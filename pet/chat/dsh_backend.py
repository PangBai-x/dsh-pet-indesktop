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

import json
import threading
import uuid
from typing import Any, Iterator
from urllib import error as urlerror
from urllib import request as urlrequest

from .models import DshSettings
from .providers import StreamEvent

REQUEST_TIMEOUT = 30.0
_TOOL_ARGS_PREVIEW_CHARS = 120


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


def extract_user_text(messages: list[dict[str, Any]]) -> str | None:
    """取最新一条**纯文本**用户消息（历史留在 DSH，重复内容不上网）。"""
    for message in reversed(messages or []):
        if not isinstance(message, dict) or message.get("role") != "user":
            continue
        content = message.get("content")
        if isinstance(content, str) and content.strip():
            return content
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
        self._session_lock = threading.Lock()
        self.last_client_msg_id: str | None = None

    # ── HTTP 基础面 ──────────────────────────────────────────────────────

    def _open(self, path: str, payload: dict[str, Any] | None = None, timeout: float = REQUEST_TIMEOUT):
        url = f"{self.settings.base_url}{path}"
        headers = {"accept": "text/event-stream" if payload is None and path.endswith("/health") is False else "*/*"}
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

    def resolve_session(self, force: bool = False) -> str:
        with self._session_lock:
            if self._session_id and not force:
                return self._session_id
            response = self._open("/pet/v1/sessions", {"channel": self.settings.entry})
            with response:
                body = json.loads(response.read().decode("utf-8"))
            session_id = str((body or {}).get("sessionId") or "")
            if not session_id:
                raise DshBackendError("DSH 会话解析失败：响应缺少 sessionId")
            self._session_id = session_id
            return session_id

    def health(self) -> dict[str, Any]:
        response = self._open("/pet/v1/health")
        with response:
            return json.loads(response.read().decode("utf-8"))

    def fetch_history(self, session_id: str | None = None, before: int | None = None, limit: int = 50) -> list[dict[str, Any]]:
        """拉历史（真相在 DSH）：GET messages 倒序游标分页 → 降序 seq 行投影。

        返回 [{role: user|assistant, text, time, seq}]（tool 行跳过——那是过程
        不是对话面；interrupted/空 assistant 行跳过，与 wire.projectEvent 同口径）。
        本地文件只是缓存，绝不回写（红线 6）。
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
            text = row.get("text")
            if role not in ("user", "assistant") or not isinstance(text, str) or not text:
                continue
            rows.append({
                "role": role,
                "text": text,
                "time": row.get("time") or 0,
                "seq": row.get("seq") or 0,
            })
        return rows

    # ── provider 兼容面：stream 生成器 ────────────────────────────────────

    def stream(
        self,
        messages: list[dict[str, Any]],
        config: Any,
        cancel_event: threading.Event,
        response_holder: list | None = None,
    ) -> Iterator[str | StreamEvent]:
        text = extract_user_text(messages)
        if not text:
            raise DshBackendError("没有可发送的用户文本（历史留在 DSH，本后端只发最新一条）")
        session_id = self.resolve_session()
        client_msg_id = f"pet-{uuid.uuid4().hex}"
        self.last_client_msg_id = client_msg_id
        payload = {"text": text, "client_msg_id": client_msg_id}
        response = self._open(f"/pet/v1/sessions/{session_id}/messages", payload, timeout=600.0)
        if response_holder is not None:
            response_holder.append(response)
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
