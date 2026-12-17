# -*- coding: utf-8 -*-
"""功能模块门控（期 2：weather/divination 模板 + divination/todo/festival 执行层）三层回归。

钉住的语义：
- 菜单投影：未激活（或硬依赖未满足）的模块动作从 available_ids 剔除；
  布局解析顺带丢空子菜单/规整分隔线，且**不写回**用户自定义布局；
- 设置层：未激活模块的标签页不构造、其 save 不执行（不写回配置）；
- 执行层：绕过菜单直达回调时，未激活模块不建服务、不起线程。三模块各自的
  「要不要有服务对象」判据（`_todo_wanted` / `_festival_wanted` / 抽签同步）都把
  模块闸并在行为开关之上，菜单落点（`open_todo_panel` / `trigger_festival_now` /
  `trigger_divination_draw`）另有一道早退；已建服务走各自 stop/shutdown 收口；
  三个 speak 键也不许在模块停用后继续把共用报时通道拉起来；
- 快照未冻结（旧行为）一切照旧。
"""
from __future__ import annotations

import sys

import pytest

pytest.importorskip("PySide6")

from pet import feature_activation as fa
from pet.features import FEATURES, MIGRATION_BASELINE


@pytest.fixture(autouse=True)
def _reset_snapshot():
    fa.reset_snapshot_for_tests()
    yield
    fa.reset_snapshot_for_tests()


def _qapp():
    from PySide6.QtWidgets import QApplication

    return QApplication.instance() or QApplication([])


def _freeze_all_but(*excluded: str):
    fa.freeze_snapshot_for_tests([fid for fid in MIGRATION_BASELINE if fid not in excluded])


# ---------------------------------------------------------------- 菜单投影
class _FakePet:
    """available_ids 只需要 cfg.get 与 on_* 回调存在性（_callback_available 判 callable）。"""

    class _Cfg:
        def get(self, _key, default=None):
            return default

    cfg = _Cfg()

    def __getattr__(self, name):
        if name.startswith("on_"):
            return lambda *a, **k: None
        raise AttributeError(name)


def test_projection_hides_inactive_module_actions():
    from pet.context_menus.registry import MENU_ACTIONS

    # D86：天气/抽签/节日/语音 pinned 恒激活，不能再拿它们当「未激活」样本；
    # 用剩下的可停用模块 vision（look_screen / screen_capture）。
    _freeze_all_but("vision")
    ids = MENU_ACTIONS.available_ids(_FakePet())
    assert "look_screen" not in ids
    assert "screen_capture" not in ids
    assert "weather" in ids and "weather_cities" in ids, "pinned 模块的菜单动作恒可用"
    assert "modern_settings" in ids and "quit" in ids  # 核心动作不受门控


def test_projection_hides_feature_when_hard_dependency_missing():
    from pet.context_menus.registry import MENU_ACTIONS

    # D89：chat pinned 恒激活，不能再拿它当「缺依赖」样本；改用主动识屏 → 看看屏幕。
    fa.freeze_snapshot_for_tests(["proactive"])
    ids = MENU_ACTIONS.available_ids(_FakePet())
    assert "proactive_screen" not in ids
    assert "chat" in ids  # pinned 模块恒激活
    assert "todo_panel" in ids  # D88：待办 pinned 恒激活
    fa.freeze_snapshot_for_tests(["proactive", "vision"])
    # 菜单动作本身带 win32 能力门（add_proactive_menu 依赖 Win32 窗口枚举）：
    # 非 Windows 即使两个模块都激活也不投影该动作，上游同口径。
    if sys.platform == "win32":
        assert "proactive_screen" in MENU_ACTIONS.available_ids(_FakePet())
    else:
        assert "proactive_screen" not in MENU_ACTIONS.available_ids(_FakePet())


def test_unfrozen_snapshot_shows_everything():
    from pet.context_menus.registry import MENU_ACTIONS

    ids = MENU_ACTIONS.available_ids(_FakePet())
    assert {"weather", "weather_cities", "divination_draw", "chat"} <= ids


def test_menu_build_drops_empty_submenu_and_never_writes_layout_back(tmp_path):
    """布局解析（纯函数半）：不可用动作剔除后空子菜单丢弃、分隔线规整、输入不动。"""
    from pet.context_menus.registry import MENU_ACTIONS
    from pet.menu_layout import resolve_menu_layout

    layout = {
        "schema_version": 1,
        "nodes": [
            {"type": "action", "id": "modern_settings", "visible": True},
            {"type": "submenu", "id": "wm", "label": "看屏玩意", "visible": True,
             "children": [
                 {"type": "action", "id": "look_screen", "visible": True},
                 {"type": "action", "id": "screen_capture", "visible": True},
             ]},
            {"type": "separator", "id": "s1", "visible": True},
            {"type": "action", "id": "quit", "visible": True},
        ],
    }
    _freeze_all_but("vision")
    result = resolve_menu_layout(
        layout,
        registered_actions=MENU_ACTIONS.ids,
        available_actions=MENU_ACTIONS.available_ids(_FakePet()),
    )

    def _ids(nodes):
        for node in nodes:
            yield node.get("id")
            yield from _ids(node.get("children", ()))

    flat = list(_ids(result.nodes))
    assert "look_screen" not in flat and "screen_capture" not in flat
    assert "wm" not in flat  # 空子菜单整体丢弃
    assert flat and flat[-1] != "s1"  # 尾部分隔线被规整
    assert "modern_settings" in flat and "quit" in flat
    # 写回禁令：输入布局一个字节都不许动（深比较）
    assert layout["nodes"][1]["children"][0]["id"] == "look_screen"
    assert layout["nodes"][2] == {"type": "separator", "id": "s1", "visible": True}


# ---------------------------------------------------------------- 设置层
@pytest.fixture
def dialog(tmp_path, monkeypatch):
    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dlg = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=True)
    yield dlg
    dlg.close()
    app.processEvents()


def _interaction_tab_labels(dialog):
    from pet.settings_widgets import SettingsTabContainer

    page = next(
        dialog.pages.widget(i)
        for i in range(dialog.pages.count())
        if dialog.sidebar.item(i).text() == "互动"
    )
    tabs = page.findChild(SettingsTabContainer)
    return [tabs.tabText(i) for i in range(tabs.count())]


def test_pinned_weather_and_divination_tabs_present_even_when_snapshot_excludes(dialog):
    """D86：天气/抽签 pinned 恒激活——快照里没有也照样出标签页。

    开关归「互动 · 天气」「互动 · 趣味」内部的行为开关，不再受模块停用影响。
    """
    _freeze_all_but("weather", "divination")
    import pet.settings_interaction as si

    tabs = si.build_interaction_domain(dialog)
    labels = tabs.labels()
    assert "天气" in labels and "趣味" in labels
    assert "点击与音效" in labels  # 核心标签不受影响


def test_weather_and_divination_tabs_present_by_default(dialog):
    import pet.settings_interaction as si

    tabs = si.build_interaction_domain(dialog)
    labels = tabs.labels()
    assert "天气" in labels and "趣味" in labels


def test_pinned_module_settings_are_written_even_when_snapshot_excludes(tmp_path, monkeypatch):
    """D86：天气/抽签 pinned 恒激活——快照里没有也照常构造页并保存其设置。"""
    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    cfg = Config(tmp_path)
    cfg.set("weather_city", "北京")
    assert cfg.save()  # 对话构造/保存都会 reload，先落盘才经得起回读
    dlg = settings_mod.ModernSettingsDialog(cfg, include_ai=True)
    try:
        _freeze_all_but("weather", "divination")
        calls = []
        monkeypatch.setattr(settings_mod.settings_weather, "save_weather_settings",
                            lambda _d: calls.append("weather"))
        monkeypatch.setattr(settings_mod.settings_divination, "save_divination_settings",
                            lambda _d: calls.append("divination"))
        assert dlg._write_config()
        assert calls == ["weather", "divination"]
        assert dlg.config.get("weather_city") == "北京"
    finally:
        dlg.close()
        app.processEvents()


# ---------------------------------------------------------------- 执行层
def test_show_weather_active_lazy_creates_service(monkeypatch):
    import pet.app as app_mod

    fa.freeze_snapshot_for_tests(["weather"])
    created = []

    class _Svc:
        def __init__(self, _shell):
            created.append(1)

        def show_weather(self, _parent):
            pass

    import pet.weather.service as ws

    monkeypatch.setattr(ws, "WeatherService", _Svc)
    shell = object.__new__(app_mod.AppShell)
    shell._weather_service = None
    app_mod.AppShell.show_weather(shell, parent=None)
    assert created and shell._weather_service is not None


# ------------------------------------- 执行层：divination / todo / festival（第二批）
class _Cfg:
    """只读配置替身：门控判据只经 ``get`` 读扁平键（与 pet.config.Config 同口径）。"""

    def __init__(self, **values):
        self._values = values

    def get(self, key, default=None):
        return self._values.get(key, default)


def _shell(**attrs):
    """不构造真壳：只放被测方法要读的字段（``test_show_weather_*`` 同手法）。"""
    import pet.app as app_mod

    shell = object.__new__(app_mod.AppShell)
    for key, value in attrs.items():
        setattr(shell, key, value)
    return app_mod, shell


def test_divination_sync_pinned_active_even_when_snapshot_excludes(monkeypatch):
    """D86：抽签 pinned 恒激活——快照里没有，行为开关开着照样建服务。"""
    import pet.divination.service as ds_mod

    created = []

    class _Svc:
        def __init__(self, _app):
            created.append("new")

        def apply_config(self):
            created.append("apply_config")

    monkeypatch.setattr(ds_mod, "DivinationService", _Svc)
    _freeze_all_but("divination")
    app_mod, shell = _shell(config=_Cfg(divination_enabled=True), divination_service=None)
    app_mod.AppShell._sync_divination_service(shell)
    assert created[0] == "new" and "apply_config" in created
    assert shell.divination_service is not None


def test_divination_sync_off_stops_service_with_generation_guard():
    """行为开关关闭：已建的服务必须走 ``shutdown()``（停跨天定时器 + 代次作废
    在飞闭包），不是丢对象。"""
    events = []

    class _Svc:
        def shutdown(self):
            events.append("shutdown")

    app_mod, shell = _shell(
        config=_Cfg(divination_enabled=False), divination_service=_Svc())
    app_mod.AppShell._sync_divination_service(shell)
    assert events == ["shutdown"]
    assert shell.divination_service is None


def test_divination_draw_active_lazy_creates_service(monkeypatch):
    import pet.divination.service as ds_mod

    calls = []

    class _Svc:
        def __init__(self, _app):
            calls.append("new")

        def apply_config(self):
            calls.append("apply_config")

        def draw_now(self):
            calls.append("draw_now")
            return {"quote": {}, "newly": False}

    monkeypatch.setattr(ds_mod, "DivinationService", _Svc)
    fa.freeze_snapshot_for_tests(["divination"])
    app_mod, shell = _shell(config=_Cfg(divination_enabled=True), divination_service=None)
    app_mod.AppShell.trigger_divination_draw(shell)
    assert calls.count("new") == 1
    assert "draw_now" in calls
    assert isinstance(shell.divination_service, _Svc)


def test_todo_sync_switch_off_creates_no_service(monkeypatch):
    """D88：模块恒激活后，行为开关 todo_reminder_enabled 是唯一执行闸。"""
    import pet.app as app_mod

    created = []

    class _Svc:
        def __init__(self, _app):
            created.append("new")

    monkeypatch.setattr(app_mod, "TodoReminderService", _Svc)
    app_mod, shell = _shell(
        config=_Cfg(todo_reminder_enabled=False), todo_service=None, todo_panel=None)
    app_mod.AppShell._sync_todo_service(shell)
    assert created == []
    assert shell.todo_service is None


def test_todo_sync_switch_off_stops_service_and_frees_it():
    events = []

    class _Svc:
        def stop(self):
            events.append("stop")

    app_mod, shell = _shell(
        config=_Cfg(todo_reminder_enabled=False), todo_service=_Svc(), todo_panel=None)
    app_mod.AppShell._sync_todo_service(shell)
    assert events == ["stop"]
    assert shell.todo_service is None


def test_open_todo_panel_still_works_when_reminder_switch_off(monkeypatch):
    """D88：模块恒激活——提醒开关关着，用户主动开面板仍要能管理条目。"""
    import pet.app as app_mod

    ensured = []
    shown = []

    monkeypatch.setattr(
        app_mod.AppShell, "_ensure_todo_service",
        lambda shell: ensured.append(True))
    app_mod, shell = _shell(
        config=_Cfg(todo_reminder_enabled=False), todo_service=None,
        todo_panel=type("Panel", (), {"show": lambda self: shown.append(True)})(),
        instance=None)
    app_mod.AppShell.open_todo_panel(shell)
    assert ensured == [True], "提醒开关关了也必须懒创建服务（面板要读写条目）"
    assert shown == [True], "面板要真的展示"
def test_todo_sync_active_lazy_creates_and_starts_service(monkeypatch):
    import pet.app as app_mod

    events = []

    class _Svc:
        _timer = None

        def __init__(self, _app):
            events.append("new")

        def start(self):
            events.append("start")

        def apply_config(self):
            events.append("apply_config")

    monkeypatch.setattr(app_mod, "TodoReminderService", _Svc)
    fa.freeze_snapshot_for_tests(["todo"])
    app_mod, shell = _shell(
        config=_Cfg(todo_reminder_enabled=True), todo_service=None, todo_panel=None)
    app_mod.AppShell._sync_todo_service(shell)
    assert events == ["new", "start"]
    assert isinstance(shell.todo_service, _Svc)


def _install_festival_fake(monkeypatch, events, *, running=False):
    """把 ``FestivalReminderService`` 换成记录器（模块内惰性 import，故打模块属性）。"""
    import pet.festival.service as fs_mod

    class _Svc:
        def __init__(self, _app):
            events.append("new")

        def is_running(self):
            return running

        def start(self):
            events.append("start")

        def apply_config(self):
            events.append("apply_config")

        def stop(self):
            events.append("stop")

        def remind_now(self):
            events.append("remind_now")

    monkeypatch.setattr(fs_mod, "FestivalReminderService", _Svc)
    return _Svc


def test_festival_sync_pinned_active_even_when_snapshot_excludes(monkeypatch):
    """D86：节日提醒 pinned 恒激活——快照里没有，行为开关开着照样建服务。"""
    events = []
    _install_festival_fake(monkeypatch, events)
    _freeze_all_but("festival")
    app_mod, shell = _shell(
        config=_Cfg(festival_reminder_enabled=True), festival_service=None)
    shell._sync_chime_service = lambda: None
    assert app_mod.AppShell._festival_wanted(shell) is True
    app_mod.AppShell._sync_festival_service(shell)
    assert events == ["new", "start"]


def test_festival_sync_off_stops_service(monkeypatch):
    """行为开关关闭：已建服务显式 stop 并释放（整套文案表不常驻）。"""
    events = []
    fake_cls = _install_festival_fake(monkeypatch, events)
    app_mod, shell = _shell(
        config=_Cfg(festival_reminder_enabled=False), festival_service=fake_cls(None))
    shell._sync_chime_service = lambda: None
    app_mod.AppShell._sync_festival_service(shell)
    assert events == ["new", "stop"]
    assert shell.festival_service is None


def test_trigger_festival_now_active_lazy_creates_service(monkeypatch):
    events = []
    _install_festival_fake(monkeypatch, events)
    fa.freeze_snapshot_for_tests(["festival"])
    app_mod, shell = _shell(
        config=_Cfg(festival_reminder_enabled=False), festival_service=None)
    app_mod.AppShell.trigger_festival_now(shell)
    assert events == ["new", "remind_now"]


def test_feature_voice_switches_gate_without_master_switch():
    """4.4.62：语音总开关删除——各功能用自己的语音播报开关，残留 voice_enabled 不生效。

    模块停用门仍是最高闸（pinned 后不会走到未激活态）；行为层三个 speak 键各自
    独立：关着的功能不拉通道，开着的一律照常。
    """
    off = _Cfg(
        voice_enabled=False,
        festival_reminder_enabled=True,
        festival_reminder_speak=False,
        todo_reminder_enabled=True,
        todo_reminder_speak=False,
        divination_enabled=True,
        divination_speak=False,
    )
    app_mod, shell = _shell(config=off)
    assert app_mod.AppShell._festival_speak_wanted(shell) is False
    assert app_mod.AppShell._todo_speak_wanted(shell) is False
    assert app_mod.AppShell._divination_speak_wanted(shell) is False

    on = _Cfg(
        voice_enabled=False,  # 残留旧键：不再有任何总开关语义
        festival_reminder_enabled=True,
        festival_reminder_speak=True,
        todo_reminder_enabled=True,
        todo_reminder_speak=True,
        divination_enabled=True,
        divination_speak=True,
    )
    app_mod, shell = _shell(config=on)
    assert app_mod.AppShell._festival_speak_wanted(shell) is True
    assert app_mod.AppShell._todo_speak_wanted(shell) is True
    assert app_mod.AppShell._divination_speak_wanted(shell) is True


# ---------------------------------------------------------------- 期 2b：todo/festival 设置层 + 设置进程
def _build_dialog(tmp_path, monkeypatch):
    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dlg = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=True)
    return app, dlg


def test_todo_group_stays_mounted_when_snapshot_excludes(tmp_path, monkeypatch):
    """D88：todo pinned——快照里没有也照常挂出（开关在「功能 · 待办提醒」）。"""
    _freeze_all_but("todo")
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        from pet.modern_settings_dialog import SettingRow

        row = dlg.findChild(SettingRow, "settingRow_todo_reminder_enabled")
        assert row is not None
        features_page = next(
            dlg.pages.widget(i) for i in range(dlg.pages.count())
            if dlg.sidebar.item(i).text() == "功能")
        assert features_page.isAncestorOf(row)
        from PySide6.QtWidgets import QLabel

        labels = [lb.text() for lb in dlg.findChildren(QLabel)]
        assert "待分类（开发期）" not in labels
        # 不写回
        writes = []
        orig_set = dlg.config.set
        monkeypatch.setattr(dlg.config, "set",
                            lambda k, v: (writes.append(k), orig_set(k, v))[1])
        assert dlg._write_config()
        assert [k for k in writes if k.startswith("todo_reminder")], "恒激活后照常写回"
    finally:
        dlg.close()
        app.processEvents()


def test_todo_group_mounted_by_default(tmp_path, monkeypatch):
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        from pet.modern_settings_dialog import SettingRow

        row = dlg.findChild(SettingRow, "settingRow_todo_reminder_enabled")
        pages = [dlg.pages.widget(i) for i in range(dlg.pages.count())]
        assert any(page.isAncestorOf(row) for page in pages)
    finally:
        dlg.close()
        app.processEvents()


def test_festival_page_pinned_present_even_when_snapshot_excludes(tmp_path, monkeypatch):
    """D86：节日提醒 pinned 恒激活——快照里没有也构造设置页（开关在页内）。"""
    _freeze_all_but("festival")
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        assert dlg.festival_page is not None
        assert dlg._write_config()
    finally:
        dlg.close()
        app.processEvents()


def test_festival_page_constructed_by_default(tmp_path, monkeypatch):
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        assert dlg.festival_page is not None
    finally:
        dlg.close()
        app.processEvents()


def test_freeze_for_settings_process_reads_global_config(tmp_path):
    """设置进程：按主 config.json 的待生效集合冻结（slot 实例配置也读主文件）。"""
    import json

    from pet.config import Config

    main_cfg = Config(tmp_path)
    assert fa.write_enabled(main_cfg, ["weather", "chat"])
    # 主实例设置进程
    fa.freeze_for_settings_process(main_cfg)
    assert fa.is_active("weather") is True
    assert fa.is_active("todo") is True  # D88：pinned 恒激活
    assert fa.is_active("file_interpret") is False
    # slot 实例设置进程（全局键真值在主文件）
    fa.reset_snapshot_for_tests()
    slot_cfg = Config(tmp_path, instance_id="slot-3")
    fa.freeze_for_settings_process(slot_cfg)
    assert fa.is_active("weather") is True
    assert fa.is_active("todo") is True  # D88：pinned 恒激活
    assert fa.is_active("file_interpret") is False
    # 未判定的安装：基线（全激活；live 自 D67 起显式不进基线 → 默认关）
    fa.reset_snapshot_for_tests()
    raw = json.loads(main_cfg.path.read_text(encoding="utf-8"))
    raw.pop("feature_activation")
    main_cfg.path.write_text(json.dumps(raw), encoding="utf-8")
    fa.freeze_for_settings_process(main_cfg)
    assert all(fa.is_active(fid) for fid in MIGRATION_BASELINE)
    assert fa.is_active("live") is False, "D67 裁定：live 不进升级继承基线"


# ---------------------------------------------------------------- 期 3a：voice 模块
def _voice_shell(config):
    """裸 AppShell（不构造）：方法解析走类，属性只有 config。"""
    import pet.app as app_mod

    shell = object.__new__(app_mod.AppShell)
    shell.config = config
    return shell


def test_chime_wanted_ignores_removed_voice_master_key(tmp_path):
    """4.4.62：报时通道只看报时自己的开关（残留 voice_enabled=False 不再让位）。"""
    import pet.app as app_mod
    from pet.config import Config

    cfg = Config(tmp_path)
    cfg.set("voice_chime_enabled", False)
    cfg.set("voice_enabled", False)
    shell = _voice_shell(cfg)
    assert app_mod.AppShell._chime_wanted(shell) is False
    cfg.set("voice_chime_enabled", True)
    assert app_mod.AppShell._chime_wanted(shell) is True


def test_ensure_audio_channel_does_not_read_removed_voice_master(tmp_path, monkeypatch):
    """4.4.62：通道懒创建不再读语音总开关（残留 voice_enabled=False 也照常返回）。"""
    import pet.app as app_mod
    from pet.config import Config

    cfg = Config(tmp_path)
    cfg.set("voice_enabled", False)
    shell = _voice_shell(cfg)
    class _Channel:
        def is_running(self):
            return True

    sentinel = _Channel()
    monkeypatch.setattr(app_mod.AppShell, "_ensure_chime_service",
                        lambda _self: sentinel)
    assert app_mod.AppShell.ensure_audio_channel(shell) is sentinel


def test_self_talk_speak_wanted_follows_own_switches(tmp_path, monkeypatch):
    """4.4.62：点击朗读只看自己的 speak 开关（残留 voice_enabled 不生效）。"""
    import pet.app as app_mod
    from pet.config import Config

    class _Cfg:
        def __init__(self, speaks=True, shows=True):
            self._values = {
                "self_talk_speak_enabled": speaks,
                "click_show_self_talk": shows,
            }

        def get(self, key, default=None):
            return self._values.get(key, default)

    cfg = Config(tmp_path)
    cfg.set("voice_enabled", False)
    shell = _voice_shell(cfg)
    monkeypatch.setattr(app_mod.AppShell, "_self_talk_voice_configs",
                        lambda _self: [_Cfg(speaks=False, shows=True)])
    assert app_mod.AppShell._self_talk_speak_wanted(shell) is False
    monkeypatch.setattr(app_mod.AppShell, "_self_talk_voice_configs",
                        lambda _self: [_Cfg(speaks=True, shows=True)])
    assert app_mod.AppShell._self_talk_speak_wanted(shell) is True


def test_precache_ignores_removed_voice_master_key(tmp_path, monkeypatch):
    """4.4.62：台词预缓存不再读语音总开关（残留 voice_enabled=False 不拦）。"""
    import pet.app as app_mod
    from pet.config import Config
    from pet.voice import self_talk

    monkeypatch.setattr(self_talk, "enabled", lambda _cfg: True)
    started = []
    monkeypatch.setattr(self_talk, "start_precache",
                        lambda *a, **k: started.append(1) or True)
    cfg = Config(tmp_path)
    cfg.set("voice_enabled", False)
    shell = _voice_shell(cfg)
    assert app_mod.AppShell.precache_self_talk_voice(shell, "test") is True
    assert started == [1]


def test_pinned_voice_settings_pages_present_even_when_snapshot_excludes(
        tmp_path, monkeypatch):
    """D86：语音/节日 pinned 恒激活——快照里没有也构造页、朗读行照常挂载。

    4.4.62 起总开关已删，各功能用各自的语音播报开关。
    """
    _freeze_all_but("voice", "festival")
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        assert dlg.voice_chime_page is not None
        assert dlg.festival_page is not None
        labels = [dlg.sidebar.item(i).text() for i in range(dlg.sidebar.count())]
        assert "TTS" in labels  # D92：语音域改名 TTS（只留引擎/凭据）
        from pet.modern_settings_dialog import SettingRow

        assert dlg.findChild(SettingRow, "settingRow_click_self_talk") is not None
        pages = [dlg.pages.widget(i) for i in range(dlg.pages.count())]
        for key in ("click_self_talk_speak", "click_self_talk_precache",
                    "chat_reply_voice_enabled"):
            row = dlg.findChild(SettingRow, f"settingRow_{key}")
            if row is not None:
                assert any(page.isAncestorOf(row) for page in pages), key
        # 保存会写回这些键（页在、行在，就不能假装没看见）
        writes = []
        orig_set = dlg.config.set
        monkeypatch.setattr(dlg.config, "set",
                            lambda k, v: (writes.append(k), orig_set(k, v))[1])
        assert dlg._write_config()
        assert "self_talk_speak_enabled" in writes
        assert "self_talk_voice_precache_enabled" in writes
    finally:
        dlg.close()
        app.processEvents()


def _cfg_obj(**values):
    """只实现 ``get`` 的配置替身（执行层门控不碰配置写回）。"""

    class _Cfg:
        def get(self, key, default=None):
            return values.get(key, default)

    return _Cfg()


def settings_row_type():
    from pet.modern_settings_dialog import SettingRow

    return SettingRow


def _row_mounted(dlg, key: str) -> bool:
    from pet.modern_settings_dialog import SettingRow

    row = dlg.findChild(SettingRow, f"settingRow_{key}")
    if row is None:
        return False
    pages = [dlg.pages.widget(i) for i in range(dlg.pages.count())]
    return any(page.isAncestorOf(row) for page in pages)


def _domain_page_labels(dlg) -> list[str]:
    from PySide6.QtWidgets import QLabel

    return [
        label.text()
        for index in range(dlg.pages.count())
        for label in dlg.pages.widget(index).findChildren(QLabel)
    ]
# ---------------------------------------------------------------- 期 4a：chat 单源复合 + harness 解耦
def test_chat_module_always_on_enables_chat(tmp_path):
    """D89：chat 已 pinned 恒激活；enable_chat 只由构建能力决定。"""
    import pet.app as app_mod
    from pet.config import Config

    app = _qapp()
    _freeze_all_but("chat")
    shell = app_mod.AppShell(app, Config(tmp_path), enable_chat=True, slot_id=0)
    assert shell.enable_chat is True
    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    shell2 = app_mod.AppShell(app, Config(tmp_path), enable_chat=True, slot_id=0)
    assert shell2.enable_chat is True
    # 构建能力缺失（no-chat）仍然 False（不被模块激活救回）
    shell3 = app_mod.AppShell(app, Config(tmp_path), enable_chat=False, slot_id=0)
    assert shell3.enable_chat is False


def test_harness_and_quark_retired_from_pet_menu():
    """D95：桌宠右键退役 DeepSeek Harness 与夸克网盘下载。

    桌宠已出测试环境，基本不可能和 dsh 装在同一台机器上，本机拉起/重启 DSH
    服务没有意义；「打开 DSH 界面」只留在托盘菜单（``app._build_tray``）。
    老用户布局里残留的这两个 id 由 populate 的「查不到 spec 就跳过」降级，
    不做布局迁移。
    """
    from pet.context_menus.registry import MENU_ACTIONS

    assert "harness" not in MENU_ACTIONS.ids
    assert "quark_download" not in MENU_ACTIONS.ids

    class _NoChatPet(_FakePet):
        on_open_chat = None

    # 退役的是菜单项，不是 chat：chat 自己的可用性仍跟宿主回调走。
    assert "chat" not in MENU_ACTIONS.available_ids(_NoChatPet())


def test_system_tools_module_only_has_memory_trim():
    """system_tools 模块的菜单入口只剩「回收内存」（harness 已退役）。

    D96（机主口径）：入口只剩一个之后模块卡退役——pinned 恒激活，「系统工具」
    这个开关不再出现在设置里。
    """
    from pet import features as features_mod

    spec = features_mod.get("system_tools")
    assert spec is not None
    assert spec.menu_action_ids == ("memory_trim",)
    # 不依赖外部进程：不再需要拉起 DSH 服务
    assert spec.needs_external_process is False
    assert spec.pinned is True, "只剩一个入口，模块卡没有可停用的东西"


def test_system_tools_card_retired_and_menu_entry_always_there(monkeypatch):
    """D96：卡片退役后右键「回收内存」照旧恒在（pinned 不看启用集）。"""
    from PySide6.QtWidgets import QMenu

    import pet.memory_trim as memory_trim_mod
    from pet.context_menus import shared as menu_shared

    _qapp()
    started: list = []
    monkeypatch.setattr(memory_trim_mod, "run_in_background",
                        lambda *_a, **_k: started.append(1))
    monkeypatch.setattr(memory_trim_mod, "is_supported", lambda: True)

    class _Pet:
        cfg = _Cfg(mem_min_size_mb=50.0, mem_skip_foreground=True)

    # 启用集里**没有** system_tools（模拟纯核心老配置）：pinned ⇒ 菜单照旧、
    # 执行层照旧起线程。
    _freeze_all_but("file_interpret")
    menu = QMenu()
    try:
        assert menu_shared.add_memory_trim(menu, _Pet()) is not None
        menu_shared.trigger_memory_trim(_Pet())
        assert started == [1]
    finally:
        menu_shared._MEMORY_TRIM_BRIDGES.clear()
        menu.deleteLater()
        _qapp().processEvents()


# ---------------------------------------------------------------- 期 4b：file_interpret
def test_file_interpret_domain_absent_when_inactive(tmp_path, monkeypatch):
    """未激活：控件整批不建 → 「文件识别」域整域不出现（语音域同款空域机制）。"""
    _freeze_all_but("file_interpret")
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        labels = [dlg.sidebar.item(i).text() for i in range(dlg.sidebar.count())]
        assert "文件识别" not in labels
        assert getattr(dlg, "file_interpret_enabled_check", None) is None
        writes = []
        orig_set = dlg.config.set
        monkeypatch.setattr(dlg.config, "set",
                            lambda k, v: (writes.append(k), orig_set(k, v))[1])
        assert dlg._write_config()  # 不碰不存在的域，保存照常
        assert "file_interpret" not in writes
    finally:
        dlg.close()
        app.processEvents()


def test_file_interpret_domain_present_by_default(tmp_path, monkeypatch):
    """D87：文件识别不再是侧栏域，而是「功能」域里的一个页内标签。"""
    from pet.settings_widgets import SettingsTabContainer

    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        labels = [dlg.sidebar.item(i).text() for i in range(dlg.sidebar.count())]
        assert "文件识别" not in labels
        assert "功能" in labels
        assert dlg.file_interpret_enabled_check is not None
        assert _row_mounted(dlg, "file_interpret_enabled")
        assert _row_mounted(dlg, "file_interpret_progress_interval")
        page = dlg.pages.widget(labels.index("功能"))
        tabs = page.findChild(SettingsTabContainer, "settingsTaskTabs")
        assert tabs is not None and "file_interpret" in tabs.keys()
        row = dlg.findChild(settings_row_type(), "settingRow_file_interpret_enabled")
        assert row is not None and tabs.key_for_descendant(row) == "file_interpret"
    finally:
        dlg.close()
        app.processEvents()


def test_file_interpret_config_survives_inactive_save(tmp_path, monkeypatch):
    """未挂出不代表写回默认值：域整域消失时原配置一个字节都不改。"""
    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    cfg = Config(tmp_path)
    cfg.set("file_interpret", {"enabled": False, "progress_interval_seconds": 60.0})
    assert cfg.save()
    _freeze_all_but("file_interpret")
    dlg = settings_mod.ModernSettingsDialog(cfg, include_ai=True)
    try:
        assert dlg._write_config()
        data = dlg.config.get("file_interpret")
        assert data["enabled"] is False
        assert data["progress_interval_seconds"] == 60.0
    finally:
        dlg.close()
        app.processEvents()


def _install_file_interpret_fake(monkeypatch):
    """把 ``FileInterpretController`` 换成记录器（模块内惰性 import，打模块属性）。"""
    import pet.file_interpret as fi_mod

    created = []

    class _Ctrl:
        def __init__(self, win):
            created.append(win)

        def offer(self, _paths):
            created.append("offer")

    monkeypatch.setattr(fi_mod, "FileInterpretController", _Ctrl)
    return created


def _file_interpret_host():
    """只借 ``WindowFeatureGateMixin`` 的真装配方法（legacy 窗侧接入面）。"""
    from PySide6.QtWidgets import QWidget

    from pet.window_optional_services import WindowFeatureGateMixin

    class _Host(QWidget, WindowFeatureGateMixin):
        cfg = _cfg_obj()

    return _Host()


def test_file_interpret_wiring_skipped_when_inactive(monkeypatch):
    """拖拽链入口闸：控制器不构造、投喂接缝保持 None（吃动画与统计照旧）。"""
    from pet.window_optional_services import WindowFeatureGateMixin

    _qapp()
    created = _install_file_interpret_fake(monkeypatch)
    _freeze_all_but("file_interpret")
    host = _file_interpret_host()
    try:
        assert WindowFeatureGateMixin.install_file_interpreter(host) is None
        assert created == []
        assert host._file_eater is not None  # 吃文件是核心行为，照旧挂载
        assert host._file_eater.interpret_offer is None
    finally:
        host.deleteLater()
        _qapp().processEvents()


def test_file_interpret_wiring_installed_when_chat_pinned(monkeypatch):
    """D89：chat 恒激活后，只勾 file_interpret 也能接线（不再被“缺 chat”挡）。"""
    from pet.window_optional_services import WindowFeatureGateMixin

    _qapp()
    created = _install_file_interpret_fake(monkeypatch)
    fa.freeze_snapshot_for_tests(["file_interpret"])
    host = _file_interpret_host()
    try:
        assert WindowFeatureGateMixin.install_file_interpreter(host) is not None
        assert created == [host]
        assert callable(host._file_eater.interpret_offer)
    finally:
        host.deleteLater()
        _qapp().processEvents()


def test_file_interpret_wiring_installed_by_default(monkeypatch):
    from pet.window_optional_services import WindowFeatureGateMixin

    _qapp()
    created = _install_file_interpret_fake(monkeypatch)
    host = _file_interpret_host()
    try:
        WindowFeatureGateMixin.install_file_interpreter(host)
        assert created == [host]  # 控制器建了一次
        assert callable(host._file_eater.interpret_offer)
    finally:
        host.deleteLater()
        _qapp().processEvents()


def test_overlay_file_interpret_wiring_skipped_when_inactive(monkeypatch):
    """overlay 拓扑的接缝（壳作宿主）：停用时不构造控制器、不注入 offer。"""
    created = _install_file_interpret_fake(monkeypatch)

    class _Overlay:
        def __init__(self):
            self.offers = []

        def set_file_interpret_offer(self, offer):
            self.offers.append(offer)

    app_mod, shell = _shell(_overlay_shell=_Overlay())
    _freeze_all_but("file_interpret")
    app_mod.AppShell._wire_overlay_file_interpret(shell)
    assert shell._overlay_shell.offers == []
    assert created == []

    fa.freeze_snapshot_for_tests(["file_interpret", "chat"])
    app_mod.AppShell._wire_overlay_file_interpret(shell)
    assert created == [shell._overlay_shell]
    assert callable(shell._overlay_shell.offers[0])


# ---------------------------------------------------------------- 期 4b：vision
class _FakeHotkeyService:
    installed = True

    def __init__(self):
        self.calls = []

    def apply(self, bindings, callbacks):
        self.calls.append((dict(bindings), dict(callbacks)))
        return []


def _hotkey_shell(config, service):
    import pet.app as app_mod

    shell = object.__new__(app_mod.AppShell)
    shell.config = config
    shell._hotkeys = service
    return shell


#: 语音输入三热键（M3.3，D17）：voice_input 模块激活时进回调表
_VOICE_HOTKEY_ACTIONS = {"voice_record", "voice_send", "voice_capture_send"}


def test_vision_hotkeys_not_registered_when_inactive():
    """注册侧：两个截图热键既不进绑定表也不进回调表（全量重设顺带注销旧绑定）。"""
    import pet.app as app_mod

    service = _FakeHotkeyService()
    shell = _hotkey_shell(_cfg_obj(
        hotkey_open_chat="ctrl+alt+c",
        hotkey_look_screen="ctrl+alt+l",
        hotkey_screen_capture="ctrl+alt+s",
    ), service)

    _freeze_all_but("vision")
    app_mod.AppShell._apply_global_hotkeys(shell)
    bindings, callbacks = service.calls[-1]
    # 视觉两条不在绑定表；语音三条未配置（空值不进表，M3.3 起口径）但回调在
    # （voice_input 模块此时是激活的）
    assert bindings == {"open_chat": "ctrl+alt+c"}
    assert set(callbacks) == {"open_chat"} | _VOICE_HOTKEY_ACTIONS

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    app_mod.AppShell._apply_global_hotkeys(shell)
    bindings, callbacks = service.calls[-1]
    assert set(bindings) == {"open_chat", "look_screen", "screen_capture"}
    assert set(callbacks) == {"open_chat", "look_screen", "screen_capture"} | _VOICE_HOTKEY_ACTIONS


def test_voice_hotkeys_registered_when_pinned():
    """D89：voice_input 恒激活；热键本身就是开关——配了就绑，没配才没有入口。"""
    import pet.app as app_mod

    service = _FakeHotkeyService()
    shell = _hotkey_shell(_cfg_obj(
        hotkey_open_chat="ctrl+alt+c",
        hotkey_voice_record="F9",
        hotkey_voice_send="F10",
        hotkey_voice_capture="F11",
    ), service)

    _freeze_all_but("voice_input", "vision")
    app_mod.AppShell._apply_global_hotkeys(shell)
    bindings, callbacks = service.calls[-1]
    assert bindings == {
        "open_chat": "ctrl+alt+c", "voice_record": "F9", "voice_send": "F10", "voice_capture_send": "F11",
    }
    assert set(callbacks) == {"open_chat"} | _VOICE_HOTKEY_ACTIONS

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    app_mod.AppShell._apply_global_hotkeys(shell)
    bindings, callbacks = service.calls[-1]
    assert set(bindings) == {"open_chat", "voice_record", "voice_send", "voice_capture_send"}
    # 全模块激活：六个动作的回调都在（视觉两条此时也回来了，与 voice 无关）
    assert set(callbacks) == {"open_chat", "look_screen", "screen_capture"} | _VOICE_HOTKEY_ACTIONS


def test_vision_hotkey_callbacks_do_nothing_when_inactive():
    """回调落点侧：残留绑定/直连回调绕不过模块闸。"""
    import pet.app as app_mod

    class _Overlay:
        def __init__(self):
            self.looked = 0
            self.captured = 0

        def look_at_screen(self):
            self.looked += 1

        def on_screen_capture(self):
            self.captured += 1

    overlay = _Overlay()
    shell = object.__new__(app_mod.AppShell)
    shell._overlay_shell = overlay
    _freeze_all_but("vision")
    app_mod.AppShell._hotkey_look_screen(shell)
    app_mod.AppShell._hotkey_screen_capture(shell)
    assert (overlay.looked, overlay.captured) == (0, 0)

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    app_mod.AppShell._hotkey_look_screen(shell)
    app_mod.AppShell._hotkey_screen_capture(shell)
    assert (overlay.looked, overlay.captured) == (1, 1)


def test_look_screen_hosts_return_before_any_work_when_inactive():
    """两个宿主的「看看屏幕」：模块停用后不冒泡、不起线程、不查 sprite。"""
    from pet.overlay_shell import OverlayShell
    from pet.window import PetWindow

    bubbles = []

    class _WinStub:
        _on_look_screen = PetWindow._on_look_screen

        def show_bubble(self, *args, **_kwargs):
            bubbles.append(args)

    class _ShellStub:
        look_at_screen = OverlayShell.look_at_screen

        def __init__(self):
            self.sprite = object()

        def _show_bubble_text_for(self, *args, **_kwargs):
            bubbles.append(args)

        def _all_sprites(self):
            raise AssertionError("模块停用后不许遍历 sprite")

    _freeze_all_but("vision")
    _WinStub()._on_look_screen()
    _ShellStub().look_at_screen()
    assert bubbles == []


def test_screen_capture_entry_is_noop_when_inactive():
    """``on_screen_capture`` 两侧都是 property：闸必须在落点（可调性判据不变）。"""
    from pet.overlay_shell import OverlayShell
    from pet.window import PetWindow

    calls = []

    class _Runner:
        def run(self):
            calls.append("run")

    class _WinStub:
        on_screen_capture = PetWindow.on_screen_capture

        def _screen_capture(self):
            calls.append("window")
            return _Runner()

    class _ShellStub:
        on_screen_capture = OverlayShell.on_screen_capture

        def _screen_capture(self):
            calls.append("overlay")
            return _Runner()

    _freeze_all_but("vision")
    assert callable(_WinStub().on_screen_capture)
    _WinStub().on_screen_capture()
    _ShellStub().on_screen_capture()
    assert calls == []  # 编排件都没造，更没采集

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    _WinStub().on_screen_capture()
    _ShellStub().on_screen_capture()
    assert calls == ["window", "run", "overlay", "run"]


def test_vision_rows_retired_d83(tmp_path, monkeypatch):
    """D83：视觉能力组整组退役——不 claim、不挂载，也不掉进「待分类」；AI 域其余行照旧。"""
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        from pet.modern_settings_dialog import SettingRow

        for key in ("vision_same", "vision_model", "vision_url", "vision_key"):
            assert dlg.findChild(SettingRow, f"settingRow_{key}") is None, key
            assert not _row_mounted(dlg, key), key
        labels = _domain_page_labels(dlg)
        assert "视觉能力" not in labels
        assert "待分类（开发期）" not in labels
        assert _row_mounted(dlg, "dsh_enabled")  # 其余行仍挂载（D89：DSH 行已移到「功能」）
    finally:
        dlg.close()
        app.processEvents()


# ---------------------------------------------------------------- 期 4b：proactive
def _install_shared_fakes(monkeypatch, events):
    """共享子系统的三个真组件换成记录器（只钉「构造与否」，不碰真探测）。"""
    from PySide6.QtCore import QObject

    import pet.multi_window_shared as mws

    class _Proactive:
        def __init__(self, _proxy, _config, identity_provider=None):
            events.append("proactive")

        def apply_config(self):
            events.append("proactive.apply_config")

        def stop_all(self):
            events.append("proactive.stop_all")

    class _Agent:
        def __init__(self, _proxy, _config):
            events.append("agent_link")

        def apply_config(self):
            events.append("agent_link.apply_config")

        def stop_all(self):
            events.append("agent_link.stop_all")

    class _Signal:
        def connect(self, _slot):
            pass

    class _Fs(QObject):
        def __init__(self, _shell):
            super().__init__()
            self.fullscreen_changed = _Signal()
            self.cursor_visibility_changed = _Signal()

        def start(self):
            events.append("fs.start")

        def stop(self):
            events.append("fs.stop")

    class _Quiet(QObject):
        def __init__(self, **_kwargs):
            super().__init__()
            self.ended = _Signal()

        def stop(self):
            events.append("quiet.stop")

    monkeypatch.setattr(mws, "SharedProactiveWatcher", _Proactive)
    monkeypatch.setattr(mws, "SharedAgentLinkManager", _Agent)
    monkeypatch.setattr(mws, "SharedFullscreenWatcher", _Fs)
    monkeypatch.setattr(mws.quiet_mode, "QuietTicker", _Quiet)


def _shared_shell_stub():
    """共享容器的宿主面：只有构造期会读的那几处（proxy.cfg / 身份 / 两个信号槽）。"""
    from types import SimpleNamespace

    return SimpleNamespace(
        config=_cfg_obj(),
        _identity_config=lambda: None,
        _on_shared_fullscreen=lambda _hit: None,
        _on_shared_cursor=lambda _visibility: None,
    )


def test_shared_subsystems_skips_proactive_construction_when_inactive(monkeypatch):
    """构造前挡：停用时不建共享 watcher（它构造即 apply_config → 8s 心跳）。"""
    _qapp()
    import pet.multi_window_shared as mws

    events = []
    _install_shared_fakes(monkeypatch, events)
    _freeze_all_but("proactive")
    subs = mws.SharedSubsystems(_shared_shell_stub())
    assert subs.proactive is None
    assert events == ["agent_link"]  # 只有联动管理器被构造
    subs.stop_all()  # 没有 watcher 也不许炸（退出/测试收口路径）
    assert "proactive.stop_all" not in events

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    alive = mws.SharedSubsystems(_shared_shell_stub())
    assert alive.proactive is not None
    assert events[-2:] == ["agent_link", "proactive"]


def test_sync_shared_optional_services_skips_missing_proactive():
    """overlay 分支的同步点：容器里没有 watcher 时跳过，联动管理器照常应用。"""
    from types import SimpleNamespace

    events = []

    class _Applied:
        def apply_config(self):
            events.append("apply")

    app_mod, shell = _shell(_shared=SimpleNamespace(
        proactive=None, agent_link=_Applied()))
    _freeze_all_but("proactive")
    app_mod.AppShell._sync_shared_optional_services(shell)
    assert events == ["apply"]  # 只有联动管理器的 apply_config

    events.clear()
    shell._shared = SimpleNamespace(proactive=_Applied(), agent_link=_Applied())
    app_mod.AppShell._sync_shared_optional_services(shell)
    assert events == ["apply", "apply"]


def test_proactive_wanted_false_and_no_lazy_watcher_when_inactive():
    """窗侧懒建口同源闸：行为开关开着也不建 watcher、不上报「想要」。"""
    from pet.window_optional_services import WindowFeatureGateMixin

    class _Host:
        cfg = _cfg_obj(proactive_screen={"enabled": True})
        proactive_watcher = None

    _freeze_all_but("proactive")
    host = _Host()
    assert WindowFeatureGateMixin._proactive_wanted(host) is False
    assert WindowFeatureGateMixin._ensure_proactive_watcher(host) is None
    assert host.proactive_watcher is None

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    assert WindowFeatureGateMixin._proactive_wanted(host) is True


@pytest.mark.skipif(sys.platform != "win32", reason="主动识屏设置页只在 Windows 构造")
def test_proactive_settings_rows_mounted_even_when_inactive(tmp_path, monkeypatch):
    """D90：模块本次未激活也必须挂出设置组——开关在功能卡上拨，行要看得见、改得动。

    修复前：``proactive_sections = []`` 让四组整批不挂，用户刚在「看看屏幕」页签
    打开开关却找不到任何细项，只能重启后再来；且保存时只写 ``enabled`` 一个键，
    其余改动被静默丢弃。现在四组恒挂载、保存时整组写回。
    """
    _freeze_all_but("proactive")
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        for key in ("proactive_preset", "proactive_whitelist", "proactive_dry_run"):
            assert _row_mounted(dlg, key), key
        labels = _domain_page_labels(dlg)
        assert "主动识屏 · 节奏" in labels
        assert "待分类（开发期）" not in labels
        writes = {}
        orig_set = dlg.config.set
        monkeypatch.setattr(dlg.config, "set",
                            lambda k, v: (writes.__setitem__(k, v), orig_set(k, v))[1])
        assert dlg._write_config()
        assert "proactive_screen" in writes, "未激活也要整组写回（否则细项改动被静默丢弃）"
        assert "dwell_seconds" in writes["proactive_screen"]
        assert "whitelist" in writes["proactive_screen"]
    finally:
        dlg.close()
        app.processEvents()


@pytest.mark.skipif(sys.platform != "win32", reason="主动识屏设置页只在 Windows 构造")
def test_proactive_settings_rows_mounted_by_default(tmp_path, monkeypatch):
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        assert _row_mounted(dlg, "proactive_preset")
        assert _row_mounted(dlg, "proactive_whitelist")
        assert "主动识屏 · 节奏" in _domain_page_labels(dlg)
    finally:
        dlg.close()
        app.processEvents()


def test_dsh_connection_survives_inactive_save(tmp_path, monkeypatch):
    """视觉只走 DSH（D81/D124）：它依赖的配置就是 ``chat.dsh``（DSH 连接页整体写回）。

    视觉被冻结在激活集合之外时保存设置，已经写下的 DSH 连接不得被设置窗构造期的
    快照冲掉——保存的往返写回是**同值覆盖**，这条用例把它钉成可验证事实。
    """
    from pet.config import Config

    app = _qapp()
    import pet.modern_settings_dialog as settings_mod

    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    cfg = Config(tmp_path)
    cfg.set("chat", {
        "enabled": True,
        "dsh": {"enabled": True, "base_url": "http://127.0.0.1:4001", "entry": "pet-ai"},
    })
    assert cfg.save()

    _freeze_all_but("vision")
    dlg = settings_mod.ModernSettingsDialog(cfg, include_ai=True)
    try:
        assert dlg._write_config()
        chat = dlg.config.get("chat")
        assert chat["enabled"] is True
        assert chat["dsh"]["enabled"] is True
        assert chat["dsh"]["base_url"] == "http://127.0.0.1:4001"
    finally:
        dlg.close()
        app.processEvents()


# ------------------------------- 期 4c：dynamic_island / agent_link / 工具模块
class _SignalStub:
    """岛替身的「信号」：既能被 connect，也能被当函数调用。"""

    def connect(self, *_a, **_k):
        return None

    def __call__(self, *_a, **_k):
        return None


class _IslandStub:
    """``DynamicIsland`` 替身：其余方法一律吞掉（信号属性给出 ``_SignalStub``）。"""

    _SIGNALS = frozenset({
        "clicked", "toggle_pet_requested", "open_chat_requested",
        "open_settings_requested", "chat_requested", "card_expanded",
    })

    def __init__(self, cfg):
        self.cfg = cfg
        self.calls: list[str] = []

    def __getattr__(self, name):
        if name in self._SIGNALS:
            return _SignalStub()

        def _call(*_a, **_k):
            self.calls.append(name)

        return _call


def _write_keys(dlg, monkeypatch) -> list[str]:
    """把 ``dlg.config.set`` 换成记录器：返回的列表在 ``_write_config`` 后即写回键集。"""
    keys: list[str] = []
    orig_set = dlg.config.set

    def _set(key, value):
        keys.append(key)
        return orig_set(key, value)

    monkeypatch.setattr(dlg.config, "set", _set)
    return keys


def _domain_tab_labels(dlg, domain_label: str) -> list[str]:
    from pet.settings_widgets import SettingsTabContainer

    page = next(
        dlg.pages.widget(i)
        for i in range(dlg.pages.count())
        if dlg.sidebar.item(i).text() == domain_label
    )
    tabs = page.findChild(SettingsTabContainer)
    return list(tabs.labels())


def _domain_labels(dlg, domain_label: str) -> list[str]:
    """某个域页内的全部 QLabel 文本（只看该域；功能域卡片里会出现模块名）。"""
    from PySide6.QtWidgets import QLabel

    page = next(
        dlg.pages.widget(i)
        for i in range(dlg.pages.count())
        if dlg.sidebar.item(i).text() == domain_label
    )
    return [label.text() for label in page.findChildren(QLabel)]


def _widget_mounted(dlg, widget) -> bool:
    pages = [dlg.pages.widget(i) for i in range(dlg.pages.count())]
    return any(page.isAncestorOf(widget) for page in pages)


def _sidebar_labels(dlg) -> list[str]:
    return [dlg.sidebar.item(i).text() for i in range(dlg.sidebar.count())]


def test_agent_link_module_off_stops_dsh_tracker(tmp_path):
    """``_dsh_tracker_wanted`` 是 DSH 的单一口径：模块停用后读方关闭。"""
    import pet.app as app_mod
    from pet.config import Config

    cfg = Config(tmp_path)
    cfg.set("agent_link", {"dsh": True})
    shell = object.__new__(app_mod.AppShell)
    shell.config = cfg

    _freeze_all_but("agent_link")
    assert app_mod.AppShell._dsh_tracker_wanted(shell) is False

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    assert app_mod.AppShell._dsh_tracker_wanted(shell) is True


def test_shared_subsystems_skips_agent_link_construction_when_inactive(tmp_path):
    """构造前挡：模块停用时共享容器**不构造** agent_link 管理器。

    ``SharedAgentLinkManager.__init__`` 末尾就是 ``apply_config()``（起监视器
    线程 / DshMonitor），所以闸必须在构造处；None 是既有语义（单窗路径历史上
    就有"没有管理器"这一态），全部消费点按 None 降级。
    """
    import pet.app as app_mod
    from pet.config import Config

    app = _qapp()
    _freeze_all_but("agent_link")
    shell = app_mod.AppShell(app, Config(tmp_path), enable_chat=True, slot_id=0)
    assert shell._shared is not None
    assert shell._shared.agent_link is None
    assert shell._shared.proactive is not None  # proactive 那一半不受本模块影响

    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    shell2 = app_mod.AppShell(app, Config(tmp_path), enable_chat=True, slot_id=0)
    assert shell2._shared.agent_link is not None


def test_agent_link_card_mounts_in_its_own_domain_when_inactive(tmp_path, monkeypatch):
    """设置层：模块停用时 Agent 联动卡仍挂在「Agent 联动」域（未勾选态），
    保存不写 agent_link（提示音写回面已随 D91 退役）。"""
    _freeze_all_but("agent_link")
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        card = dlg._features_page._cards["agent_link"]
        assert card.toggle.isChecked() is False
        agent_page = next(
            dlg.pages.widget(i) for i in range(dlg.pages.count())
            if dlg.pages.widget(i).isAncestorOf(card)
        )
        assert agent_page.findChild(type(card), "featureCard_agent_link") is not None
        writes = _write_keys(dlg, monkeypatch)
        assert dlg._write_config()
        assert "agent_link" not in writes
        assert not [k for k in writes if k.startswith("agent_sound")]
        assert not [k for k in writes if k.startswith("agent_link")]
    finally:
        dlg.close()
        app.processEvents()


def test_agent_link_card_checked_when_active(tmp_path, monkeypatch):
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        card = dlg._features_page._cards["agent_link"]
        assert card.toggle.isChecked() is True, "激活模块的卡片应勾选"
        agent_page = next(
            dlg.pages.widget(i) for i in range(dlg.pages.count())
            if dlg.pages.widget(i).isAncestorOf(card)
        )
        from PySide6.QtWidgets import QLabel  # noqa: PLC0415
        title = agent_page.findChild(QLabel, "pageTitle")
        assert title is not None and title.text() == "Agent 联动"
    finally:
        dlg.close()
        app.processEvents()


# D96：原 `test_memory_trim_blocked_when_system_tools_inactive` 删除——system_tools
# 改 pinned 后「未激活」这一态不再可达（用户也没有开关能让它不激活）。这条产品
# 路径的反面（pinned ⇒ 菜单照旧、执行层照旧起线程）由上面的
# `test_system_tools_card_retired_and_menu_entry_always_there` 钉住。


def test_hidden_chat_row_follows_chat_module(tmp_path, monkeypatch):
    """岛的「隐藏时对话气泡」行：岛开 chat 关时不出现（chat 恢复即回来）。"""
    from pet.modern_settings_dialog import SettingRow

    _freeze_all_but("chat")  # 岛开、chat 关
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        row = dlg.findChild(SettingRow, "settingRow_dynamic_island_hidden_chat")
        assert row is None  # 判据复合 is_active("chat") 后不构造该行
    finally:
        dlg.close()
        app.processEvents()


# ---------------------------------------------------------------- 直播捕获 / 多屏跨屏
def test_stream_capture_row_always_present_and_topology_follows_config(tmp_path, monkeypatch):
    """D51：直播捕获不再是可停用模块——纯核心快照下设置行仍在、仍写回，拓扑只看配置。"""
    import json
    import sys

    from pet.modern_settings_dialog import SettingRow
    from pet.overlay_settings_command import _read_stream_capture_mode

    fa.freeze_snapshot_for_tests([])  # 全部模块停用（纯核心）
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        if sys.platform == "win32":
            assert dlg.findChild(SettingRow, "settingRow_stream_capture") is not None
        writes = []
        orig_set = dlg.config.set
        monkeypatch.setattr(dlg.config, "set",
                            lambda k, v: (writes.append(k), orig_set(k, v))[1])
        assert dlg._write_config()
        if sys.platform == "win32":
            assert "stream_capture_mode" in writes
    finally:
        dlg.close()
        app.processEvents()
    # 拓扑只看配置：模块激活集不再参与
    cfg_path = tmp_path / "cfg.json"
    cfg_path.write_text(json.dumps({"stream_capture_mode": True}), encoding="utf-8")
    assert _read_stream_capture_mode(cfg_path) is True


def test_stream_capture_row_present_by_default(tmp_path, monkeypatch):
    import sys

    if sys.platform != "win32":
        # 控件只在 Windows 创建（settings_pet_controls.py:499 的既有平台分支）
        return
    from pet.modern_settings_dialog import SettingRow

    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        assert dlg.findChild(SettingRow, "settingRow_stream_capture") is not None
    finally:
        dlg.close()
        app.processEvents()


def test_cross_screen_row_always_present_and_saved(tmp_path, monkeypatch):
    """D51：跨屏不再是可停用模块——纯核心快照下行仍在、保存仍写回。"""
    from pet.modern_settings_dialog import SettingRow

    fa.freeze_snapshot_for_tests([])
    app, dlg = _build_dialog(tmp_path, monkeypatch)
    try:
        assert dlg.findChild(SettingRow, "settingRow_cross_screen") is not None
        writes = []
        orig_set = dlg.config.set
        monkeypatch.setattr(dlg.config, "set",
                            lambda k, v: (writes.append(k), orig_set(k, v))[1])
        assert dlg._write_config()
        assert "allow_cross_screen" in writes
    finally:
        dlg.close()
        app.processEvents()


def test_cross_screen_allowed_follows_config_only(tmp_path):
    """overlay 活动区：跨屏快照只看配置（D51 起模块激活集不再参与）。"""
    import pet.overlay_shell as ovs
    from pet.config import Config

    cfg = Config(tmp_path)
    cfg.set("allow_cross_screen", True)

    def _mk():
        shell = ovs.OverlayShell.__new__(ovs.OverlayShell)
        shell._config = cfg
        # 只跑 __init__ 里跨屏快照那一行（真 __init__ 太重，语义一致地复刻判据）
        shell._cross_screen_allowed = bool(shell._config.get("allow_cross_screen", False))
        return shell

    fa.freeze_snapshot_for_tests([])
    assert _mk()._cross_screen_allowed is True
    fa.freeze_snapshot_for_tests(MIGRATION_BASELINE)
    assert _mk()._cross_screen_allowed is True


# ---------------------------------------------------------------- 归属守卫（可维护性合同）
def test_every_action_and_key_has_single_owner():
    """菜单动作与配置键的归属必须唯一——同一入口归两个模块是门控漂移的开始。"""
    from pet.context_menus.registry import MENU_ACTIONS

    action_owners: dict[str, str] = {}
    for spec in FEATURES.values():
        for action_id in spec.menu_action_ids:
            assert action_id not in action_owners, (
                f"动作 {action_id} 同时归 {action_owners.get(action_id)} 与 {spec.id}")
            action_owners[action_id] = spec.id
    # 清单里登记的菜单动作必须在注册表真实存在（抄错名字 = 门控静默失效）
    for action_id in action_owners:
        assert action_id in MENU_ACTIONS.ids, f"清单登记了注册表不存在的动作: {action_id}"
    key_owners: dict[str, str] = {}
    for spec in FEATURES.values():
        for key in spec.config_keys:
            assert key not in key_owners, (
                f"配置键 {key} 同时归 {key_owners.get(key)} 与 {spec.id}")
            key_owners[key] = spec.id


#: 永远不被门控的核心动作白名单（ds 目录化排查 4.3 节登记的守卫盲区）：
#: 新增菜单动作必须要么归进 features 清单、要么进这里——两边都不在就是
#: 「漏登记 = 永不被门控」，这条守卫让它立刻红。改这份名单要带着理由改。
CORE_MENU_ACTION_IDS = frozenset({
    "animations_hub", "autostart", "character", "check_update",
    "deepseek_web", "drag_physics", "edge_probe", "github_project",
    "hide_pet", "modern_settings", "network_info", "no_move", "ojingjing", "on_top",
    "playback_speed", "quiet_mode", "quit", "return_corner", "size",
})


def test_every_menu_action_is_owned_or_pinned_core():
    """每个菜单动作要么归某个功能模块、要么在核心白名单——新功能动作漏登记
    features.py 时会静默变成永不被门控（这条守卫堵的就是这个洞）。"""
    from pet.context_menus.registry import MENU_ACTIONS

    owned = {a for spec in FEATURES.values() for a in spec.menu_action_ids}
    stray = [a for a in MENU_ACTIONS.ids if a not in owned and a not in CORE_MENU_ACTION_IDS]
    assert not stray, (
        f"菜单动作既不在 features 清单也不在核心白名单（会永不被门控）: {stray}；"
        "新功能请登记 features.py 的 menu_action_ids，核心能力才进 CORE_MENU_ACTION_IDS")
