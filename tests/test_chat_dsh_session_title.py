# -*- coding: utf-8 -*-
"""D80：AI 聊天窗的会话名与 DSH 一致。

契约：``_refresh_history_from_dsh`` 把插件回传的 DSH 标题写进本地只读缓存的
``custom_title``，随 ``_refresh_sessions`` 刷到头部与侧栏；初始化顺序保证首帧
就是 DSH 名（不是首条消息/「新会话」派生名）。DSH 是真相，本地缓存绝不回写。

provider 用桩替换（只钉聊天窗消费标题的契约）；真实 HTTP 解析见
``test_chat_dsh_backend.py`` 的 ``test_dsh_provider_parses_session_title``。
"""
from __future__ import annotations

from PySide6.QtWidgets import QApplication

from pet.config import Config

TITLE = "鲸鱼娘｜default｜桌宠·对话"


def _app():
    return QApplication.instance() or QApplication([])


def _dsh_config(tmp_path):
    cfg = Config(tmp_path)
    chat = dict(cfg.get("chat") or {})
    dsh = dict(chat.get("dsh") or {})
    dsh.update({"enabled": True, "base_url": "http://127.0.0.1:1", "entry": "pet-ai"})
    chat["dsh"] = dsh
    cfg.set("chat", chat)
    return cfg


class _FakeProvider:
    """D80 标题契约 + D103 会话投影：一条 pet-ai 会话的映射与历史。"""

    def __init__(self, title: str, session_id: str = "s-ai"):
        self._title = title
        self._session_id = session_id
        self.history_calls = 0

    def list_sessions(self):
        return [{
            "entry": "pet-ai",
            "slotId": "default",
            "sessionId": self._session_id,
            "createdAt": "2026-12-04T08:00:00+00:00",
            "title": self._title,
        }]

    def resolve_session(self, force: bool = False, entry: str | None = None):
        return self._session_id

    def pin_session(self, session_id: str):
        self._session_id = str(session_id)

    def fetch_history(self, session_id=None, before=None, limit: int = 50):
        self.history_calls += 1
        return [{"role": "user", "text": "你好呀", "time": 1, "seq": 1}]

    def session_title(self) -> str:
        return self._title


def _install_provider(monkeypatch, provider):
    from pet.chat import dsh_backend, widgets

    monkeypatch.setattr(dsh_backend, "DshProvider", _FakeProvider)
    monkeypatch.setattr(dsh_backend, "chat_provider_for", lambda settings: provider)
    # widgets 顶部同名别名（ChatService 构造用）一并替换，免得拿到用 settings 构造的替身
    monkeypatch.setattr(widgets, "chat_provider_for", lambda settings: provider)
    return _FakeProvider


def test_chat_header_and_sidebar_use_dsh_session_title(tmp_path, monkeypatch):
    _app()
    from pet.chat.widgets import ChatWindow

    provider = _FakeProvider(TITLE)
    _install_provider(monkeypatch, provider)

    win = ChatWindow(_dsh_config(tmp_path), "shenshen")
    try:
        # DSH 标题写进本地只读缓存
        assert win.session.custom_title == TITLE
        # 头部（会话名）首帧 = DSH 名，不是「你好呀」/「新会话」
        assert win.title_label.text() == TITLE
        # 侧栏行是功能名（分组是档），完整 DSH 标题在 tooltip（D103）
        current = win.session_list.currentItem()
        assert current is not None
        row = win.session_list.itemWidget(current)
        assert row is not None
        assert row.title.text() == "AI 对话"
        assert current.toolTip() == TITLE
        # 任务栏窗口名保持「AI 对话」（会话名不抢窗口名）
        assert win.windowTitle() == "AI 对话"
        assert provider.history_calls == 1
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_local_cache_keeps_previous_title_when_dsh_has_none(tmp_path, monkeypatch):
    """旧插件/标题缺失：保留原 custom_title 缓存，不伪造也不清空。"""
    _app()
    from pet.chat.widgets import ChatWindow

    cfg = _dsh_config(tmp_path)
    # 预置本地缓存：上次已知标题
    provider = _FakeProvider("")
    _install_provider(monkeypatch, provider)
    first = ChatWindow(cfg, "shenshen")
    try:
        first.session.custom_title = "上次已知标题"
        first.store.save(first.session)
    finally:
        first.close()
        first.deleteLater()
        _app().processEvents()

    again = ChatWindow(cfg, "shenshen")
    try:
        assert again.session.custom_title == "上次已知标题"
        assert again.title_label.text() == "上次已知标题"
    finally:
        again.close()
        again.deleteLater()
        _app().processEvents()