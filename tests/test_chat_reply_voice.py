"""助手回复朗读（``pet/chat_reply_voice.py``）的行为守卫。

覆盖九件事：两条纯函数（清洗 / 切句）、滴灌顺序、忙时不丢队列、新回复覆盖旧队列、
默认关门禁、启停订阅幂等、``channel_idle`` 公开面、以及"歌词链不许接朗读"。

全部用注入的假通道与假时钟，不建真 ``VoiceChimeService``、不跑 Qt 事件循环：
朗读的价值在"什么时候送下一句"，那部分应当能脱离音频栈被验证。
"""

from __future__ import annotations

from pathlib import Path

import pytest

from pet.chat_reply_voice import (
    MAX_SENTENCE_CHARS,
    ChatReplyReader,
    clean_for_speech,
    split_sentences,
)

REPO_ROOT = Path(__file__).resolve().parent.parent


class FakeChannel:
    """假音频通道：``idle`` 手动翻，``heard`` 记录真正被念出来的句子。"""

    def __init__(self, *, idle: bool = True) -> None:
        self.idle = idle
        self.heard: list[str] = []

    def speak(self, sentence: str) -> bool:
        assert self.idle, "通道忙的时候不该被塞新句子（宿主必须先问 channel_idle）"
        self.heard.append(sentence)
        self.idle = False  # 起播即占用，直到测试手动放行
        return True

    def channel_idle(self) -> bool:
        return self.idle


class FakeClock:
    """假调度器：把 ``schedule(ms, fn)`` 存起来，由测试手动 ``tick()``。"""

    def __init__(self) -> None:
        self.pending: list = []

    def schedule(self, ms: int, fn) -> None:
        self.pending.append((ms, fn))

    def tick(self) -> None:
        due, self.pending = self.pending, []
        for _, fn in due:
            fn()


def _reader(channel: FakeChannel, clock: FakeClock, *, enabled: bool = True) -> ChatReplyReader:
    return ChatReplyReader(
        speak=channel.speak,
        channel_idle=channel.channel_idle,
        enabled=lambda: enabled,
        schedule=clock.schedule,
    )


# --------------------------------------------------------------- 纯函数
def test_clean_for_speech_strips_markdown_keeps_words():
    text = (
        "## 标题\n"
        "看这个[链接](https://example.com)，**重点**在这。\n"
        "```python\nprint('hi')\n```\n"
        "- 列表项一\n"
    )
    cleaned = clean_for_speech(text)
    assert "代码略" in cleaned
    assert "print" not in cleaned, "代码块内容不该被念出来"
    assert "https://example.com" not in cleaned, "链接目标不该被念出来"
    assert "链接" in cleaned and "重点" in cleaned, "链接文字与正文要保留"
    assert "#" not in cleaned and "**" not in cleaned and "- 列表项" not in cleaned
    assert "标题" in cleaned and "列表项一" in cleaned


def test_split_sentences_splits_on_sentence_end():
    sentences = split_sentences("第一句。第二句！第三句？")
    assert sentences == ["第一句。", "第二句！", "第三句？"]


def test_split_sentences_hard_splits_overlong_piece():
    long_piece = "啊" * 300
    sentences = split_sentences(long_piece)
    assert sentences, "超长文本不能被整体丢掉"
    assert all(len(s) <= MAX_SENTENCE_CHARS for s in sentences)
    assert sum(len(s) for s in sentences) == 300, "硬切不许丢字"


# --------------------------------------------------------------- 滴灌
def test_sends_one_sentence_at_a_time():
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("第一句。第二句。第三句。")
    assert channel.heard == ["第一句。"], "通道空闲时只该送第一句"
    assert reader.pending == 2, "剩下的必须留在队列里，不能一次全塞进去"
    channel.idle = True
    clock.tick()
    assert channel.heard == ["第一句。", "第二句。"], "通道空出来才送下一句"
    channel.idle = True
    clock.tick()
    assert channel.heard == ["第一句。", "第二句。", "第三句。"]
    assert reader.pending == 0


def test_busy_channel_keeps_queue_until_idle():
    channel = FakeChannel(idle=False)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("第一句。第二句。")
    assert channel.heard == [], "通道忙时不许塞句子"
    assert reader.pending == 2, "忙的时候必须把句子留在队列里（不是丢掉）"
    assert clock.pending, "忙的时候要排一次重试"
    channel.idle = True
    clock.tick()
    assert channel.heard == ["第一句。"]


def test_new_reply_replaces_old_queue():
    channel = FakeChannel(idle=False)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("旧的甲。旧的乙。")
    assert reader.pending == 2
    reader.feed("新的这一句。")
    assert reader.pending == 1, "新回复覆盖旧队列（与通道「新覆盖旧」同口径）"
    channel.idle = True
    clock.tick()
    assert channel.heard == ["新的这一句。"], "过期的那两句一句都不该再念"


# --------------------------------------------------------------- 开关与订阅
def test_disabled_reader_speaks_nothing():
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock, enabled=False)
    reader.feed("这句不该被念。")
    assert channel.heard == []
    assert reader.pending == 0
    assert not clock.pending


def test_start_stop_are_idempotent():
    from pet.chat.service import ChatService

    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    before = len(ChatService._global_finished_listeners)

    assert reader.start() is True
    assert reader.start() is False, "重复 start 不该重复订阅"
    assert len(ChatService._global_finished_listeners) == before + 1
    assert reader.subscribed

    reader.stop()
    assert not reader.subscribed
    assert len(ChatService._global_finished_listeners) == before
    reader.stop()  # 再停一次不许抛


def test_channel_idle_is_public_and_truthful():
    from pet.voice.chime_service import VoiceChimeService

    assert isinstance(VoiceChimeService.channel_idle, property), (
        "朗读要靠公开的 channel_idle 判据，而不是去摸私有 _channel_idle"
    )



def test_vision_replies_reach_the_same_subscription():
    """识屏问答 / 看看屏幕的回复走视觉管线，也必须进「念出回复」的同一个订阅。"""
    from pet.chat.service import ChatService
    from pet.chat_reply_voice import notify_reply_finished

    heard: list[str] = []
    ChatService.register_global_finished(heard.append)
    try:
        notify_reply_finished("识屏的回答。")
        notify_reply_finished("   ")  # 空回复不送（没有可念的内容）
    finally:
        ChatService.unregister_global_finished(heard.append)
    assert heard == ["识屏的回答。"]


# ----------------------------------------------------- D67 多源优先级队列
def _drain_until_done(channel, clock, expected_extra: int) -> None:
    """把队列送完：通道每空闲一拍念一句，直到新增句数念够。"""
    for _ in range(expected_extra):
        channel.idle = True
        clock.tick()
    channel.idle = True
    clock.tick()


def test_master_path_no_args_replaces_only_master_pending():
    """无参 feed（主人路径）替换主人未播句——队列里只有主人句时与 D67 前逐位一致。"""
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("甲一句。甲二句。")  # 立即泵出第一句；通道转忙
    assert channel.heard == ["甲一句。"]
    reader.feed("乙一句。")  # 甲二句作废（主人同源替换）
    _drain_until_done(channel, clock, 1)
    assert channel.heard == ["甲一句。", "乙一句。"], "主人新回复替换主人旧排队"


def test_master_feed_keeps_other_sources_pending():
    """主人的整队替换收窄到同源内：礼物的未播句绝不因主人插话作废（D67 裁定 3）。"""
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("谢礼一。谢礼二。", source="live:1:p0", priority=0)
    assert channel.heard == ["谢礼一。"]
    reader.feed("主人甲。主人乙。")  # 无参 = 主人路径，priority 0 同级 FIFO
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "谢礼二。", "礼物未播句存活"
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "主人甲。"
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "主人乙。"


def test_higher_priority_jumps_queued_lower():
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("弹幕甲。弹幕乙。", source="live:1:p2", priority=2)
    assert channel.heard == ["弹幕甲。"]
    reader.feed("谢礼甲。", source="live:1:p0", priority=0)
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "谢礼甲。", "P0 插到已排队的 P2 前"
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "弹幕乙。"


def test_same_source_refire_replaces_its_pending():
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("弹幕甲。弹幕乙。", source="live:1:p2", priority=2)
    reader.feed("弹幕丙。", source="live:1:p2", priority=2)
    channel.idle = True
    clock.tick()
    assert channel.heard == ["弹幕甲。", "弹幕丙。"], "同源连发只替换该源未播句"


def test_same_priority_keeps_fifo_across_sources():
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("弹幕A。", source="live:1:p2")  # 无显式 priority → 兜底 P2
    reader.feed("谢礼B。", source="live:1:p0", priority=0)
    reader.feed("主人C。", source="live:1:p1", priority=1)
    channel.idle = True
    clock.tick()
    channel.idle = True
    clock.tick()
    channel.idle = True
    clock.tick()
    assert channel.heard == ["弹幕A。", "谢礼B。", "主人C。"], "首句即时念出，其余按 P0>P1>P2"


def test_speaking_sentence_is_never_interrupted():
    """正在播的句子不被插队打断；新事件排在当前句之后按优先级出队。"""
    channel = FakeChannel(idle=True)
    clock = FakeClock()
    reader = _reader(channel, clock)
    reader.feed("谢礼一。谢礼二。", source="live:1:p0", priority=0)
    assert channel.heard == ["谢礼一。"] and channel.channel_idle() is False
    reader.feed("弹幕一。", source="live:1:p2", priority=2)
    clock.tick()  # 通道忙：pump 只重排，不送句
    assert channel.heard == ["谢礼一。"], "正在播的句子不被打断"
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "谢礼二。"
    channel.idle = True
    clock.tick()
    assert channel.heard[-1] == "弹幕一。"


# ------------------------------------------- fork R24 追加：每一句都带自己的归属
#
# 用户口径（2026-12-13）：只要发声，一律按所属档的 TTS 链念。此前自动朗读一律不带
# 归属，插件只能按「未绑档」处理——档里配的 TTS 被整个跳过。


class ScopedChannel(FakeChannel):
    """带归属的通道替身：``scoped`` 记下每一句连同它属于哪条对话。"""

    def __init__(self) -> None:
        super().__init__()
        self.scoped: list[tuple[str, str, str]] = []

    def speak_scoped(self, sentence: str, session_id: str, entry: str) -> bool:
        assert self.idle, "通道忙的时候不该被塞新句子（宿主必须先问 channel_idle）"
        self.scoped.append((sentence, session_id, entry))
        self.idle = False
        return True


def _scoped_reader(channel: ScopedChannel, clock: FakeClock) -> ChatReplyReader:
    return ChatReplyReader(
        speak=channel.speak,
        speak_scoped=channel.speak_scoped,
        channel_idle=channel.channel_idle,
        enabled=lambda: True,
        schedule=clock.schedule,
    )


def test_scoped_sentences_carry_their_conversation_all_the_way_to_speech():
    """每一句都记着自己的归属，念的时候原样交给通道——排队、被插队也不丢。"""
    channel = ScopedChannel()
    clock = FakeClock()
    reader = _scoped_reader(channel, clock)

    reader.feed("第一句。第二句。", source="live:1:p2", priority=2, session_id="sess-live")
    reader.feed("主动的一句。", source="proactive:pet-ai", entry="pet-ai")
    reader.feed("主人的回复。")  # 不带归属的调用方：照旧只念文本

    assert channel.scoped == [("第一句。", "sess-live", "")]
    channel.idle = True
    clock.tick()  # 主人那句优先级最高，先念
    assert channel.heard == ["主人的回复。"]
    assert len(channel.scoped) == 1, "没带归属的句子不走带归属的那个入口"
    channel.idle = True
    clock.tick()
    assert channel.scoped[-1] == ("第二句。", "sess-live", ""), "同一条回复的每一句都带会话"
    channel.idle = True
    clock.tick()
    assert channel.scoped[-1] == ("主动的一句。", "", "pet-ai"), "只知道入口的带入口名"


def test_scoped_sentences_fall_back_to_plain_speak_without_the_scoped_injection():
    """没注入 ``speak_scoped``（旧注入 / 只关心滴灌顺序的测试）：照常念，只是不带归属。"""
    channel = FakeChannel()
    clock = FakeClock()
    reader = _reader(channel, clock)

    reader.feed("一句。", session_id="sess-1", entry="pet-shot")

    assert channel.heard == ["一句。"]


def test_vision_reply_carries_its_entry_to_the_subscription():
    """识屏回复只知道入口：入口名随通知下去，插件按它当前绑定的档念。"""
    from pet.chat.service import ChatService
    from pet.chat_reply_voice import notify_reply_finished

    seen: list[tuple[str, str, str]] = []

    def listener(text, *, session_id="", entry=""):
        seen.append((text, session_id, entry))

    ChatService.register_global_finished(listener)
    try:
        notify_reply_finished("屏幕上是代码。", entry="pet-screen")
    finally:
        ChatService.unregister_global_finished(listener)
    assert seen == [("屏幕上是代码。", "", "pet-screen")]


def test_single_argument_listeners_still_get_the_text_when_a_scope_is_present():
    """只收一个参数的旧订阅者不受影响：照旧拿到文本。"""
    from pet.chat.service import ChatService
    from pet.chat_reply_voice import notify_reply_finished

    plain: list[str] = []
    ChatService.register_global_finished(plain.append)
    try:
        notify_reply_finished("带归属也不影响旧订阅者。", entry="pet-shot")
    finally:
        ChatService.unregister_global_finished(plain.append)
    assert plain == ["带归属也不影响旧订阅者。"]
