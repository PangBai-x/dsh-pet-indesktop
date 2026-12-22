# -*- coding: utf-8 -*-
"""语音输入回答气泡（D86）：reply_ready 接线 + 播完才收。

背景：``VoiceInputController.reply_ready``（D17 预留）在 ``AppShell`` 从未接线，
语音发送后的回复只进朗读（默认关），用户什么都看不到。修复同时要求「语音播完前
气泡不会消失」：气泡先按字数给足兜底时长，音频通道回报这一段 ``speak`` 真正
念完后才安全收起。收起有三道闸（文本匹配 / 提醒占用 / 气泡归属），不能误关
审批气泡或别的新气泡。
"""

from __future__ import annotations

import os
import types

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest  # noqa: E402
from PySide6.QtCore import QObject, Signal  # noqa: E402

from pet.app import AppShell  # noqa: E402


class _Bubble:
    def __init__(self) -> None:
        self._raw_text = ""


class _Host:
    """最小气泡宿主：与 PetWindow / OverlayShell 同名的消费面。"""

    def __init__(self, *, shown: bool = True) -> None:
        self._shown = shown
        self.calls: list[dict] = []
        self.hide_calls = 0
        self._alert_current = None
        self._speech_bubble = _Bubble()

    def show_bubble(self, text, duration_ms=3200, **kwargs):
        self.calls.append({"text": text, "duration_ms": duration_ms, **kwargs})
        if not self._shown:
            return False
        self._speech_bubble._raw_text = str(text)
        return True

    def hide_bubble(self):
        self.hide_calls += 1
        self._speech_bubble._raw_text = ""


def _shell(host=None, *, config=None):
    shell = object.__new__(AppShell)
    shell._overlay_shell = None
    shell.instance = types.SimpleNamespace(win=host if host is not None else _Host())
    shell.config = config or {"voice_input_max_seconds": 60}
    return shell


# ---------------------------------------------------------------- 气泡展示


def test_reply_bubble_is_shown_with_generous_duration():
    host = _Host()
    shell = _shell(host)
    text = "好" * 100
    AppShell._voice_reply_bubble(shell, text)
    assert len(host.calls) == 1
    call = host.calls[0]
    assert call["text"] == text
    # 4s + 300ms/字 → 100 字 = 34s，远大于正常 TTS 播放时长
    assert call["duration_ms"] >= 30000
    assert getattr(shell, "_voice_reply_bubble_text", "") == text


def test_reply_bubble_min_duration_and_blank_guard():
    host = _Host()
    shell = _shell(host)
    AppShell._voice_reply_bubble(shell, "嗯")
    assert host.calls[0]["duration_ms"] == 8000
    AppShell._voice_reply_bubble(shell, "   ")
    assert len(host.calls) == 1, "空回复不冒泡"


def test_reply_bubble_not_tracked_when_host_rejects():
    """被提醒让路/隐藏丢弃时不能留下活动记账，否则播完会误收当前提醒。"""
    host = _Host(shown=False)
    shell = _shell(host)
    AppShell._voice_reply_bubble(shell, "你好")
    assert host.calls and getattr(shell, "_voice_reply_bubble_text", "") == ""


# ---------------------------------------------------------------- 播完收起


def test_speech_finished_hides_matching_bubble():
    host = _Host()
    shell = _shell(host)
    AppShell._voice_reply_bubble(shell, "今天的天气不错")
    AppShell._on_voice_speech_finished(shell, "今天的天气不错")
    assert host.hide_calls == 1
    assert getattr(shell, "_voice_reply_bubble_text", "") == ""


def test_speech_finished_ignores_other_speech():
    """报时/点击朗读/直播的另一段念完，不得收走回答气泡。"""
    host = _Host()
    shell = _shell(host)
    AppShell._voice_reply_bubble(shell, "回答")
    AppShell._on_voice_speech_finished(shell, "现在是下午三点")
    assert host.hide_calls == 0
    assert shell._voice_reply_bubble_text == "回答"


def test_speech_finished_does_not_dismiss_active_alert():
    """审批/问题占用气泡位时，播完也不许调用 hide_bubble（会清掉提醒队列）。"""
    host = _Host()
    shell = _shell(host)
    AppShell._voice_reply_bubble(shell, "回答")
    host._alert_current = {"text": "审批请求"}
    AppShell._on_voice_speech_finished(shell, "回答")
    assert host.hide_calls == 0
    assert shell._voice_reply_bubble_text == "回答"


def test_speech_finished_does_not_hide_newer_bubble():
    """气泡已被新内容覆盖：只清记账，不关别人的气泡。"""
    host = _Host()
    shell = _shell(host)
    AppShell._voice_reply_bubble(shell, "回答")
    host._speech_bubble._raw_text = "更新通知"
    AppShell._on_voice_speech_finished(shell, "回答")
    assert host.hide_calls == 0
    assert getattr(shell, "_voice_reply_bubble_text", "") == ""


# ---------------------------------------------------------------- 接线


class _FakeVoiceController(QObject):
    reply_ready = Signal(str)

    def __init__(self, **_kwargs):
        super().__init__()


def test_reply_ready_is_connected_to_bubble(monkeypatch):
    """根因回归锁：控制器构造时必须把 reply_ready 接到气泡（此前无人消费）。"""
    import pet.voice_input as voice_input_mod

    monkeypatch.setattr(voice_input_mod, "VoiceInputController", _FakeVoiceController)
    host = _Host()
    shell = _shell(host)
    # _voice_input 还要读上限；_bubble_host 用 host。
    controller = AppShell._voice_input(shell)
    controller.reply_ready.emit("语音发送后的回答")
    assert [c["text"] for c in host.calls] == ["语音发送后的回答"]


@pytest.fixture(autouse=True)
def _reset_snapshot():
    from pet import feature_activation as fa

    fa.reset_snapshot_for_tests()
    yield
    fa.reset_snapshot_for_tests()

# ------------------------------------------------- 语音期间暂停自动隐藏（4.4.82）
class _HoldBubble(_Bubble):
    def __init__(self):
        super().__init__()
        self.held = 0
        self.released = 0
        self.holding = False

    def hold_auto_hide(self):
        self.held += 1
        self.holding = True
        return True

    def release_auto_hide(self):
        self.released += 1
        self.holding = False
        return True


class _HoldHost(_Host):
    def __init__(self):
        super().__init__()
        self._speech_bubble = _HoldBubble()


class _FakeSpeakService:
    def __init__(self, result=True, boom=False):
        self.result = result
        self.boom = boom
        self.spoken = []

    def speak(self, text, **kwargs):
        self.spoken.append((text, kwargs))
        if self.boom:
            raise RuntimeError("tts boom")
        return self.result


def _prepare_voice_speaker(shell, host, service, monkeypatch):
    from pet.app import AppShell

    monkeypatch.setattr(AppShell, "_chat_reply_voice_wanted", lambda self: True)
    monkeypatch.setattr(AppShell, "ensure_audio_channel", lambda self: service)
    monkeypatch.setattr(AppShell, "_hotkey_overlay", lambda self: None)


def test_voice_reply_speaker_holds_bubble_while_speaking(monkeypatch):
    """语音生成/朗读期间暂停气泡自动隐藏；播完才收（此前慢合成会先掉气泡）。"""
    host = _HoldHost()
    shell = _shell(host)
    service = _FakeSpeakService()
    _prepare_voice_speaker(shell, host, service, monkeypatch)

    AppShell._voice_reply_bubble(shell, "回答全文")
    bubble = host._speech_bubble
    AppShell._voice_reply_speaker(shell, "回答全文")
    assert bubble.holding is True and bubble.held == 1
    assert service.spoken and service.spoken[0][0] == "回答全文"

    AppShell._on_voice_speech_finished(shell, "回答全文")
    assert bubble.holding is False and bubble.released == 1
    assert host.hide_calls == 1


def test_voice_reply_speaker_releases_when_speak_not_started_or_raises(monkeypatch):
    """speak 没接受/抛异常时不能把气泡留在暂停态。"""
    host = _HoldHost()
    shell = _shell(host)
    service = _FakeSpeakService(result=False)
    _prepare_voice_speaker(shell, host, service, monkeypatch)

    AppShell._voice_reply_bubble(shell, "回答全文")
    bubble = host._speech_bubble
    AppShell._voice_reply_speaker(shell, "回答全文")
    assert bubble.held == 1 and bubble.released == 1 and bubble.holding is False

    service2 = _FakeSpeakService(boom=True)
    _prepare_voice_speaker(shell, host, service2, monkeypatch)
    AppShell._voice_reply_bubble(shell, "另一条回答")
    with pytest.raises(RuntimeError):
        AppShell._voice_reply_speaker(shell, "另一条回答")
    assert bubble.held == 2 and bubble.released == 2 and bubble.holding is False


def test_voice_reply_speaker_without_matching_bubble_does_not_hold(monkeypatch):
    """没有这条回复的气泡（被提醒让路丢弃）时不碰当前气泡的倒计时。"""
    host = _HoldHost()
    host._shown = False
    shell = _shell(host)
    service = _FakeSpeakService()
    _prepare_voice_speaker(shell, host, service, monkeypatch)

    AppShell._voice_reply_bubble(shell, "回答全文")
    AppShell._voice_reply_speaker(shell, "回答全文")
    assert host._speech_bubble.held == 0
