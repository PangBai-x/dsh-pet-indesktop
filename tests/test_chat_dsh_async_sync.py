# -*- coding: utf-8 -*-
"""4.4.58：DSH 同步不得阻塞 GUI；连不上/换地址时显示空态而不是旧缓存。

用户口径：
1. 即便 DSH 地址是错的/DSH 没启动，打开 AI 对话也不该卡死；此时对话应为空；
2. 地址换成另一个有效地址后，旧地址的对话消失，显示新地址的对话。
"""
from __future__ import annotations

import threading
import time
from types import SimpleNamespace

from PySide6.QtWidgets import QApplication

from pet.config import Config
from pet.chat.dsh_backend import DshBackendError


def _app():
    return QApplication.instance() or QApplication([])


def _pump_until(predicate, timeout=3.0):
    app = _app()
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return True
        time.sleep(0.01)
    app.processEvents()
    return bool(predicate())


def _row(entry: str, session_id: str, slot: str = "default", title: str = "") -> dict:
    return {
        "entry": entry,
        "slotId": slot,
        "slotName": slot,
        "sessionId": session_id,
        "createdAt": "2026-12-04T08:00:00+00:00",
        "title": title or "鲸鱼娘｜default｜桌宠·对话",
    }


def _dsh_config(tmp_path, base_url="http://127.0.0.1:3001"):
    cfg = Config(tmp_path)
    chat = dict(cfg.get("chat") or {})
    dsh = dict(chat.get("dsh") or {})
    dsh.update({"enabled": True, "base_url": base_url, "entry": "pet-ai"})
    chat["dsh"] = dsh
    cfg.set("chat", chat)
    return cfg


class _RemoteFakeProvider:
    """带 uses_network 标记的假后端：模拟真实 HTTP provider 的后台预取路径。"""

    uses_network = True

    def __init__(self, rows=None, current=None, histories=None, error=None, hold=None):
        self.settings = SimpleNamespace(entry="pet-ai")
        self.rows = list(rows or [])
        self.current = dict(current or {})
        self.histories = dict(histories or {})
        self.error = error
        self.hold = hold
        self.started = threading.Event()
        self.calls: list[str] = []

    def _maybe_hold(self):
        self.started.set()
        if self.hold is not None:
            self.hold.wait(5)

    def list_sessions(self):
        self.calls.append("list_sessions")
        self._maybe_hold()
        if self.error:
            raise DshBackendError(self.error)
        return list(self.rows)

    def resolve_session(self, force: bool = False, entry: str | None = None):
        self.calls.append(f"resolve:{bool(force)}")
        self._maybe_hold()
        if self.error:
            raise DshBackendError(self.error)
        return self.current.get(entry or "pet-ai", "")

    def fetch_history(self, session_id=None, before=None, limit=50):
        self.calls.append(f"history:{session_id}")
        self._maybe_hold()
        if self.error:
            raise DshBackendError(self.error)
        return list(self.histories.get(session_id, []))

    def pin_session(self, session_id: str):
        self.pinned = str(session_id)

    def session_title(self) -> str:
        return "鲸鱼娘｜default｜桌宠·对话"

    def stream(self, messages, config, cancel_event=None, **kwargs):
        yield "好的"


def _install(monkeypatch, provider_factory):
    from pet.chat import dsh_backend, widgets

    monkeypatch.setattr(dsh_backend, "DshProvider", _RemoteFakeProvider)
    monkeypatch.setattr(widgets, "DshProvider", _RemoteFakeProvider, raising=False)
    monkeypatch.setattr(dsh_backend, "chat_provider_for", lambda settings: provider_factory(settings))
    monkeypatch.setattr(widgets, "chat_provider_for", lambda settings: provider_factory(settings))


def test_open_chat_does_not_block_gui_and_unreachable_shows_empty(tmp_path, monkeypatch):
    """打开对话窗立即返回；后台拉取失败 → 空态，不展示本地旧缓存。"""
    _app()
    from pet.chat.session_store import SessionStore
    from pet.chat.widgets import ChatWindow

    cfg = _dsh_config(tmp_path)
    # 预置旧缓存（属于 3001 的旧对话）：连接失败时绝不能继续摆出来
    store = SessionStore(cfg.dir)
    old = store.create("shenshen")
    old.dsh_session_id = "s-old"
    old.dsh_entry = "pet-ai"
    old.dsh_slot = "default"
    old.messages = []
    store.save(old)
    store.flush()

    hold = threading.Event()
    provider = _RemoteFakeProvider(error="DSH 连接失败（http://127.0.0.1:3001）：refused", hold=hold)
    _install(monkeypatch, lambda settings: provider)

    began = time.monotonic()
    win = ChatWindow(cfg, "shenshen")
    elapsed = time.monotonic() - began
    try:
        assert elapsed < 1.0, f"构造聊天窗被 DSH 网络阻塞了 {elapsed:.2f}s"
        assert provider.started.wait(2.0), "后台同步线程没有启动"
        assert win._dsh_pending is True
        assert win.session_list.count() == 0
        assert "正在连接 DSH" in win.empty_state.text()
        assert win._bubbles == []
        # 放行（失败）
        hold.set()
        assert _pump_until(lambda: not win._dsh_pending)
        assert win.session_list.count() == 0
        assert win._bubbles == []
        assert "DSH 未连接" in win.empty_state.text()
        # 缓存文件仍在磁盘（只清展示，不删用户数据）
        assert any(s.session_id == old.session_id for s in SessionStore(cfg.dir).list("shenshen"))
    finally:
        hold.set()
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_switch_dsh_address_replaces_conversations_and_unreachable_is_empty(tmp_path, monkeypatch):
    """换到有效地址：旧地址对话消失、显示新地址对话；换成连不上的地址：空。"""
    _app()
    from pet.chat.session_store import SessionStore
    from pet.chat.widgets import ChatWindow

    cfg = _dsh_config(tmp_path, "http://127.0.0.1:3001")
    provider_a = _RemoteFakeProvider(
        rows=[_row("pet-ai", "s-a")],
        current={"pet-ai": "s-a"},
        histories={"s-a": [{"role": "user", "text": "来自 A 的对话"}]},
    )
    provider_b = _RemoteFakeProvider(
        rows=[_row("pet-ai", "s-b")],
        current={"pet-ai": "s-b"},
        histories={"s-b": [{"role": "user", "text": "来自 B 的对话"}]},
    )
    provider_bad = _RemoteFakeProvider(error="DSH 连接失败（http://127.0.0.1:3999）：refused")
    providers = {
        "http://127.0.0.1:3001": provider_a,
        "http://127.0.0.1:3002": provider_b,
        "http://127.0.0.1:3999": provider_bad,
    }
    _install(monkeypatch, lambda settings: providers[settings.dsh.base_url])

    win = ChatWindow(cfg, "shenshen")
    try:
        assert _pump_until(lambda: not win._dsh_pending and win._dsh_projection)
        assert win.session.dsh_session_id == "s-a"
        assert [m.content for m in win.session.messages] == ["来自 A 的对话"]
        assert win.session_list.count() >= 1

        # 改地址到 B（设置保存 → refresh_settings 走同一路径）
        chat = dict(cfg.get("chat"))
        chat["dsh"] = {**dict(chat["dsh"]), "base_url": "http://127.0.0.1:3002"}
        cfg.set("chat", chat)
        win.refresh_settings()
        # 旧地址内容立即收起（不把 A 的对话短暂留在界面上）
        assert win._dsh_degraded() is True
        assert win.session_list.count() == 0
        assert _pump_until(lambda: not win._dsh_pending and win._dsh_projection)
        assert win.session.dsh_session_id == "s-b"
        assert [m.content for m in win.session.messages] == ["来自 B 的对话"]
        assert [b.content for b in win._bubbles] == ["来自 B 的对话"]
        # A 的缓存文件仍在磁盘但不列在侧栏/当前会话里
        assert win.store.list("shenshen")
        assert "s-a" not in {s.dsh_session_id for s in win.store.list("shenshen")
                            if s.session_id == win.session.session_id}

        # 改成连不上的地址 → 空态，B 的内容也不继续留着
        chat["dsh"] = {**dict(chat["dsh"]), "base_url": "http://127.0.0.1:3999"}
        cfg.set("chat", chat)
        win.refresh_settings()
        assert win._dsh_degraded() is True
        assert _pump_until(lambda: not win._dsh_pending and not win._dsh_projection)
        assert win.session_list.count() == 0
        assert win._bubbles == []
        assert "DSH 未连接" in win.empty_state.text()
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_real_dsh_provider_declares_network_backend():
    from pet.chat.dsh_backend import DshProvider

    assert DshProvider.uses_network is True


def test_same_address_offline_shows_scoped_cache_but_wrong_address_is_empty(tmp_path, monkeypatch):
    """同地址连不上 → 离线展示该地址上次对话；从没连过的新地址 → 空。"""
    _app()
    from pet.chat.widgets import ChatWindow

    cfg = _dsh_config(tmp_path, "http://127.0.0.1:3001")
    provider = _RemoteFakeProvider(
        rows=[_row("pet-ai", "s-3001")],
        current={"pet-ai": "s-3001"},
        histories={"s-3001": [{"role": "user", "text": "来自 3001 的对话"}]},
    )
    _install(monkeypatch, lambda settings: provider)

    win = ChatWindow(cfg, "shenshen")
    try:
        assert _pump_until(lambda: not win._dsh_pending and win._dsh_projection)
        assert win.session.dsh_session_id == "s-3001"
        assert [b.content for b in win._bubbles] == ["来自 3001 的对话"]

        # DSH 停了，但地址没变：同地址缓存应继续离线可见
        provider.error = "DSH 连接失败（http://127.0.0.1:3001）：refused"
        win.refresh_settings()
        assert _pump_until(lambda: not win._dsh_pending and not win._dsh_projection)
        assert win._dsh_degraded() is True
        assert win.session.dsh_session_id == "s-3001"
        assert [b.content for b in win._bubbles] == ["来自 3001 的对话"]

        # 换成一个从未连过、也连不上的地址：空（不能拿 3001 的缓存充数）
        chat = dict(cfg.get("chat"))
        chat["dsh"] = {**dict(chat["dsh"]), "base_url": "http://127.0.0.1:3999"}
        cfg.set("chat", chat)
        win.refresh_settings()
        assert _pump_until(lambda: not win._dsh_pending and not win._dsh_projection)
        assert win._dsh_degraded() is True
        assert win.session_list.count() == 0
        assert win._bubbles == []
        assert "DSH 未连接" in win.empty_state.text()
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_async_send_defers_until_slot_check_switches_session(tmp_path, monkeypatch):
    """DSH 在线时发送前换档探测也走后台：确认后自动续发到新档会话。"""
    _app()
    from pet.chat.widgets import ChatWindow

    cfg = _dsh_config(tmp_path)
    provider = _RemoteFakeProvider(
        rows=[_row("pet-ai", "s-ai"), _row("pet-ai", "s-ai-2", slot="工作")],
        current={"pet-ai": "s-ai"},
        histories={"s-ai": [{"role": "user", "text": "旧档"}], "s-ai-2": []},
    )
    _install(monkeypatch, lambda settings: provider)
    win = ChatWindow(cfg, "shenshen")
    try:
        assert _pump_until(lambda: not win._dsh_pending and win._dsh_projection)
        assert win.session.dsh_session_id == "s-ai"

        # 用户在 DSH 侧换了档，但桌宠窗口还没重新激活，直接发送
        provider.current["pet-ai"] = "s-ai-2"
        win.input.setPlainText("新档里的话")
        win.send_message()
        assert _pump_until(lambda: win.session.dsh_session_id == "s-ai-2"
                          and not win._slot_check_send_pending and not win.service.busy)
        assert any(m.content == "新档里的话" for m in win.session.messages)
        assert win.input.toPlainText() == ""
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()
