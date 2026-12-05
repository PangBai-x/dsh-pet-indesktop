# -*- coding: utf-8 -*-
"""DSH 语音合成 provider（M4 / D53）：桌宠朗读的**主**后端，本地 TTS 作兜底。

红线 8：TTS 的供应商 / 凭据 / 音色配置全在 DSH 插件（tts row）；桌宠这里只有一个
连接面（`chat.dsh` 的地址与口令）和两个可选覆盖（音色 / 语速）。请求形状：

    POST {base_url}/pet/v1/tts   {text, session_id?}
      → 200 {ok, url: "/pet/v1/tts/<key>.mp3", cached, ms, ring}
      → 4xx/5xx {error: {code, message}}（插件按红线 7 显式报错，这里原样上抛）
    GET  {base_url}{url}         → audio/mpeg 字节

    ``session_id`` 由合成调用方经 ``plan["session_id"]`` 透传（D98）：插件据此解析
    出档走 D64 档级 TTS 绑定，与 DSH Web 的朗读请求算出同一份内容哈希缓存键，
    跨端同文不再重复合成。懒得拿/拿不到会话的调用方（报时、节日等）不带即可，
    插件按「未绑定档」处理，与旧行为逐字一致。它只放 ``plan``（每次合成的独立
    字典），**不进 ``values``/``flavor``**——桌面本地缓存键不受影响。

服务层（`pet/voice/chime_service`）把本 provider 放在尝试链链首：DSH 连不上 / tts
组件未启用 / 未配置供应商时按既有链路回退到 edge / sapi / 豆包 / MiMo，并在日志
里留下逐环原因——不会静默降级（红线 7）。

本模块顶层不 import Qt、不 import `pet.chat`：连接参数通过 :func:`configure` 注入
一个配置对象（AppShell 启动时调一次），读的时候才取 `chat_settings().dsh`。
"""

from __future__ import annotations

import json
import logging
import urllib.error
import urllib.request
from pathlib import Path

from .base import TtsProvider, TtsUnavailable, register

logger = logging.getLogger(__name__)

AVAILABILITY_CODE = "dsh-not-connected"
UNAVAILABLE_MESSAGE = "DSH 未连接：在 设置 → DSH 连接 里填写地址与口令"
#: 单环请求超时（秒）：合成整段回复可能要几秒，别把用户等待拖到一分钟。
REQUEST_TIMEOUT_S = 30.0

#: AppShell 注入的配置对象（只在 provider 里按需读，不做快照）。
_config = None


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


def clean_speed(value) -> float:
    try:
        number = float(value)
    except (TypeError, ValueError):
        return 1.0
    return max(0.5, min(2.0, round(number, 2)))


class DshTtsProvider(TtsProvider):
    id = "dsh"
    label = "DSH 语音合成（插件 tts）"
    #: 不是「后备」：链序由 ``pet/voice_chime.synth_attempts`` 决定（DSH 在前）。
    is_fallback = False
    #: 不进设置页（D54 用户口径）：供应商 / 凭据 / 音色全在 DSH 插件 tts row
    #: （红线 8），桌宠对它没有任何本地参数——语音总开关（voice_enabled）是
    #: 唯一的控制面。
    in_settings = False
    availability_code = AVAILABILITY_CODE
    unavailable_message = UNAVAILABLE_MESSAGE
    fields = ()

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

    def synth(self, text: str, plan: dict, out_path) -> None:
        target = endpoint()
        if target is None:
            raise TtsUnavailable(AVAILABILITY_CODE, UNAVAILABLE_MESSAGE)
        base, token = target
        payload = {
            "text": str(text or ""),
        }
        # D98：朗读按钮带的会话 id → 插件按 D64 档绑定算缓存键，与 Web 同文同键。
        # 只认非空字符串；报时/节日等无会话的合成不带这个字段，行为同旧。
        session_id = str(plan.get("session_id") or "").strip() if isinstance(plan, dict) else ""
        if session_id:
            payload["session_id"] = session_id
        headers = {"content-type": "application/json"}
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
            detail = ""
            try:
                detail = exc.read().decode("utf-8", "replace")
            except Exception:  # noqa: BLE001
                pass
            message = _error_message(detail) or f"HTTP {exc.code}"
            raise RuntimeError(f"DSH 语音合成失败：{message}") from exc
        except Exception as exc:  # noqa: BLE001 —— 网络/超时统一上抛给回退链
            raise RuntimeError(f"DSH 语音合成请求失败：{exc}") from exc
        try:
            body = json.loads(raw.decode("utf-8"))
        except Exception as exc:  # noqa: BLE001
            raise RuntimeError(f"DSH 语音合成返回不是 JSON：{exc}") from exc
        url = str((body or {}).get("url") or "")
        if not url:
            raise RuntimeError(f"DSH 语音合成未返回音频地址：{str(body)[:200]}")
        audio_url = url if url.startswith(("http://", "https://")) else f"{base}{url}"
        audio_request = urllib.request.Request(
            audio_url,
            headers=({"authorization": f"Bearer {token}"} if token else {}),
            method="GET",
        )
        try:
            with urllib.request.urlopen(audio_request, timeout=REQUEST_TIMEOUT_S) as response:
                audio = response.read()
        except Exception as exc:  # noqa: BLE001
            raise RuntimeError(f"DSH 语音合成音频下载失败：{exc}") from exc
        if not audio:
            raise RuntimeError("DSH 语音合成返回空音频")
        Path(out_path).write_bytes(audio)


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
