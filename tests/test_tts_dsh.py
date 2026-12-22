# -*- coding: utf-8 -*-
"""DSH 语音合成 provider（D53/D54）：连接判定、请求形状、错误透出、链首与开关。

D54 用户口径后的形状：provider **没有任何本地配置字段**（in_settings=False）——
供应商/凭据/音色全在 DSH 插件 tts row（红线 8）；桌宠唯一的控制面是语音总开关
（``voice_enabled``，D86）：开 = DSH 已连接时排链首；关 = 所有 TTS 静音（服务层
断路，不走链序）。R24 追加（「只要发声都按档的 TTS 链」）之后：每条请求都带归属
（会话 / 入口 / 桌宠主对话入口），本地文件名跟插件的内容哈希键，插件给出「这个档按
设置不出声」的结论（``TtsRefused``）后本地引擎不再接手。4.4.70 起**其余一切失败**
（连不上 / 插件合成失败 / 非结论 HTTP 错误）都退本地引擎——插件 0.2.4 起一句话只认
一环、同环重试耗尽才回 502，那时本地 edge 是唯一的兜底。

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
    def __init__(self, enabled=True, base_url="http://127.0.0.1:3080", token="tok", entry="pet-ai"):
        self.enabled = enabled
        self.base_url = base_url
        self.token = token
        #: 连接配置里的默认入口（桌宠主对话）；没有会话的合成按它当前绑定的档算。
        self.entry = entry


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
            # 没有会话的请求带入桌宠主对话的入口（R24 追加）
            assert payload == {"text": "你好。", "entry": "pet-ai"}
            assert request.get_header("Authorization") == "Bearer tok"
            return _Response(json.dumps({"ok": True, "url": "/pet/v1/tts/abc.mp3"}).encode())
        return _Response(b"ID3-audio")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    out = tmp_path / "a.mp3"
    # 没有 key 可用（plan 没带 cache_dir）→ 音频只写进 out_path，命名权留给调用方。
    assert dsh_mod.PROVIDER.synth("你好。", {}, out) is None
    assert out.read_bytes() == b"ID3-audio"
    assert calls[1].full_url == "http://127.0.0.1:3080/pet/v1/tts/abc.mp3"


def test_synth_scopes_every_request_session_then_entry_then_main_entry(monkeypatch, tmp_path):
    """每条请求都带归属，插件才知道按哪个档的 TTS 链念（R24 追加：所有出声一律按档）。

    有会话带会话（这条对话所属的档）；没有会话就带入口（报时 / 提醒 / 自言自语 =
    桌宠主对话当前绑定的档）；连入口都没配的旧配置才什么都不带。
    4.4.69：有会话时入口**也带**（plan 给了用 plan 的，没给用主对话的）——会话在插件
    那边过期时它退到这个入口的档，不再悄悄按「未绑档」走。
    """
    dsh_mod.configure(_Config(_Dsh()))
    posted = []

    def fake_urlopen(request, timeout=0):
        if request.full_url.endswith("/pet/v1/tts"):
            posted.append(json.loads(request.data.decode("utf-8")))
        return _Response(json.dumps({"ok": True, "url": "/pet/v1/tts/abc.mp3"}).encode())

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    synth = dsh_mod.PROVIDER.synth
    synth("一", {"session_id": "sess-1", "entry": "pet-shot"}, tmp_path / "1.mp3")
    synth("二", {"entry": "pet-screen"}, tmp_path / "2.mp3")
    synth("三", {}, tmp_path / "3.mp3")
    synth("四", {"session_id": "   "}, tmp_path / "4.mp3")
    assert posted == [
        {"text": "一", "session_id": "sess-1", "entry": "pet-shot"},
        {"text": "二", "entry": "pet-screen"},
        {"text": "三", "entry": "pet-ai"},
        {"text": "四", "entry": "pet-ai"},
    ]

    dsh_mod.configure(_Config(_Dsh(entry="")))
    synth("五", {}, tmp_path / "5.mp3")
    assert posted[-1] == {"text": "五"}, "连接配置里没有入口名时不瞎猜，交给插件按未绑档处理"


def test_synth_declares_that_actions_are_stripped_client_side(monkeypatch, tmp_path):
    """4.4.72：桌宠自己先剥括号舞台指示（``chat_reply_voice.strip_actions``），送来的句子不会
    整句都是动作。请求头向插件声明这一点——插件据此把「剥完没话可念」的请求直接回绝，
    不再按原文合成；不带这个头的旧桌宠仍走过渡口径（按原文合成，免得它退本地引擎把
    动作念出来还冒泡报错）。
    """
    dsh_mod.configure(_Config(_Dsh()))
    declared = []

    def fake_urlopen(request, timeout=0):
        if request.full_url.endswith("/pet/v1/tts"):
            declared.append(request.get_header("X-pet-strips-actions"))
        return _Response(json.dumps({"ok": True, "url": "/pet/v1/tts/abc.mp3"}).encode())

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    dsh_mod.PROVIDER.synth("你眼花了吧。", {}, tmp_path / "a.mp3")
    assert declared == ["1"], "合成请求必须声明「括号动作已在客户端剥过」"
    assert dsh_mod.STRIPS_ACTIONS_HEADER == "x-pet-strips-actions", "头名与插件 api.ts 读的是同一个"


def test_provider_names_its_output_after_the_plugin():
    """本地文件名由插件的内容哈希键决定——调用方必须「问过才知道」。"""
    assert dsh_mod.PROVIDER.names_output is True


def test_synth_names_the_local_file_by_plugin_key_and_skips_the_download_on_reuse(
    monkeypatch, tmp_path
):
    """同一个键 = 同一段音频：本地已有就不再下载，直接把路径交给调用方。

    键里含着档的 TTS 绑定与音色（插件算的），所以换档、换音色都会换键、换文件——
    本地缓存不可能把旧声音播给新配置听。
    """
    dsh_mod.configure(_Config(_Dsh()))
    cache_dir = tmp_path / "voice_chime_cache"
    cache_dir.mkdir()
    gets: list[str] = []
    key = "0123456789abcdef0123456789abcdef"

    def fake_urlopen(request, timeout=0):
        if request.full_url.endswith("/pet/v1/tts"):
            return _Response(
                json.dumps({"ok": True, "url": f"/pet/v1/tts/{key}.mp3", "key": key}).encode()
            )
        gets.append(request.full_url)
        return _Response(b"ID3-audio")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    plan = {"cache_dir": str(cache_dir), "entry": "pet-ai"}
    final = cache_dir / f"dsh-{key}.mp3"

    out = tmp_path / "a.mp3"
    assert dsh_mod.PROVIDER.synth("你好。", plan, out) == str(final)
    assert out.read_bytes() == b"ID3-audio", "音频写进调用方给的临时路径，由它原子换名"
    out.replace(final)  # 调用方（worker）的换名

    gets.clear()
    second = tmp_path / "b.mp3"
    assert dsh_mod.PROVIDER.synth("你好。", plan, second) == str(final)
    assert gets == [], "本地已有同一个键的完整文件：不再下载"
    assert not second.exists()


@pytest.mark.parametrize(
    "code,message",
    [
        ("tts-disabled", "当前档未开放此能力（tts）"),
    ],
)
def test_plugin_verdict_is_a_refusal_not_a_fallback_signal(monkeypatch, tmp_path, code, message):
    """连上了、插件说「这个档按设置不出声」= 明确结论：抛 ``TtsRefused``，服务层停链、不退本地引擎。

    旧行为是普通 ``RuntimeError``，与「连不上」同一种待遇——于是在档关了语音生成的
    场合，桌宠照样用本地引擎念出来，绕过了用户在插件里的设置。4.4.70 起它是**唯一**
    停链的结论码（合成失败等回退本地引擎，见
    ``test_plugin_synthesis_failure_falls_back_to_the_local_engine``）。
    """
    import urllib.error

    dsh_mod.configure(_Config(_Dsh()))

    class _Err(urllib.error.HTTPError):
        def read(self):
            return json.dumps({"error": {"code": code, "message": message}}).encode()

    def fake_urlopen(request, timeout=0):
        raise _Err(request.full_url, 403, "x", {}, None)

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    with pytest.raises(dsh_mod.TtsRefused) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "x.mp3")
    assert info.value.code == "tts-disabled"
    assert message in str(info.value) and "tts-disabled" in str(info.value)


@pytest.mark.parametrize(
    "status,code,message,category",
    [
        (502, "tts-failed", "合成失败（合成一号，共试了 4 次）→ 合成一号超时",
         "插件合成失败（重试后仍失败）"),
        (503, "tts-unavailable", "语音合成组件未启用", "插件返回 HTTP 503"),
        (404, "tts-cache-miss", "缓存里已无此键", "插件返回 HTTP 404"),
    ],
)
def test_plugin_synthesis_failure_falls_back_to_the_local_engine(
        monkeypatch, tmp_path, status, code, message, category):
    """4.4.70：插件合成失败（502 ``tts-failed``）不再是停链结论——退本地引擎出声。

    用户口径（2026-12-21）：插件一句话只认一环、同一环重试 3 次，还失败就「直接走
    桌宠 edge」。改前 502 被当成结论：桌宠只出文字，本地引擎明明可用也不出声。
    现在只有 403 ``tts-disabled`` 停链；其余插件错误码（合成失败 / 插件侧服务未就绪 /
    取音频时缓存已清）都是「DSH 这一环现在用不了」：抛 ``DshTtsError``（带给用户看
    的分类），服务层照常回退本地 edge。
    """
    import urllib.error

    dsh_mod.configure(_Config(_Dsh()))

    class _Err(urllib.error.HTTPError):
        def read(self):
            return json.dumps({"error": {"code": code, "message": message}}).encode()

    def fake_urlopen(request, timeout=0):
        raise _Err(request.full_url, status, "x", {}, None)

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    with pytest.raises(dsh_mod.DshTtsError) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "x.mp3")
    assert not isinstance(info.value, dsh_mod.TtsRefused), "不是结论：服务层照常回退本地引擎"
    assert code in str(info.value) and message in str(info.value), "原因照旧带全（进日志）"
    assert info.value.category == category, "分类是人话，不带地址 / 口令 / 响应体"


def test_only_the_disabled_verdict_stops_the_chain():
    """停链结论清单只剩「按设置不出声」；改前的另外三个码都要能回退。"""
    assert dsh_mod.VERDICT_CODES == frozenset({"tts-disabled"})


def test_cooldown_failure_has_its_own_category():
    """冷却期内的回错没有重试过——分类不说「重试后仍失败」，说「刚失败过，冷却中」。"""
    message = "DSH 语音合成返回 HTTP 502：合成失败（「合成一号」回错后冷却中，9 秒后再试）（tts-failed）"
    assert dsh_mod.fallback_category(message) == "插件里这家供应商刚失败过，冷却中"


@pytest.mark.parametrize(
    "status,body",
    [
        (405, {"error": {"code": "method-not-allowed", "message": "POST 不支持"}}),
        (405, None),  # 空体 / 非 JSON（网关或别的服务占着端口）
        (404, {"error": {"code": "not-found", "message": "路由不存在"}}),
        (502, "Bad Gateway"),  # 非插件错误包（纯文本）
    ],
)
def test_non_verdict_http_errors_are_not_refusals(monkeypatch, tmp_path, status, body):
    """4.4.62：非插件结论的 HTTP 错误（405 / 404 / 非插件响应体）必须按普通失败处理。

    此前任何 HTTPError 都抛 TtsRefused → 服务层停链只出文字：用户填了 DSH 地址
    （服务端回 405 路由不存在）却不再回退本地 TTS。只有 VERDICT_CODES 里的插件
    结论才停链，其余要能回退本地 edge（4.4.64 起 SAPI 已删）。
    """
    import urllib.error

    dsh_mod.configure(_Config(_Dsh()))

    class _Err(urllib.error.HTTPError):
        def read(self):
            if body is None:
                return b""
            if isinstance(body, str):
                return body.encode()
            return json.dumps(body).encode()

    def fake_urlopen(request, timeout=0):
        raise _Err(request.full_url, status, "err", {}, None)

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    with pytest.raises(RuntimeError) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "x.mp3")
    assert not isinstance(info.value, dsh_mod.TtsRefused)
    assert str(status) in str(info.value), "报错里要能看出 HTTP 状态码"


def test_dsh_405_still_falls_back_to_the_local_engine(monkeypatch, tmp_path):
    """4.4.62 端到端：DSH 回 405（method-not-allowed）→ worker 继续试本地引擎出声。"""
    import urllib.error

    from pet import tts
    from pet.voice.chime_service import _TTSWorker

    dsh_mod.configure(_Config(_Dsh()))

    class _Err(urllib.error.HTTPError):
        def read(self):
            return json.dumps(
                {"error": {"code": "method-not-allowed", "message": "POST 不支持"}}
            ).encode()

    def fake_urlopen(request, timeout=0):
        raise _Err(request.full_url, 405, "Method Not Allowed", {}, None)

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)

    class _Local(tts.TtsProvider):
        id = "_t_local_after_405"
        label = "本地（替身）"

        def plan(self, values):
            return {"ext": "mp3"}

        def synth(self, text, plan, out_path):
            Path(out_path).write_bytes(b"local-voice")

    monkeypatch.setattr(_Local, "availability", lambda self, values: "", raising=False)
    tts.register(_Local())
    try:
        done = []
        attempts = [
            tts.TtsAttempt(provider="dsh", plan={"ext": "mp3"}),
            tts.TtsAttempt(provider="_t_local_after_405", plan={"ext": "mp3"}),
        ]
        target = tmp_path / "local.mp3"
        worker = _TTSWorker(
            "405 也要回退本地。", attempts,
            [tmp_path / "a.mp3", target],
            lambda path, text, error: done.append((path, error)))
        worker.start()
        worker.join(10)
        assert not worker.is_alive()
        assert done == [(str(target), "")], "405 不是插件结论，应回退本地引擎并成功出声"
        assert target.read_bytes() == b"local-voice"
    finally:
        tts.unregister("_t_local_after_405")


def test_dsh_502_tts_failed_still_falls_back_to_the_local_engine(monkeypatch, tmp_path):
    """4.4.70 端到端：插件回 502（tts-failed，同环重试耗尽）→ worker 继续试本地引擎出声。"""
    import urllib.error

    from pet import tts
    from pet.voice.chime_service import _TTSWorker

    dsh_mod.configure(_Config(_Dsh()))

    class _Err(urllib.error.HTTPError):
        def read(self):
            return json.dumps({"error": {
                "code": "tts-failed",
                "message": "合成失败（合成一号，共试了 4 次）→ 合成一号超时",
            }}).encode()

    def fake_urlopen(request, timeout=0):
        raise _Err(request.full_url, 502, "Bad Gateway", {}, None)

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)

    class _Local(tts.TtsProvider):
        id = "_t_local_after_502"
        label = "本地（替身）"

        def plan(self, values):
            return {"ext": "mp3"}

        def synth(self, text, plan, out_path):
            Path(out_path).write_bytes(b"local-voice")

    monkeypatch.setattr(_Local, "availability", lambda self, values: "", raising=False)
    tts.register(_Local())
    try:
        done = []
        attempts = [
            tts.TtsAttempt(provider="dsh", plan={"ext": "mp3"}),
            tts.TtsAttempt(provider="_t_local_after_502", plan={"ext": "mp3"}),
        ]
        target = tmp_path / "local.mp3"
        worker = _TTSWorker(
            "插件合不出来也要有声。", attempts,
            [tmp_path / "a.mp3", target],
            lambda path, text, error: done.append((path, error)))
        worker.start()
        worker.join(10)
        assert not worker.is_alive()
        assert done == [(str(target), "")], "合成失败不是停链结论，应回退本地引擎并成功出声"
        assert target.read_bytes() == b"local-voice"
        assert worker.fallback_reason == "插件合成失败（重试后仍失败）", "服务层据此冒泡说明这句是谁念的"
    finally:
        tts.unregister("_t_local_after_502")


def test_unreachable_plugin_is_not_a_verdict(monkeypatch, tmp_path):
    """连不上（超时 / 拒绝连接）不是结论：仍是普通异常，本地引擎照常兜底。"""
    dsh_mod.configure(_Config(_Dsh()))

    def fake_urlopen(request, timeout=0):
        raise OSError("Connection refused")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    with pytest.raises(RuntimeError) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "x.mp3")
    assert not isinstance(info.value, dsh_mod.TtsRefused)


def test_synth_sends_session_id_from_plan_for_slot_binding(monkeypatch, tmp_path):
    """D98：plan 里的 session_id → POST payload，让插件走 D64 档绑定算缓存键。

    没有会话的请求带入桌宠主对话的入口（R24 追加：报时 / 节日等也按档），不再裸发；
    有会话的也带主对话入口兜底（4.4.69）。
    """
    dsh_mod.configure(_Config(_Dsh()))
    posted = []

    def fake_urlopen(request, timeout=0):
        if request.full_url.endswith("/pet/v1/tts"):
            posted.append(json.loads(request.data.decode("utf-8")))
            return _Response(json.dumps({"ok": True, "url": "/pet/v1/tts/abc.mp3"}).encode())
        return _Response(b"ID3-audio")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    dsh_mod.PROVIDER.synth("你好。", {"session_id": "sess-web-1"}, tmp_path / "a.mp3")
    dsh_mod.PROVIDER.synth("你好。", {"session_id": ""}, tmp_path / "b.mp3")
    dsh_mod.PROVIDER.synth("你好。", {}, tmp_path / "c.mp3")
    assert posted == [
        {"text": "你好。", "session_id": "sess-web-1", "entry": "pet-ai"},
        {"text": "你好。", "entry": "pet-ai"},
        {"text": "你好。", "entry": "pet-ai"},
    ]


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
    # 本地兜底仍在链上（DSH 连不上 / 插件合成失败时不会静音；只有插件说「这个档按
    # 设置不出声」才停链，见 test_plugin_verdict_is_a_refusal_not_a_fallback_signal）
    assert "edge" in [a.provider for a in attempts]


def test_chain_keeps_local_first_when_dsh_not_connected():
    attempts = _chain_attempts()
    assert "dsh" not in [a.provider for a in attempts]


def test_chain_always_prefers_plugin_when_connected():
    """D86：链序不再有「只用本地」分支——总开关开着就是插件优先、本地兜底。

    总开关关着时不会走到链序（服务层直接静音），因此 `synth_attempts` 不再
    接受 `use_plugin` 这个半开半关的中间态。
    """
    dsh_mod.configure(_Config(_Dsh()))
    for cfg in (
        {"backend": "edge", "fallback": True, "providers": {}},
        {"backend": "edge", "fallback": True, "use_plugin": False, "providers": {}},
    ):
        attempts = synth_attempts(cfg)
        assert attempts[0].provider == "dsh"
        assert "edge" in [a.provider for a in attempts]


def test_normalize_has_no_voice_master_key():
    """4.4.62：语音总开关删除，旧配置里的 voice_enabled 不再进入归一化结果。"""
    from pet.voice_chime import normalize_chime_config

    assert "voice_enabled" not in normalize_chime_config({})
    assert "voice_enabled" not in normalize_chime_config({"voice_enabled": False})


def test_non_verdict_failures_carry_a_user_facing_category(monkeypatch, tmp_path):
    """4.4.69：非结论性失败带一句给用户看的分类（退本地引擎出声时冒泡用）。

    实测反馈：另一台电脑连本机时「偶现音色与设定不一致，不知道是插件还是桌宠的
    TTS」——根因之一就是超时 / 反代 5xx 之后悄无声息地退到本地引擎。分类里只有
    人话（请求超时 / 插件返回 HTTP 502），不带地址、口令、响应体。
    """
    import io
    import urllib.error

    dsh_mod.configure(_Config(_Dsh()))

    def raise_timeout(request, timeout=0):
        raise TimeoutError("The read operation timed out")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", raise_timeout)
    with pytest.raises(dsh_mod.DshTtsError) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "a.mp3")
    assert not isinstance(info.value, dsh_mod.TtsRefused), "超时不是插件结论：服务层照常回退"
    assert info.value.category == "请求超时"

    # 反代给了个不带插件错误体的 502（网关 / 上游挂了）：同样不是结论，照样可回退
    def raise_502(request, timeout=0):
        raise urllib.error.HTTPError(request.full_url, 502, "Bad Gateway", {},
                                     io.BytesIO(b"<html>502 Bad Gateway</html>"))

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", raise_502)
    with pytest.raises(dsh_mod.DshTtsError) as info:
        dsh_mod.PROVIDER.synth("喂", {}, tmp_path / "b.mp3")
    assert info.value.category == "插件返回 HTTP 502"

    assert dsh_mod.fallback_category("DSH 语音合成返回空音频") == "插件没给出音频"
    assert dsh_mod.fallback_category("DSH 语音合成请求失败：[WinError 10061] ") == "连不上 DSH"


def test_synth_logs_which_ring_spoke(monkeypatch, tmp_path, caplog):
    """来源留痕：这句是插件的哪个供应商念的、是不是缓存命中，记进日志。

    插件 0.2.4 起一句话只认一环（未绑档 = 排第一的供应商，已绑档 = 档绑定的那一环），
    不再逐家回退——「音色和设置里不一样」时先看这条日志念的是不是那一环。
    """
    import logging

    dsh_mod.configure(_Config(_Dsh()))
    body = {"ok": True, "url": "/pet/v1/tts/abc12345.mp3", "key": "abc12345abc12345",
            "ring": "breeze-tts", "ringName": "合成一号", "cached": True, "ms": 3}

    def fake_urlopen(request, timeout=0):
        if request.full_url.endswith("/pet/v1/tts"):
            return _Response(json.dumps(body).encode())
        return _Response(b"ID3-audio")

    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", fake_urlopen)
    with caplog.at_level(logging.INFO, logger=dsh_mod.logger.name):
        dsh_mod.PROVIDER.synth("你好。", {"session_id": "sess-1"}, tmp_path / "a.mp3")
    message = next(record.getMessage() for record in caplog.records if "语音来源" in record.getMessage())
    assert "环「合成一号」(breeze-tts)" in message, "环名与环 id 都在：设置页里认名字，日志里认 id"
    assert "缓存命中" in message and "会话 sess-1" in message


def test_request_timeout_outlasts_the_plugin_total_budget():
    """桌宠的超时要比插件**一句话的总预算**略长（首次 12 秒 + 重试 3 次各 6 秒 = 30 秒）。

    两者相等时每次插件卡住都是两边同时超时：桌宠拿不到插件的任何结论。略长一点，
    桌宠等到的一定是「音频」或「显式失败」之一——失败时再改用本地引擎，不白等。
    插件的预算在 ``TTS_FIRST_ATTEMPT_TIMEOUT_MS + TTS_RETRIES * TTS_RETRY_TIMEOUT_MS``
    （pet-suite ``src/tts.ts``），改那边要同步这里的下界。
    """
    assert 30.0 < dsh_mod.REQUEST_TIMEOUT_S <= 40.0
