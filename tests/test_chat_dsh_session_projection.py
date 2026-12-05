# -*- coding: utf-8 -*-
"""D103：AI 对话侧栏 = 桌宠四入口的 DSH 会话投影（按**档**分组、组内列**功能**）。

用户口径三条：
1. 插件那边换了档，桌宠的对话也要换，且聊天记录与 DSH 一致（只要桌宠这几个
   功能的对话）；
2. 侧栏不能只显示一个会话——「看看屏幕」等几个入口的会话也要列出来；
3. 分组应该是「档 → 各功能名」，不是「功能 → 档名」。

契约：
- 分组 = 档（映射行的 `slotName` / `slotId`，D109 起标题只剩功能名），组内行 = 功能名
  （AI 对话 / 看看屏幕 / 截图提问 / 文件解读），只投影这四个入口（QQ / 直播不进来）。
- 当前会话 = 插件当前绑定的档；开窗对齐一次，发送前与窗口重新激活时再对一次，
  换档即换会话（含空历史覆盖，不留「标题新、内容旧」的混合态）。
- 每条会话都能直接接着聊：发送前把后端钉到当前会话（`pin_session`），消息进
  那一条本身，不是一律进 pet-ai。
- 「看看屏幕」问答不再往 AI 对话里塞副本（它有自己的会话，塞了就与 DSH 不一致）。
"""
from __future__ import annotations

from PySide6.QtCore import Qt
from PySide6.QtWidgets import QApplication

from pet.config import Config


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


def _row(entry: str, session_id: str, slot: str = "default") -> dict:
    label = {
        "pet-ai": "桌宠·对话",
        "pet-files": "桌宠·文件识别",
        "pet-shot": "桌宠·截图提问",
        "pet-screen": "桌宠·看看屏幕",
    }.get(entry, entry)
    return {
        "entry": entry,
        "slotId": slot,
        # D109：档名独立回传，标题只剩功能名（分组不再靠解析标题）
        "slotName": slot,
        "sessionId": session_id,
        "createdAt": "2026-12-04T08:00:00+00:00",
        "cardId": "card-1",
        "title": f"鲸鱼娘｜{label}",
    }


class _FakeProvider:
    """投影需要的五个面：列表 / 解析 / 钉会话 / 标题 / 历史。"""

    def __init__(self, rows, current: dict | str, histories=None, titles=None):
        self.rows = list(rows)
        if isinstance(current, str):
            current = {"pet-ai": current}
        self.current = dict(current)
        self.histories = dict(histories or {})
        self.titles = dict(titles or {})
        self.history_calls: list[str] = []
        self.force_calls: list[tuple[str, bool]] = []
        self.pinned = ""

    def list_sessions(self):
        return list(self.rows)

    def resolve_session(self, force: bool = False, entry: str | None = None):
        channel = entry or "pet-ai"
        self.force_calls.append((channel, bool(force)))
        return self.current.get(channel, "")

    def pin_session(self, session_id: str):
        self.pinned = str(session_id)

    def session_title(self) -> str:
        for row in self.rows:
            if row["sessionId"] in (self.pinned, *self.current.values()):
                return row["title"]
        return ""

    def fetch_history(self, session_id=None, before=None, limit=50):
        sid = session_id or self.pinned or self.current.get("pet-ai", "")
        self.history_calls.append(sid)
        return list(self.histories.get(sid, []))


def _install(monkeypatch, provider):
    from pet.chat import dsh_backend, widgets

    monkeypatch.setattr(dsh_backend, "DshProvider", _FakeProvider)
    monkeypatch.setattr(dsh_backend, "chat_provider_for", lambda settings: provider)
    # widgets 顶部有同名别名（ChatService 构造用），一并替换，免得真去建 HTTP 后端
    monkeypatch.setattr(widgets, "chat_provider_for", lambda settings: provider)


def _rows():
    return [
        _row("pet-ai", "s-ai"),
        _row("pet-screen", "s-screen"),
        _row("pet-shot", "s-shot"),
        _row("pet-files", "s-files"),
        _row("qq-private", "s-qq"),
        _row("live:room:p0", "s-live"),
    ]


def _sidebar(win):
    """[(分组, 行文字)]：分组 = 无 UserRole 的表头行。"""
    out = []
    group = None
    for index in range(win.session_list.count()):
        item = win.session_list.item(index)
        if item.data(Qt.ItemDataRole.UserRole) is None:
            group = item.text()
            continue
        row = win.session_list.itemWidget(item)
        out.append((group, row.title.text() if row is not None else item.text()))
    return out


def _window(tmp_path, monkeypatch, provider, character="shenshen"):
    from pet.chat.widgets import ChatWindow

    _install(monkeypatch, provider)
    return ChatWindow(_dsh_config(tmp_path), character)


def _cache(win, dsh_session_id):
    return next(
        session for session in win.store.list("shenshen")
        if session.dsh_session_id == dsh_session_id
    )


def test_sidebar_groups_by_slot_then_lists_features(tmp_path, monkeypatch):
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": [{"role": "user", "text": "你好"}]})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        rows = _sidebar(win)
        groups = list(dict.fromkeys(group for group, _text in rows))
        assert groups == ["default"]
        assert [text for _group, text in rows] == ["AI 对话", "看看屏幕", "截图提问", "文件解读"]
        # QQ / 直播不进来：4 条行 + 1 条分组表头
        assert win.session_list.count() == len(rows) + len(groups)
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_each_slot_gets_its_own_group(tmp_path, monkeypatch):
    _app()
    rows = _rows() + [_row("pet-ai", "s-ai-work", slot="工作")]
    provider = _FakeProvider(rows, {"pet-ai": "s-ai"})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        pairs = _sidebar(win)
        assert list(dict.fromkeys(group for group, _t in pairs)) == ["default", "工作"]
        assert ("default", "AI 对话") in pairs
        assert ("default", "看看屏幕") in pairs
        assert ("工作", "AI 对话") in pairs
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_current_session_follows_the_bound_slot(tmp_path, monkeypatch):
    _app()
    provider = _FakeProvider(
        _rows(),
        {"pet-ai": "s-ai"},
        {"s-ai": [{"role": "user", "text": "旧档的问题"}, {"role": "assistant", "text": "旧档的回答"}]},
    )
    win = _window(tmp_path, monkeypatch, provider)
    try:
        assert win.session.dsh_session_id == "s-ai"
        assert win.session.dsh_slot == "default"
        assert win.session.custom_title == "鲸鱼娘｜桌宠·对话"
        assert [m.content for m in win.session.messages] == ["旧档的问题", "旧档的回答"]
        # 头部显示完整标题
        assert win.title_label.text() == "鲸鱼娘｜桌宠·对话"
        # 发送目标已钉在当前会话上
        assert provider.pinned == "s-ai"
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_slot_switch_on_send_moves_to_the_new_session(tmp_path, monkeypatch):
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": [{"role": "user", "text": "旧档"}]})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        provider.rows.append(_row("pet-ai", "s-ai-2", slot="工作"))
        provider.current["pet-ai"] = "s-ai-2"
        provider.histories["s-ai-2"] = [{"role": "user", "text": "新档第一句"}]

        assert win._check_slot_change() is True
        assert win.session.dsh_session_id == "s-ai-2"
        assert win.session.dsh_slot == "工作"
        assert [m.content for m in win.session.messages] == ["新档第一句"]
        assert provider.pinned == "s-ai-2"
        # 新档的会话已经进侧栏
        assert ("工作", "AI 对话") in _sidebar(win)
        assert ("default", "AI 对话") in _sidebar(win)
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_empty_new_slot_clears_the_old_history(tmp_path, monkeypatch):
    """换到刚建的空档：不能留着旧档的消息（否则标题新、内容旧）。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": [{"role": "user", "text": "旧档的话"}]})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        provider.rows.append(_row("pet-ai", "s-ai-empty", slot="新档"))
        provider.current["pet-ai"] = "s-ai-empty"
        provider.histories["s-ai-empty"] = []

        assert win._check_slot_change() is True
        assert win.session.dsh_session_id == "s-ai-empty"
        assert win.session.messages == []
        assert "DSH 未连接" not in win.empty_state.text()
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_no_slot_change_means_no_extra_resolve(tmp_path, monkeypatch):
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        assert win._check_slot_change() is False
        assert win.session.dsh_session_id == "s-ai"
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_feature_sessions_are_chattable_and_send_into_themselves(tmp_path, monkeypatch):
    """看看屏幕等入口的会话也能直接聊：消息进那条会话本身，不是一律进 pet-ai。"""
    _app()
    provider = _FakeProvider(
        _rows(),
        {"pet-ai": "s-ai", "pet-screen": "s-screen"},
        {
            "s-ai": [{"role": "user", "text": "聊天"}],
            "s-screen": [
                {"role": "user", "text": "[看看屏幕] 前台窗口"},
                {"role": "assistant", "text": "这是屏幕分析"},
            ],
        },
    )
    win = _window(tmp_path, monkeypatch, provider)
    try:
        win.select_session(_cache(win, "s-screen").session_id)
        assert win.session.dsh_entry == "pet-screen"
        assert [m.content for m in win.session.messages][-1] == "这是屏幕分析"
        # 不是只读：能打字、能发
        assert win.composer.input.isReadOnly() is False
        win.composer.input.setPlainText("接着问一句")
        assert win.composer.send.isEnabled() is True
        # 发送目标钉在这条会话上（不是 pet-ai 那条）
        assert provider.pinned == "s-screen"
        # 换档检测对的是「看看屏幕」这个入口
        win._check_slot_change()
        assert ("pet-screen", True) in provider.force_calls

        # 切回 AI 对话 → 又钉回 pet-ai 那条
        win.select_session(_cache(win, "s-ai").session_id)
        assert provider.pinned == "s-ai"
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_screen_slot_change_switches_that_feature_only(tmp_path, monkeypatch):
    """在「看看屏幕」里换档：切到新的屏幕会话，AI 对话那条不动。"""
    _app()
    provider = _FakeProvider(
        _rows(),
        {"pet-ai": "s-ai", "pet-screen": "s-screen"},
        {"s-screen": [{"role": "assistant", "text": "旧的屏幕分析"}]},
    )
    win = _window(tmp_path, monkeypatch, provider)
    try:
        win.select_session(_cache(win, "s-screen").session_id)
        provider.rows.append(_row("pet-screen", "s-screen-2", slot="工作"))
        provider.current["pet-screen"] = "s-screen-2"
        provider.histories["s-screen-2"] = [{"role": "assistant", "text": "新的屏幕分析"}]

        assert win._check_slot_change() is True
        assert win.session.dsh_session_id == "s-screen-2"
        assert win.session.dsh_entry == "pet-screen"
        assert win.session.dsh_slot == "工作"
        assert [m.content for m in win.session.messages] == ["新的屏幕分析"]
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_legacy_local_sessions_are_not_listed(tmp_path, monkeypatch):
    """DSH 接入前的老本地会话不再出现在列表里（文件保留，不删）。"""
    _app()
    from pet.chat.widgets import ChatWindow

    legacy = ChatWindow(Config(tmp_path), "shenshen")
    legacy_id = legacy.session.session_id
    legacy.close()
    legacy.deleteLater()
    _app().processEvents()

    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        ids = [
            win.session_list.item(index).data(Qt.ItemDataRole.UserRole)
            for index in range(win.session_list.count())
            if win.session_list.item(index).data(Qt.ItemDataRole.UserRole)
        ]
        assert legacy_id not in ids
        assert win.store.load(legacy_id, "shenshen") is not None
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_look_sync_does_not_duplicate_into_chat(tmp_path, monkeypatch):
    """看看屏幕有自己的会话：不再往 AI 对话里塞副本（塞了就与 DSH 不一致）。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": [{"role": "user", "text": "聊天"}]})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        before = len(win.session.messages)
        win.append_look_sync("[看看屏幕] 前台窗口：测试", "这是屏幕分析结果")
        assert len(win.session.messages) == before
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_new_and_delete_are_disabled_under_projection(tmp_path, monkeypatch):
    """会话归 DSH 管：桌宠这边不提供新建/删除（本地删了下次投影又回来）。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        assert win.new_session_button.isHidden() is True
        assert win.delete_session_button.isEnabled() is False
        assert win.clear_button.isEnabled() is False
        before = win.session.session_id
        win.new_session()
        assert win.session.session_id == before
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_deleted_slot_disappears_from_sidebar(tmp_path, monkeypatch):
    """DSH 里删掉的档，侧栏必须跟着消失（本地缓存文件保留，只是不再列出）。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": []})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        assert ("default", "看看屏幕") in _sidebar(win)
        provider.rows = [row for row in provider.rows if row["sessionId"] != "s-screen"]
        win._sync_from_dsh()
        win._refresh_sessions()

        assert ("default", "看看屏幕") not in _sidebar(win)
        assert ("default", "AI 对话") in _sidebar(win)
        # 本地文件不删：缓存还在磁盘上，只是不再是「会话列表」的一部分
        assert _cache(win, "s-screen") is not None
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_empty_mapping_does_not_fall_back_to_stale_local_rows(tmp_path, monkeypatch):
    """映射一条都不剩（档删光/入口全解绑）：侧栏空着并说明，不拿旧缓存充数。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": [{"role": "user", "text": "旧话"}]})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        provider.rows = []
        provider.current = {}
        win._sync_from_dsh()
        win._refresh_sessions()

        assert win.session_list.count() == 0, "映射为空时不该再列本地旧会话"
        assert "DSH 里没有这个入口的会话" in win.empty_state.text()
        assert win.session.messages == [], "旧会话内容也不能继续挂着"
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_deleted_current_session_rebinds_to_the_live_one(tmp_path, monkeypatch):
    """当前会话在 DSH 里没了：自动切到该入口现在的存活会话。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": [{"role": "user", "text": "旧档"}]})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        provider.rows = [
            _row("pet-ai", "s-ai-2"),
            _row("pet-screen", "s-screen"),
            _row("pet-shot", "s-shot"),
            _row("pet-files", "s-files"),
        ]
        provider.current["pet-ai"] = "s-ai-2"
        provider.histories["s-ai-2"] = [{"role": "user", "text": "新会话"}]

        win._sync_from_dsh()
        win._refresh_sessions()

        assert win.session.dsh_session_id == "s-ai-2"
        assert [m.content for m in win.session.messages] == ["新会话"]
        assert ("default", "AI 对话") in _sidebar(win)
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_degraded_mode_keeps_only_the_newest_copy_per_slot_entry():
    """DSH 不可达时退回本地列表，也不能把同档同功能的两条缓存都列出来。"""
    from types import SimpleNamespace

    from pet.chat.widgets import _dedupe_local_copies

    def row(session_id, dsh_id, slot, entry, updated):
        return SimpleNamespace(
            session_id=session_id, dsh_session_id=dsh_id, dsh_slot=slot,
            dsh_entry=entry, updated_at=updated,
        )

    old = row("local-old", "s-dead", "pet测试", "pet-ai", "2026-12-05T12:00:00+00:00")
    new = row("local-new", "s-live", "pet测试", "pet-ai", "2026-12-05T13:00:00+00:00")
    other = row("local-screen", "s-screen", "pet测试", "pet-screen", "2026-12-05T12:30:00+00:00")
    plain = row("plain-1", "", "", "", "2026-12-05T12:00:00+00:00")
    plain2 = row("plain-2", "", "", "", "2026-12-05T12:00:00+00:00")

    kept = _dedupe_local_copies([old, new, other, plain, plain2])
    ids = [item.session_id for item in kept]
    assert "local-old" not in ids, "同档同功能只留最近使用的那条"
    assert {"local-new", "local-screen", "plain-1", "plain-2"} <= set(ids)


def test_projection_retries_after_dsh_restart(tmp_path, monkeypatch):
    """开窗时 DSH 还在重启 → 降级；下一次窗口激活/发送要自己恢复投影。"""
    _app()
    provider = _FakeProvider(_rows(), {"pet-ai": "s-ai"}, {"s-ai": []})
    win = _window(tmp_path, monkeypatch, provider)
    try:
        assert win._dsh_projection is True
        real_rows = list(provider.rows)

        def _down():
            raise RuntimeError("DSH 正在重启")

        provider.list_sessions = _down
        win._sync_from_dsh()
        assert win._dsh_projection is False

        provider.list_sessions = lambda: list(real_rows)
        win._check_slot_change()
        assert win._dsh_projection is True
        assert ("default", "AI 对话") in _sidebar(win)
    finally:
        win.close()
        win.deleteLater()
        _app().processEvents()


def test_slot_label_uses_mapping_slot_name_not_title():
    """D109：会话标题只剩功能名，档分组改看映射行的 slotName/slotId。"""
    from pet.chat.widgets import _slot_label

    assert _slot_label({"slotName": "工作", "slotId": "work", "title": "鲸鱼娘｜桌宠·对话"}) == "工作"
    assert _slot_label({"slotId": "work", "title": "用户在 DSH 改的名字"}) == "work"
    # D103 老数据无 slotName/slotId 时仍能从旧标题中段取档名
    assert _slot_label({"title": "鲸鱼娘｜老档｜桌宠·对话"}) == "老档"
    assert _slot_label({}) == "默认档"
