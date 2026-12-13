# -*- coding: utf-8 -*-
"""主动唤醒桌宠半（``pet/proactive_inbox.py``，R26）的行为守卫。

覆盖：取件轮询（取到就入队、``drain`` 交 GUI 线程呈现）、``enabled`` → 快/慢轮询
间隔、脏数据过滤、失败退避留痕、DSH 未启用静默等待、provider 随连接配置重建、
停机不静默丢已取件、真线程起停（事件同步）、停机时线程卡在取件请求里不被析构
（含「在运行中的事件循环里停机」这条最贴近真机的）、AppShell 接线（双闸 + 气泡
徽标 + 朗读投喂 + 与 live 轮询器逐一对应的同步点 / 释放点）。除线程起停与停机那
几条外全部同步驱动，不出网。

设计稿决策表 R26：调度与生成在 DSH，桌宠只取件呈现；聊天窗不动（红线 6）。
"""

from __future__ import annotations

import contextlib
import inspect
import threading
import types

import pytest

import pet.proactive_inbox as inbox_mod
from pet.app import AppShell
from pet.proactive_inbox import (
    BACKOFF_MAX_MULTIPLIER,
    BUBBLE_MS,
    POLL_SECONDS_FAST,
    POLL_SECONDS_SLOW,
    SOURCE_LABEL,
    ProactiveInbox,
    ProactiveItem,
)


class FakeProvider:
    """假 DshProvider：按序吐 claim 结果；``fail`` = 抛错（模拟 DSH 不可达）。"""

    def __init__(self, results=None, fail=False) -> None:
        self.results = list(results or [])
        self.fail = fail
        self.calls = 0
        self.on_call: threading.Event | None = None

    def claim_proactive(self) -> dict:
        self.calls += 1
        if self.on_call is not None:
            self.on_call.set()
        if self.fail:
            raise RuntimeError("DSH 不可达")
        return self.results.pop(0) if self.results else {"enabled": False, "items": []}


def _inbox(provider, **kwargs) -> ProactiveInbox:
    """构造不开线程的 inbox（provider_factory 直接注入假 provider）。"""
    seen: list[ProactiveItem] = []
    inbox = ProactiveInbox(on_items=seen.append, provider_factory=lambda: provider, **kwargs)
    inbox._seen = seen  # 测试观测面
    return inbox


# --------------------------------------------------------------- 取件与呈现
def test_claimed_items_are_presented_in_order():
    provider = FakeProvider(results=[{
        "enabled": True,
        "items": [
            {"id": "a", "entry": "pet-ai", "slotId": "default", "text": "早呀"},
            {"id": "b", "entry": "pet-files", "slotId": "default", "text": "文件看完啦"},
        ],
    }])
    inbox = _inbox(provider)
    assert inbox.poll_cycle() is True
    assert inbox.pending() == 2
    assert inbox.drain() == 2
    assert inbox._seen == [
        ProactiveItem(entry="pet-ai", slot_id="default", text="早呀"),
        ProactiveItem(entry="pet-files", slot_id="default", text="文件看完啦"),
    ]
    assert inbox.pending() == 0
    assert inbox.drain() == 0, "取走即清，不重复呈现"


def test_nothing_to_claim_is_silent():
    inbox = _inbox(FakeProvider())
    assert inbox.poll_cycle() is True
    assert inbox.pending() == 0
    assert inbox.drain() == 0


def test_enabled_flag_switches_poll_interval():
    provider = FakeProvider(results=[{"enabled": True, "items": []}, {"enabled": False, "items": []}])
    inbox = _inbox(provider)
    assert inbox.next_delay() == pytest.approx(POLL_SECONDS_SLOW), "还没问到插件 = 先按慢轮询"
    inbox.poll_cycle()
    assert inbox.next_delay() == pytest.approx(POLL_SECONDS_FAST), "有桌宠对话开着主动唤醒 = 5s"
    inbox.poll_cycle()
    assert inbox.next_delay() == pytest.approx(POLL_SECONDS_SLOW), "没开 = 60s"
    assert POLL_SECONDS_FAST < POLL_SECONDS_SLOW


def test_malformed_items_are_dropped():
    payload = {
        "enabled": True,
        "items": [
            "not-a-dict",
            {"id": "a", "entry": "pet-ai", "slotId": "default", "text": "   "},
            {"id": "b", "entry": 7, "slotId": "default", "text": "入口不是字符串"},
            {"id": "c", "text": "缺 slotId"},
            {"id": "d", "entry": "pet-ai", "slotId": "default", "text": "  这条是好的  "},
        ],
    }
    inbox = _inbox(FakeProvider(results=[payload]))
    inbox.poll_cycle()
    inbox.drain()
    assert inbox._seen == [ProactiveItem(entry="pet-ai", slot_id="default", text="这条是好的")]


def test_drain_survives_presenter_exception():
    calls: list[str] = []

    def presenter(item: ProactiveItem) -> None:
        calls.append(item.text)
        if len(calls) == 1:
            raise RuntimeError("气泡炸了")

    inbox = ProactiveInbox(on_items=presenter, provider_factory=lambda: FakeProvider(results=[{
        "enabled": False,
        "items": [
            {"id": "a", "entry": "pet-ai", "slotId": "default", "text": "第一条"},
            {"id": "b", "entry": "pet-ai", "slotId": "default", "text": "第二条"},
        ],
    }]))
    inbox.poll_cycle()
    assert inbox.drain() == 2
    assert calls == ["第一条", "第二条"], "单条呈现失败不丢队列（红线 7）"


# --------------------------------------------------------------- 失败与等待
def test_poll_failure_backs_off_and_leaves_trace(caplog):
    inbox = _inbox(FakeProvider(fail=True))
    with caplog.at_level("ERROR", logger="pet.proactive_inbox"):
        assert inbox.poll_cycle() is False
    assert inbox.backoff_multiplier == 2.0
    assert "DSH 不可达" in inbox.last_error
    assert inbox.next_delay() == pytest.approx(POLL_SECONDS_SLOW * 2.0), "失败后间隔翻倍"
    assert any("主动唤醒取件失败" in record.getMessage() for record in caplog.records)
    for _ in range(10):
        inbox.poll_cycle()
    assert inbox.backoff_multiplier == BACKOFF_MAX_MULTIPLIER, "退避封顶"
    inbox._provider_factory = lambda: FakeProvider()
    assert inbox.poll_cycle() is True
    assert inbox.backoff_multiplier == 1.0, "恢复后间隔回正常"


def test_settings_none_waits_silently():
    inbox = ProactiveInbox(on_items=lambda item: None, settings_source=lambda: None)
    assert inbox._current_provider() is None, "DSH 关 = 没有可问的人"
    assert inbox.poll_cycle() is True, "门没开不是故障"
    assert inbox.pending() == 0


def test_provider_rebuilt_when_settings_change(monkeypatch):
    built: list[types.SimpleNamespace] = []

    class StubProvider:
        def __init__(self, settings) -> None:
            built.append(settings)

        def claim_proactive(self) -> dict:
            return {"enabled": False, "items": []}

    monkeypatch.setattr("pet.proactive_inbox.DshProvider", StubProvider)
    holder = {"settings": types.SimpleNamespace(enabled=True, base_url="http://a:3080", token="t0")}
    inbox = ProactiveInbox(on_items=lambda item: None, settings_source=lambda: holder["settings"])
    first = inbox._current_provider()
    assert first is not None and built[-1].base_url == "http://a:3080"
    assert inbox._current_provider() is first, "配置没变不重建"
    holder["settings"] = types.SimpleNamespace(enabled=True, base_url="http://b:3080", token="t1")
    assert inbox._current_provider() is not first, "连接目标变了必须重建（保存连接后生效）"
    holder["settings"] = types.SimpleNamespace(enabled=False, base_url="http://b:3080", token="t1")
    assert inbox._current_provider() is None, "DSH 关 = 静默等待"


def test_stop_reports_unpresented_items_instead_of_dropping_silently(caplog):
    inbox = _inbox(FakeProvider(results=[{
        "enabled": False,
        "items": [{"id": "a", "entry": "pet-ai", "slotId": "default", "text": "还没来得及说"}],
    }]))
    inbox.poll_cycle()
    assert inbox.pending() == 1
    with caplog.at_level("WARNING", logger="pet.proactive_inbox"):
        inbox.stop()
    assert inbox.pending() == 0
    assert any("1 条" in record.getMessage() and "没来得及呈现" in record.getMessage() for record in caplog.records)


def test_real_thread_polls_and_stops_cleanly():
    """真线程起停：worker 在跑、stop() 秒级返回、重复 start 不起第二条线程。"""
    called = threading.Event()
    provider = FakeProvider()
    provider.on_call = called
    inbox = ProactiveInbox(on_items=lambda item: None, provider_factory=lambda: provider)
    try:
        inbox.start()
        first_worker = inbox._worker
        inbox.start()
        assert inbox._worker is first_worker, "start 幂等"
        assert first_worker is not None and first_worker.isRunning()
        assert called.wait(10.0), "10s 内应至少取件一次（事件同步，不猜时序）"
    finally:
        inbox.stop()
    assert inbox._worker is None
    worker = first_worker
    assert worker is not None and not worker.isRunning(), "轮询线程已退出"
    inbox.stop()  # 再停一次不出事


# --------------------------------------------------------- 停机时线程卡在取件请求里
class _BlackHoled:
    """连接被黑洞：取件请求一直不返回，直到放行。"""

    def __init__(self, result: dict | None = None) -> None:
        self.entered = threading.Event()
        self.release = threading.Event()
        self.result: dict = result or {"enabled": False, "items": []}

    def claim_proactive(self) -> dict:
        self.entered.set()
        self.release.wait(20.0)
        return self.result


def _stuck_inbox(monkeypatch, stuck: _BlackHoled) -> ProactiveInbox:
    """起一个真线程并让它卡进取件调用；停机等待缩到 50ms（不为等超时白耗 3 秒）。"""
    monkeypatch.setattr(inbox_mod, "STOP_WAIT_MS", 50)
    inbox = ProactiveInbox(on_items=lambda item: None, provider_factory=lambda: stuck)
    inbox.start()
    assert stuck.entered.wait(10.0), "线程没进到取件调用里"
    return inbox


def _release(stuck: _BlackHoled, worker) -> None:
    """用例收尾：放行请求、等线程退出、把它从残留名单里摘掉（用例中途红了也不留活线程）。"""
    stuck.release.set()
    with contextlib.suppress(RuntimeError):
        worker.wait(10_000)
    with contextlib.suppress(ValueError):
        inbox_mod._STUCK_WORKERS.remove(worker)


def test_stop_keeps_a_thread_stuck_in_a_request_alive(monkeypatch, caplog):
    """停机时线程还卡在取件请求里：不 deleteLater、不丢引用——挂到名单上等它自己退出，下次收走。"""
    stuck = _BlackHoled()
    inbox = _stuck_inbox(monkeypatch, stuck)
    worker = inbox._worker
    try:
        with caplog.at_level("WARNING", logger="pet.proactive_inbox"):
            inbox.stop()
        assert inbox._worker is None
        assert worker in inbox_mod._STUCK_WORKERS, "卡住的线程挂在名单上，引用没丢"
        assert worker.isRunning()
        assert any("没停下" in record.getMessage() for record in caplog.records), "留痕（红线 7）"
        stuck.release.set()
        assert worker.wait(10_000), "请求返回后线程自己退出"
        inbox_mod._reap_stuck_workers()
        assert worker not in inbox_mod._STUCK_WORKERS, "自己退出的残留线程已收走"
    finally:
        _release(stuck, worker)


def test_gate_close_inside_a_running_loop_survives_a_stuck_thread(monkeypatch):
    """最贴近真机的一条：在**正在运行的事件循环里**停机（= 关 DSH 开关的槽函数），线程卡在
    取件请求里，之后循环继续转。修复前 stop() 里的 deleteLater 会在下一拍析构在跑的线程——
    Qt 致命断言，整个测试进程中止（所以这条若回归，看到的不是 failed 而是 pytest 直接崩）。
    跑嵌套事件循环前必须有 QApplication：没有它主线程就没有事件派发器，``exec()`` 会变成
    空转、定时器永不触发（本文件其余用例不需要应用对象，所以不放在模块级）。"""
    from PySide6.QtCore import QEventLoop, QTimer
    from PySide6.QtWidgets import QApplication

    QApplication.instance() or QApplication([])
    stuck = _BlackHoled()
    inbox = _stuck_inbox(monkeypatch, stuck)
    worker = inbox._worker
    loop = QEventLoop()
    beats: list[int] = []

    def gate_closed():
        inbox.stop()  # 等不到线程后返回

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
        assert worker in inbox_mod._STUCK_WORKERS
    finally:
        _release(stuck, worker)


def test_items_fetched_after_stop_are_reported_not_dropped_silently(monkeypatch, caplog):
    """停机之后才回来的那次取件带回了消息：没机会呈现了，必须留痕并清掉（红线 7）。"""
    stuck = _BlackHoled(result={"enabled": False, "items": [
        {"id": "a", "entry": "pet-ai", "slotId": "default", "text": "停机后才回来"}]})
    inbox = _stuck_inbox(monkeypatch, stuck)
    worker = inbox._worker
    try:
        with caplog.at_level("WARNING", logger="pet.proactive_inbox"):
            inbox.stop()  # 请求还在途 → 线程挂名单
            stuck.release.set()  # 请求这才返回，带着一条消息
            assert worker.wait(10_000)
        assert inbox.pending() == 0, "没机会呈现的清掉，不留假待办"
        assert any("没来得及呈现" in record.getMessage() for record in caplog.records)
    finally:
        _release(stuck, worker)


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


def _stub_shell(overlay=None, reader=None, dsh_enabled=True):
    shell = object.__new__(AppShell)
    shell._overlay = overlay if overlay is not None else _StubOverlay()
    shell.chat_reply_reader = reader
    shell._dsh_enabled = dsh_enabled
    shell.config = types.SimpleNamespace(
        chat_settings=lambda: types.SimpleNamespace(
            dsh=types.SimpleNamespace(enabled=shell._dsh_enabled, base_url="http://x:3080", token="")
        )
    )
    shell._hotkey_overlay = lambda: shell._overlay
    return shell


def _patch_activation(monkeypatch, *, active: bool) -> None:
    """冻结功能门快照替身：``chat`` 激活与否由测试定，其余模块恒关。"""
    from pet import feature_activation as activation

    def fake(feature_id: str) -> bool:
        return active and feature_id == "chat"

    monkeypatch.setattr(activation, "is_active", fake)
    monkeypatch.setattr("pet.app.feature_activation_mod.is_active", fake)


def test_shell_proactive_gate_is_double(monkeypatch):
    _patch_activation(monkeypatch, active=True)
    assert AppShell._proactive_inbox_wanted(_stub_shell(dsh_enabled=True)) is True
    assert AppShell._proactive_inbox_wanted(_stub_shell(dsh_enabled=False)) is False, "DSH 关 = 不启动"
    _patch_activation(monkeypatch, active=False)
    assert AppShell._proactive_inbox_wanted(_stub_shell(dsh_enabled=True)) is False, "AI 对话模块未激活 = 不启动"


def test_shell_present_proactive_bubble_and_reader():
    shell = _stub_shell()
    reader = _StubReader()
    shell.chat_reply_reader = reader
    AppShell._present_proactive(shell, ProactiveItem(entry="pet-ai", slot_id="default", text="早呀，起来了吗"))
    call = shell._overlay.calls[0]
    assert call["text"] == "早呀，起来了吗"
    assert call["subtitle"] == SOURCE_LABEL, "来源徽标走 subtitle"
    assert call["duration_ms"] == BUBBLE_MS
    assert reader.feeds == [
        {"text": "早呀，起来了吗", "source": "proactive:pet-ai", "priority": None,
         "session_id": "", "entry": "pet-ai"}
    ], (
        "朗读按来源入现有队列（受「念出回复」开关控制），并带上这条消息的入口——"
        "念的时候按该入口在插件里绑定的档（fork R24 追加）"
    )


def test_shell_present_proactive_without_reader_is_safe():
    shell = _stub_shell()
    shell.chat_reply_reader = None
    AppShell._present_proactive(shell, ProactiveItem(entry="pet-ai", slot_id="default", text="没有朗读器"))
    assert len(shell._overlay.calls) == 1, "没朗读器也照样冒泡"


def test_shell_present_proactive_survives_reader_failure(caplog):
    shell = _stub_shell()

    class BoomReader:
        def feed(self, text, **_scope):
            raise RuntimeError("通道炸了")

    shell.chat_reply_reader = BoomReader()
    with caplog.at_level("ERROR", logger="root"):
        AppShell._present_proactive(shell, ProactiveItem(entry="pet-ai", slot_id="default", text="朗读失败"))
    assert len(shell._overlay.calls) == 1, "朗读失败不影响已经冒出来的气泡，且留痕"
    assert any("主动消息投喂朗读失败" in record.getMessage() for record in caplog.records)


def test_shell_sync_proactive_inbox_follows_double_gate(monkeypatch):
    events: list[str] = []
    monkeypatch.setattr(AppShell, "_ensure_proactive_inbox", lambda self: events.append("on"))
    monkeypatch.setattr(AppShell, "_release_proactive_inbox", lambda self: events.append("off"))
    _patch_activation(monkeypatch, active=True)
    AppShell._sync_proactive_inbox(_stub_shell(dsh_enabled=True))
    _patch_activation(monkeypatch, active=False)
    AppShell._sync_proactive_inbox(_stub_shell(dsh_enabled=True))
    assert events == ["on", "off"]


def test_shell_proactive_inbox_synced_wherever_live_relay_is():
    """同步点不漏：live 轮询器在哪同步 / 释放（三处同步、两处释放），主动唤醒取件器就跟到哪。"""
    # 整个模块源码：设置保存那一处在模块级函数里（拿到的是 shell 引用），不在类体里
    import pet.app as app_module

    source = inspect.getsource(app_module)
    lines = source.splitlines()

    def _has_partner(index: int, needle: str, window: int = 14) -> bool:
        return any(needle in line for line in lines[index + 1:index + 1 + window])

    # 调用点（self. / shell. 两种写法都算；def 行不带括号调用的形状，不会命中）
    live_syncs = [i for i, line in enumerate(lines) if "._sync_live_relay()" in line]
    live_releases = [i for i, line in enumerate(lines) if "._release_live_relay()" in line]
    assert len(live_syncs) >= 3, "设置保存 / 外部改配置 / 启动三处都要同步 live"
    for index in live_syncs:
        assert _has_partner(index, "_sync_proactive_inbox()"), f"第 {index + 1} 行同步了 live 却漏了主动唤醒取件器"
    lifecycle_releases = 0
    for index in live_releases:
        if any("_ensure_live_relay()" in line for line in lines[max(0, index - 4):index]):
            continue  # _sync_live_relay 自己的关闸分支，不是生命周期收口点
        lifecycle_releases += 1
        assert _has_partner(index, "_release_proactive_inbox()"), f"第 {index + 1} 行释放了 live 却漏了主动唤醒取件器"
    assert lifecycle_releases >= 1, "退出路径要释放 live"
    assert "if self._proactive_inbox_wanted():" in source and "self._ensure_proactive_inbox()" in source, (
        "启动时与 live 同样按双闸决定是否建取件器"
    )
