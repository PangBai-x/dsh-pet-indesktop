# -*- coding: utf-8 -*-
"""live 桌宠半表达侧（``pet/live_relay.py``，D67）的行为守卫。

覆盖七块：三窗发现与 seq 游标增量（首轮只定位不回放）、只吃 assistant 行、
p0/p1/p2 → P0/P1/P2 与来源徽标映射、仲裁器 P0>P1>P2 同级 FIFO、失败退避留痕、
speak/呈现面（D69 合并窗 + 分源色配置）消费、provider 随连接配置重建，以及
AppShell 呈现接线（气泡徽标 + 朗读投喂双闸）。全部用注入的假 provider / 假
overlay，不出网（D69 计时器用例用 50ms 短窗实转 QTimer）。只有「停机时线程卡在
轮询请求里」那两条起真线程（R26 终审在主动唤醒取件器上实测复现的致命断言，
两个轮询器写法相同，一并修、一并守）。

设计稿 §14.3 item5 D67 小节：轮询即在线心跳、朗读优先级队列、聊天窗不动（红线 6）。
"""

from __future__ import annotations

import contextlib
import logging
import threading
import time
import types

import pytest

import pet.live_relay as live_relay_mod
from pet.app import AppShell
from pet.live_relay import (
    ACCENT_BY_WINDOW,
    PRIORITY_BY_WINDOW,
    SOURCE_LABEL_BY_WINDOW,
    LiveArbiter,
    LiveRelay,
    LiveReplyEvent,
    window_of,
)


class FakeProvider:
    """假 DshProvider：sessions 枚举 + 每窗降序历史行 + live status。"""

    def __init__(self, sessions=None, histories=None, status=None, fail_list=False) -> None:
        self.sessions = sessions or []
        self.histories = histories or {}
        self.status = status
        self.fail_list = fail_list
        self.fetch_calls: list[tuple] = []

    def list_sessions(self) -> list[dict]:
        if self.fail_list:
            raise RuntimeError("DSH 不可达")
        return self.sessions

    def fetch_history(self, session_id=None, before=None, limit=50) -> list[dict]:
        self.fetch_calls.append((session_id, before, limit))
        rows = list(self.histories.get(session_id, []))
        if before is not None:
            rows = [r for r in rows if r["seq"] < before]
        return rows[: max(1, int(limit))]

    def live_status(self):
        if self.status is None:
            raise RuntimeError("live status 不可用")
        return self.status


def _row(seq: int, role: str, text: str = "") -> dict:
    return {"role": role, "text": text, "time": 0, "seq": seq}


def _session(entry: str, sid: str) -> dict:
    return {"entry": entry, "slotId": "default", "sessionId": sid, "createdAt": 0, "cardId": "main"}


def _relay(provider: FakeProvider, **kwargs) -> LiveRelay:
    """构造不开线程的 relay（provider_factory 直接注入假 provider）。"""
    seen: list[LiveReplyEvent] = []
    relay = LiveRelay(
        on_reply=seen.append,
        provider_factory=lambda: provider,
        **kwargs,
    )
    relay._seen = seen  # 测试观测面
    return relay


# --------------------------------------------------------------- 纯函数
def test_window_of_parses_live_entries():
    assert window_of("live:21452505:p0") == "p0"
    assert window_of("live:21452505:p1") == "p1"
    assert window_of("live:21452505:p2") == "p2"
    assert window_of("pet-main") is None, "非 live 入口不属于任何窗"
    assert window_of("qq-private") is None
    assert window_of("live:21452505") is None, "没有窗段的 live 入口不认识"
    assert window_of("live:21452505:p9") is None, "未知窗段拒绝（宁缺勿滥）"
    assert window_of("") is None


def test_window_priority_and_label_tables():
    assert PRIORITY_BY_WINDOW == {"p0": 0, "p1": 1, "p2": 2}, "礼物 P0 > 主人 P1 > 弹幕 P2（§14.3 item5）"
    assert SOURCE_LABEL_BY_WINDOW["p0"] == "礼物·谢礼"
    assert SOURCE_LABEL_BY_WINDOW["p1"] == "主人弹幕"
    assert SOURCE_LABEL_BY_WINDOW["p2"] == "弹幕·回复"
    assert set(ACCENT_BY_WINDOW) == {"p0", "p1", "p2"}, "三套出厂配色必须齐（D69 起为可覆盖的出厂默认）"


# --------------------------------------------------------------- 仲裁器
def test_arbiter_pops_by_priority_then_fifo():
    arbiter = LiveArbiter()
    e_p2 = LiveReplyEvent("live:1:p2", "s2", "弹幕回复", 1, 2, "弹幕·回复")
    e_p0_first = LiveReplyEvent("live:1:p0", "s0", "谢礼一", 2, 0, "礼物·谢礼")
    e_p1 = LiveReplyEvent("live:1:p1", "s1", "主人回复", 3, 1, "主人弹幕")
    e_p0_second = LiveReplyEvent("live:1:p0", "s0", "谢礼二", 4, 0, "礼物·谢礼")
    for event in (e_p2, e_p0_first, e_p1, e_p0_second):
        arbiter.submit(event)
    assert [arbiter.pop_next() for _ in range(4)] == [e_p0_first, e_p0_second, e_p1, e_p2]
    assert arbiter.pop_next() is None


def test_arbiter_high_priority_jumps_queue():
    arbiter = LiveArbiter()
    arbiter.submit(LiveReplyEvent("live:1:p2", "s2", "先排的弹幕", 1, 2, "弹幕·回复"))
    arbiter.submit(LiveReplyEvent("live:1:p2", "s2", "第二排弹幕", 2, 2, "弹幕·回复"))
    arbiter.submit(LiveReplyEvent("live:1:p0", "s0", "插队的谢礼", 3, 0, "礼物·谢礼"))
    first = arbiter.pop_next()
    assert first.text == "插队的谢礼", "排队中高优先级插队"
    assert arbiter.pop_next().text == "先排的弹幕", "同级保持 FIFO"


# --------------------------------------------------------------- 轮询与游标
def test_zero_live_sessions_is_silent():
    provider = FakeProvider(sessions=[])
    relay = _relay(provider)
    relay.poll_cycle()
    relay.drain()
    assert relay._seen == []
    assert provider.fetch_calls == [], "没有 live 会话就不该拉历史"


def test_non_live_sessions_never_fetched():
    provider = FakeProvider(sessions=[_session("pet-main", "s-pet"), _session("qq-private", "s-qq")])
    relay = _relay(provider)
    relay.poll_cycle()
    assert provider.fetch_calls == []


def test_first_round_locates_tail_without_replay():
    provider = FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(7, "user", "主播好"), _row(5, "assistant", "旧回复")]},
    )
    relay = _relay(provider)
    relay.poll_cycle()
    relay.drain()
    assert relay._seen == [], "首轮只定位游标，不回放历史"
    relay.poll_cycle()
    relay.drain()
    assert relay._seen == [], "游标之后无新行 = 无事件（不重复消费同一页）"


def test_new_assistant_rows_are_emitted_incrementally():
    provider = FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(7, "user", "主播好"), _row(5, "assistant", "旧回复")]},
    )
    relay = _relay(provider)
    relay.poll_cycle()  # 定位游标 = 7
    provider.histories["s-p2"] = [_row(9, "assistant", "新回复一"), _row(7, "user", "主播好")]
    relay.poll_cycle()
    relay.drain()
    assert len(relay._seen) == 1
    event = relay._seen[0]
    assert event.text == "新回复一"
    assert event.seq == 9
    assert event.entry == "live:1:p2"
    assert event.session_id == "s-p2"
    relay.drain()
    assert len(relay._seen) == 1, "drain 清空仲裁队列，事件不重复呈现"


def test_user_rows_advance_cursor_but_never_emit():
    provider = FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(7, "user", "主播好")]},
    )
    relay = _relay(provider)
    relay.poll_cycle()
    # 弹幕 user 行进来了（seq 8），回复还没生成
    provider.histories["s-p2"] = [_row(8, "user", "第二条弹幕"), _row(7, "user", "主播好")]
    relay.poll_cycle()
    relay.drain()
    assert relay._seen == []
    # 回复生成完（seq 9）→ 只出这一条，弹幕行不朗读不出气泡
    provider.histories["s-p2"] = [_row(9, "assistant", "回复"), _row(8, "user", "第二条弹幕")]
    relay.poll_cycle()
    relay.drain()
    assert [e.text for e in relay._seen] == ["回复"]


def test_window_mapping_priority_and_labels():
    provider = FakeProvider(
        sessions=[_session("live:1:p0", "s-p0"), _session("live:1:p1", "s-p1"), _session("live:1:p2", "s-p2")],
        histories={
            "s-p0": [_row(1, "assistant", "旧")],
            "s-p1": [_row(1, "assistant", "旧")],
            "s-p2": [_row(1, "assistant", "旧")],
        },
    )
    relay = _relay(provider)
    relay.poll_cycle()  # 定位游标 = 1（旧行不回放）
    provider.histories = {
        "s-p0": [_row(2, "assistant", "谢礼回复"), _row(1, "assistant", "旧")],
        "s-p1": [_row(2, "assistant", "主人回复"), _row(1, "assistant", "旧")],
        "s-p2": [_row(2, "assistant", "弹幕回复"), _row(1, "assistant", "旧")],
    }
    relay.poll_cycle()
    relay.drain()
    by_label = {e.source_label: e for e in relay._seen}
    assert by_label["礼物·谢礼"].priority == 0 and by_label["礼物·谢礼"].entry == "live:1:p0"
    assert by_label["主人弹幕"].priority == 1 and by_label["主人弹幕"].entry == "live:1:p1"
    assert by_label["弹幕·回复"].priority == 2 and by_label["弹幕·回复"].entry == "live:1:p2"


def test_gap_fill_walks_back_when_backlog_exceeds_page():
    provider = FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(7, "user", "主播好")]},
    )
    relay = _relay(provider, page_limit=2)
    relay.poll_cycle()  # 游标 = 7
    # 一口气攒了 5 条新回复（relay 停了一阵），最新一页只有 2 条
    provider.histories["s-p2"] = [
        _row(12, "assistant", "回复五"),
        _row(11, "assistant", "回复四"),
        _row(10, "assistant", "回复三"),
        _row(9, "assistant", "回复二"),
        _row(8, "assistant", "回复一"),
        _row(7, "user", "主播好"),
    ]
    relay.poll_cycle()
    relay.drain()
    assert [e.text for e in relay._seen] == ["回复一", "回复二", "回复三", "回复四", "回复五"], (
        "积压超过一页也要按 seq 升序补齐（不静默丢中间段）"
    )


def test_poll_failure_backs_off_and_leaves_trace(caplog):
    provider = FakeProvider(sessions=[], fail_list=True)
    relay = _relay(provider)
    with caplog.at_level(logging.ERROR, logger="pet.live_relay"):
        assert relay.poll_cycle() is False
        assert relay.backoff_multiplier == 2.0, "失败一次 = 下一轮退避"
        assert relay.poll_cycle() is False
        assert relay.backoff_multiplier == 4.0, "连续失败指数退避"
    assert any("live 轮询失败" in r.message for r in caplog.records), "红线 7：失败显式留痕"
    provider.fail_list = False
    assert relay.poll_cycle() is True
    assert relay.backoff_multiplier == 1.0, "恢复成功 = 退避复位"


def test_speak_flag_consumed_from_live_status():
    provider = FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(1, "user", "hi")]},
        status={"speak": False},
    )
    relay = _relay(provider)
    relay.poll_cycle()
    provider.histories["s-p2"] = [_row(2, "assistant", "回复")]
    relay.poll_cycle()
    relay.drain()
    assert relay._seen[0].speak is False, "插件 speak=False = 事件不带朗读（气泡照出）"

    provider.status = {"speak": True}
    provider.histories["s-p2"] = [_row(3, "assistant", "回复二"), _row(2, "assistant", "回复")]
    relay.poll_cycle()
    relay.drain()
    assert relay._seen[-1].speak is True


def test_speak_flag_keeps_last_value_when_status_unavailable():
    provider = FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(1, "user", "hi")]},
        status={"speak": False},
    )
    relay = _relay(provider)
    relay.poll_cycle()
    provider.status = None  # live 组件关/读失败
    provider.histories["s-p2"] = [_row(2, "assistant", "回复")]
    relay.poll_cycle()
    relay.drain()
    assert relay._seen[0].speak is False, "speak 读失败保持上次值（偏好面 fail-soft，不是数据）"


def test_settings_none_waits_silently():
    relay = LiveRelay(on_reply=lambda e: None, settings_source=lambda: None)
    assert relay.poll_cycle() is True, "DSH 未启用 = 静默等待，不是错误"
    assert relay.drain() == 0


def test_provider_rebuilt_when_settings_change():
    holder = {"settings": types.SimpleNamespace(enabled=True, base_url="http://a:3080", token="t1")}
    relay = LiveRelay(on_reply=lambda e: None, settings_source=lambda: holder["settings"])
    first = relay._current_provider()
    assert first is not None and first.settings.base_url == "http://a:3080"
    assert relay._current_provider() is first, "配置没变不重建"
    holder["settings"] = types.SimpleNamespace(enabled=True, base_url="http://b:3080", token="t1")
    second = relay._current_provider()
    assert second is not first, "连接目标变了必须重建 provider（保存连接后生效）"
    holder["settings"] = types.SimpleNamespace(enabled=False, base_url="http://b:3080", token="t1")
    assert relay._current_provider() is None, "DSH 关 = 静默等待"


def test_drain_survives_presenter_exception():
    calls: list[str] = []

    def presenter(event: LiveReplyEvent) -> None:
        calls.append(event.text)
        if len(calls) == 1:
            raise RuntimeError("气泡炸了")

    arbiter = LiveArbiter()
    arbiter.submit(LiveReplyEvent("live:1:p0", "s0", "第一条", 1, 0, "礼物·谢礼"))
    arbiter.submit(LiveReplyEvent("live:1:p0", "s0", "第二条", 2, 0, "礼物·谢礼"))
    relay = _relay(FakeProvider())
    relay._arbiter = arbiter
    relay._on_reply = presenter
    relay.drain()
    assert calls == ["第一条", "第二条"], "单条呈现失败不丢队列（红线 7）"


# --------------------------------------------------------------- AppShell 接线
class _StubOverlay:
    def __init__(self) -> None:
        self.calls: list[dict] = []

    def show_bubble(self, text, duration_ms=3200, subtitle=None, **kwargs):
        self.calls.append({"text": text, "duration_ms": duration_ms, "subtitle": subtitle, **kwargs})


class _StubReader:
    def __init__(self) -> None:
        self.feeds: list[dict] = []

    def feed(self, text, *, source="", priority=None, session_id="", entry=""):
        self.feeds.append({"text": text, "source": source, "priority": priority,
                           "session_id": session_id, "entry": entry})


def _stub_shell(overlay=None, reader=None, dsh_enabled=True, active=True):
    shell = object.__new__(AppShell)
    shell._overlay = overlay if overlay is not None else _StubOverlay()
    shell.chat_reply_reader = reader
    shell._live_active = active
    shell._dsh_enabled = dsh_enabled
    shell.config = types.SimpleNamespace(
        chat_settings=lambda: types.SimpleNamespace(
            dsh=types.SimpleNamespace(enabled=shell._dsh_enabled, base_url="http://x:3080", token="")
        )
    )
    shell._hotkey_overlay = lambda: shell._overlay
    return shell


def _patch_activation(monkeypatch, *, active: bool = True) -> None:
    """冻结功能门快照替身：``live`` 激活与否由测试定，其余模块恒关。"""
    from pet import feature_activation as activation

    def fake(feature_id: str) -> bool:
        return active and feature_id == "live"

    monkeypatch.setattr(activation, "is_active", fake)
    monkeypatch.setattr("pet.app.feature_activation_mod.is_active", fake)


def test_shell_live_gate_is_double(monkeypatch):
    _patch_activation(monkeypatch, active=True)
    assert AppShell._live_relay_wanted(_stub_shell(dsh_enabled=True)) is True
    assert AppShell._live_relay_wanted(_stub_shell(dsh_enabled=False)) is False, "DSH 关 = 不启动"
    _patch_activation(monkeypatch, active=False)
    assert AppShell._live_relay_wanted(_stub_shell(dsh_enabled=True)) is False, "模块未激活 = 不启动"


def test_shell_present_live_reply_bubble_and_reader():
    shell = _stub_shell()
    reader = _StubReader()
    shell.chat_reply_reader = reader
    event = LiveReplyEvent("live:1:p0", "s0", "谢谢老板的礼物", 1, 0, "礼物·谢礼", speak=True)
    AppShell._present_live_reply(shell, event)
    overlay = shell._overlay
    assert len(overlay.calls) == 1
    call = overlay.calls[0]
    assert call["text"] == "谢谢老板的礼物"
    assert call["subtitle"] == "礼物·谢礼", "来源徽标走 subtitle"
    assert call.get("accent") == ACCENT_BY_WINDOW["p0"], "分源配色三件套按窗上色"
    assert reader.feeds == [
        {"text": "谢谢老板的礼物", "source": "live:1:p0", "priority": 0,
         "session_id": "s0", "entry": ""}
    ], ("朗读投喂带 source/priority（ChatReplyReader 优先级队列消费），"
        "并带上这条回复的会话——念的时候按它所属的档（fork R24 追加）")


def test_shell_present_live_reply_no_reader_when_speak_off():
    shell = _stub_shell()
    reader = _StubReader()
    shell.chat_reply_reader = reader
    event = LiveReplyEvent("live:1:p2", "s2", "不念", 1, 2, "弹幕·回复", speak=False)
    AppShell._present_live_reply(shell, event)
    assert len(shell._overlay.calls) == 1, "气泡照出（speak 只管朗读）"
    assert reader.feeds == [], "speak=False 不投喂朗读"


def test_shell_present_live_reply_reader_none_is_safe():
    shell = _stub_shell(reader=None)
    event = LiveReplyEvent("live:1:p1", "s1", "主人", 1, 1, "主人弹幕")
    AppShell._present_live_reply(shell, event)
    assert len(shell._overlay.calls) == 1, "朗读器不存在（念出回复关）= 只出气泡"


def test_shell_present_live_reply_uses_relay_accents():
    """relay 存在时 accent 取插件 presentation 覆盖色；relay 缺席回退出厂。"""
    shell = _stub_shell()
    shell.live_relay = types.SimpleNamespace(accents=lambda: {
        "p0": "#123456", "p1": ACCENT_BY_WINDOW["p1"], "p2": ACCENT_BY_WINDOW["p2"],
    })
    event = LiveReplyEvent("live:1:p0", "s0", "自定义色", 1, 0, "礼物·谢礼")
    AppShell._present_live_reply(shell, event)
    assert shell._overlay.calls[0].get("accent") == "#123456", "分源样式配置面（D69）：插件色覆盖出厂"

    shell2 = _stub_shell()
    event2 = LiveReplyEvent("live:1:p0", "s0", "出厂色", 1, 0, "礼物·谢礼")
    AppShell._present_live_reply(shell2, event2)
    assert shell2._overlay.calls[0].get("accent") == ACCENT_BY_WINDOW["p0"], "relay 缺席 = 出厂配色（fail-soft）"


# --------------------------------------------------------------- 合并窗（D69）
def _p2_provider(presentation: dict) -> FakeProvider:
    """p2 窗 + 游标定位在 1 的假 provider（presentation 即插件回传的呈现面）。"""
    return FakeProvider(
        sessions=[_session("live:1:p2", "s-p2")],
        histories={"s-p2": [_row(1, "user", "hi")]},
        status={"speak": True, "presentation": presentation},
    )


def test_merge_timer_parented_and_single_shot():
    """D68 家族纪律：QTimer 必须带父（relay），且 singleShot（一次窗一次冲刷）。"""
    relay = _relay(FakeProvider())
    assert relay._merge_timer.parent() is relay, "无父子 QTimer = D68 同族风险形状"
    assert relay._merge_timer.isSingleShot()
    assert relay.accents() == dict(ACCENT_BY_WINDOW), "accents() 返回出厂配色（fail-soft 初值）"


def test_relay_adopted_to_app_when_present():
    """D68 家族纪律：relay 挂跨线程 queued 事件（worker.arrived），有 app 必须过继。"""
    from PySide6.QtWidgets import QApplication

    app = QApplication.instance() or QApplication([])
    relay = _relay(FakeProvider())
    assert relay.parent() is app, "无父 relay + 在途 queued 事件 = 引用清零即删 C++（悬垂）"


def test_p2_events_merge_within_window():
    provider = _p2_provider({"bubbleMerge": True, "bubbleMergeWindowMs": 2000})
    relay = _relay(provider)
    relay.poll_cycle()  # 定位游标 = 1
    provider.histories["s-p2"] = [
        _row(3, "assistant", "回复二"),
        _row(2, "assistant", "回复一"),
        _row(1, "user", "hi"),
    ]
    relay.poll_cycle()
    assert relay.drain() == 2, "两条 p2 消费进合并缓冲"
    assert relay._seen == [], "窗未到点不呈现"
    relay._flush_merge()
    assert len(relay._seen) == 1, "窗到点冲刷折叠成一个事件"
    merged = relay._seen[0]
    assert merged.text == "回复一\n回复二", "text 按序 \\n 拼接"
    assert merged.seq == 3 and merged.entry == "live:1:p2"
    assert merged.source_label == "弹幕·回复" and merged.priority == 2
    assert merged.speak is True, "speak 取最后一条（整批一次朗读 feed）"


def test_merge_cap_flushes_at_three():
    provider = _p2_provider({"bubbleMerge": True, "bubbleMergeWindowMs": 2000})
    relay = _relay(provider)
    relay.poll_cycle()
    provider.histories["s-p2"] = [
        _row(4, "assistant", "回复三"),
        _row(3, "assistant", "回复二"),
        _row(2, "assistant", "回复一"),
        _row(1, "user", "hi"),
    ]
    relay.poll_cycle()
    relay.drain()
    assert len(relay._seen) == 1, "满 3 条立即冲刷，不等窗到点"
    assert relay._seen[0].text == "回复一\n回复二\n回复三"


def test_merge_timer_flushes_after_window():
    """真 QTimer 接线验证（50ms 短窗，轮询事件循环到冲刷，不实等 2s 出厂窗）。"""
    from PySide6.QtWidgets import QApplication

    app = QApplication.instance() or QApplication([])
    provider = _p2_provider({"bubbleMerge": True, "bubbleMergeWindowMs": 50})
    relay = _relay(provider)
    relay.poll_cycle()
    provider.histories["s-p2"] = [_row(2, "assistant", "回复一"), _row(1, "user", "hi")]
    relay.poll_cycle()
    assert relay.drain() == 1
    assert relay._seen == []
    deadline = time.monotonic() + 2.0
    while time.monotonic() < deadline and relay._seen == []:
        app.processEvents()
        time.sleep(0.01)
    assert len(relay._seen) == 1 and relay._seen[0].text == "回复一", "QTimer 到点自动冲刷（接线不悬空）"
    assert not relay._merge_timer.isActive(), "冲刷后计时器停走"


def test_high_priority_not_buffered_by_merge():
    provider = FakeProvider(
        sessions=[_session("live:1:p0", "s-p0"), _session("live:1:p2", "s-p2")],
        histories={"s-p0": [_row(1, "assistant", "旧")], "s-p2": [_row(1, "assistant", "旧")]},
        status={"presentation": {"bubbleMerge": True, "bubbleMergeWindowMs": 5000}},
    )
    relay = _relay(provider)
    relay.poll_cycle()  # 定位游标 = 1
    provider.histories = {
        "s-p0": [_row(2, "assistant", "谢礼"), _row(1, "assistant", "旧")],
        "s-p2": [_row(2, "assistant", "弹幕回复"), _row(1, "assistant", "旧")],
    }
    relay.poll_cycle()
    relay.drain()
    assert [e.text for e in relay._seen] == ["谢礼"], "p0 即时呈现，不被 p2 合并缓冲挡（插队零特殊处理）"
    relay._flush_merge()
    assert [e.text for e in relay._seen] == ["谢礼", "弹幕回复"], "缓冲的 p2 窗到点补呈现"


def test_merge_off_keeps_d67_one_by_one():
    provider = _p2_provider({"bubbleMerge": False, "bubbleMergeWindowMs": 2000})
    relay = _relay(provider)
    relay.poll_cycle()
    provider.histories["s-p2"] = [
        _row(3, "assistant", "回复二"),
        _row(2, "assistant", "回复一"),
        _row(1, "user", "hi"),
    ]
    relay.poll_cycle()
    relay.drain()
    assert [e.text for e in relay._seen] == ["回复一", "回复二"], "merge 关 = D67 逐条回归锁"


def test_merge_window_zero_disables_merge():
    provider = _p2_provider({"bubbleMerge": True, "bubbleMergeWindowMs": 0})
    relay = _relay(provider)
    relay.poll_cycle()
    provider.histories["s-p2"] = [_row(2, "assistant", "回复一"), _row(1, "user", "hi")]
    relay.poll_cycle()
    relay.drain()
    assert [e.text for e in relay._seen] == ["回复一"], "窗 0 = 不合并（逐条）"


def test_accents_config_overrides_factory_invalid_falls_back():
    provider = FakeProvider(
        sessions=[],
        status={"presentation": {"accents": {"p0": "#ff0000", "p1": "nope", "p2": "#0f0"}}},
    )
    relay = _relay(provider)
    relay.poll_cycle()
    accents = relay.accents()
    assert accents["p0"] == "#ff0000", "合法色值覆盖出厂"
    assert accents["p1"] == ACCENT_BY_WINDOW["p1"], "非法色值逐键回退出厂（#rgb/#rrggbb 之外不收）"
    assert accents["p2"] == "#0f0", "#rgb 短形也合法"


def test_presentation_fail_soft_keeps_last():
    provider = _p2_provider({
        "bubbleMerge": True,
        "bubbleMergeWindowMs": 1234,
        "accents": {"p0": "#abcdef"},
    })
    relay = _relay(provider)
    relay.poll_cycle()
    assert relay._bubble_merge is True
    assert relay._merge_window_ms == 1234.0
    assert relay.accents()["p0"] == "#abcdef"
    provider.status = None  # live 组件关/读失败
    relay.poll_cycle()
    assert relay._bubble_merge is True and relay._merge_window_ms == 1234.0, "presentation 读失败保持上次（fail-soft）"
    assert relay.accents()["p0"] == "#abcdef", "自定义色不因读失败回弹出厂"


def test_stop_flushes_pending_merge_buffer():
    provider = _p2_provider({"bubbleMerge": True, "bubbleMergeWindowMs": 2000})
    relay = _relay(provider)
    relay.poll_cycle()
    provider.histories["s-p2"] = [_row(2, "assistant", "回复一"), _row(1, "user", "hi")]
    relay.poll_cycle()
    relay.drain()
    assert relay._seen == []
    relay.stop()
    assert [e.text for e in relay._seen] == ["回复一"], "停机冲掉合并缓冲（不静默丢，红线 7）"


# --------------------------------------------------------- 停机时线程卡在轮询请求里
class _BlackHoled:
    """连接被黑洞：每轮的第一个请求一直不返回，直到放行。"""

    def __init__(self) -> None:
        self.entered = threading.Event()
        self.release = threading.Event()

    def list_sessions(self) -> list[dict]:
        self.entered.set()
        self.release.wait(20.0)
        raise RuntimeError("DSH 不可达")


def _stuck_relay(monkeypatch, stuck: _BlackHoled) -> LiveRelay:
    """起一个真线程并让它卡进轮询请求；停机等待缩到 50ms（不为等超时白耗 3 秒）。"""
    monkeypatch.setattr(live_relay_mod, "STOP_WAIT_MS", 50)
    relay = LiveRelay(on_reply=lambda event: None, provider_factory=lambda: stuck)
    relay.start()
    assert stuck.entered.wait(10.0), "线程没进到轮询请求里"
    return relay


def _release(stuck: _BlackHoled, worker) -> None:
    """用例收尾：放行请求、等线程退出、把它从残留名单里摘掉（用例中途红了也不留活线程）。"""
    stuck.release.set()
    with contextlib.suppress(RuntimeError):
        worker.wait(10_000)
    with contextlib.suppress(ValueError):
        live_relay_mod._STUCK_WORKERS.remove(worker)


def test_stop_keeps_a_thread_stuck_in_a_request_alive(monkeypatch, caplog):
    """停机时线程还卡在轮询请求里：不 deleteLater、不丢引用——挂到名单上等它自己退出，下次收走。"""
    stuck = _BlackHoled()
    relay = _stuck_relay(monkeypatch, stuck)
    worker = relay._worker
    try:
        with caplog.at_level("WARNING", logger="pet.live_relay"):
            relay.stop()
        assert relay._worker is None
        assert worker in live_relay_mod._STUCK_WORKERS, "卡住的线程挂在名单上，引用没丢"
        assert worker.isRunning()
        assert any("没停下" in record.getMessage() for record in caplog.records), "留痕（红线 7）"
        stuck.release.set()
        assert worker.wait(10_000), "请求返回后线程自己退出"
        live_relay_mod._reap_stuck_workers()
        assert worker not in live_relay_mod._STUCK_WORKERS, "自己退出的残留线程已收走"
    finally:
        _release(stuck, worker)


def test_gate_close_inside_a_running_loop_survives_a_stuck_thread(monkeypatch):
    """最贴近真机的一条：在**正在运行的事件循环里**停机（= 关 DSH 开关的槽函数），线程卡在轮询
    请求里，之后循环继续转。修复前 stop() 里的 deleteLater 会在下一拍析构在跑的线程——Qt 致命
    断言，整个测试进程中止（所以这条若回归，看到的不是 failed 而是 pytest 直接崩）。"""
    from PySide6.QtCore import QEventLoop, QTimer
    from PySide6.QtWidgets import QApplication

    # 跑嵌套事件循环前必须有 QApplication：没有它主线程就没有事件派发器，exec() 会空转、
    # 定时器永不触发（本文件其余用例不需要应用对象，所以不放在模块级）。
    QApplication.instance() or QApplication([])
    stuck = _BlackHoled()
    relay = _stuck_relay(monkeypatch, stuck)
    worker = relay._worker
    loop = QEventLoop()
    beats: list[int] = []

    def gate_closed():
        relay.stop()  # 等不到线程后返回

        def next_beat():
            beats.append(1)
            if len(beats) >= 5:
                loop.quit()
            else:
                QTimer.singleShot(20, next_beat)

        QTimer.singleShot(20, next_beat)

    QTimer.singleShot(0, gate_closed)
    QTimer.singleShot(10_000, loop.quit)  # 兜底：不让用例挂死
    try:
        loop.exec()
        assert len(beats) >= 5, "停机之后事件循环还得转得下去"
        assert worker in live_relay_mod._STUCK_WORKERS
    finally:
        _release(stuck, worker)
