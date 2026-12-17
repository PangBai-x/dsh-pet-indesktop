# -*- coding: utf-8 -*-
"""Phase 4.1b 窗口能力 parity offscreen 单测（QT_QPA_PLATFORM=offscreen 可跑）。

每条对应一条「旧语义 = 新行为」（pet/window.py / pet/window_screen.py）：
- FullscreenWatcher：全屏探测翻转、配置门关停即恢复、探针异常不翻转；
- OverlayShell：on_top 应用与持久化、全屏隐藏/恢复（含穿透档）、拖拽滞留冲刷、
  runtime 避让标记写/更新/删除、托盘显隐。

whale.10：「光标隐藏时自动穿透」整体退役——光标探测去抖、自动穿透收敛、
``_converge_pending`` 待办与 grab 收尾补做等用例随功能一并删除。

纪律：探测函数注入假探针；同步直调 handler，不 sleep 赌时序。
"""
from __future__ import annotations

import json
import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from pathlib import Path

from PySide6.QtCore import QObject, QPointF, QRect, Qt, Signal
from PySide6.QtGui import QGuiApplication
from PySide6.QtWidgets import QApplication

from pet.overlay_peripherals import FullscreenWatcher
from pet.overlay_shell import OverlayShell

app = QApplication.instance() or QApplication([])


# ---------------------------------------------------------------- 假件
class FakeScreen(QObject):
    geometryChanged = Signal(QRect)
    availableGeometryChanged = Signal(QRect)
    refreshRateChanged = Signal(float)

    def __init__(self, geo, avail, *, dpr=1.0, refresh=60.0):
        super().__init__()
        self._geo = QRect(*geo)
        self._avail = QRect(*avail)
        self._dpr = float(dpr)
        self._refresh = float(refresh)

    def geometry(self):
        return QRect(self._geo)

    def availableGeometry(self):
        return QRect(self._avail)

    def devicePixelRatio(self):
        return self._dpr

    def refreshRate(self):
        return self._refresh

    def set_refresh(self, rate):
        """同分辨率下切刷新率（60↔165/180）：触发 refreshRateChanged。"""
        self._refresh = float(rate)
        self.refreshRateChanged.emit(self._refresh)


class CapSprite:
    SIZE = (120, 80)

    def __init__(self, lib, pos, scale):
        self.lib = lib
        self.pos = QPointF(pos)
        self.scale = scale
        self.home_screen = None
        self.interaction_state = "normal"
        self.dragging = False

    def rect(self):
        return QRect(int(self.pos.x()), int(self.pos.y()), *self.SIZE)

    def body_rect(self):
        r = self.rect()
        return QRect(r.x() + 10, r.y() + 10, r.width() - 20, r.height() - 20)

    def set_dpr(self, dpr):
        pass

    def set_bounds(self, bounds):
        pass

    def set_clamp_rects(self, rects):
        self.clamp_rects = None if rects is None else tuple(rects)

    def set_pos(self, pos):
        self.pos = QPointF(pos)

    def advance(self, dt):
        return None

    def paint(self, painter):
        pass

    def alpha_at(self, local):
        return 0

    def on_release(self, pos):
        pass


class CapLibrary:
    def __init__(self):
        self.manifest = {}
        self.folder_map = {}
        self.folder_files = {}

    def names(self):
        return []

    def stop_all_clips(self):
        pass

    def pause_warm(self):
        pass


class CapConfig:
    """假配置面 = 生产里的 ``instance.config``（overlay 拓扑下即 SlotRoutedConfig）。

    每宠键的**真值在槽档案里**（规范 §五「唯一归属表」）：构造与 ``set`` 都把每宠键
    写进 ``config-slot-0.json``，全局键留在内存里。旧版把每宠键只塞进这个内存字典、
    由壳体回读的做法随契约作废——那样档案永远为空，读端只好回落默认值。
    """

    def __init__(self, tmp_path: Path, values=None):
        self._values = dict(values or {})
        self.dir = tmp_path
        self.instance_id = ""
        self.saved = 0
        self._write_slot_values(self._values)
        # 全新安装默认无桌宠；既有壳测试夹具显式落 slot0 活跃（显式空/坏文件测试
        # 先写盘，这里只在文件缺失时补种，不会覆盖它们的场景）。
        from pet import pet_profiles
        if not pet_profiles.active_set_path(self.dir).exists():
            pet_profiles.save_active_set(self.dir, [0])

    def _write_slot_values(self, values) -> None:
        from pet import pet_profiles

        per_pet = {key: value for key, value in values.items()
                   if key in pet_profiles.PER_PET_KEYS}
        if not per_pet:
            return
        result = pet_profiles.write_profile_settings(self.dir, 0, per_pet)
        if not result.ok:  # 假配置自己写不进去 = 测试前提没成立，别让用例默默跑在默认值上
            raise AssertionError(f"CapConfig 每宠键落档失败：{result}")

    def get(self, key, default=None):
        return self._values.get(key, default)

    def set(self, key, value):
        self._values[key] = value
        self._write_slot_values({key: value})

    def save(self):
        self.saved += 1


class CapInstance:
    def __init__(self, config):
        self.config = config

    def _create_library(self, character_id):
        return CapLibrary()


def _make_shell(tmp_path, config_values=None, screen=None):
    config = CapConfig(tmp_path, config_values)
    instance = CapInstance(config)
    screen = screen or FakeScreen((0, 0, 1920, 1080), (0, 0, 1920, 1040))
    shell = OverlayShell(
        app, instance, screen=screen,
        sprite_factory=lambda lib, pos, scale: CapSprite(lib, pos, scale))
    return shell


def _markers(config_dir: Path):
    return list(config_dir.glob("pet-runtime-v2-*.json"))


# ---------------------------------------------------------------- watcher 单元
def test_watcher_fullscreen_flip_and_gate():
    state = {"hit": False}
    w = FullscreenWatcher(fullscreen_probe=lambda: state["hit"])
    hits = []
    w.fullscreen_changed.connect(hits.append)
    w.set_fullscreen_enabled(True)
    state["hit"] = True
    w._poll_fullscreen()
    assert hits == [True]
    state["hit"] = False
    w._poll_fullscreen()
    assert hits == [True, False]
    # 配置门：开着时被隐藏（hit=True），关门 → 立即恢复 False 并停表
    state["hit"] = True
    w._poll_fullscreen()
    assert hits[-1] is True
    w.set_fullscreen_enabled(False)
    assert hits[-1] is False
    assert not w._fs_timer.isActive()
    w.stop()



def test_watcher_probe_exception_keeps_state():
    calls = {"n": 0}

    def flaky():
        calls["n"] += 1
        if calls["n"] == 1:
            return True
        raise RuntimeError("probe boom")

    w = FullscreenWatcher(fullscreen_probe=flaky)
    hits = []
    w.fullscreen_changed.connect(hits.append)
    w.set_fullscreen_enabled(True)
    w._poll_fullscreen()
    w._poll_fullscreen()             # 异常：不翻转
    assert hits == [True]
    assert w._fs_last is True
    w.stop()


# ---------------------------------------------------------------- shell 能力
def test_on_top_applied_from_config_and_persisted(tmp_path):
    shell = _make_shell(tmp_path, {"on_top": False})
    flags = shell.overlay.windowFlags()
    assert not (flags & Qt.WindowType.WindowStaysOnTopHint)
    shell.set_on_top(True)
    assert shell.overlay.windowFlags() & Qt.WindowType.WindowStaysOnTopHint
    assert shell._config.get("on_top") is True
    assert shell._config.saved >= 1
    shell._delete_runtime_marker()










class _RecordingThroughController:
    """记录 set_drag_active 调用的假穿透控制器（真控制器是 Win32/平台边界）。"""

    def __init__(self):
        self.drag_states: list[bool] = []

    def set_drag_active(self, active):
        self.drag_states.append(bool(active))

    def resume(self):
        pass

    def stop(self):
        pass


def test_end_drag_finishes_the_grab_through_the_existing_protocol(tmp_path):
    """屏事件收尾 grab（``_end_drag``）必须走既有 grab 收尾协议。

    旧实现自己清 ``_mouse_grab``/``_press_global`` 就返回：不清 click-only /
    拖拽提交旗标、不 ``set_drag_active(False)``，残留旗标会让下一次点击误判为
    「拖拽中」，穿透与拖拽态一起错乱。
    """
    shell = _make_shell(tmp_path, {"mouse_through": False})
    try:
        overlay = shell.overlay
        sprite = shell.sprite
        released: list = []
        sprite.on_release = released.append
        controller = _RecordingThroughController()
        overlay._input_controller = controller
        # 在途会话（混装形态：两个旗标都占着——旧实现两个都不清）
        overlay._mouse_grab = sprite
        overlay._press_click_only = True
        overlay._drag_committed = True
        overlay._press_global = QPointF(10, 10).toPoint()

        shell._end_drag()

        assert released == [QPointF(sprite.pos)]        # 按当前位置松手，且只松一次
        assert overlay._mouse_grab is None
        assert overlay._press_click_only is False       # 旧实现不清
        assert overlay._drag_committed is False         # 旧实现不清
        assert overlay._press_global is None
        assert controller.drag_states == [False]        # 旧实现不调
    finally:
        shell._delete_runtime_marker()


def test_end_drag_without_a_grab_touches_nothing(tmp_path):
    """没有在途会话：``_end_drag`` 不产生任何收尾副作用（幂等入口）。"""
    shell = _make_shell(tmp_path, {"mouse_through": False})
    try:
        overlay = shell.overlay
        released: list = []
        shell.sprite.on_release = released.append
        controller = _RecordingThroughController()
        overlay._input_controller = controller

        shell._end_drag()
        shell._end_drag()

        assert released == []
        assert controller.drag_states == []
    finally:
        shell._delete_runtime_marker()



def test_fullscreen_hides_and_restores(tmp_path):
    shell = _make_shell(tmp_path, {"auto_hide_fullscreen": True})
    shell.overlay.show()
    shell._on_fullscreen_changed(True)
    assert shell._auto_hidden is True
    assert not shell.overlay.isVisible()
    shell._on_fullscreen_changed(False)
    assert shell._auto_hidden is False
    assert shell.overlay.isVisible()
    shell.overlay.close()
    shell._delete_runtime_marker()


def test_refresh_settings_syncs_auto_hide_fullscreen(tmp_path):
    """4.4.62 回归：刷新设置必须同步 ``_auto_hide_fullscreen``。

    旧实现只刷新穿透侧，运行期关掉「全屏时自动隐藏」后回调仍按旧值走隐藏，
    全屏穿透永远不生效。
    """
    shell = _make_shell(tmp_path, {
        "auto_hide_fullscreen": True, "fullscreen_passthrough": False})
    try:
        assert shell._auto_hide_fullscreen is True
        shell.overlay.show()
        shell._config.set("auto_hide_fullscreen", False)
        shell._config.set("fullscreen_passthrough", True)
        shell.refresh_settings()

        assert shell._auto_hide_fullscreen is False
        assert shell._fullscreen_passthrough is True
        assert shell._watcher._fs_timer.isActive(), "穿透档必须启用全屏探测"

        # 已全屏：按新口径走穿透（不隐藏、整窗穿透），而不是旧值的隐藏
        shell._watcher._fs_last = True
        shell._on_fullscreen_changed(True)
        assert shell._auto_hidden is False
        assert shell._auto_fullscreen_passthrough is True
        assert shell.overlay.mouse_through is True
    finally:
        shell.overlay.close()
        shell._delete_runtime_marker()


def test_fullscreen_hidden_stays_when_config_off(tmp_path):
    shell = _make_shell(tmp_path, {"auto_hide_fullscreen": False})
    # 配置关 → watcher 全屏门未启用（计时器未开）
    assert not shell._watcher._fs_timer.isActive()
    shell._delete_runtime_marker()


def test_runtime_marker_lifecycle(tmp_path):
    shell = _make_shell(tmp_path)
    shell.start()
    markers = _markers(tmp_path)
    assert len(markers) == 1
    data = json.loads(markers[0].read_text(encoding="utf-8"))
    body = shell.sprite.body_rect()
    origin = shell.overlay.geometry().topLeft()
    assert (data["x"], data["y"]) == (origin.x() + body.x(), origin.y() + body.y())
    assert (data["w"], data["h"]) == (body.width(), body.height())
    # 移动 → 节流后更新
    shell.sprite.set_pos(QPointF(500, 400))
    shell._last_marker_write = 0.0
    shell._on_main_sprite_moved(shell.sprite)
    data2 = json.loads(markers[0].read_text(encoding="utf-8"))
    assert (data2["x"], data2["y"]) == (origin.x() + 500 + 10, origin.y() + 400 + 10)
    shell.stop()
    assert _markers(tmp_path) == []


def test_tray_toggle_visibility(tmp_path):
    shell = _make_shell(tmp_path)
    shell.overlay.show()
    shell._toggle_pet_visible()
    assert not shell.overlay.isVisible()
    shell._toggle_pet_visible()
    assert shell.overlay.isVisible()
    shell.overlay.close()
    shell._delete_runtime_marker()


def test_refresh_settings_reapplies(tmp_path):
    shell = _make_shell(tmp_path, {"mouse_through": False, "on_top": True})
    shell._config.set("mouse_through", True)
    shell._config.set("on_top", False)
    shell.refresh_settings()
    assert shell.overlay.mouse_through is True
    assert not (shell.overlay.windowFlags() & Qt.WindowType.WindowStaysOnTopHint)
    shell._delete_runtime_marker()


def test_refresh_rate_change_rewires_tick_interval(tmp_path, monkeypatch):
    """同分辨率切刷新率（60→180Hz）时 refreshRateChanged 应让 tick 间隔立即重读。

    回归：此前只接 geometryChanged，同分辨率模式切换不重读刷新率，
    运行中的桌宠卡在 16ms(60Hz) 档直到重启（任务A 实锤缺口）。刷新率取**屏枚举**
    里最高一档（单窗覆盖整个虚拟桌面），故这台"机器"上只有这块假屏。
    """
    screen = FakeScreen((0, 0, 1920, 1080), (0, 0, 1920, 1040), refresh=60.0)
    monkeypatch.setattr(QGuiApplication, "screens", staticmethod(lambda: [screen]))
    shell = _make_shell(tmp_path, {"on_top": False}, screen=screen)
    shell.start()
    driver = shell.overlay.tick_driver
    assert driver._timer.interval() == 16
    screen.set_refresh(180.0)
    assert driver._timer.interval() == 6
    shell._delete_runtime_marker()
