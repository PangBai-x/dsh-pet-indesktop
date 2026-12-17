# -*- coding: utf-8 -*-
"""D48（2026-11-26）：全屏时鼠标穿透 + 不出现在截屏/录屏。

覆盖四件事：

1. ``platform_win._set_windows_display_affinity`` 的 Win32 调用形状
   （``WDA_EXCLUDEFROMCAPTURE`` / ``WDA_NONE``，失败返回 False）；
2. 捕获排除是 HWND 属性——``OverlayWindow.showEvent`` 每次显示都要重放；
3. 全屏穿透优先于全屏隐藏（``window_screen.on_fullscreen_changed``）；
4. 两个开关的设置写回与运行期立即应用（``set_*``）。

纪律：offscreen + 假 host/假 user32，不起真实窗口/不 sleep（AGENTS.md 时序纪律）。
"""
from __future__ import annotations

import os
import sys

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest  # noqa: E402
from PySide6.QtWidgets import QApplication  # noqa: E402

from pet import platform_win, window_screen
from pet.overlay_window import OverlayWindow

app = QApplication.instance() or QApplication([])


# ---------------------------------------------------------------- 假 user32
class _FakeUser32:
    def __init__(self, accept: bool = True):
        self.accept = bool(accept)
        self.calls: list[tuple[int, int]] = []

    def SetWindowDisplayAffinity(self, hwnd, affinity):
        self.calls.append((int(hwnd), int(affinity)))
        return 1 if self.accept else 0


def test_display_affinity_sets_exclude_and_clears():
    user32 = _FakeUser32()
    assert platform_win._set_windows_display_affinity(0x1234, True, user32=user32) is True
    assert platform_win._set_windows_display_affinity(0x1234, False, user32=user32) is True
    assert user32.calls == [(0x1234, platform_win._WDA_EXCLUDEFROMCAPTURE), (0x1234, 0)]
    assert platform_win._WDA_EXCLUDEFROMCAPTURE == 0x11


def test_display_affinity_failure_is_reported_not_raised():
    """老系统/不支持时 API 返回 0：调用方拿到 False，绝不抛异常阻塞显示。"""
    user32 = _FakeUser32(accept=False)
    assert platform_win._set_windows_display_affinity(0x1234, True, user32=user32) is False


# ---------------------------------------------------------------- 窗口重放
def test_overlay_show_replays_capture_exclusion(monkeypatch):
    """改 flags 重建原生窗口会丢属性：每次 showEvent 都要按配置重放一次。"""
    if sys.platform != "win32":
        pytest.skip("捕获排除属性走 Win32 SetWindowDisplayAffinity")
    calls: list[tuple[int, bool]] = []
    monkeypatch.setattr(
        "pet.overlay_window._set_windows_display_affinity",
        lambda hwnd, on: calls.append((int(hwnd), bool(on))) or True,
    )
    overlay = OverlayWindow()
    try:
        overlay.hide_from_capture = True
        overlay.show()
        app.processEvents()
        assert calls and calls[-1][1] is True, "显示时必须置捕获排除"
        overlay.hide()
        app.processEvents()
        overlay.hide_from_capture = False
        overlay.show()
        app.processEvents()
        assert calls[-1][1] is False, "关掉开关后显示要清掉排除"
    finally:
        overlay.close()
        overlay.deleteLater()


# ---------------------------------------------------------------- 全屏穿透
class _FakeBubble:
    def __init__(self):
        self.hidden = 0

    def hide(self):
        self.hidden += 1


class _FakeHost:
    """``window_screen`` 需要的最小宿主面（legacy PetWindow 的替身）。"""

    def __init__(self, *, auto_hide=True, passthrough=False):
        self.auto_hide_fullscreen = auto_hide
        self.fullscreen_passthrough = passthrough
        self._auto_fullscreen_passthrough = False
        self._auto_hidden = False
        self._visible = True
        self._speech_bubble = _FakeBubble()
        self.mouse_through = False
        self.cfg = _FakeCfg()
        self.through_applied = 0
        self.hidden_calls = 0
        self.shown_calls = 0
        self.watch_started = 0
        self.watch_stopped = 0

    # 可见性
    def isVisible(self):  # noqa: N802 - Qt 命名
        return self._visible

    def hide(self, *, notify=True):
        self.hidden_calls += 1
        self._visible = False

    def show(self):
        self.shown_calls += 1
        self._visible = True

    def _apply_effective_mouse_through(self):
        self.through_applied += 1
        self.mouse_through = bool(
            self.fullscreen_passthrough and self._auto_fullscreen_passthrough)

    # 监视器
    def _watch_required(self):
        return bool(self.auto_hide_fullscreen or self.fullscreen_passthrough)

    def _start_fs_watch(self):
        self.watch_started += 1

    def _stop_fs_watch(self):
        self.watch_stopped += 1

    # 捕获排除
    def _apply_capture_exclusion(self):
        self.capture_applied = True
        return True


class _FakeCfg:
    def __init__(self):
        self.values: dict = {}
        self.saves = 0

    def set(self, key, value):
        self.values[key] = value

    def save(self):
        self.saves += 1


def test_hide_wins_over_fullscreen_passthrough():
    """2026-11-26 用户口径：隐藏优先——两项都开时按隐藏处理，不置穿透。"""
    host = _FakeHost(auto_hide=True, passthrough=True)
    window_screen.on_fullscreen_changed(host, True)

    assert host.hidden_calls == 1, "隐藏优先"
    assert host._auto_hidden is True
    assert host._auto_fullscreen_passthrough is False
    assert host.mouse_through is False


def test_fullscreen_passthrough_applies_when_hide_is_off():
    """关掉「全屏时自动隐藏」后，全屏穿透才生效：不隐藏、整窗穿透。"""
    host = _FakeHost(auto_hide=False, passthrough=True)
    window_screen.on_fullscreen_changed(host, True)

    assert host.hidden_calls == 0
    assert host._auto_hidden is False
    assert host._auto_fullscreen_passthrough is True
    assert host.mouse_through is True


def test_fullscreen_passthrough_clears_on_exit():
    host = _FakeHost(auto_hide=False, passthrough=True)
    window_screen.on_fullscreen_changed(host, True)
    window_screen.on_fullscreen_changed(host, False)

    assert host._auto_fullscreen_passthrough is False
    assert host.mouse_through is False, "退出全屏立即恢复可点击"


def test_fullscreen_hide_still_works_when_passthrough_off():
    host = _FakeHost(auto_hide=True, passthrough=False)
    window_screen.on_fullscreen_changed(host, True)
    assert host.hidden_calls == 1 and host._auto_hidden is True
    assert host.mouse_through is False, "隐藏模式下不需要穿透"

    window_screen.on_fullscreen_changed(host, False)
    assert host._auto_hidden is False and host.shown_calls == 1


def test_passthrough_armed_immediately_when_already_fullscreen():
    """运行期打开穿透且已处于全屏：按最后一次探测结果立即生效（隐藏已关）。"""
    host = _FakeHost(auto_hide=False, passthrough=False)
    host._fs_last = True
    window_screen.set_fullscreen_passthrough(host, True)
    assert host.cfg.values["fullscreen_passthrough"] is True
    assert host._auto_fullscreen_passthrough is True
    assert host.mouse_through is True


def test_set_fullscreen_passthrough_persists_and_clears_flag():
    host = _FakeHost(auto_hide=False, passthrough=True)
    host._auto_fullscreen_passthrough = True

    window_screen.set_fullscreen_passthrough(host, False)
    assert host.cfg.values["fullscreen_passthrough"] is False
    assert host._auto_fullscreen_passthrough is False
    assert host.through_applied >= 1, "关闭时重算一次有效穿透"
    assert host.cfg.saves == 1


def test_set_hide_from_capture_applies_immediately():
    if sys.platform != "win32":
        pytest.skip("hide_from_capture 只在 Windows 立刻应用到窗口")
    host = _FakeHost()
    window_screen.set_hide_from_capture(host, True)
    assert host.cfg.values["hide_from_capture"] is True
    assert host.hide_from_capture is True
    assert host.capture_applied is True, "保存后立即对当前窗口生效"
