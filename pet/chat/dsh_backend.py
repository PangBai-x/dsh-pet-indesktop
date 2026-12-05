"""DshBackend：桌宠 ↔ DSH 插件 /pet/v1 的 HTTP+SSE 客户端（M2.3，设计稿 §14.2）。

单一真相在 DSH（会话/记忆/模型/工具都在插件侧）：本后端不携带任何本地 LLM 逻辑，
**不保留本地 provider 回退**——DSH 掉线/未配置显式报错（红线 7），绝不静默。
对话历史留在 DSH 会话里：每次发送只带最新一条用户文本（extract_user_text），
client_msg_id（pet-<uuid>）幂等去重由插件负责（设计稿 §5）。

接口形状与 OpenAICompatibleProvider 对齐（stream 生成器 yield str/StreamEvent），
``ChatService._Worker`` 零改动切换后端。事件映射（§5 契约）：

    token → 正文增量（str）
    tool  → StreamEvent('status', '🔧 …')（非正文活动行）
    done  → 结束（completed/aborted/error 任何理由都视为流结束，文本由增量拼出）
    error → DshBackendError（ChatService.failed 显式报错卡）

归属性事实（DEVELOPMENT §8 事实 33-36）：SSE 无 done/error 帧即断流 = 显式报错；
取消路径（cancel_event）静默停——那是用户主动停止，不是故障。
"""

from __future__ import annotations

import base64
import json
import threading
import uuid
from typing import Any, Iterator
from urllib import error as urlerror
from urllib import request as urlrequest

from .models import DshSettings
from .providers import StreamEvent

from .. import __version__

REQUEST_TIMEOUT = 30.0
_TOOL_ARGS_PREVIEW_CHARS = 120
_IMAGE_NAME_BY_MIME = {
    "image/png": "image.png",
    "image/jpeg": "image.jpg",
    "image/webp": "image.webp",
    "image/gif": "image.gif",
}


class DshBackendError(RuntimeError):
    """DSH 后端不可用 / 未配置 / 流式失败——ChatService.failed 直接展示。"""


# ── 纯函数：SSE 解析与事件映射（单测覆盖） ───────────────────────────────────


class SseFrameParser:
    """增量 SSE 帧解析：event:/data: 行 + 空行成帧；注释行（: ping）丢弃。

    feed() 接收任意切片（str），返回该切片里凑齐的 (event, data_json) 帧；
    缓冲区跨切片保留（curl/urllib 分块到达是常态）。CRLF 容忍。
    """

    def __init__(self) -> None:
        self._buffer = ""

    def feed(self, chunk: str) -> list[tuple[str, str]]:
        self._buffer += chunk
        frames: list[tuple[str, str]] = []
        while "\n\n" in self._buffer or "\r\n\r\n" in self._buffer:
            sep = "\r\n\r\n" if "\r\n\r\n" in self._buffer and (
                "\n\n" not in self._buffer or self._buffer.index("\r\n\r\n") < self._buffer.index("\n\n")
            ) else "\n\n"
            raw, self._buffer = self._buffer.split(sep, 1)
            event, data = self._parse_frame(raw)
            if data is not None:
                frames.append((event, data))
        return frames

    @staticmethod
    def _parse_frame(raw: str) -> tuple[str, str | None]:
        event = "message"
        data_lines: list[str] = []
        for line in raw.replace("\r\n", "\n").split("\n"):
            if not line or line.startswith(":"):
                continue
            if line.startswith("event:"):
                event = line[len("event:"):].strip()
            elif line.startswith("data:"):
                data_lines.append(line[len("data:"):].strip())
        if not data_lines:
            return event, None
        return event, "\n".join(data_lines)


def map_sse_event(event: str, data: Any) -> tuple[str, Any, Any]:
    """一帧 SSE → 输出动作三元组 (kind, payload, extra)。

    kind ∈ text/activity/end/skip/fail：
      ('text', t, None)             正文增量 → 上层 yield str
      ('activity', 'status', text)  工具活动 → 上层 yield StreamEvent
      ('end', reason, None)         回合结束（reason: completed/aborted/error/…）
      ('skip', None, None)          非契约事件（assistant/message 等），忽略
      ('fail', message, None)       error 事件 → 上层抛 DshBackendError
    """
    if event == "token":
        text = data.get("text") if isinstance(data, dict) else None
        if isinstance(text, str) and text:
            return ("text", text, None)
        return ("skip", None, None)
    if event == "tool" and isinstance(data, dict):
        phase = data.get("phase")
        name = str(data.get("name") or "")
        call_id = str(data.get("callId") or "")
        if phase == "call":
            args = str(data.get("arguments") or "")
            preview = args[:_TOOL_ARGS_PREVIEW_CHARS] + ("…" if len(args) > _TOOL_ARGS_PREVIEW_CHARS else "")
            label = f"🔧 调用工具 {name}" + (f"（{preview}）" if preview else "")
            return ("activity", label, "status")
        if phase == "result":
            label = f"🔧 工具返回 {name or call_id}" + ("（失败）" if data.get("isError") else "")
            return ("activity", label, "status")
        return ("skip", None, None)
    if event == "done" and isinstance(data, dict):
        return ("end", str(data.get("reason") or "unknown"), None)
    if event == "error":
        if isinstance(data, dict):
            code = str(data.get("code") or "")
            message = str(data.get("message") or "")
            return ("fail", f"DSH 后端错误（{code}）：{message}" if code else message or "DSH 后端错误", None)
        return ("fail", "DSH 后端错误", None)
    return ("skip", None, None)


def _parse_data_url(url: str) -> tuple[str, bytes] | None:
    """data:{mime};base64,{b64} → (mime, bytes)；非图片 / 非 base64 / 解码失败 → None。"""
    if not url.startswith("data:"):
        return None
    head, _, payload = url.partition(",")
    meta = head[len("data:"):]
    mime = meta.split(";")[0].strip().lower()
    if not mime.startswith("image/") or "base64" not in meta:
        return None
    try:
        data = base64.b64decode(payload, validate=True)
    except Exception:
        return None
    if not data:
        return None
    return (mime, data)


def parse_user_message(content: Any) -> tuple[str, list[tuple[str, bytes]]]:
    """最新一条用户消息 content（str | OpenAI 多模态块数组）→ (文本, 图片[(mime, bytes)])。

    多模态形状 = 桌宠主窗 `image_payloads()` 的既有产物：
    ``{"type":"image_url","image_url":{"url":"data:{mime};base64,…"}}``——
    M3.2 接缝：DshProvider.stream 把这些图片上传成 DSH 附件引用（M3.1 协议，
    事实 38），调用方零改动。非图片 / 非内联 data URL 的块一律跳过（文件解读
    走纯文本提取，不经此路径）。
    """
    if isinstance(content, str):
        return (content, [])
    if not isinstance(content, list):
        return ("", [])
    parts: list[str] = []
    images: list[tuple[str, bytes]] = []
    for block in content:
        if isinstance(block, str):
            parts.append(block)
            continue
        if not isinstance(block, dict):
            continue
        block_type = block.get("type")
        if block_type == "text" and isinstance(block.get("text"), str):
            parts.append(block["text"])
        elif block_type == "image_url":
            holder = block.get("image_url")
            url = holder.get("url") if isinstance(holder, dict) else None
            parsed = _parse_data_url(url) if isinstance(url, str) else None
            if parsed is not None:
                images.append(parsed)
    return ("\n".join(part for part in parts if part), images)


def extract_user_text(messages: list[dict[str, Any]]) -> str | None:
    """取最新一条用户消息的文本（多模态块数组的 text 块也算；历史留在 DSH）。"""
    for message in reversed(messages or []):
        if not isinstance(message, dict) or message.get("role") != "user":
            continue
        text, _images = parse_user_message(message.get("content"))
        if text.strip():
            return text
    return None


# ── 后端选择工厂（连接配置本体在 models.DshSettings / ChatSettings.dsh） ──────


def chat_provider_for(settings: Any):
    """按 ChatSettings 挑聊天后端：dsh.enabled → DshProvider（无本地回退，红线 8
    "所有 AI 配置在 DSH 插件设置"）；未启用 → 上游 OpenAICompatibleProvider（过渡态）。"""
    dsh = getattr(settings, "dsh", None)
    if dsh is not None and getattr(dsh, "enabled", False):
        return DshProvider(dsh)
    from .providers import OpenAICompatibleProvider

    return OpenAICompatibleProvider()


# ── DshProvider：provider 兼容的 DSH 后端 ────────────────────────────────────


class DshProvider:
    """HTTP+SSE 后端。线程模型与 OpenAICompatibleProvider 相同：stream() 在
    ChatService 的 worker QThread 里跑，cancel_event 置位即停。"""

    def __init__(self, settings: DshSettings, opener: Any = None) -> None:
        self.settings = settings
        self._opener = opener or urlrequest.urlopen
        self._session_id: str | None = None
        # D80：DSH 会话标题（最近一次 /pet/v1/sessions 响应值；未解析为空串）
        self._session_title: str = ""
        self._session_lock = threading.Lock()
        self.last_client_msg_id: str | None = None

    # ── HTTP 基础面 ──────────────────────────────────────────────────────

    def _open(self, path: str, payload: dict[str, Any] | None = None, timeout: float = REQUEST_TIMEOUT):
        url = f"{self.settings.base_url}{path}"
        headers = {"accept": "text/event-stream" if payload is None and path.endswith("/health") is False else "*/*"}
        # 客户端标识（whale.8）：插件用它记在线状态（/pet/v1/pet/status），
        # 也用于区分桌宠与浏览器来源；每次请求都带，不依赖会话是否已解析。
        headers["x-pet-client-id"] = "pet"
        headers["x-pet-client-version"] = str(__version__)
        data = None
        if payload is not None:
            data = json.dumps(payload, ensure_ascii=False).encode("utf-8")
            headers["content-type"] = "application/json"
        if self.settings.token:
            headers["authorization"] = f"Bearer {self.settings.token}"
        request = urlrequest.Request(url, data=data, headers=headers, method="POST" if data is not None else "GET")
        try:
            return self._opener(request, timeout=timeout)
        except urlerror.HTTPError as exc:
            detail = ""
            try:
                detail = exc.read().decode("utf-8", "replace")[:300]
            except Exception:
                pass
            raise DshBackendError(f"DSH {path} HTTP {exc.code}: {detail or exc.reason}") from exc
        except (urlerror.URLError, OSError, TimeoutError) as exc:
            raise DshBackendError(f"DSH 连接失败（{self.settings.base_url}）：{exc}") from exc

    # ── 会话解析（缓存；409 = D22 档未配置 → 显式报错） ─────────────────────

    def resolve_session(self, force: bool = False, entry: str | None = None) -> str:
        """解析（或缓存）某入口当前绑定档的会话 id。

        ``entry`` 默认本后端配置的那个入口；侧栏点开「看看屏幕」等其它入口的
        会话时传该入口，换档检测才对得是**那一条**（D103）。
        """
        channel = entry or self.settings.entry
        with self._session_lock:
            if self._session_id and not force and channel == self.settings.entry:
                return self._session_id
            response = self._open("/pet/v1/sessions", {"channel": channel})
            with response:
                body = json.loads(response.read().decode("utf-8"))
            session_id = str((body or {}).get("sessionId") or "")
            if not session_id:
                raise DshBackendError("DSH 会话解析失败：响应缺少 sessionId")
            title = (body or {}).get("title")
            if isinstance(title, str) and title.strip():
                # 只覆盖非空标题：旧插件不返回 title 时保留上次已知值
                self._session_title = title.strip()
            self._session_id = session_id
            return session_id

    def pin_session(self, session_id: str) -> None:
        """把发送目标钉到指定会话（D103）。

        侧栏里点开的是「某个入口某档」的那条真会话，用户在那儿打字就该进那条
        ——`stream()` 走 ``resolve_session()``，所以发送前把缓存改成它即可。
        """
        session_id = str(session_id or "").strip()
        if not session_id:
            return
        with self._session_lock:
            self._session_id = session_id

    def session_title(self) -> str:
        """DSH 会话标题（D80；最近一次 resolve 响应值，未解析/旧插件为空串）。

        房间名以 DSH 为准：插件回传实时投影，用户在 DSH 改名后下次开窗同步。
        """
        with self._session_lock:
            return self._session_title

    def health(self) -> dict[str, Any]:
        response = self._open("/pet/v1/health")
        with response:
            return json.loads(response.read().decode("utf-8"))

    def fetch_history(self, session_id: str | None = None, before: int | None = None, limit: int = 50) -> list[dict[str, Any]]:
        """拉历史（真相在 DSH）：GET messages 倒序游标分页 → 降序 seq 行投影。

        返回 [{role: user|assistant, text, time, seq}]（tool 行跳过——那是过程
        不是对话面；interrupted/空 assistant 行跳过，与 wire.projectEvent 同口径）。
        M3.2：带附件的行渲染占位（`[图片 {name}]`）——纯图行 text 为空但 attachments>0，
        不跳过；文图混排在文本后追加占位。本地文件只是缓存，绝不回写（红线 6）。
        """
        sid = session_id or self.resolve_session()
        query = f"?limit={max(1, min(int(limit), 200))}"
        if before is not None:
            query += f"&before={int(before)}"
        response = self._open(f"/pet/v1/sessions/{sid}/messages{query}")
        with response:
            body = json.loads(response.read().decode("utf-8"))
        rows: list[dict[str, Any]] = []
        for row in (body or {}).get("messages") or []:
            if not isinstance(row, dict):
                continue
            role = row.get("role")
            if role not in ("user", "assistant"):
                continue
            text = row.get("text")
            text = text if isinstance(text, str) else ""
            names = row.get("attachmentNames") if isinstance(row.get("attachmentNames"), list) else []
            placeholders = "\n".join(f"[图片 {name}]" for name in names if isinstance(name, str) and name)
            combined = f"{text}\n{placeholders}" if text and placeholders else (text or placeholders)
            if not combined:
                continue
            rows.append({
                "role": role,
                "text": combined,
                "time": row.get("time") or 0,
                "seq": row.get("seq") or 0,
            })
        return rows

    def list_sessions(self) -> list[dict[str, Any]]:
        """枚举 pet 会话映射（GET /pet/v1/sessions，D67 live 轮询用面）。

        返回 [{entry, slotId, sessionId, createdAt, cardId}]——按映射全量投影，
        调用方（live_relay）按 entry 前缀自滤三窗。HTTP 错误照常抛
        :class:`DshBackendError`（轮询线程留痕退避）。
        """
        response = self._open("/pet/v1/sessions")
        with response:
            body = json.loads(response.read().decode("utf-8"))
        rows = (body or {}).get("sessions")
        if not isinstance(rows, list):
            return []
        return [row for row in rows if isinstance(row, dict)]

    def live_status(self) -> dict[str, Any] | None:
        """GET /pet/v1/live/status（live 组件关 = HTTP 404 → None，不算错误）。

        D67 消费面只有 ``speak`` 一个键（是否朗读由插件配置决定、桌宠执行）；
        其余状态键是插件排查面，这里不解释。
        """
        try:
            response = self._open("/pet/v1/live/status")
        except DshBackendError as exc:
            if getattr(getattr(exc, "__cause__", None), "code", None) == 404:
                return None
            raise
        with response:
            body = json.loads(response.read().decode("utf-8"))
        return body if isinstance(body, dict) else None

    # ── 附件上传（M3.1 协议：{kind, data:<base64>, name?} → 宿主 ref 原样） ──

    def upload_attachment(self, mime: str, data: bytes, name: str | None = None) -> dict[str, Any]:
        """上传一张图片 → ImageAttachmentRef（sha256 内容寻址，事实 38）。"""
        session_id = self.resolve_session()
        payload = {
            "kind": "image",
            "data": base64.b64encode(data).decode("ascii"),
            "name": name or _IMAGE_NAME_BY_MIME.get(mime, "image.bin"),
        }
        response = self._open(f"/pet/v1/sessions/{session_id}/attachments", payload, timeout=REQUEST_TIMEOUT)
        with response:
            body = json.loads(response.read().decode("utf-8"))
        ref = (body or {}).get("attachment")
        if not isinstance(ref, dict) or not ref.get("attachmentId"):
            raise DshBackendError("DSH 附件上传失败：响应缺少 attachmentId")
        return ref

    # ── 纯转写（D97）：wav → /stt → 文本，不入会话 ────────────────────────

    def transcribe(self, audio: bytes, session_id: str | None = None) -> str:
        """纯转写：16k mono wav → ``POST /pet/v1/stt`` → ``{text}``。

        与 :meth:`send_voice` 的区别是**不入会话、不产生回复**——聊天窗输入框旁的
        麦克风按钮用它：转写结果填进输入框等用户编辑（D25 口径，与 DSH Web 的
        ``voice.mjs`` 同一个端点、同一语义）。

        ``session_id`` 给了且映射到档时，插件按该档的 D22 stt 闸门计次；不给 =
        纯调试调用、不占档频次。调用方（桌宠聊天窗）应尽量给：用户在哪个会话里
        按的麦克风，就该按那个会话所属档计。

        STT 未配置 / 档禁用 / 供应商失败都是 HTTP 错误（插件原样给中文 detail），
        统一转成 :class:`DshBackendError` 显式报出（红线 7）。
        """
        if not audio:
            raise DshBackendError("语音识别失败：音频为空")
        payload: dict[str, Any] = {"audio": base64.b64encode(audio).decode("ascii")}
        if session_id:
            payload["session_id"] = session_id
        # 识别是同步阻塞的（供应商链最长要跑十几秒），超时给足；短于 30s 会把
        # 正常的云端识别误判成连接失败。
        response = self._open("/pet/v1/stt", payload, timeout=120.0)
        with response:
            try:
                body = json.loads(response.read().decode("utf-8"))
            except (ValueError, OSError) as exc:
                raise DshBackendError(f"语音识别失败：响应不是合法 JSON（{exc}）") from exc
        text = str((body or {}).get("text") or "").strip()
        if not text:
            # 静音 / 没听清：插件回空串是合法结果，但对用户必须显式说清楚，
            # 不能表现为「按了没反应」（红线 7）。
            raise DshBackendError("语音识别没有结果（可能是没听清或麦克风静音）")
        return text

    # ── 语音输入（M3.3，D17）：wav → /voice → SSE 同 messages 事件面 ──────

    def send_voice(
        self,
        audio: bytes,
        screenshot: bytes | None,
        cancel_event: threading.Event,
    ) -> Iterator[str | StreamEvent]:
        """语音输入：16k mono wav → ``POST /pet/v1/sessions/{sid}/voice`` → SSE。

        插件侧契约（M3.3 / D17）：STT 由 core 完成（红线 8），转写作为用户消息
        进会话，回复以同一 SSE 事件面返回；STT 失败/未配置/档禁用 = HTTP 错误
        （插件原样给中文 detail）或 SSE error 帧——都走 :class:`DshBackendError`
        显式报出，转写**不入会话**的语义由插件侧保证。

        ``screenshot``（F11 截图并发送）：JPEG/PNG 字节，与语音**同一条消息**
        进视觉路由（M3.1 附件协议在插件侧复用）；None = 纯语音。
        """
        if not audio:
            raise DshBackendError("语音发送失败：音频为空")
        session_id = self.resolve_session()
        client_msg_id = f"pet-{uuid.uuid4().hex}"
        self.last_client_msg_id = client_msg_id
        payload: dict[str, Any] = {
            "audio": base64.b64encode(audio).decode("ascii"),
            "client_msg_id": client_msg_id,
        }
        if screenshot:
            payload["screenshot"] = base64.b64encode(screenshot).decode("ascii")
        response = self._open(f"/pet/v1/sessions/{session_id}/voice", payload, timeout=600.0)
        yield from self._consume_sse(response, cancel_event)

    # ── SSE 消费（stream / send_voice 共用环） ────────────────────────────

    def _consume_sse(self, response: Any, cancel_event: threading.Event) -> Iterator[str | StreamEvent]:
        parser = SseFrameParser()
        produced = False
        try:
            while not cancel_event.is_set():
                chunk = response.read(1024)
                if not chunk:
                    break
                for event, raw in parser.feed(chunk.decode("utf-8", "replace")):
                    try:
                        data = json.loads(raw) if raw is not None else None
                    except json.JSONDecodeError:
                        data = None
                    kind, value, extra = map_sse_event(event, data)
                    if kind == "text":
                        produced = True
                        yield value
                    elif kind == "activity":
                        produced = True
                        yield StreamEvent(extra or "status", value)
                    elif kind == "end":
                        return
                    elif kind == "fail":
                        raise DshBackendError(value)
        finally:
            try:
                response.close()
            except Exception:
                pass
        # 走到这里 = 流关闭但没收到 done（非取消路径）→ 断流显式报错（红线 7）
        if not cancel_event.is_set():
            raise DshBackendError("SSE 流中断（未收到 done 帧）；DSH 侧回合可能仍在继续，可从历史读取")
        _ = produced  # 取消路径不校验产出

    # ── provider 兼容面：stream 生成器 ────────────────────────────────────

    def stream(
        self,
        messages: list[dict[str, Any]],
        config: Any,
        cancel_event: threading.Event,
        response_holder: list | None = None,
    ) -> Iterator[str | StreamEvent]:
        latest = next(
            (m for m in reversed(messages or []) if isinstance(m, dict) and m.get("role") == "user"),
            None,
        )
        text, images = parse_user_message(latest.get("content") if latest else None)
        if not text.strip():
            raise DshBackendError("没有可发送的用户文本（历史留在 DSH，本后端只发最新一条）")
        session_id = self.resolve_session()
        client_msg_id = f"pet-{uuid.uuid4().hex}"
        self.last_client_msg_id = client_msg_id
        payload: dict[str, Any] = {"text": text, "client_msg_id": client_msg_id}
        if images:
            # M3.2 多模态接缝：data-URL 图片 → DSH 附件（M3.1 协议）→ 引用随消息直通。
            # 上传失败显式报错（红线 7）——绝不静默丢图。
            attachments = []
            for mime, data in images:
                ref = self.upload_attachment(mime, data)
                attachments.append({"kind": "image", "attachment": ref})
            payload["attachments"] = attachments
        response = self._open(f"/pet/v1/sessions/{session_id}/messages", payload, timeout=600.0)
        if response_holder is not None:
            response_holder.append(response)
        yield from self._consume_sse(response, cancel_event)
