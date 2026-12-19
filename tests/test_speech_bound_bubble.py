# -*- coding: utf-8 -*-
"""语音绑定气泡（4.4.69）：AI 对话回复 / 文件解读的气泡随语音寿命。

用户口径：语音念完气泡才消失，整个过程中不可互动。点击自言自语早有这套门禁
（``begin_click_interaction``），这里把「先出气泡、再由 ChatReplyReader 朗读」
的回复接到同一套规则上。
"""
from __future__ import annotations

import pytest

from pet import window_alerts


class _Bubble:
    def __init__(self):
        self.visible = True
        self.dismissed = 0

    def isVisible(self):  # noqa: N802 - Qt 命名
        return self.visible

    def dismiss(self):
        self.visible = False
        self.dismissed += 1


class _Host:
    def __init__(self, shown=True):
        self.shown = shown
        self.calls = []
        self._speech_bubble = _Bubble()

    def show_bubble(self, text, duration_ms=3200, **_kwargs):
        self.calls.append((text, duration_ms))
        return self.shown


@pytest.fixture(autouse=True)
def _clean(monkeypatch):
    window_alerts._SPEECH_BOUND_BUBBLES.clear()
    monkeypatch.setattr(window_alerts, "_schedule_click_poll", lambda host: None)
    yield
    window_alerts._SPEECH_BOUND_BUBBLES.clear()


def test_show_speech_bound_bubble_binds_text_and_click_gate():
    host = _Host()
    ok = window_alerts.show_speech_bound_bubble(
        host, "解读完成：第一句。第二句。", speech_pending=True)
    assert ok is True
    assert host.calls and host.calls[0][0].startswith("解读完成：")
    # 兜底时长按字数估（4s + 300ms/字），不是旧的 3.2s
    assert host.calls[0][1] >= 8000
    assert host._speech_bound_text.startswith("解读完成：")
    assert window_alerts.click_interaction_active(host) is True
    assert (host, host._speech_bound_text) in window_alerts._SPEECH_BOUND_BUBBLES


def test_finished_hides_only_after_last_sentence():
    host = _Host()
    window_alerts.show_speech_bound_bubble(host, "第一句。第二句。", speech_pending=True)
    bubble = host._speech_bubble

    window_alerts.speech_bound_finished("第一句。")
    assert bubble.dismissed == 0, "不是最后一句就收 = 语音还在念气泡先没了"
    assert window_alerts.click_interaction_active(host) is True

    window_alerts.speech_bound_finished("第二句。")
    assert bubble.dismissed == 1
    assert window_alerts.click_interaction_active(host) is False
    assert not window_alerts._SPEECH_BOUND_BUBBLES


def test_bubble_not_shown_does_not_bind_or_gate():
    host = _Host(shown=False)
    assert window_alerts.show_speech_bound_bubble(host, "x") is False
    assert window_alerts.click_interaction_active(host) is False
    assert not window_alerts._SPEECH_BOUND_BUBBLES


def test_pet_chat_link_reply_uses_bound_bubble(monkeypatch):
    from pet.chat.pet_link import PetChatLink

    calls = []

    def fake_show(host, text, *, speech_pending=False):
        calls.append((host, text, speech_pending))
        return True

    monkeypatch.setattr(window_alerts, "show_speech_bound_bubble", fake_show)
    host = _Host()
    link = PetChatLink(host)
    assert link.reply("回复全文", speech_pending=True) is True
    assert calls == [(host, "回复全文", True)]


# ---------------------------------------------------------------- 判据：会不会真的被念


def test_reply_speech_pending_needs_a_live_enabled_reader_and_a_sentence():
    """绑定与否问在用的朗读器，不只看配置键。

    实测缺陷（改前）：各出口只看 ``chat_reply_voice_enabled``——voice 模块没激活时
    配置是开的、朗读器却不存在，气泡照样去等一个不会来的「念完了」。
    """
    from pet.chat_reply_voice import ChatReplyReader, reply_speech_pending

    assert reply_speech_pending("会念的回复。") is False, "没有朗读器：气泡别空等"
    switch = {"on": True}
    reader = ChatReplyReader(speak=lambda _text: True, channel_idle=lambda: True,
                             enabled=lambda: switch["on"], schedule=lambda *_args: None)
    try:
        assert reply_speech_pending("会念的回复。") is True
        switch["on"] = False
        assert reply_speech_pending("会念的回复。") is False, "「念出回复」关着 = 不绑定"
        switch["on"] = True
        assert reply_speech_pending("……") is False, "拆不出句子：没有语音可等"
    finally:
        reader.stop()
    assert reply_speech_pending("会念的回复。") is False, "停掉的朗读器不算数"


def test_speech_bound_abort_releases_gate_but_keeps_bubble():
    host = _Host()
    window_alerts.show_speech_bound_bubble(host, "回复全文", speech_pending=True)
    bubble = host._speech_bubble

    window_alerts.speech_bound_abort(host, "回复全文")

    assert window_alerts.click_interaction_active(host) is False, "投喂失败：点击立即放行"
    assert bubble.dismissed == 0, "回复还在屏上给人读，只是不再等语音"
    assert not window_alerts._SPEECH_BOUND_BUBBLES
    window_alerts.speech_bound_finished("回复全文")
    assert bubble.dismissed == 0, "解绑之后迟到的「念完了」不会误收别的气泡"


def test_present_proactive_unbinds_when_feed_fails(monkeypatch):
    """气泡按「会念」绑定后投喂失败：解绑，不留一个等不到语音的门禁。"""
    from pet.app import AppShell
    from pet.chat_reply_voice import ChatReplyReader
    from pet.proactive_inbox import ProactiveItem

    class _BoomReader(ChatReplyReader):
        def feed(self, text, **_scope):
            raise RuntimeError("通道炸了")

    shell = object.__new__(AppShell)
    host = _Host()
    monkeypatch.setattr(AppShell, "_bubble_host", lambda self: host)
    reader = _BoomReader(speak=lambda _text: True, channel_idle=lambda: True,
                         enabled=lambda: True, schedule=lambda *_args: None)
    shell.chat_reply_reader = reader
    try:
        AppShell._present_proactive(
            shell, ProactiveItem(entry="pet-ai", slot_id="default", text="早呀，起来了吗"))
    finally:
        reader.stop()

    assert host.calls and host.calls[0][1] >= 8000, "绑定气泡上过屏（按字数估的兜底时长）"
    assert window_alerts.click_interaction_active(host) is False
    assert not window_alerts._SPEECH_BOUND_BUBBLES


def test_unspoken_speech_sentence_still_reports_so_a_bound_bubble_can_close():
    """合成失败 / 被拒 / 静音丢弃的 speak 句没有 EndOfMedia：照样回报「这一段结束」。

    不回报的话绑定气泡要挂到兜底时长（长回复两三分钟），期间点击也被挡着。
    """
    from pet.voice import chime_service as svc_mod

    service = object.__new__(svc_mod.VoiceChimeService)
    reports: list[str] = []
    service.on_speech_finished = reports.append

    service._end_unspoken_speech("speak", "最后一句。")
    service._end_unspoken_speech("play", "报时")
    service._end_unspoken_speech(svc_mod.PRECACHE_ROLE, "预合成")

    assert reports == ["最后一句。"], "只回报 speak 角色：报时 / 预合成不冒充回复念完"
