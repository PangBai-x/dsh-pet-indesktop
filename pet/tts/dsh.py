# -*- coding: utf-8 -*-
"""DSH 语音合成 provider（M4 / D53）：桌宠所有出声的**主**后端，本地 TTS 只在它没出声时兜底。

红线 8：TTS 的供应商 / 凭据 / 音色配置全在 DSH 插件（tts row）；桌宠这里只有一个
连接面（`chat.dsh` 的地址与口令）。请求形状：

    POST {base_url}/pet/v1/tts   {text, session_id?, entry?}   + 请求头 x-pet-strips-actions: 1
      → 200 {ok, url: "/pet/v1/tts/<key>.mp3", key, cached, ms, ring, ringName}
      → 4xx/5xx {error: {code, message}}（插件按红线 7 显式报错，这里原样上抛）
    GET  {base_url}{url}         → audio/mpeg 字节

**括号里的动作不念**（4.4.72）：桌宠在客户端先剥括号舞台指示
（``chat_reply_voice.strip_actions``），送去合成的句子只剩说出口的话，也不会整句都是
动作。请求头 :data:`STRIPS_ACTIONS_HEADER` 把这件事告诉插件——插件据此把「剥完没话
可念」的请求直接回绝（422 ``tts-nothing-to-speak``），不再按原文把动作念出来；不带
这个头的旧桌宠仍走插件的过渡口径（按原文合成，免得它退本地引擎念动作还冒泡报错）。

**每条请求都带归属**（R24 追加，用户口径「只要发声都按档的 TTS 链」）——插件据此
决定走哪个档的那一环、用哪个音色、过不过这个档的语音开关：

* 有对话的（回复朗读 / 直播回复 / 主动消息）带 ``plan["session_id"]``（D98）；
* 指定了入口的（识屏回复、取件只知道入口的）带 ``plan["entry"]``；
* 都没有的（报时 / 节日 / 待办 / 自言自语）带桌宠主对话的入口（连接配置的
  ``entry``，出厂 ``pet-ai``）= 桌宠当前这个人的档。连接配置里连入口名都没有才
  什么都不带，插件按「未绑档」处理。
* 4.4.69 起**入口一直带**（有会话时也带）：会话在插件那边过期 / 认不出时，插件退到
  这个入口当前绑定的档，不再悄悄按「未绑档」走（未绑档 = 语音合成里排第一的供应商）。

**本地文件名由插件决定**（``names_output``）：响应里的 ``key`` 是插件按「生效的
合成环 + 音色 + 文本」算的内容哈希键。``plan["cache_dir"]`` 给了就把最终文件定在
``<cache_dir>/dsh-<key>.mp3``——换档、换音色、换供应商都会换键、换文件，桌宠这边
的缓存不可能把旧声音播给新配置听；同一个键本地已有完整文件时直接返回路径、
不再下载。

**结论与故障分开**（红线 7）：插件连上了并回答**明确的 TTS 结论**——错误码在
:data:`VERDICT_CODES` 里（4.4.70 起只剩「这个档按设置不出声」）——抛
:class:`TtsRefused`，服务层停掉尝试链、只出文字；**其余一切失败**都是普通异常，
服务层照常回退到本地 edge：连不上（未启用 / 拒绝连接 / 超时）、非结论的 HTTP 错误
（405 路由不存在 / 404 / 401 / 网关 5xx 等「DSH 这一环现在用不了」），以及 4.4.70
起插件自己的合成失败（502 ``tts-failed``：同一供应商重试耗尽——用户口径「重试 3 次
还错就直接走桌宠 edge」，此时本地引擎是唯一的兜底）。edge 再失败只出文字
（4.4.64 起 SAPI 已删）。4.4.62 用户反馈：填了 DSH 地址但服务端回 405 合成失败时，
桌宠不再回退本地 TTS、只出文字——根因是这里把所有 HTTPError 都当成了插件结论。

本模块顶层不 import Qt、不 import `pet.chat`：连接参数通过 :func:`configure` 注入
一个配置对象（AppShell 启动时调一次），读的时候才取 `chat_settings().dsh`。
"""

from __future__ import annotations

import json
import logging
import re
import urllib.error
import urllib.request
from pathlib import Path

from .base import TtsProvider, TtsRefused, TtsUnavailable, register

logger = logging.getLogger(__name__)

AVAILABILITY_CODE = "dsh-not-connected"
UNAVAILABLE_MESSAGE = "DSH 未连接：在 设置 → DSH 连接 里填写地址与口令"
#: 单次请求超时（秒）：合成整段回复可能要几秒，别把用户等待拖到一分钟。
#:
#: 必须比插件**一句话的总预算**略长（插件 0.2.4 起首次 ≤12 秒 + 重试 3 次各 ≤6 秒
#: = 30 秒，``TTS_TIMEOUT_MS``）：桌宠等到的一定是插件的结论——音频，或「同环重试
#: 耗尽」的显式失败——然后才决定改用本地引擎。两边同时超时的话桌宠拿不到任何
#: 结论，只能自己退本地，而插件那头其实还在重试。
#: 4.4.69 的教训：旧值与插件单环超时相等（30 秒），主环每次挂死都是桌宠先放弃。
REQUEST_TIMEOUT_S = 35.0
#: 插件内容哈希键的形状（与插件 ``GET /pet/v1/tts/{key}.mp3`` 路由同一条正则）；
#: 对不上就不拿它当文件名，命名权交回调用方。
KEY_PATTERN = re.compile(r"^[0-9a-f]{8,64}$")
#: 本地缓存文件名前缀：与桌宠自己的 16 位内容键、其它后端的产物区分开。
CACHE_PREFIX = "dsh-"
#: 插件对这次合成下了**结论**、桌宠据此停链的错误码。4.4.70 起只剩一个：
#: ``tts-disabled``——档按设置关了语音生成 / 额度用完（403）。那是用户在插件里的
#: 设置，退到本地引擎出声等于绕过它（R24 追加）。
#:
#: 不在其中（= 普通失败，服务层回退本地 edge）：``tts-failed`` 插件同一供应商重试
#: 耗尽（502）、``tts-unavailable`` 插件侧 tts 服务未就绪（503）、``tts-cache-miss``
#: 取音频时插件缓存里已无此键（404）——4.4.70 起；以及其它 HTTP 错误，尤其
#: ``method-not-allowed``（405，路由不存在：DSH 没装 pet-suite / 端口被别的服务
#: 占着）。
VERDICT_CODES = frozenset({"tts-disabled"})

#: 4.4.72：桌宠在客户端先剥括号舞台指示（``chat_reply_voice.strip_actions``）。每条合成
#: 请求都带这个头（值 1）向插件声明该能力——头名与插件 ``api.ts`` 读的是同一个。
STRIPS_ACTIONS_HEADER = "x-pet-strips-actions"

#: AppShell 注入的配置对象（只在 provider 里按需读，不做快照）。
_config = None


def fallback_category(text) -> str:
    """这次失败属于哪一类：给用户看的一句，不带地址 / 口令 / 响应体细节。

    回退本地引擎出声时要冒泡说明「为什么这句不是插件里配的音色」（4.4.69），冒泡里
    只放这个分类；完整原因照旧进日志。
    """
    raw = str(text or "")
    low = raw.lower()
    if "冷却中" in raw:
        # 插件里这家供应商刚失败过、还在冷却：这一次没有重试，说清楚是上一次的余波。
        return "插件里这家供应商刚失败过，冷却中"
    if "tts-failed" in low:
        # 插件同一供应商重试耗尽（502）：说人话，别让用户去猜「HTTP 502」是什么。
        return "插件合成失败（重试后仍失败）"
    match = re.search(r"HTTP (\d{3})", raw)
    if match:
        return f"插件返回 HTTP {match.group(1)}"
    if "timed out" in low or "timeout" in low:
        return "请求超时"
    if "空音频" in raw or "未返回音频" in raw or "不是 json" in low:
        return "插件没给出音频"
    return "连不上 DSH"


class DshTtsError(RuntimeError):
    """DSH 这一环这次没出声（**不是**需要停链的结论）：服务层照常回退本地引擎。

    包括连不上 / 超时 / 非结论 HTTP 错误，以及 4.4.70 起插件自己的合成失败
    （502 ``tts-failed``）。``category``（:func:`fallback_category`）是给用户看的一句
    原因：回退本地引擎出声时服务层冒泡说明「为什么这句不是插件里配的音色」——否则
    用户只听出音色变了，不知道这句是哪一头的 TTS 念的。
    """

    def __init__(self, message: str) -> None:
        super().__init__(message)
        self.category = fallback_category(message)


def configure(config) -> None:
    """注入配置对象（AppShell 启动时调一次）；传 ``None`` 解除（测试用）。"""
    global _config
    _config = config


def _dsh_settings():
    if _config is None:
        return None
    try:
        return _config.chat_settings().dsh
    except Exception:  # noqa: BLE001 —— 配置面不可用按未连接处理（显式在 availability 里说）
        logger.exception("读取 DSH 连接配置失败（语音合成按未连接处理）")
        return None


def endpoint() -> tuple[str, str] | None:
    """当前 DSH 端点 ``(base_url, token)``；未启用/未配地址 = ``None``。"""
    dsh = _dsh_settings()
    if dsh is None or not getattr(dsh, "enabled", False):
        return None
    base = str(getattr(dsh, "base_url", "") or "").strip().rstrip("/")
    if not base:
        return None
    return base, str(getattr(dsh, "token", "") or "")


def ready() -> bool:
    return endpoint() is not None


def main_entry() -> str:
    """桌宠主对话的入口名（连接配置的 ``entry``，出厂 ``pet-ai``）；没配 = 空串。

    没有对话可带的出声（报时 / 提醒 / 自言自语）按这个入口**当前绑定的档**念——
    桌宠当前是哪个人，就用在插件里给那个人配的 TTS。
    """
    dsh = _dsh_settings()
    return str(getattr(dsh, "entry", "") or "").strip()



class DshTtsProvider(TtsProvider):
    id = "dsh"
    label = "DSH 语音合成（插件 tts）"
    #: 不是「后备」：链序由 ``pet/voice_chime.synth_attempts`` 决定（DSH 在前）。
    is_fallback = False
    #: 不进设置页（D54 用户口径）：供应商 / 凭据 / 音色全在 DSH 插件 tts row
    #: （红线 8），桌宠对它没有任何本地参数；是否出声由各功能自己的语音播报
    #: 开关决定（4.4.62 起总开关删除）。
    in_settings = False
    availability_code = AVAILABILITY_CODE
    unavailable_message = UNAVAILABLE_MESSAGE
    fields = ()
    #: 音频叫什么名字由插件的内容哈希键决定（见模块文档「本地文件名由插件决定」）。
    names_output = True

    def plan(self, values: dict) -> dict:
        return {
            "provider": self.id,
            "ext": "mp3",
        }

    def flavor(self, values: dict) -> str:
        # 地址进 flavor：换 DSH 服务器后不该命中旧音频缓存。
        base = endpoint()
        return base[0] if base else ""

    def availability(self, values: dict) -> str:
        return "" if ready() else AVAILABILITY_CODE

    def synth(self, text: str, plan: dict, out_path) -> str | None:
        target = endpoint()
        if target is None:
            raise TtsUnavailable(AVAILABILITY_CODE, UNAVAILABLE_MESSAGE)
        base, token = target
        payload = {
            "text": str(text or ""),
        }
        scope = plan if isinstance(plan, dict) else {}
        # 归属（见模块文档）：会话优先；入口**一直带**（4.4.69）——会话在插件那边过期
        # 或认不出时，插件退到这个入口当前绑定的档，而不是悄悄按「未绑档」走（未绑档 =
        # 语音合成里排第一的供应商，不是档里绑的那一个）。旧插件多带一个 entry 不受影响。
        session_id = str(scope.get("session_id") or "").strip()
        entry = str(scope.get("entry") or "").strip() or main_entry()
        if session_id:
            payload["session_id"] = session_id
        if entry:
            payload["entry"] = entry
        headers = {"content-type": "application/json", STRIPS_ACTIONS_HEADER: "1"}
        if token:
            headers["authorization"] = f"Bearer {token}"
        request = urllib.request.Request(
            f"{base}/pet/v1/tts",
            data=json.dumps(payload, ensure_ascii=False).encode("utf-8"),
            headers=headers,
            method="POST",
        )
        try:
            with urllib.request.urlopen(request, timeout=REQUEST_TIMEOUT_S) as response:
                raw = response.read()
        except urllib.error.HTTPError as exc:
            # 只有插件明确结论（VERDICT_CODES，现只剩「这个档按设置不出声」）才停链：
            # 那是用户在插件里的设置，退到本地引擎出声等于绕过它（R24 追加）。其余
            # 一律 = DSH 这一环这次没出声，抛普通异常让服务层照常回退本地 edge
            # （405 等：4.4.63；插件合成失败 502：4.4.70）。
            code, message = _classify_http_error(exc)
            if code in VERDICT_CODES:
                raise TtsRefused(code, message or f"HTTP {exc.code}") from exc
            raise DshTtsError(
                f"DSH 语音合成返回 HTTP {exc.code}："
                f"{message or '插件未处理该请求（非合成结论，回退本地语音）'}"
            ) from exc
        except Exception as exc:  # noqa: BLE001 —— 网络/超时统一上抛给回退链
            raise DshTtsError(f"DSH 语音合成请求失败：{exc}") from exc
        try:
            body = json.loads(raw.decode("utf-8"))
        except Exception as exc:  # noqa: BLE001
            raise DshTtsError(f"DSH 语音合成返回不是 JSON：{exc}") from exc
        url = str((body or {}).get("url") or "")
        # 来源留痕（4.4.69）：每一句是谁念的都记一笔。插件 0.2.4 起一句话只认一环
        # （未绑档 = 排第一的供应商，已绑档 = 档绑定的那一环）——「音色和设置里不一样」
        # 时先查这里，再对插件的 GET /pet/v1/debug/tts-trace（那边记着每次尝试的结果）。
        ring = str((body or {}).get("ring") or "")
        ring_name = str((body or {}).get("ringName") or ring)
        logger.info(
            "语音来源：DSH 插件语音合成 · 环「%s」(%s) · %s · 归属 %s",
            ring_name, ring or "?",
            "缓存命中" if (body or {}).get("cached")
            else f"新合成 {(body or {}).get('ms') or '?'}ms",
            f"会话 {session_id}" if session_id else (f"入口 {entry}" if entry else "未给"),
        )
        if not url:
            # 插件答应了却没给地址：按「答非所问」处理（普通异常，可回退）——它没有
            # 对这次合成下结论，谈不上停链。
            raise DshTtsError(f"DSH 语音合成未返回音频地址：{str(body)[:200]}")
        final: Path | None = None
        cache_dir = str(scope.get("cache_dir") or "").strip()
        key = str((body or {}).get("key") or "")
        if cache_dir and KEY_PATTERN.match(key):
            final = Path(cache_dir) / f"{CACHE_PREFIX}{key}.mp3"
            if final.is_file() and final.stat().st_size > 0:
                # 同一个键 = 插件那头同一段音频；本地这份是完整的，不必再下载。
                return str(final)
        audio_url = url if url.startswith(("http://", "https://")) else f"{base}{url}"
        audio_request = urllib.request.Request(
            audio_url,
            headers=({"authorization": f"Bearer {token}"} if token else {}),
            method="GET",
        )
        try:
            with urllib.request.urlopen(audio_request, timeout=REQUEST_TIMEOUT_S) as response:
                audio = response.read()
        except urllib.error.HTTPError as exc:
            # 取音频时的结论（403 tts-disabled）同样停链；404 tts-cache-miss（缓存已被
            # 清理）与其它 HTTP 错误是这一环没出声，回退本地语音（4.4.70）。
            code, message = _classify_http_error(exc)
            if code in VERDICT_CODES:
                raise TtsRefused(code, message or f"HTTP {exc.code}") from exc
            raise DshTtsError(
                f"DSH 语音合成音频下载返回 HTTP {exc.code}："
                f"{message or '插件未处理该请求（非合成结论，回退本地语音）'}"
            ) from exc
        except Exception as exc:  # noqa: BLE001 —— 传输层没走完（超时 / 断开）：可回退
            raise DshTtsError(f"DSH 语音合成音频下载失败：{exc}") from exc
        if not audio:
            raise DshTtsError("DSH 语音合成返回空音频")
        Path(out_path).write_bytes(audio)
        # 音频已在 out_path（调用方原子换名到 final）；None = 命名权留给调用方。
        return str(final) if final is not None else None


def _classify_http_error(exc) -> tuple[str, str]:
    """HTTP 错误响应体 → ``(code, message)``；读不出/空体给空串（不是插件结论）。"""
    detail = ""
    try:
        detail = exc.read().decode("utf-8", "replace")
    except Exception:  # noqa: BLE001
        pass
    return _error_code(detail), _error_message(detail)


def _error_code(detail: str) -> str:
    """插件错误体里的原因码（``{error:{code,message}}``）；没有 = 空串。"""
    try:
        body = json.loads(str(detail or "").strip() or "null")
    except Exception:  # noqa: BLE001
        return ""
    error = (body or {}).get("error") if isinstance(body, dict) else None
    return str(error.get("code") or "").strip() if isinstance(error, dict) else ""


def _error_message(detail: str) -> str:
    """插件错误体 → 用户可读一句（``{error:{code,message}}`` 或纯文本）。"""
    text = str(detail or "").strip()
    if not text:
        return ""
    try:
        body = json.loads(text)
    except Exception:  # noqa: BLE001
        return text[:300]
    error = (body or {}).get("error") if isinstance(body, dict) else None
    if isinstance(error, dict):
        message = str(error.get("message") or "").strip()
        code = str(error.get("code") or "").strip()
        return f"{message}（{code}）" if message and code else message or code
    if isinstance(error, str):
        return error
    return text[:300]


PROVIDER = register(DshTtsProvider())
