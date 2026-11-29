# -*- coding: utf-8 -*-
"""live 桌宠半表达侧（``pet/live_relay.py``，D67）的行为守卫。

覆盖五块：三窗发现与 seq 游标增量（首轮只定位不回放）、只吃 assistant 行、
p0/p1/p2 → P0/P1/P2 与来源徽标映射、仲裁器 P0>P1>P2 同级 FIFO、失败退避留痕、
speak 消费、provider 随连接配置重建，以及 AppShell 呈现接线（气泡徽标 + 朗读投喂
双闸）。全部用注入的假 provider / 假 overlay，不建真线程、不出网。

设计稿 §14.3 item5 D67 小节：轮询即在线心跳、朗读优先级队列、聊天窗不动（红线 6）。
"""

from __future__ import annotations

import logging
import types

import pytest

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
    assert set(ACCENT_BY_WINDOW) == {"p0", "p1", "p2"}, "三套出厂配色必须齐（分源样式写死桌宠）"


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

    def feed(self, text, *, source="", priority=None):
        self.feeds.append({"text": text, "source": source, "priority": priority})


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
        {"text": "谢谢老板的礼物", "source": "live:1:p0", "priority": 0}
    ], "朗读投喂带 source/priority（ChatReplyReader 优先级队列消费）"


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
