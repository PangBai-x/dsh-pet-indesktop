# -*- coding: utf-8 -*-
"""截图翻译引擎（``pet/screen_capture/translate.py``）：OCR 原文 → 官方翻译 API 的薄封装。

D124 起「一家翻译服务都没添加 → 用本地聊天模型直调」的兜底随桌宠本地 LLM 路径一并
删除（本地配置面早在 whale.8 就没了，那条路只会 401）。引擎现在只做三件事，这里钉死：

1. **空文本先拒**：没有可翻译的东西当场报错，连供应商配置都不去读；
2. **官方接口的结果 / 失败原样透出**：成功返回译文，失败抛 :class:`TranslateError`
   ——不换路、不吞错（D15：用户选了翻译这条路，失败是这条路的失败）；
3. **一家都没添加 = 一句能照着做的话**：与动作条置灰提示**同一个常量**（措辞只有一份），
   且绝不回头碰聊天配置（没有「聊天配置」可碰了）。

官方接口本身的签名 / 分块 / 供应商链见 ``tests/test_translate_api.py``。
"""

from __future__ import annotations

import pytest

from pet.screen_capture import translate as translate_mod
from pet.screen_capture.reasons import TRANSLATION_UNAVAILABLE_REASON
from pet.screen_capture.translate import TranslateError, translate_text


class _NoChatConfig:
    """没有聊天配置面的宿主：谁去读 ``chat_settings`` 谁就是走了已删除的回退路。"""

    def __init__(self):
        self.provider_lookups = 0

    def chat_settings(self):
        pytest.fail("截图翻译不该再读聊天配置（D124：没有聊天模型兜底）")

    def get(self, key, default=None):
        if key == "translation":
            self.provider_lookups += 1
        return default


def test_empty_text_is_refused_before_any_lookup():
    """空文本没有可翻译的东西：当场报错，供应商配置一个字节都不读。"""
    config = _NoChatConfig()
    for blank in ("", "   ", "\n\t "):
        with pytest.raises(TranslateError) as exc_info:
            translate_text(blank, config)
        assert "没有可翻译的文字" in str(exc_info.value)
    assert config.provider_lookups == 0


def test_official_result_is_returned_as_is(monkeypatch):
    from pet.screen_capture import translate_api

    seen: dict[str, str] = {}

    def fake(text, config, target=None):
        seen.update(text=text, target=str(target))
        return "官方译文"

    monkeypatch.setattr(translate_api, "translate_with_api", fake)
    assert translate_text("Hello", _NoChatConfig(), target="中文") == "官方译文"
    assert seen == {"text": "Hello", "target": "中文"}


def test_official_failure_is_explicit_and_never_swapped_for_another_route(monkeypatch):
    """官方接口已配置但失败：原样报错，不换路（D15/D87）。"""
    from pet.screen_capture import translate_api

    def fail(*args, **kwargs):
        raise translate_api.TranslateApiError("百度翻译签名错误（检查 AppID / 密钥）")

    monkeypatch.setattr(translate_api, "translate_with_api", fail)
    with pytest.raises(TranslateError, match="签名错误"):
        translate_text("Hello", _NoChatConfig())


def test_no_provider_configured_says_what_to_do_and_never_touches_chat_config(monkeypatch):
    """一家翻译服务都没添加 → 报「要先添加翻译服务」，不去读聊天配置（没有兜底）。"""
    from pet.screen_capture import translate_api

    monkeypatch.setattr(
        translate_api, "translate_with_api", lambda text, config, target=None: None
    )
    with pytest.raises(TranslateError) as exc_info:
        translate_text("Hello", _NoChatConfig())
    assert str(exc_info.value) == TRANSLATION_UNAVAILABLE_REASON
    assert "截图翻译" in TRANSLATION_UNAVAILABLE_REASON  # 说清楚去哪添加


def test_unavailable_reason_is_shared_with_the_disabled_button():
    """按钮置灰提示与点下去的报错是同一个常量（reasons.py：一句话只有一份）。"""
    from pet.screen_capture import actions as actions_mod
    from pet.screen_capture import overlay as overlay_mod

    assert actions_mod.TRANSLATION_UNAVAILABLE_REASON is TRANSLATION_UNAVAILABLE_REASON
    assert overlay_mod.TRANSLATION_UNAVAILABLE_REASON is TRANSLATION_UNAVAILABLE_REASON
    assert translate_mod.TRANSLATION_UNAVAILABLE_REASON is TRANSLATION_UNAVAILABLE_REASON


def test_translate_module_has_no_chat_model_fallback_left():
    """结构守卫：引擎源码里不再出现聊天 provider 的任何痕迹（删除后不许悄悄长回来）。"""
    import inspect

    source = inspect.getsource(translate_mod)
    for needle in ("resolve_chat_context", "chat.providers", "Authorization", "urlopen"):
        assert needle not in source, needle
