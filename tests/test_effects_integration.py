# -*- coding: utf-8 -*-
"""边缘探头在右键菜单与设置页中的集成测试。"""
from __future__ import annotations

from PySide6.QtCore import QRect
from PySide6.QtGui import QPixmap
from PySide6.QtWidgets import QApplication, QMenu

from pet.config import Config
from pet.context_menu import populate_context_menu
from pet.modern_settings_dialog import ModernSettingsDialog
from pet.window_optional_services import WindowFeatureGateMixin


def _qapp():
    return QApplication.instance() or QApplication([])


class _Config:
    def __init__(self):
        self.values = {
            "context_menu_layout": None,
            "context_menu_appearance": {"theme": "light"},
            "character": "shenshen",
            "on_top": True,
            "edge_probe_enabled": False,
        }

    def get(self, key, default=None):
        return self.values.get(key, default)

    def set(self, key, value):
        self.values[key] = value

    def save(self):
        return None


class _Pet:
    def __init__(self):
        self.cfg = _Config()
        self.on_open_chat = lambda self: None
        self.on_look_screen = lambda self: None
        self.on_check_update = lambda self: None
        self.on_open_modern_settings = lambda self: None
        self.idles = ["idle"]
        self.turns = moves = clicks = acts = []
        self.playback_speed = self.scale = 1.0
        self.drag_physics = self.no_move = self.mouse_through = False
        self.edge_toggles = []

    def icon_pixmap(self, size=64):
        pixmap = QPixmap(size, size)
        pixmap.fill()
        return pixmap

    def set_edge_probe_enabled(self, enabled):
        self.edge_toggles.append(bool(enabled))
        self.cfg.values["edge_probe_enabled"] = bool(enabled)

    def __getattr__(self, name):
        return lambda *args, **kwargs: None


def _find_action(menu, text):
    return next(action for action in menu.actions() if action.text() == text)


def test_modern_menu_has_edge_probe_in_pet_controls():
    app = _qapp()
    menu = QMenu()
    pet = _Pet()
    populate_context_menu(menu, pet)
    controls = next(action.menu() for action in menu.actions() if action.text() == "桌宠控制")
    edge = _find_action(controls, "边缘探头")
    assert edge.isCheckable()
    assert not edge.isChecked()
    edge.setChecked(True)
    assert pet.edge_toggles == [True]
    menu.close()
    app.processEvents()


def test_settings_dialog_has_effect_toggles_and_writes_config(tmp_path, monkeypatch):
    app = _qapp()
    # 该用例只验证设置写回，不验证音频预热；在 Windows headless CI 上触发
    # QSoundEffect 异步加载的 processEvents 可能产生 access violation。
    monkeypatch.setattr(
        "pet.modern_settings_dialog.warm_click_sound_effects",
        lambda *args, **kwargs: None,
    )
    cfg = Config(tmp_path)
    dialog = ModernSettingsDialog(cfg, include_ai=False)
    assert dialog.edge_probe_check is not None
    dialog.edge_probe_check.setChecked(True)
    assert dialog._write_config() is True
    cfg.reload()  # #271：写盘走路由视图另建的主配置，传入对象需重读才可见
    assert cfg.get("edge_probe_enabled") is True
    dialog.reject()
    app.processEvents()


class _ActiveProbe:
    active = True
    clicked = 0

    def on_clicked(self):
        self.clicked += 1


class _FilterHost(WindowFeatureGateMixin):
    idles = ["idle"]
    turns = ["turn"]

    def __init__(self):
        self._edge_probe = _ActiveProbe()

    def _pick(self, pool):
        return pool[0]


def test_effect_filter_switch_restricts_probe_session_to_idle_turn():
    from pet.window_optional_services import WindowFeatureGateMixin

    host = _FilterHost()
    assert host._effects_filter_switch("turn") == "turn"
    assert host._effects_filter_switch("idle") == "idle"
    assert host._effects_filter_switch("click") == "idle"
    assert host._effects_consume_click() is True
    assert host._edge_probe.clicked == 1
    assert host._effects_probe_active() is True
    assert host._effects_skip_turn_facing() is True


def test_real_window_move_blocked_during_edge_probe(tmp_path, monkeypatch):
    """回归：边缘探头会话期间自动/手动移动都不得建立位移计划。

    之前 _try_move 不检查探头状态：掷骰掷中移动（或右键菜单手动触发）时，
    移动动画被 _effects_filter_switch 降级为待机且 _switch 返回 True，于是
    移动计划照常建立，窗口挂着探头姿态被平移出屏幕边缘。
    """
    from tests.pet_window_fakes import FakeLibrary

    from pet.edge_probe import OFF, PEEKING
    from pet.window import PetWindow

    class _Scr:
        def availableGeometry(self):
            return QRect(0, 0, 1920, 1080)

        def devicePixelRatio(self):
            return 1.0

    app = _qapp()
    cfg = Config(tmp_path)
    cfg.set("auto_hide_fullscreen", False)
    cfg.set("collision_enabled", False)
    cfg.set("edge_probe_enabled", True)
    win = PetWindow(FakeLibrary(), cfg)
    try:
        assert win.moves, "FakeLibrary 应提供移动动画"
        monkeypatch.setattr(win, "_screen_available", lambda: _Scr())
        win.facing = "right"
        win.move(400, 300)
        win._edge_probe._mode = PEEKING  # 探头稳态（直接置位，跳过进入过渡）

        # 自动掷骰路径：必须直接拒绝，不建位移计划。
        assert win._try_move() is False
        assert win._move_plan is None
        assert not win._move_timer.isActive()
        # 手动触发（右键菜单“移动”）同样不得位移。
        win._trigger_move(win.moves[0])
        assert win._move_plan is None
        assert not win._move_timer.isActive()

        # 退出探头会话后移动恢复可用（正向对照，证明上面是闸门拦的，
        # 而非环境本身放不下）。
        win._edge_probe._mode = OFF
        win._edge_probe._side = None
        assert win._try_move() is True
        assert win._move_plan is not None
        win._cancel_move()
    finally:
        win.close()
        app.processEvents()
