# -*- coding: utf-8 -*-
"""DSH 语音合成 provider（D53/D54）：连接判定、请求形状、错误透出、链首与开关。

D54 用户口径后的形状：provider **没有任何本地配置字段**（in_settings=False）——
供应商/凭据/音色全在 DSH 插件 tts row（红线 8）；桌宠唯一的控制面是
「使用插件的语音合成」开关（``voice_chime_use_plugin_tts``）：开 = DSH 已连接时
排链首、失败退本地；关 = 只发本地链。

全部用替身，不打网络、不建 Qt：provider 的价值在「什么时候发什么请求、失败怎么
说清楚」，这两件事应当能脱离 HTTP 栈被验证。
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from pet.tts import dsh as dsh_mod  # noqa: E402
from pet.voice_chime import synth_attempts  # noqa: E402


class _Dsh:
    def __init__(self, enabled=True, base_url="http://127.0.0.1:3080", token="tok"):
        self.enabled = enabled
        self.base_url = base_url
        self.token = token


class _Settings:
    def __init__(self, dsh):
        self.dsh = dsh


class _Config:
    def __init__(self, dsh):
        self._dsh = dsh

    def chat_settings(self):
        return _Settings(self._dsh)


@pytest.fixture(autouse=True)
def _reset():
    dsh_mod.configure(None)
    yield
    dsh_mod.configure(None)


def test_provider_is_not_a_setting():
    """D54：插件合成不占「语音引擎」下拉，也没有任何本地参数行。"""
    provider = dsh_mod.PROVIDER
    assert provider.in_settings is False
    assert provider.fields == ()
    from pet.tts import settings_providers

    assert provider.id not in [p.id for p in settings_providers()]


def test_availability_follows_dsh_connection():
    provider = dsh_mod.PROVIDER
    assert provider.availability({}) == dsh_mod.AVAILABILITY_CODE
    dsh_mod.configure(_Config(_Dsh()))
    assert provider.availability({}) == ""
    dsh_mod.configure(_Config(_Dsh(enabled=False)))
    assert provider.availability({}) == dsh_mod.AVAILABILITY_CODE
    dsh_mod.configure(_Config(_Dsh(base_url="")))
    assert provider.availability({}) == dsh_mod.AVAILABILITY_CODE


def test_plan_has_no_local_parameters():
    """合成计划只带 provider 与扩展名：音色/语速由插件 tts row 决定（红线 8）。"""
    dsh_mod.configure(_Config(_Dsh()))
    plan = dsh_mod.PROVIDER.plan({"voice": "ignored", "speed": 9})
    assert plan == {"provider": "dsh", "ext": "mp3"}
    # 缓存键只随端点变（换服务器不命中旧音频）
    assert dsh_mod.PROVIDER.flavor({}) == "http://127.0.0.1:3080"
    assert dsh_mod.PROVIDER.flavor({}) == dsh_mod.PROVIDER.flavor({"voice": "alloy"})


class _Response:
    def __init__(self, body=b"", *, status=200):
        self._body = body
        self.status = status

    def read(self):
        return self._body

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


def test_synth_posts_text_then_downloads_audio(monkeypatch, tmp_path):
    dsh_mod.configure(_Config(_Dsh()))
    calls = []

    def fake_urlopen(request, timeout=0):
        calls.append(request)
        if request.full_url.endswith("/pet/v1/tts"):
            payload = json.loads(request.data.decode("utf-8"))
            assert payload == {"text": "你好。"}
            assert request.get_header("Authorization") == "Bearer tok"
            return _Response(json.dumps({"ok": True, "url": "/pet/v1/tts/abc.mp3"}).encode())
        return _Response(b"ID3-audio")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    out = tmp_path / "a.mp3"
    dsh_mod.PROVIDER.synth("你好。", {}, out)
    assert out.read_bytes() == b"ID3-audio"
    assert calls[1].full_url == "http://127.0.0.1:3080/pet/v1/tts/abc.mp3"


def test_synth_surfaces_plugin_error_body(monkeypatch, tmp_path):
    import urllib.error

    dsh_mod.configure(_Config(_Dsh()))

    class _Err(urllib.error.HTTPError):
        def read(self):
            return json.dumps(
                {"error": {"code": "tts-unavailable", "message": "语音合成组件未启用"}}
            ).encode()

    def fake_urlopen(request, timeout=0):
        raise _Err(request.full_url, 503, "Service Unavailable", {}, None)

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    with pytest.raises(RuntimeError) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "x.mp3")
    assert "语音合成组件未启用" in str(info.value)
    assert "tts-unavailable" in str(info.value)


def test_synth_without_connection_is_unavailable_not_silent(tmp_path):
    with pytest.raises(dsh_mod.TtsUnavailable):
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "x.mp3")


def _chain_attempts():
    return synth_attempts({"backend": "edge", "fallback": True, "providers": {}})


def test_chain_puts_dsh_first_when_connected():
    dsh_mod.configure(_Config(_Dsh()))
    attempts = _chain_attempts()
    assert attempts[0].provider == "dsh"
    assert [a.provider for a in attempts].count("dsh") == 1
    # 本地兜底仍在链上（DSH 失败不会静音）
    assert "edge" in [a.provider for a in attempts]


def test_chain_keeps_local_first_when_dsh_not_connected():
    attempts = _chain_attempts()
    assert "dsh" not in [a.provider for a in attempts]


def test_plugin_switch_off_uses_local_only():
    """开关关着：DSH 再可用也不发链首（用户口径 D54）。"""
    dsh_mod.configure(_Config(_Dsh()))
    attempts = synth_attempts(
        {"backend": "edge", "fallback": True, "use_plugin": False, "providers": {}}
    )
    assert "dsh" not in [a.provider for a in attempts]


def test_plugin_switch_on_keeps_dsh_first():
    dsh_mod.configure(_Config(_Dsh()))
    attempts = synth_attempts(
        {"backend": "edge", "fallback": True, "use_plugin": True, "providers": {}}
    )
    assert attempts[0].provider == "dsh"


def test_normalize_carries_the_switch_default_on():
    from pet.voice_chime import normalize_chime_config

    assert normalize_chime_config({})["use_plugin"] is True
    assert normalize_chime_config({"voice_chime_use_plugin_tts": False})["use_plugin"] is False
