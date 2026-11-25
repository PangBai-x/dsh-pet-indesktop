# -*- coding: utf-8 -*-
"""overlay 外围窗口能力（Phase 4.1b）：全屏监视器。

语义逐位对齐旧架构的每窗路径（pet/window_screen.py 的
``on_fullscreen_changed`` 与 multi_window_shared 的探测节拍），只是消费者从
PetWindow 换成 OverlayShell：

- 全屏探测 1Hz（platform_win._fg_fullscreen_probe）：前台出现全屏应用 →
  隐藏 overlay（``auto_hide_fullscreen``）；或按 D48 改为整窗穿透
  （``fullscreen_passthrough``，**隐藏优先**——见 window_screen.on_fullscreen_changed）。
- 仅 Windows；门全关时停表省电。

whale.10（2026-11-26 用户裁定）：**「光标隐藏时自动穿透」整体退役**——20Hz
光标探测、0.2s 去抖、``OverlayVisibilityGate``（它只为光标探测表服务）一并删除，
本模块只剩全屏这一半。

探测函数可注入（测试喂假探针，不碰 Win32）。
"""
from __future__ import annotations

import sys

from PySide6.QtCore import QObject, QTimer, Signal

_FULLSCREEN_POLL_MS = 1000


class FullscreenWatcher(QObject):
    """overlay 版全屏监视（4.1b parity）。

    历史类名 ``FullscreenCursorWatcher`` 的光标半已随功能退役：只发
    ``fullscreen_changed``。
    """

    fullscreen_changed = Signal(bool)

    def __init__(self, parent: QObject | None = None, *,
                 fullscreen_probe=None) -> None:
        super().__init__(parent)
        if fullscreen_probe is None and sys.platform == "win32":
            from . import platform_win
            fullscreen_probe = lambda: platform_win._fg_fullscreen_probe()[0]  # noqa: E731
        self._fullscreen_probe = fullscreen_probe or (lambda: False)
        self._fullscreen_enabled = False
        self._fs_last = False
        self._fs_timer = QTimer(self)
        self._fs_timer.setInterval(_FULLSCREEN_POLL_MS)
        self._fs_timer.timeout.connect(self._poll_fullscreen)

    # ---------------------------------------------------------------- 开关
    def set_fullscreen_enabled(self, on: bool) -> None:
        """``auto_hide_fullscreen`` / ``fullscreen_passthrough`` 配置门：关时停表。

        全屏探测表**不**随 overlay 显隐停表（O2）：隐藏后它是唯一的恢复路径。
        """
        on = bool(on)
        if on == self._fullscreen_enabled:
            return
        self._fullscreen_enabled = on
        if on:
            self._fs_last = False
            self._fs_timer.start()
        else:
            self._fs_timer.stop()
            if self._fs_last:
                self._fs_last = False
                self.fullscreen_changed.emit(False)  # 关门即恢复（不滞留隐藏态）

    # ---------------------------------------------------------------- 探测（同步直调可测）
    def _poll_fullscreen(self) -> None:
        try:
            hit = bool(self._fullscreen_probe())
        except Exception:
            return  # 探测失败不翻转状态（旧路径同样静默）
        if hit != self._fs_last:
            self._fs_last = hit
            self.fullscreen_changed.emit(hit)

    def stop(self) -> None:
        self._fs_timer.stop()
