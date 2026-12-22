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


@pytest.fixture
def qapp():
    from PySide6.QtWidgets import QApplication

    app = QApplication.instance() or QApplication([])
    yield app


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


class _FakeChatService:
    """``ChatService`` 的替身：只管「回复完成」订阅表。"""

    def __init__(self):
        self.registered: list = []

    def register_global_finished(self, callback):
        self.registered.append(callback)

    def unregister_global_finished(self, callback):
        if callback in self.registered:
            self.registered.remove(callback)


def _auto_reader(monkeypatch, *, enabled=True, with_service=True):
    """壳上那种**自动**朗读器：订阅「回复完成」才登记（手动 🔊 的那种从不订阅）。"""
    from pet.chat_reply_voice import ChatReplyReader

    service = _FakeChatService() if with_service else None
    monkeypatch.setattr(ChatReplyReader, "_chat_service", staticmethod(lambda: service))
    switch = {"on": enabled}
    reader = ChatReplyReader(speak=lambda _text, *_a: True, channel_idle=lambda: True,
                             enabled=lambda: switch["on"], schedule=lambda *_args: None)
    return reader, switch, service


def test_reply_speech_pending_needs_a_subscribed_enabled_reader_and_a_sentence(monkeypatch):
    """绑定与否问**订阅着的自动**朗读器，不只看配置键。

    实测缺陷（改前）：各出口只看 ``chat_reply_voice_enabled``——voice 模块没激活时
    配置是开的、朗读器却不存在，气泡照样去等一个不会来的「念完了」。
    """
    from pet.chat_reply_voice import reply_speech_pending

    assert reply_speech_pending("会念的回复。") is False, "没有朗读器：气泡别空等"
    reader, switch, service = _auto_reader(monkeypatch)
    try:
        assert reply_speech_pending("会念的回复。") is False, "光构造、没订阅上：不会念任何回复"
        assert reader.start() is True
        assert reply_speech_pending("会念的回复。") is True
        switch["on"] = False
        assert reply_speech_pending("会念的回复。") is False, "「念出回复」关着 = 不绑定"
        switch["on"] = True
        assert reply_speech_pending("……") is False, "拆不出句子：没有语音可等"
    finally:
        reader.stop()
    assert reply_speech_pending("会念的回复。") is False, "停掉的朗读器不算数"
    assert service.registered == [], "退订干净"

    orphan, _switch, _service = _auto_reader(monkeypatch, with_service=False)
    try:
        assert orphan.start() is False, "没有聊天模块：订阅不上"
        assert reply_speech_pending("会念的回复。") is False, "订阅不上 = 不会念回复，别绑"
    finally:
        orphan.stop()


def test_chat_window_manual_reader_never_binds_reply_bubbles(tmp_path, qapp, monkeypatch):
    """回归（2026-12-19 推送后自查）：聊天窗那颗 🔊 的手动朗读器不许让回复气泡去等语音。

    手动朗读器随窗口常驻、永远启用（用户点了就是要念），但只在按钮被点时才念。
    判据若看「任何在用的朗读器」，默认配置（「念出回复」关着）下只要聊天窗开着，
    每条 AI 回复的气泡都会被绑去等一个不会来的「念完了」——挂到兜底时长（长回复
    两三分钟），期间还不能点桌宠。
    """
    from pet.chat.widgets import ChatWindow
    from pet.chat_reply_voice import reply_speech_pending
    from pet.config import Config

    host = _Host()
    win = ChatWindow(Config(tmp_path), "dafeiyu", pet_window=host,
                      speak=lambda *_args: True, channel_idle=lambda: True)
    try:
        assert win._reader is not None and win._reader.enabled is True, "前提：聊天窗装了手动朗读器"
        assert win._reader.subscribed is False
        assert reply_speech_pending("今天天气不错。") is False

        win.pet_link.reply("今天天气不错。", speech_pending=reply_speech_pending("今天天气不错。"))
        assert len(host.calls) == 1 and host.calls[0][1] < 8000, "普通定时气泡，不按字数等到几分钟"
        assert window_alerts.click_interaction_active(host) is False, "没有语音可等：不挡点击"
        assert not window_alerts._SPEECH_BOUND_BUBBLES

        reader, _switch, _service = _auto_reader(monkeypatch)
        try:
            reader.start()
            assert reply_speech_pending("今天天气不错。") is True, "「念出回复」开着且订阅上了才绑定"
        finally:
            reader.stop()
    finally:
        win._reader.stop()
        win.deleteLater()


def test_live_and_proactive_ask_the_reader_they_feed(monkeypatch):
    """直播回复 / 主动消息直接投喂壳上那个朗读器：问它一个就够（不看订阅表）。"""
    from pet.app import AppShell
    from pet.chat_reply_voice import ChatReplyReader, reader_will_speak
    from pet.live_relay import LiveReplyEvent
    from pet.proactive_inbox import ProactiveItem

    assert reader_will_speak(None, "一句。") is False
    assert reader_will_speak(_StubReader(), "一句。") is False, "只会 feed 的最小替身：按不念处理"

    shell = object.__new__(AppShell)
    host = _Host()
    monkeypatch.setattr(AppShell, "_bubble_host", lambda self: host)
    reader = ChatReplyReader(speak=lambda _text, *_a: True, channel_idle=lambda: True,
                             enabled=lambda: True, schedule=lambda *_args: None)
    shell.chat_reply_reader = reader
    try:
        AppShell._present_live_reply(
            shell, LiveReplyEvent("live:1:p0", "s0", "谢谢老板的礼物", 1, 0, "礼物·谢礼", speak=True))
        assert host.calls[0][1] >= 8000 and window_alerts.click_interaction_active(host) is True, (
            "壳上的朗读器开着：直播回复气泡等语音（没订阅「回复完成」也一样，它是被直接投喂的）")
        window_alerts.speech_bound_finished("谢谢老板的礼物")
        assert window_alerts.click_interaction_active(host) is False, "尾句念完：放行"

        AppShell._present_proactive(
            shell, ProactiveItem(entry="pet-ai", slot_id="default", text="早呀，起来了吗。"))
        assert window_alerts.click_interaction_active(host) is True
        window_alerts.speech_bound_finished("早呀，起来了吗。")
        assert window_alerts.click_interaction_active(host) is False
    finally:
        reader.stop()


class _StubReader:
    def feed(self, text, **_scope):
        pass


def test_new_bound_bubble_on_a_host_retires_the_old_binding():
    """一个宿主只有一个头顶气泡位：新回复上屏，旧绑定不可能再等到它的尾句。"""
    host = _Host()
    window_alerts.show_speech_bound_bubble(host, "旧回复的尾句。", speech_pending=True)
    window_alerts.show_speech_bound_bubble(host, "新回复的尾句。", speech_pending=True)

    assert window_alerts._SPEECH_BOUND_BUBBLES == [(host, "新回复的尾句。")]
    bubble = host._speech_bubble
    window_alerts.speech_bound_finished("旧回复的尾句。")
    assert bubble.dismissed == 0, "旧回复的尾句（多半已被顶掉、不会再念）不该收走新气泡"
    window_alerts.speech_bound_finished("新回复的尾句。")
    assert bubble.dismissed == 1


def test_release_all_lets_clicks_through_and_keeps_bubbles():
    """不会再有自动朗读（关掉「念出回复」/ 点了「停止朗读」）：气泡留着给人读，点击放行。"""
    hosts = [_Host(), _Host()]
    for host in hosts:
        window_alerts.show_speech_bound_bubble(host, "回复全文。", speech_pending=True)

    window_alerts.speech_bound_release_all()

    assert not window_alerts._SPEECH_BOUND_BUBBLES
    for host in hosts:
        assert window_alerts.click_interaction_active(host) is False
        assert host._speech_bubble.dismissed == 0, "回复还在屏上"
    window_alerts.speech_bound_finished("回复全文。")
    assert all(host._speech_bubble.dismissed == 0 for host in hosts), "释放后迟到的回报不误收"


def test_shell_releases_bound_bubbles_when_reading_ends_by_hand(monkeypatch):
    """关掉「念出回复」（设置应用路径）与聊天窗「停止朗读」都放行绑定气泡；退出路径不碰。"""
    from pet.app import AppShell

    class _Channel:
        stopped = 0

        def stop(self):
            self.stopped += 1

    class _Reader:
        stopped = 0

        def stop(self):
            self.stopped += 1

    # ① 摘掉朗读器
    shell = object.__new__(AppShell)
    host = _Host()
    shell.chat_reply_reader = _Reader()
    window_alerts.show_speech_bound_bubble(host, "回复全文。", speech_pending=True)
    assert AppShell._release_chat_reply_reader(shell) is True
    shell._release_speech_bound_bubbles()
    assert shell.chat_reply_reader is None
    assert window_alerts.click_interaction_active(host) is False, "没有朗读器了：别再等「念完了」"
    assert host._speech_bubble.dismissed == 0, "气泡留给人读"
    assert AppShell._release_chat_reply_reader(shell) is False, "本来就没有：如实回报，调用方不必再放行"

    # ② 聊天窗「停止朗读」停的是整条通道：同样放行
    window_alerts.show_speech_bound_bubble(host, "回复全文。", speech_pending=True)
    shell.voice_chime_service = _Channel()
    AppShell._stop_chat_speaking(shell)
    assert shell.voice_chime_service.stopped == 1
    assert window_alerts.click_interaction_active(host) is False
    assert not window_alerts._SPEECH_BOUND_BUBBLES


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


def _bare_service(reports: list[str]):
    """绕过 __init__ 的服务替身：只带这几个用例会碰到的面。"""
    from pet.voice import chime_service as svc_mod

    service = object.__new__(svc_mod.VoiceChimeService)
    service.on_speech_finished = reports.append
    return service


def test_every_silent_end_of_a_speak_sentence_reports(tmp_path):
    """speak 句「受理了但不会出声」的每个出口都回报——没有 EndOfMedia 可等。"""
    import datetime

    # ① 没有可用的合成后端（DSH 没连、本地引擎缺依赖）
    reports: list[str] = []
    service = _bare_service(reports)
    service._usable_attempts = lambda: ()
    service._notify_missing_tts = lambda: None
    service._fire("念不出来的一句。", datetime.datetime(2026, 12, 19, 10, 0), None,
                  show_bubble=False, role="speak")
    service._fire("报时不在此列", datetime.datetime(2026, 12, 19, 10, 0), None)
    assert reports == ["念不出来的一句。"], "只回报 speak；报时角色不冒充回复念完"

    # ② 免打扰 / 录音暂停：起播前被闸丢弃
    reports = []
    service = _bare_service(reports)
    service._usable_attempts = lambda: (object(),)
    service._recording_pause = True
    service._fire("被静音的一句。", datetime.datetime(2026, 12, 19, 10, 0), "气泡文字",
                  show_bubble=False, role="speak")
    assert reports == ["被静音的一句。"]

    # ③ 排队时被闸丢弃（通道不空闲 + 免打扰）
    reports = []
    service = _bare_service(reports)
    service._channel_idle = lambda: False
    service._quiet_muted = lambda: True
    assert service.speak("排队即丢弃。", respect_quiet=True) is True
    assert reports == ["排队即丢弃。"]

    # ④ 排队槽里那条还没轮到就被新来的顶掉：旧的不会再播
    reports = []
    service = _bare_service(reports)
    service._channel_idle = lambda: False
    service._quiet_muted = lambda: False
    service._pending_speech = "被顶掉的旧句子。"
    assert service.speak("新来的句子。", respect_quiet=False) is True
    assert reports == ["被顶掉的旧句子。"], "被顶掉的那句照样回报：等它尾句的气泡别空等"
    assert service._pending_speech == "新来的句子。"


# ------------------------------------------------- 语音期间气泡不先消失（4.4.82）
class _RealBubbleHost:
    """带真实 PetSpeechBubble 的最小宿主：验证定时器真的被暂停/收起。"""

    def __init__(self):
        from pet.speech_bubble import PetSpeechBubble

        self._speech_bubble = PetSpeechBubble()
        self.on_self_talk_speaking = lambda: False
        self._click_interaction_since = 0.0

    def show_bubble(self, text, duration_ms=3200, **kwargs):
        self._speech_bubble.show_text(text, __import__("PySide6.QtCore", fromlist=["QRect"]).QRect(0, 0, 120, 120), duration_ms)
        return True


def test_speech_bound_bubble_pauses_auto_hide_until_last_sentence(qapp):
    """复现缺陷：兜底时长先到期、语音还没念完，气泡先消失；门禁却还守着。

    修复：进入点击门禁/语音绑定时暂停气泡自动隐藏，尾句念完 dismiss 收尾。
    """
    host = _RealBubbleHost()
    try:
        ok = window_alerts.show_speech_bound_bubble(
            host, "第一句。第二句。", speech_pending=True)
        assert ok is True
        bubble = host._speech_bubble
        assert bubble.isVisible()
        assert bubble._hide_timer.isActive() is False, "语音没念完，倒计时必须暂停"
        assert bubble._held_auto_hide_ms is not None
        window_alerts.speech_bound_finished("第一句。")
        assert bubble.isVisible(), "中间句念完不收"
        assert bubble._hide_timer.isActive() is False
        window_alerts.speech_bound_finished("第二句。")
        assert bubble.isVisible() is False, "尾句念完才收"
        assert window_alerts.click_interaction_active(host) is False
    finally:
        host._speech_bubble.dismiss()


def test_speech_bound_abort_restores_auto_hide_remaining():
    """解绑（投喂失败等）不能把气泡永远留在暂停态：恢复剩余倒计时让气泡自己收。"""
    host = _RealBubbleHost()
    try:
        window_alerts.show_speech_bound_bubble(host, "回复全文。", speech_pending=True)
        bubble = host._speech_bubble
        assert bubble._hide_timer.isActive() is False
        window_alerts.speech_bound_abort(host, "回复全文。")
        assert window_alerts.click_interaction_active(host) is False
        assert bubble._hide_timer.isActive() is True, "解绑后倒计时继续"
        assert bubble.isVisible()
    finally:
        bubble = host._speech_bubble
        bubble.dismiss()


def test_speech_bound_bubble_trailing_action_still_matches_last_sentence():
    """回复原文带括号舞台指示：音频通道回报的是清洗后的句子，尾句匹配也要对上。"""
    host = _Host()
    text = "没有，那是系统自动加载的……你眼花了吧（尾巴僵直）。"
    window_alerts.show_speech_bound_bubble(host, text, speech_pending=True)
    bubble = host._speech_bubble
    # 朗读器按句末标点/省略号切句，尾句实际回报的就是「你眼花了吧。」（清洗后的最后一句）。
    assert window_alerts._speech_bound_tail(text).endswith("你眼花了吧")
    window_alerts.speech_bound_finished("你眼花了吧。")
    assert bubble.dismissed == 1, "带尾随动作的回复也要在念完后收起"
    assert window_alerts.click_interaction_active(host) is False


def test_speech_bound_abort_with_trailing_action_matches():
    host = _Host()
    text = "没有，那是系统自动加载的……你眼花了吧（尾巴僵直）。"
    window_alerts.show_speech_bound_bubble(host, text, speech_pending=True)
    window_alerts.speech_bound_abort(host, text)
    assert window_alerts.click_interaction_active(host) is False
    assert not window_alerts._SPEECH_BOUND_BUBBLES
