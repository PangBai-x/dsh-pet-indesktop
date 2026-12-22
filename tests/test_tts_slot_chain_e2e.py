# -*- coding: utf-8 -*-
"""所有出声按所属档的 TTS 链（fork R24 追加）——端到端。

用户口径（2026-12-13）：「只要和发声有关，都按所属档的 TTS 链走」，2026-12-21 收口为
「一句话只认一环」：插件里未绑档走排第一的供应商、已绑档走档绑定的那一环，同环重试
耗尽才回 502 ``tts-failed``；链在 DSH 插件里。桌宠这一侧要对的是：每条请求带对归属、
不拿本地旧缓存 / 本地引擎抢在插件前面；插件说「这个档按设置不出声」（403
``tts-disabled``）才停链，插件合成失败则退本地 edge 出声并说明。

本文件走**真实**的那条路：真实的 ``VoiceChimeService``、真实的 ``_TTSWorker`` 线程、
真实的 ``DshTtsProvider``、真实的 ``ChatReplyReader`` 与 ``AppShell._speak_chat_reply``。
只替换两个边界：

* 网络——``urllib.request.urlopen`` 换成一个插件替身：它像真插件一样按「档 → 音色 +
  文本」算内容哈希键、同一个键给同一份音频，并能按档回 403 ``tts-disabled`` /
  502 ``tts-failed`` / 直接连不上；
* 播放设备——假播放器（只记下播了哪个文件）。

本地 edge 留在链上且一律「可用」（4.4.64 起 SAPI 已删），但它的 ``synth`` 被替身接住并记账——
这样「有没有退本地引擎」是一个可以直接断言的事实，而不是靠听。

纪律：不固定 sleep 猜时序（轮询 + 宽预算），线程用真实的（合成线程本来就短命）。
"""

from __future__ import annotations

import hashlib
import io
import json
import logging
import sys
import time
import urllib.error
from pathlib import Path
from types import SimpleNamespace

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from pet.chat_reply_voice import ChatReplyReader  # noqa: E402
from pet.config import Config  # noqa: E402
from pet.tts import dsh as dsh_mod  # noqa: E402
from pet.voice import chime_service as svc_mod  # noqa: E402
from tests.test_voice_chime_service import (  # noqa: E402
    _App,
    _FakeAudioOut,
    _FakePlayer,
    _qapp,
)

#: 单步等待预算：合成线程 + 回环替身是毫秒级，给足余量应对满载的 CI runner。
STEP_TIMEOUT_S = 15.0


class _Response:
    def __init__(self, body=b""):
        self._body = body

    def read(self):
        return self._body

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


class _StubPlugin:
    """插件 ``POST /pet/v1/tts`` 的替身。

    * 归属 → 档：带 ``session_id`` 的按会话名取（``sess-home`` → ``home``），否则按入口
      取（``pet-ai`` → ``home``、``pet-shot`` → ``work``）；
    * 键 = 档的音色 + 文本（真插件按「生效的环 + 音色 + 文本」算，同一个道理）：换档、
      换音色都会换键；
    * 音频内容里带着键——播了哪个文件，看字节就知道是哪个档的哪把音色。
    """

    def __init__(self) -> None:
        self.requests: list[dict] = []
        self.downloads: list[str] = []
        self.voice_of = {"home": "v-home", "work": "v-work"}
        self.disabled: set[str] = set()
        self.fail_all: tuple[int, str, str] | None = None
        self.unreachable = False

    @staticmethod
    def slot_of(payload: dict) -> str | None:
        session_id = str(payload.get("session_id") or "")
        if session_id:
            return session_id.removeprefix("sess-")
        return {"pet-ai": "home", "pet-shot": "work"}.get(str(payload.get("entry") or ""))

    def key_of(self, slot: str, text: str) -> str:
        voice = self.voice_of[slot]
        return hashlib.sha1(f"{voice}|{text}".encode("utf-8")).hexdigest()[:32]

    def __call__(self, request, timeout=0):
        url = request.full_url
        if url.endswith("/pet/v1/tts"):
            if self.unreachable:
                raise OSError("Connection refused")
            payload = json.loads(request.data.decode("utf-8"))
            self.requests.append(payload)
            verdict = self.fail_all
            if self.slot_of(payload) in self.disabled:
                verdict = (403, "tts-disabled", "当前档未开放此能力（tts）")
            if verdict is not None:
                status, code, message = verdict
                body = json.dumps({"error": {"code": code, "message": message}}).encode("utf-8")
                raise urllib.error.HTTPError(url, status, "x", {}, io.BytesIO(body))
            key = self.key_of(self.slot_of(payload), payload["text"])
            return _Response(json.dumps(
                {"ok": True, "url": f"/pet/v1/tts/{key}.mp3", "key": key}).encode("utf-8"))
        key = url.rsplit("/", 1)[1].split(".")[0]
        self.downloads.append(key)
        return _Response(b"ID3" + key.encode("ascii"))


@pytest.fixture
def rig(tmp_path, monkeypatch):
    """连着 DSH 的真实音频通道 + 插件替身；本地引擎在链上记账。"""

    class _Dsh:
        enabled = True
        base_url = "http://127.0.0.1:3080"
        token = "tok"
        entry = "pet-ai"

    class _Settings:
        dsh = _Dsh()

    class _DshConfig:
        def chat_settings(self):
            return _Settings()

    dsh_mod.configure(_DshConfig())
    plugin = _StubPlugin()
    monkeypatch.setattr(dsh_mod.urllib.request, "urlopen", plugin)
    local_calls: list[str] = []
    for provider in svc_mod.tts.providers():
        if provider.id == "dsh":
            continue

        def _local(self, text, plan, out_path, _id=provider.id):
            local_calls.append(_id)
            Path(out_path).write_bytes(b"LOCAL")
            return None

        monkeypatch.setattr(type(provider), "availability", lambda self, values: False)
        monkeypatch.setattr(type(provider), "synth", _local)

    _qapp()
    cfg = Config(base=tmp_path)
    app = _App(cfg)
    service = svc_mod.VoiceChimeService(app)
    service._player = _FakePlayer()
    service._audio_out = _FakeAudioOut()
    service._ensure_player = lambda: True
    service._terminal_statuses = ("END", "BAD")
    service.apply_config()
    try:
        yield SimpleNamespace(service=service, app=app, plugin=plugin,
                              local_calls=local_calls, cfg=cfg, player=service._player)
    finally:
        dsh_mod.configure(None)


def _settle(predicate, timeout: float = STEP_TIMEOUT_S) -> bool:
    """驱动事件循环直到条件成立（宽预算；返回是否等到）。"""
    app = _qapp()
    deadline = time.monotonic() + timeout
    while not predicate() and time.monotonic() < deadline:
        app.processEvents()
        time.sleep(0.005)
    app.processEvents()
    return bool(predicate())


def _played(rig) -> list[bytes]:
    return [Path(source).read_bytes() for source in rig.player.sources]


def _audio_of(rig, slot: str, text: str) -> bytes:
    return b"ID3" + rig.plugin.key_of(slot, text).encode("ascii")


def _utter(rig, text: str, count: int, **scope) -> None:
    """说一句并等它播出来（``count`` = 播完这一句之后累计的起播次数）。"""
    assert rig.service.speak(text, respect_quiet=False, **scope) is True
    assert _settle(lambda: rig.player.plays == count), (
        f"第 {count} 句没有播出来：busy={rig.service._busy} 归属={scope} "
        f"本地引擎调用={rig.local_calls}")


def _end_segment(rig) -> None:
    rig.service._on_media_status("END")


# ----------------------------------------------------- 归属：每条请求都带对


def test_same_sentence_in_two_slots_is_asked_for_twice_and_never_answered_locally(rig):
    """同一句「好呀。」在两个档里是两份音频；本地引擎一次都不许接手。

    实测缺陷（改前）：桌宠的缓存只按句子文字命名，两个档说同一句话互相命中；而且
    合成前先查本地 edge 的旧缓存，档里配的音色被桌宠设置里的本地音色顶掉。
    """
    _utter(rig, "好呀。", 1, session_id="sess-home")
    assert _played(rig) == [_audio_of(rig, "home", "好呀。")]

    _end_segment(rig)
    _utter(rig, "好呀。", 2, entry="pet-shot")
    assert _played(rig)[-1] == _audio_of(rig, "work", "好呀。"), "另一个档 = 另一份音频"

    assert _audio_of(rig, "home", "好呀。") != _audio_of(rig, "work", "好呀。")
    assert rig.local_calls == [], "连着 DSH：本地引擎不许出声"
    assert [(row.get("session_id"), row.get("entry")) for row in rig.plugin.requests] == [
        ("sess-home", "pet-ai"), (None, "pet-shot"),
    ], "每条请求都带对归属（有会话时入口也带：会话过期时插件退到它，4.4.69）"
    assert sorted(path.name for path in rig.service._cache_dir.glob("dsh-*.mp3")) == sorted(
        f"dsh-{rig.plugin.key_of(slot, '好呀。')}.mp3" for slot in ("home", "work"))


def test_auto_read_aloud_hands_each_sentence_to_its_own_conversation(rig):
    """「念出回复」：普通回复带会话、直播回复带会话、只知道入口的带入口。

    实测缺陷（改前）：自动朗读一律不带归属，插件只能按「未绑档」处理，档里配的 TTS
    被整个跳过——只有聊天窗里手动点「朗读」那一条路带了会话。
    """
    from pet.app import AppShell

    shell = object.__new__(AppShell)
    shell.voice_chime_service = rig.service
    shell.ensure_audio_channel = lambda: rig.service
    reader = ChatReplyReader(
        speak=shell._speak_chat_reply,
        speak_scoped=shell._speak_chat_reply,
        channel_idle=lambda: AppShell._chat_reply_channel_idle(shell),
        enabled=lambda: True,
        interval_ms=20,
    )

    reader.feed("第一句。第二句。", session_id="sess-home")
    reader.feed("主动的一句。", source="proactive:pet-shot", entry="pet-shot")

    for count in (1, 2, 3):
        assert _settle(lambda count=count: rig.player.plays == count), f"第 {count} 句没有播出来"
        _end_segment(rig)

    assert [(row["text"], row.get("session_id"), row.get("entry")) for row in rig.plugin.requests] == [
        ("第一句。", "sess-home", "pet-ai"),
        ("第二句。", "sess-home", "pet-ai"),
        ("主动的一句。", None, "pet-shot"),
    ]
    assert _played(rig)[:2] == [_audio_of(rig, "home", "第一句。"), _audio_of(rig, "home", "第二句。")]
    assert _played(rig)[2] == _audio_of(rig, "work", "主动的一句。")
    assert rig.local_calls == []


def test_session_less_utterances_belong_to_the_pets_main_entry(rig):
    """报时这类没有对话的出声，按桌宠主对话（连接配置的入口）当前绑定的档念。"""
    rig.service.say_now("现在时刻十点整。")

    assert _settle(lambda: rig.player.plays == 1)
    assert rig.plugin.requests == [{"text": "现在时刻十点整。", "entry": "pet-ai"}]
    assert _played(rig) == [_audio_of(rig, "home", "现在时刻十点整。")]


# ----------------------------------------------------- 缓存：跟档、跟音色


def test_changing_the_slot_voice_in_the_plugin_is_heard_on_the_very_next_utterance(rig):
    """在插件里给档换音色：下一句就是新声音；同一个键再来才复用本地那一份。"""
    _utter(rig, "好呀。", 1, session_id="sess-home")
    first = _played(rig)[0]
    downloads_after_first = len(rig.plugin.downloads)

    rig.plugin.voice_of["home"] = "v-home-new"
    _end_segment(rig)
    _utter(rig, "好呀。", 2, session_id="sess-home")
    second = _played(rig)[1]
    assert second != first, "同一句话、同一个档，换音色后必须是另一份音频"
    assert len(rig.plugin.downloads) == downloads_after_first + 1, "新键 = 重新下载"

    _end_segment(rig)
    _utter(rig, "好呀。", 3, session_id="sess-home")
    assert _played(rig)[2] == second
    assert len(rig.plugin.downloads) == downloads_after_first + 1, "同一个键：本地已有，不再下载"
    assert rig.local_calls == []


# ------------------------------------- 结论：只有「按设置不出声」才停链，其余失败退本地


def test_slot_with_tts_switched_off_stays_silent_and_quiet_about_it(rig, caplog):
    """档关了语音生成：不出声、不退本地引擎、也不冒「合成失败」的泡。

    实测缺陷（改前）：插件的拒绝与「连不上」同等待遇，桌宠接着用本地引擎念出来——
    用户在插件里关掉的开关被绕过。
    """
    rig.plugin.disabled.add("work")
    with caplog.at_level(logging.INFO, logger="pet.voice.chime_service"):
        assert rig.service.speak("好呀。", entry="pet-shot", respect_quiet=False) is True
        assert _settle(lambda: not rig.service._busy)

    assert rig.player.plays == 0
    assert rig.local_calls == [], "插件已经说了不行，本地引擎不得接手"
    assert rig.app.win.bubbles == [], "按设置不出声不是故障，不该弹「合成失败」"
    assert any("按设置不出语音" in record.getMessage() for record in caplog.records), "留一条说明（红线 7）"


def test_plugin_synthesis_failure_falls_back_to_the_local_engine_and_says_so(rig, caplog):
    """4.4.70：插件合成失败（502 ``tts-failed``，同环重试耗尽）→ 退本地引擎出声，并说明。

    用户口径（2026-12-21）：插件「失败重试 3 次，还错就……直接走桌宠 edge」。改前 502
    被当成停链结论：只出文字，本地引擎明明可用也不出声。
    """
    svc_mod._ANNOUNCED_NOTES.clear()
    rig.plugin.fail_all = (502, "tts-failed", "合成失败（合成一号，共试了 4 次）→ 合成一号超时")
    with caplog.at_level(logging.INFO, logger=svc_mod.logger.name):
        assert rig.service.speak("插件合不出来。", entry="pet-shot", respect_quiet=False) is True
        assert _settle(lambda: rig.player.plays == 1)

    assert _played(rig) == [b"LOCAL"], "本地引擎接手出声"
    assert rig.local_calls, "插件合成失败不是停链结论：本地引擎必须接手"
    assert any("插件合成失败" in text and "本地语音" in text for text, _ in rig.app.win.bubbles), (
        "退到本地引擎出声要冒泡说明：这句是桌宠本地的 TTS、为什么（红线 7）")
    assert any("语音来源：改用" in record.getMessage() for record in caplog.records), "日志留痕：这句是谁念的"


def test_plugin_and_local_engine_both_failing_is_text_only_with_a_visible_note(rig, monkeypatch):
    """插件合成失败、本地 edge 也失败：只出文字，冒泡说明（两层都失败才是真没念出来）。"""
    rig.plugin.fail_all = (502, "tts-failed", "合成失败（合成一号，共试了 4 次）→ 合成一号超时")
    local = next(p for p in svc_mod.tts.providers() if p.id != "dsh")

    def _local_down(self, text, plan, out_path):
        rig.local_calls.append(self.id)
        raise RuntimeError("edge-tts：No audio was received")

    monkeypatch.setattr(type(local), "synth", _local_down)
    assert rig.service.speak("谁都合不出来。", entry="pet-shot", respect_quiet=False) is True
    assert _settle(lambda: not rig.service._busy)

    assert rig.player.plays == 0
    assert rig.local_calls, "插件失败后确实去问了本地引擎"
    assert any("语音合成失败" in text for text, _ in rig.app.win.bubbles), "两层都失败要显式告诉用户（红线 7）"


def test_unreachable_plugin_still_falls_back_to_the_local_engine(rig):
    """对照：DSH 整个连不上不是「结论」——本地引擎照常兜底（既有设计不变）。"""
    rig.plugin.unreachable = True

    assert rig.service.speak("连不上也要有声。", respect_quiet=False) is True
    assert _settle(lambda: rig.player.plays == 1)

    assert _played(rig) == [b"LOCAL"]
    assert rig.local_calls, "连不上时本地引擎必须接手"


def test_local_takeover_says_so_once(rig, caplog):
    """4.4.69：本地引擎替 DSH 出声时要说明（红线 7：降级不静默）。

    实测反馈（2026-12-19，另一台电脑连本机时）：「偶现音色与设定不一致，甚至有时候
    是 TTS 的声音，不知道是插件那边的还是桌宠这边的」——那多半就是这一条退路。现在
    日志记「语音来源：改用…」，气泡说明是本地语音、为什么；同一个原因只冒一次。
    """
    svc_mod._ANNOUNCED_NOTES.clear()
    rig.plugin.unreachable = True
    with caplog.at_level(logging.INFO, logger=svc_mod.logger.name):
        _utter(rig, "连不上也要有声。", 1)
    _end_segment(rig)
    assert rig.local_calls, "连不上时本地引擎必须接手"
    assert any("连不上 DSH" in text and "本地语音" in text for text, _ in rig.app.win.bubbles), (
        "退到本地引擎出声要冒泡说明：这句是桌宠本地的 TTS、为什么")
    assert any("语音来源：改用" in record.getMessage() for record in caplog.records), "日志留痕：这句是谁念的"

    bubbles_before = len(rig.app.win.bubbles)
    with caplog.at_level(logging.INFO, logger=svc_mod.logger.name):
        _utter(rig, "换一句也一样。", 2)
    _end_segment(rig)
    assert len(rig.app.win.bubbles) == bubbles_before, "同一个原因不重复冒泡"
    assert rig.local_calls, "该出声还是出声（说明不影响降级）"
