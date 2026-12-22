# -*- coding: utf-8 -*-
"""
Win32 平台层 —— 从 pet/window.py 剥离（结构优化批 6-3）。

纯搬移：逐行搬移不改逻辑；ctypes 调用约定、argtypes 声明与搬移前逐字符一致。
这些是直接触碰原生 API 的代码，任何一处改动都可能造成真实崩溃。
"""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import logging
import os
from typing import TYPE_CHECKING

from PySide6.QtCore import QPoint, QRect, QTimer
from PySide6.QtGui import QCursor

from . import vision as vision_mod

if TYPE_CHECKING:
    from .window import PetWindow


# ---- Win32：全屏判定用常量/结构 ----
GWL_STYLE = -16             # GetWindowLongW：取窗口样式
GWL_EXSTYLE = -20           # GetWindowLongW：取扩展样式
_WS_CAPTION = 0x00C00000    # WS_BORDER | WS_DLGFRAME（带标题栏）
_WS_EX_TOPMOST = 0x00000008  # 置顶：真全屏游戏/视频几乎必带，普通最大化窗口不带
_WS_EX_TRANSPARENT = 0x00000020
# 不接收激活：鼠标点击不夺前台（issue #98）。工具窗口（Tool）不带该位时，
# 点击桌宠会把它变成前台窗口，用户随后的键盘输入全部落到桌宠上，而桌宠不处理
# Ctrl+C/Ctrl+V —— 观感就是"整机复制粘贴失效"，点回原窗口或退出桌宠才恢复。
_WS_EX_NOACTIVATE = 0x08000000

# ---- Win32：捕获排除（SetWindowDisplayAffinity）用常量 ----
_WDA_NONE = 0x00000000
# 窗口对截屏/录屏/所有捕获 API 不可见（Win10 2004+）。注意它**无法只排除某一类
# 捕获**：OBS 窗口捕获同样看不到桌宠（D48，2026-11-26 用户口径：只警告不互斥）。
_WDA_EXCLUDEFROMCAPTURE = 0x00000011

# ---- Win32：置顶重申（SetWindowPos）用常量 ----
_HWND_TOPMOST = -1      # 插到 topmost 带最上（每次调用都重排，不只是置样式位）
_HWND_NOTOPMOST = -2
_SWP_NOSIZE = 0x0001
_SWP_NOMOVE = 0x0002
_SWP_NOACTIVATE = 0x0010

# ---- Win32：Shell「不是全屏应用」豁免用属性名 ----
_NON_RUDE_PROP = "NonRudeHWND"


class _WinRect(ctypes.Structure):
    _fields_ = [('left', ctypes.c_long), ('top', ctypes.c_long),
                ('right', ctypes.c_long), ('bottom', ctypes.c_long)]


class _WinMonitorInfo(ctypes.Structure):
    """GetMonitorInfoW 的 MONITORINFO（只读 rcMonitor：显示器完整几何，物理像素）。"""
    _fields_ = [('cbSize', ctypes.c_ulong), ('rcMonitor', _WinRect),
                ('rcWork', _WinRect), ('dwFlags', ctypes.c_ulong)]


def _set_windows_click_through(hwnd: int, enabled: bool, user32=None) -> bool:
    """切换 layered HWND 的输入穿透扩展样式。"""
    user32 = user32 or ctypes.windll.user32
    style = int(user32.GetWindowLongW(hwnd, GWL_EXSTYLE))
    updated = style | _WS_EX_TRANSPARENT if enabled else style & ~_WS_EX_TRANSPARENT
    if updated == style:
        return False
    user32.SetWindowLongW(hwnd, GWL_EXSTYLE, updated)
    return True


def _set_windows_no_activate(hwnd: int, user32=None) -> bool:
    """置位 WS_EX_NOACTIVATE：鼠标点击桌宠不再夺走前台/键盘焦点（issue #98）。

    只影响"激活"：窗口照样收到鼠标与键盘消息（点击、拖拽、逐像素穿透判定都不
    受影响，实测点击仍能进 mousePressEvent），但不会成为前台窗口，因此用户正在
    编辑的应用保持前台与输入焦点——Ctrl+C/Ctrl+V 不会再落到桌宠上。

    与改 flags 不同，这里只改扩展样式位，不重建原生窗口。
    返回 True 表示本次真的改了样式。
    """
    user32 = user32 or ctypes.windll.user32
    style = int(user32.GetWindowLongW(hwnd, GWL_EXSTYLE))
    updated = style | _WS_EX_NOACTIVATE
    if updated == style:
        return False
    user32.SetWindowLongW(hwnd, GWL_EXSTYLE, updated)
    return True


def _set_windows_display_affinity(hwnd: int, on: bool, user32=None) -> bool:
    """切换「不出现在截屏/录屏」（D48，2026-11-26）。

    ``SetWindowDisplayAffinity(HWND, WDA_EXCLUDEFROMCAPTURE)``：窗口对截屏、
    录屏、OBS/直播软件的**所有**捕获 API 不可见（显示捕获里是一块空洞）。

    两点必须知道：

    - **无法只排除某一类捕获**——OBS 的窗口捕获同样看不到桌宠。所以「直播捕获
      兼容」（``stream_capture_mode``）与本开关共存时，设置行只给红字警告，
      不互相禁用（用户口径 2026-11-26）。
    - 属性挂在 HWND 上：``setWindowFlag``（置顶/穿透）重建原生窗口后会丢失，
      每次 ``showEvent`` 都要重放（与 ``_set_windows_non_rude_hwnd`` 同一先例）。

    ``WDA_EXCLUDEFROMCAPTURE`` 需要 Win10 2004+；更老的系统上 API 返回 False，
    这里按「尽力而为、失败静默」处理（调用方不阻塞显示）。返回 True = 本次
    调用被系统接受。
    """
    user32 = user32 or ctypes.windll.user32
    try:
        user32.SetWindowDisplayAffinity.argtypes = [wintypes.HWND, wintypes.DWORD]
        user32.SetWindowDisplayAffinity.restype = wintypes.BOOL
    except Exception:  # noqa: BLE001 - 替身/老系统没有这个导出
        pass
    return bool(user32.SetWindowDisplayAffinity(
        hwnd, _WDA_EXCLUDEFROMCAPTURE if on else _WDA_NONE))


def _set_windows_topmost(hwnd: int, on: bool, user32=None) -> bool:
    """原生重设置顶：``SetWindowPos(HWND_TOPMOST / HWND_NOTOPMOST)``。

    与 Qt ``WindowStaysOnTopHint`` 的差别正是这里存在的理由：Qt 只在 flags
    **变化**时写一次 ``WS_EX_TOPMOST``，此后窗口只是"身在 topmost 带里"，而带内
    先后仍由"谁最近被激活/显示"决定；带 ``WindowDoesNotAcceptFocus`` 的窗口
    （桌宠浮层、气泡）从不激活，一旦被别的 topmost 窗（本进程聊天窗/设置窗/气泡、
    第三方置顶工具）盖住就再也不会自己回来。本函数**每次调用都重排 z 序**，
    把窗口重新插到 topmost 带最上。

    ``SWP_NOACTIVATE``：只改 z 序、不夺用户键盘焦点（与 issue #98 同口径）；
    ``SWP_NOMOVE``/``SWP_NOSIZE``：不动几何，不产生重排/重绘。
    ``user32=None`` 时取真实 user32 并声明 argtypes——64 位下 HWND 是指针，
    不声明会被 ctypes 默认 int32 截断成无效句柄（口径同 6ebfd2b 的
    ``window.py::_win_set_topmost``）。返回 API 是否成功。
    """
    if user32 is None:
        user32 = ctypes.windll.user32
        user32.SetWindowPos.argtypes = [
            wintypes.HWND, wintypes.HWND,
            ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
            ctypes.c_uint,
        ]
        user32.SetWindowPos.restype = wintypes.BOOL
    return bool(user32.SetWindowPos(
        hwnd,
        _HWND_TOPMOST if on else _HWND_NOTOPMOST,
        0, 0, 0, 0,
        _SWP_NOSIZE | _SWP_NOMOVE | _SWP_NOACTIVATE,
    ))


def _set_windows_non_rude_hwnd(hwnd: int, user32=None) -> bool:
    """告诉 Shell「本窗不是全屏应用」：任务栏不再被压到 z 序底部。

    背景（issue #296）：Shell 的 "rude window manager" 按几何判定全屏应用——
    铺满整块显示器的窗口会让任务栏移到 z 序底部，用户观感是「任务栏被所有
    悬浮窗挡住」。overlay 合成窗铺满 ``screen.geometry()``（含任务栏），
    4.3.0 默认 overlay 后高概率复现；4.2.1 的 legacy 小窗不受影响。

    MS 文档（``ITaskbarList2::MarkFullscreenWindow`` Remarks）：自 Windows 7
    起，``SetProp(hwnd, L"NonRudeHWND", HANDLE(TRUE))`` 可豁免该判定；它与
    ``MarkFullscreenWindow(FALSE)`` 的差别是 Shell **不会**回落到自动检测。

    **必须在窗口显示之前调用**（本机探针：Qt ``showEvent`` 时原生窗
    ``IsWindowVisible=False``，满足前置条件）。属性挂在 HWND 上：
    ``setWindowFlag`` 重建原生窗后丢失，靠下一次 ``showEvent`` 重放。

    ``user32=None`` 时取真实 user32 并声明 argtypes——64 位下 HWND/HANDLE 是
    指针，不声明会被 ctypes 默认 int32 截断成无效句柄（同
    ``_set_windows_topmost`` 的 6ebfd2b 口径）。返回 API 是否成功。
    """
    if user32 is None:
        user32 = ctypes.windll.user32
        user32.SetPropW.argtypes = [wintypes.HWND, wintypes.LPCWSTR, wintypes.HANDLE]
        user32.SetPropW.restype = wintypes.BOOL
    return bool(user32.SetPropW(hwnd, _NON_RUDE_PROP, ctypes.c_void_p(1)))


class WindowsPerPixelInputController:
    """根据光标所在像素动态切换 layered window 的输入穿透。

    HTTRANSPARENT 只能继续命中当前线程的窗口，无法穿透到其他应用。
    WS_EX_TRANSPARENT 会让 Windows 在命中时跳过 layered 桌宠窗口；独立
    定时器在窗口不再收到鼠标消息时仍能检测光标并恢复角色区域交互。
    """

    NORMAL_POLL_INTERVAL_MS = 10
    #: 光标在窗口包围盒外：逐像素判定必然「无命中 → 穿透」，低频空转即可
    #: （overlay 铺满整屏时，命中判定还要每 tick 走一遍全部 sprite 的 alpha
    #: 查询；小窗 legacy 更是绝大多数时间都在盒外）。
    IDLE_POLL_INTERVAL_MS = 50
    DRAG_POLL_INTERVAL_MS = 100
    #: 穿透态缓存不设过期时间，但每 N 次 refresh 无条件重读一次窗口样式
    #: （低频校正）：旧实现每 10ms 读一次样式，任何外部改写都会在一个 tick
    #: 内被纠正（window.py:4094-4096 的收敛契约就建立在这上面）；缓存后仍需
    #: 兜住「不知道是谁改了样式」的情况，代价是 10ms 档 1 次读/秒。
    RECHECK_EVERY_N_REFRESHES = 100

    # 类级默认值：既有测试用 object.__new__ 绕过 __init__ 拼控制器，
    # 读这些字段必须是安全的（未初始化 = 缓存无效，必然重放一次样式）。
    _applied_through: bool | None = None
    _applied_hwnd: int | None = None
    _applied_mouse_through: bool | None = None
    _refreshes_since_read: int = 0

    def __init__(self, window: "PetWindow") -> None:
        self._window = window
        self._timer = QTimer(window)
        self._timer.setInterval(self.NORMAL_POLL_INTERVAL_MS)
        self._timer.timeout.connect(self.refresh)
        self._timer.start()

    def should_click_through(self, global_pos: QPoint) -> bool:
        win = self._window
        if win.mouse_through:
            return True
        if getattr(win, '_press_global', None) is not None or not win.isVisible():
            return False
        local = win.mapFromGlobal(global_pos)
        if not QRect(0, 0, win.width(), win.height()).contains(local):
            return False
        return win._is_transparent_at(local)

    def _cursor_inside_window(self, global_pos: QPoint) -> bool:
        """光标是否落在窗口包围盒内（两段式轮询的定档判据）。"""
        win = self._window
        local = win.mapFromGlobal(global_pos)
        return QRect(0, 0, win.width(), win.height()).contains(local)

    def _sync_poll_interval(self, inside: bool) -> None:
        """按光标位置切档：盒内 10ms（逐像素跟手），盒外 50ms（低频）。

        拖拽中（``_press_global`` 非 None）不参与定档：100ms 档由
        ``set_drag_active`` 独占（拖拽期 should_click_through 恒 False，
        轮询只是保活）。
        """
        if getattr(self._window, '_press_global', None) is not None:
            return
        target = (self.NORMAL_POLL_INTERVAL_MS if inside
                  else self.IDLE_POLL_INTERVAL_MS)
        if self._timer.interval() != target:
            self._timer.setInterval(target)

    def refresh(self) -> None:
        try:
            pos = QCursor.pos()
            self._sync_poll_interval(self._cursor_inside_window(pos))
            enabled = self.should_click_through(pos)
            self._apply_through(enabled)
        except (AttributeError, OSError, RuntimeError):
            logging.debug("更新 Windows 逐像素鼠标穿透失败", exc_info=True)

    def _apply_through(self, enabled: bool) -> None:
        """把目标穿透态写进窗口样式；状态未变时不再读样式（O2）。

        跳过条件（四个条件同时成立才跳过）：
        1. 句柄未变——``setWindowFlags`` 之类的原生窗口重建会让样式归零，
           句柄变了必须重放；
        2. 目标态未变——逐像素命中的结论与上次相同；
        3. ``window.mouse_through`` 未变——仓库内唯一的外部样式写入口
           （``window.py:_apply_effective_mouse_through``）必定先改这个标志
           再写样式，标志变了即说明样式可能已被改写，缓存立即作废；
        4. 未到低频校正窗口——每 ``RECHECK_EVERY_N_REFRESHES`` 次 refresh
           无条件重读一次，兜住未知的外部改写（见该类常量注释）。

        为什么可以跳过 Win32 读：``_set_windows_click_through`` 的唯一作用就是
        把样式收敛到目标态，它自己的早退判断（读到的样式 == 目标）正是我们要
        省掉的那次读；缓存失效的四个入口覆盖了窗口重建/外部改写/停表恢复。
        """
        win = self._window
        hwnd = int(win.winId())
        mouse_through = bool(getattr(win, "mouse_through", False))
        self._refreshes_since_read += 1
        cache_valid = (
            self._applied_through == enabled
            and self._applied_hwnd == hwnd
            and self._applied_mouse_through == mouse_through
            and self._refreshes_since_read < self.RECHECK_EVERY_N_REFRESHES
        )
        if cache_valid:
            return
        _set_windows_click_through(hwnd, enabled)
        self._applied_through = enabled
        self._applied_hwnd = hwnd
        self._applied_mouse_through = mouse_through
        self._refreshes_since_read = 0

    def _invalidate_through_cache(self) -> None:
        """缓存作废（停表/恢复时调用）：下次 refresh 必然重读样式。"""
        self._applied_through = None
        self._applied_hwnd = None
        self._applied_mouse_through = None

    def resume(self) -> None:
        """隐藏后恢复（与 ``stop()`` 对称）：重开轮询表并立即收敛一次穿透态。

        停表期间窗口样式可能被外部改写、原生窗口也可能被重建，故先作废缓存
        再 refresh —— 「显示即立刻写正确穿透态」是硬要求：显示后不能有一段
        时间按陈旧样式吞掉点击。
        """
        self._invalidate_through_cache()
        self._refreshes_since_read = 0
        self.refresh()
        self._timer.start()

    def set_drag_active(self, active: bool) -> None:
        """拖拽按下/松手时切换轮询频率。

        拖拽（_press_global 非 None）期间 should_click_through 恒返回 False，
        每 10ms 轮询纯属空转：降频到 100ms 减少 Win32/QCursor 调用。
        松手后立即按光标位置重新定档（盒内 10ms / 盒外 50ms）并强制刷新一次
        穿透状态；非拖拽状态重复调用是 no-op。
        """
        if active:
            if self._timer.interval() != self.DRAG_POLL_INTERVAL_MS:
                self._timer.setInterval(self.DRAG_POLL_INTERVAL_MS)
            return
        if self._timer.interval() == self.NORMAL_POLL_INTERVAL_MS:
            return
        self._timer.setInterval(self.NORMAL_POLL_INTERVAL_MS)
        self.refresh()

    def stop(self) -> None:
        self._timer.stop()
        # 停表期间样式可能被外部改写、原生窗口也可能被重建：缓存作废，
        # 下次 refresh/resume 必然重新读一次样式（旧实现靠每次读兜住）。
        self._invalidate_through_cache()
        if not self._window.mouse_through:
            try:
                _set_windows_click_through(int(self._window.winId()), False)
            except (AttributeError, OSError, RuntimeError):
                pass


_FS_SKIP_CLASSES = {
    'Progman', 'WorkerW', 'Shell_TrayWnd', 'Shell_SecondaryTrayWnd',
    'Windows.UI.Core.CoreWindow',  # 开始菜单/通知中心全屏层
}

# 已知覆盖层工具进程（截图/取色工具的全屏监听层不是"全屏应用"）：
# 实测 PixPin（pixpin.exe）打字时热键监听闪现全屏覆盖层曾致桌宠误隐藏频闪
_FS_SKIP_PROCS = {'pixpin.exe', 'snipaste.exe'}


def _fullscreen_geometry_hit(l: float, t: float, r: float, b: float,
                             geom, has_caption: bool, topmost: bool = False) -> bool:
    """覆盖整屏几何，且（无标题栏 或 置顶）= 真全屏。

    判据组合的原因：
    - 带标题栏的普通/最大化窗口（含 Windows 自动隐藏任务栏场景）不置顶 → 排除；
    - 真全屏游戏/视频：多数去掉标题栏（无标题栏直接命中）；Unity/UE 系游戏
      （如绝区零）全屏时保留 WS_CAPTION 样式位但几乎必带 WS_EX_TOPMOST，用
      置顶位兜住；
    - 已最大化后按 F11 的窗口（IsZoomed 仍为真、标题栏被清掉）也正常命中。

    geom 兼容 QRect（方法访问）与 win32 RECT（属性访问）。
    """
    if has_caption and not topmost:
        return False
    gl = geom.left() if callable(getattr(geom, "left", None)) else geom.left
    gt = geom.top() if callable(getattr(geom, "top", None)) else geom.top
    gr = geom.right() if callable(getattr(geom, "right", None)) else geom.right
    gb = geom.bottom() if callable(getattr(geom, "bottom", None)) else geom.bottom
    return l <= gl and t <= gt and r >= gr and b >= gb


def _fs_user_busy_state() -> tuple[bool, int]:
    """SHQueryUserNotificationState：Windows 自报的全屏/演示忙状态。

    与几何判定互补——几何判定在 DPI 虚拟化、跨屏、DWM 边界差异下可能漏判，
    而这个 API 是 Windows 自己（Focus Assist/通知静默）判定"用户正在
    全屏"的依据，游戏和全屏视频都会触发。返回 (是否全屏忙, 原始状态值)。
    """
    if os.name != 'nt':
        return False, -1
    try:
        state = ctypes.c_int(0)
        hr = ctypes.windll.shell32.SHQueryUserNotificationState(ctypes.byref(state))
        if hr != 0:  # S_OK
            return False, -1
        # 3=QUNS_RUNNING_D3D_FULL_SCREEN 4=QUNS_PRESENTATION_MODE——只认这两个
        # 无歧义「真全屏应用」信号。QUNS_BUSY(2) 不收：Win11 下它对任意全屏
        # 置顶窗（包括本进程自己的 overlay 合成窗）都会报 BUSY——overlay 可见
        # → BUSY=2 → 判全屏 → 隐藏 → BUSY 消退 → 显示 → BUSY=2……实机抓到
        # 1Hz 自激频闪（2026-09-23，soak 日志逐秒翻转 64 次）。真全屏游戏/
        # 视频仍由 QUNS=3 或几何判定（覆盖整屏+无标题栏/置顶）覆盖，不损失。
        return state.value in (3, 4), state.value
    except Exception:
        return False, -1


def _fg_fullscreen_probe() -> tuple[bool, str]:
    """前台窗口全屏探测，返回 (是否全屏, 诊断描述)。

    可在任意线程调用——不触碰 Qt 对象。判定链：
    1. foreground_window_info()（vision.py）：排除不可见/最小化/cloaked
       窗口，取 DWM 框架边界（物理像素，与本进程 DPI awareness 一致）；
    2. 排除本进程、已知覆盖层工具进程（_FS_SKIP_PROCS）与 shell 窗口；
    3. 排除 WS_EX_TOOLWINDOW 工具窗口（截图覆盖层/输入法候选框/悬浮面板）；
    4. 几何判定：窗口覆盖所在显示器完整几何（含任务栏），且无标题栏或置顶；
    5. 兜底判定：Windows SHQueryUserNotificationState 报告全屏忙状态。
    """
    if os.name != 'nt':
        return False, "非 Windows"
    u32 = ctypes.windll.user32
    # 句柄是 64 位指针：显式声明签名，避免 ctypes 默认 int32 截断
    u32.MonitorFromWindow.restype = wintypes.HANDLE
    u32.MonitorFromWindow.argtypes = [wintypes.HWND, wintypes.DWORD]
    u32.GetWindowLongW.argtypes = [wintypes.HWND, ctypes.c_int]
    u32.GetClassNameW.argtypes = [wintypes.HWND, ctypes.c_wchar_p, ctypes.c_int]
    info = vision_mod.foreground_window_info()
    if not info:
        return False, "无可判定前台窗口(不可见/最小化/cloaked)"
    hwnd = info['hwnd']
    # 排除本进程与其他变体/多开的桌宠进程（置顶小窗，几何不会误判，
    # 但 SHQueryUserNotificationState 兜底需要进程名兜底排除）
    proc = info.get('process', '')
    if info.get('pid') == os.getpid() or proc.lower().startswith('dsh-pet-'):
        return False, f"前台是桌宠自身 {proc}"
    # 已知覆盖层工具进程永不视为全屏（实测：PixPin 截屏覆盖层全屏无边框置顶，
    # 用户打字时其热键监听闪现覆盖层 → 误命中全屏 → 桌宠频闪）。
    if proc.lower() in _FS_SKIP_PROCS:
        return False, f"覆盖层工具进程 {proc}"
    # 排除桌面/任务栏等 shell 窗口
    buf = ctypes.create_unicode_buffer(256)
    u32.GetClassNameW(hwnd, buf, 256)
    cls = buf.value
    if cls in _FS_SKIP_CLASSES:
        return False, f"shell 窗口 {cls}"

    style = u32.GetWindowLongW(hwnd, GWL_STYLE)
    has_caption = bool(style & _WS_CAPTION)
    exstyle = u32.GetWindowLongW(hwnd, GWL_EXSTYLE)
    topmost = bool(exstyle & _WS_EX_TOPMOST)
    # 工具窗口（WS_EX_TOOLWINDOW：截图覆盖层/输入法候选框/悬浮面板）永不视为
    # 全屏——实测 PixPin 截屏覆盖层（全屏、无标题栏、置顶）曾触发桌宠误隐藏
    # 频闪（用户打字时 PixPin 覆盖层闪现 → 几何覆盖误判全屏）。
    if exstyle & 0x00000080:  # WS_EX_TOOLWINDOW
        return False, f"工具窗口 cls={cls} proc={info.get('process', '')}"
    x, y, w, h = info['rect']
    # 窗口所在显示器的完整几何（与 GetWindowRect/DWM 边界同为
    # 本进程 DPI awareness 下的坐标，天然一致）
    mon = u32.MonitorFromWindow(hwnd, 2)  # MONITOR_DEFAULTTONEAREST
    mi = _WinMonitorInfo()
    mi.cbSize = ctypes.sizeof(_WinMonitorInfo)
    if not u32.GetMonitorInfoW(mon, ctypes.byref(mi)):
        return False, f"GetMonitorInfoW 失败 cls={cls}"
    if _fullscreen_geometry_hit(
            x, y, x + w, y + h, mi.rcMonitor, has_caption, topmost):
        return True, f"几何覆盖 cls={cls} proc={info.get('process', '')}"
    busy, bstate = _fs_user_busy_state()
    if busy:
        return True, (f"SHQueryUserNotificationState={bstate} "
                      f"cls={cls} proc={info.get('process', '')}")
    detail = (f"未命中 cls={cls} proc={info.get('process', '')} "
              f"caption={has_caption} topmost={topmost} "
              f"rect=({x},{y},{x + w},{y + h}) "
              f"monitor=({mi.rcMonitor.left},{mi.rcMonitor.top},"
              f"{mi.rcMonitor.right},{mi.rcMonitor.bottom}) busy={bstate}")
    return False, detail


def _fg_fullscreen_win32() -> bool:
    """前台窗口是否真全屏。仅返回布尔值，诊断细节见 _fg_fullscreen_probe。"""
    try:
        return _fg_fullscreen_probe()[0]
    except Exception:
        return False


def _register_windows_hotkey(hotkey_id: int, modifiers: int, vk: int,
                             hwnd: int = 0, user32=None) -> bool:
    """注册一个**系统级**热键：``RegisterHotKey(hwnd, id, modifiers, vk)``。

    ``hwnd=0`` 表示绑到本线程的消息队列——本进程的 Qt 消息循环会把它转成
    ``WM_HOTKEY`` 送给原生事件过滤器（见 ``pet/hotkeys.py``）。

    为什么必须走 Win32：桌宠的合成窗是「不接受焦点」的置顶窗，Qt 的
    ``QShortcut``/``QKeySequence`` 只在窗口有焦点时有效，对桌宠等于永远不触发。
    返回 API 是否成功：``False`` 绝大多数情况是**这个组合已被别的程序占用**
    （Windows 的全局热键表是独占的），要如实报给用户，不能静默。

    ``user32=None`` 时取真实 user32 并声明 argtypes——口径同
    :func:`_set_windows_topmost`（64 位下 HWND 不声明会被截断）。
    """
    if user32 is None:
        user32 = ctypes.windll.user32
        user32.RegisterHotKey.argtypes = [
            wintypes.HWND, ctypes.c_int, ctypes.c_uint, ctypes.c_uint,
        ]
        user32.RegisterHotKey.restype = wintypes.BOOL
    return bool(user32.RegisterHotKey(hwnd, int(hotkey_id), int(modifiers), int(vk)))


def _unregister_windows_hotkey(hotkey_id: int, hwnd: int = 0, user32=None) -> bool:
    """注销热键：``UnregisterHotKey(hwnd, id)``（幂等，未注册时返回 False）。"""
    if user32 is None:
        user32 = ctypes.windll.user32
        user32.UnregisterHotKey.argtypes = [wintypes.HWND, ctypes.c_int]
        user32.UnregisterHotKey.restype = wintypes.BOOL
    return bool(user32.UnregisterHotKey(hwnd, int(hotkey_id)))


# ---- Win32：低级键盘钩子（全局热键的回退通道） -------------------------------
# 2026-12-19 用户实测：LOL 全屏时热键失效（腾讯视频正常）。LOL 以管理员权限运行
# 时前台窗口属于高完整性进程，UIPI 会把普通权限进程的 WM_HOTKEY 屏蔽；WH_KEYBOARD_LL
# 低级键盘钩子不受这一限制（AutoHotkey 等全局热键工具的标准做法），作为回退通道
# 与 RegisterHotKey 并存（hotkeys.py 负责去重）。
WH_KEYBOARD_LL = 13
_WM_KEYDOWN = 0x0100
_WM_KEYUP = 0x0101
_WM_SYSKEYDOWN = 0x0104
_WM_SYSKEYUP = 0x0105
_VK_SHIFT = 0x10
_VK_CONTROL = 0x11
_VK_MENU = 0x12
_VK_LWIN = 0x5B
_VK_RWIN = 0x5C
_MOD_ALT = 0x0001
_MOD_CONTROL = 0x0002
_MOD_SHIFT = 0x0004
_MOD_WIN = 0x0008


class _KBDLLHOOKSTRUCT(ctypes.Structure):
    """Win32 ``KBDLLHOOKSTRUCT``（只读 vkCode）。"""

    _fields_ = [
        ("vkCode", wintypes.DWORD),
        ("scanCode", wintypes.DWORD),
        ("flags", wintypes.DWORD),
        ("time", wintypes.DWORD),
        ("dwExtraInfo", ctypes.c_size_t),
    ]


def _windows_key_modifiers(user32=None) -> int:
    """当前按住的修饰键位（与 ``hotkey_spec.MOD_*`` 同位；低级钩子匹配用）。

    ``GetAsyncKeyState`` 高位置 1 = 当前按下；钩子回调跑在安装线程的消息泵里，
    此刻读到的就是本次按键的修饰状态。
    """
    u32 = user32
    if u32 is None:
        if os.name != "nt":
            return 0
        u32 = ctypes.windll.user32
    mods = 0
    for vk, bit in ((_VK_CONTROL, _MOD_CONTROL), (_VK_MENU, _MOD_ALT),
                    (_VK_SHIFT, _MOD_SHIFT), (_VK_LWIN, _MOD_WIN),
                    (_VK_RWIN, _MOD_WIN)):
        try:
            if int(u32.GetAsyncKeyState(vk)) & 0x8000:
                mods |= bit
        except Exception:
            continue
    return mods


#: 低级键盘钩子回调原型（只在 Windows 建：Linux 的 ctypes 没有 WINFUNCTYPE）。
_HOOKPROC = None


def _keyboard_hook_proc_type():
    global _HOOKPROC
    if os.name != "nt":
        return None
    if _HOOKPROC is None:
        _HOOKPROC = ctypes.WINFUNCTYPE(
            ctypes.c_ssize_t, ctypes.c_int, wintypes.WPARAM, wintypes.LPARAM)
    return _HOOKPROC


def _install_windows_keyboard_hook(handler, user32=None):
    """安装 ``WH_KEYBOARD_LL`` 低级键盘钩子；返回 ``(handle, proc)``，失败返回 ``None``。

    ``handler(vk, down, mods)`` 在每个键盘事件上同步调用（``mods`` 取
    :func:`_windows_key_modifiers`）；**永不吞键**（总是 ``CallNextHookEx``）。
    非 Windows（且没注入 user32 替身）直接返回 ``None``。
    """
    if user32 is None and os.name != "nt":
        return None
    proto = _keyboard_hook_proc_type()
    if proto is None:
        return None
    if user32 is not None and not hasattr(user32, "SetWindowsHookExW"):
        return None  # 测试替身没有钩子 API：按不支持处理（不刷告警）
    u32 = user32
    if u32 is None:
        u32 = ctypes.WinDLL("user32")
        u32.SetWindowsHookExW.restype = ctypes.c_void_p
        u32.SetWindowsHookExW.argtypes = [
            ctypes.c_int, proto, ctypes.c_void_p, wintypes.DWORD,
        ]
        u32.UnhookWindowsHookEx.argtypes = [ctypes.c_void_p]
        u32.UnhookWindowsHookEx.restype = wintypes.BOOL
        u32.CallNextHookEx.restype = ctypes.c_ssize_t
        u32.CallNextHookEx.argtypes = [
            ctypes.c_void_p, ctypes.c_int, wintypes.WPARAM, wintypes.LPARAM,
        ]
        u32.GetAsyncKeyState.restype = ctypes.c_short
        u32.GetAsyncKeyState.argtypes = [ctypes.c_int]

    def _proc(n_code, w_param, l_param):
        try:
            if n_code >= 0 and w_param in (_WM_KEYDOWN, _WM_SYSKEYDOWN,
                                           _WM_KEYUP, _WM_SYSKEYUP):
                info = ctypes.cast(l_param, ctypes.POINTER(_KBDLLHOOKSTRUCT)).contents
                down = w_param in (_WM_KEYDOWN, _WM_SYSKEYDOWN)
                handler(int(info.vkCode), down, _windows_key_modifiers(u32))
        except Exception:
            pass  # 钩子回调绝不向外抛（会拖垮系统输入链）
        try:
            return u32.CallNextHookEx(None, n_code, w_param, l_param)
        except Exception:
            return 0

    proc = proto(_proc)
    try:
        handle = u32.SetWindowsHookExW(WH_KEYBOARD_LL, proc, None, 0)
    except Exception:
        logging.warning("低级键盘钩子安装异常", exc_info=True)
        return None
    if not handle:
        return None
    return (handle, proc)


def _unhook_windows_keyboard_hook(handle, user32=None) -> bool:
    """卸载低级键盘钩子（幂等：无句柄返回 False）。"""
    if not handle:
        return False
    u32 = user32
    if u32 is None:
        if os.name != "nt":
            return False
        u32 = ctypes.WinDLL("user32")
        u32.UnhookWindowsHookEx.argtypes = [ctypes.c_void_p]
        u32.UnhookWindowsHookEx.restype = wintypes.BOOL
    try:
        return bool(u32.UnhookWindowsHookEx(handle[0] if isinstance(handle, tuple) else handle))
    except Exception:
        logging.debug("低级键盘钩子卸载异常", exc_info=True)
        return False


# ---- Win32：Raw Input 键盘通道（全局热键主通道，2026-12-22） -----------------
# 4.4.66 的低级键盘钩子回退在 LOL 实测仍无效：LOL 以管理员权限运行，普通权限进程
# 的 WM_HOTKEY、WH_KEYBOARD_LL 与 GetAsyncKeyState 都会被 UIPI 拦掉。Raw Input
# （RIDEV_INPUTSINK）走设备栈直达注册窗口的消息队列，不经钩子链/窗口消息权限判定，
# 普通权限进程也能收到管理员窗口的按键；代价是只监听、不吞键。
WM_INPUT = 0x00FF
RIDEV_REMOVE = 0x00000001
RIDEV_INPUTSINK = 0x00000100
RIM_TYPEKEYBOARD = 1
RI_KEY_BREAK = 0x0001
RID_INPUT = 0x10000003


class _RAWINPUTDEVICE(ctypes.Structure):
    _fields_ = [
        ("usUsagePage", ctypes.c_ushort),
        ("usUsage", ctypes.c_ushort),
        ("dwFlags", wintypes.DWORD),
        ("hwndTarget", wintypes.HWND),
    ]


class _RAWINPUTHEADER(ctypes.Structure):
    _fields_ = [
        ("dwType", wintypes.DWORD),
        ("dwSize", wintypes.DWORD),
        ("hDevice", wintypes.HANDLE),
        ("wParam", wintypes.WPARAM),
    ]


class _RAWKEYBOARD(ctypes.Structure):
    _fields_ = [
        ("MakeCode", ctypes.c_ushort),
        ("Flags", ctypes.c_ushort),
        ("Reserved", ctypes.c_ushort),
        ("VKey", ctypes.c_ushort),
        ("Message", wintypes.UINT),
        ("ExtraInformation", wintypes.UINT),
    ]


_RAW_USER32 = None


def _real_raw_user32():
    """缓存声明过签名的 user32（64 位下 HRAWINPUT/HWND 不声明会被截断）。"""
    global _RAW_USER32
    if _RAW_USER32 is None:
        u32 = ctypes.WinDLL("user32")
        u32.RegisterRawInputDevices.restype = wintypes.BOOL
        u32.RegisterRawInputDevices.argtypes = [
            ctypes.POINTER(_RAWINPUTDEVICE), wintypes.UINT, wintypes.UINT,
        ]
        u32.GetRawInputData.restype = wintypes.UINT
        u32.GetRawInputData.argtypes = [
            wintypes.HANDLE, wintypes.UINT, ctypes.c_void_p,
            ctypes.POINTER(wintypes.UINT), wintypes.UINT,
        ]
        _RAW_USER32 = u32
    return _RAW_USER32


def _raw_keyboard_input_available(user32=None) -> bool:
    """当前环境能否走 Raw Input 键盘通道（非 Windows 且无替身 → False）。"""
    if user32 is None:
        return os.name == "nt"
    return hasattr(user32, "RegisterRawInputDevices") and hasattr(user32, "GetRawInputData")


def _register_keyboard_raw_input(hwnd: int, user32=None) -> bool:
    """用 ``RIDEV_INPUTSINK`` 把键盘原始输入投递到 ``hwnd``（窗口无焦点也收）。"""
    if user32 is None:
        if os.name != "nt":
            return False
        user32 = _real_raw_user32()
    rid = _RAWINPUTDEVICE(0x01, 0x06, RIDEV_INPUTSINK, hwnd)
    try:
        return bool(user32.RegisterRawInputDevices(
            ctypes.byref(rid), 1, ctypes.sizeof(_RAWINPUTDEVICE)))
    except Exception:
        logging.debug("注册键盘原始输入异常", exc_info=True)
        return False


def _unregister_keyboard_raw_input(user32=None) -> bool:
    """注销本进程的键盘原始输入注册（``RIDEV_REMOVE`` + ``hwndTarget=NULL``）。"""
    if user32 is None:
        if os.name != "nt":
            return False
        user32 = _real_raw_user32()
    rid = _RAWINPUTDEVICE(0x01, 0x06, RIDEV_REMOVE, None)
    try:
        return bool(user32.RegisterRawInputDevices(
            ctypes.byref(rid), 1, ctypes.sizeof(_RAWINPUTDEVICE)))
    except Exception:
        logging.debug("注销键盘原始输入异常", exc_info=True)
        return False


#: 原生 Raw Input 隐藏窗：类名 + 回调表（WndProc 收到 WM_INPUT 时按 hwnd 查回调）
_RAW_WINDOW_CLASS = "DshPetRawInputSink"
_RAW_WINDOW_HANDLERS: dict[int, object] = {}
_RAW_WINDOW_PROC = None
#: 进程级唯一、模块全局强引用保活的 Raw Input WndProc（见 ``_raw_window_wndproc``）。
_RAW_WINDOW_WNDPROC = None
_RAW_WINDOW_USER32 = None
_RAW_WINDOW_CLASS_REGISTERED = False


class _WNDCLASSEXW(ctypes.Structure):
    _fields_ = [
        ("cbSize", wintypes.UINT), ("style", wintypes.UINT), ("lpfnWndProc", ctypes.c_void_p),
        ("cbClsExtra", ctypes.c_int), ("cbWndExtra", ctypes.c_int),
        ("hInstance", wintypes.HINSTANCE), ("hIcon", wintypes.HICON),
        ("hCursor", wintypes.HANDLE), ("hbrBackground", wintypes.HBRUSH),
        ("lpszMenuName", wintypes.LPCWSTR), ("lpszClassName", wintypes.LPCWSTR),
        ("hIconSm", wintypes.HICON),
    ]


def _raw_window_user32():
    global _RAW_WINDOW_USER32
    if _RAW_WINDOW_USER32 is None:
        u32 = ctypes.WinDLL("user32")
        u32.DefWindowProcW.restype = ctypes.c_ssize_t
        u32.DefWindowProcW.argtypes = [
            wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM,
        ]
        u32.CreateWindowExW.restype = wintypes.HWND
        u32.CreateWindowExW.argtypes = [
            wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD,
            ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int,
            wintypes.HWND, wintypes.HMENU, wintypes.HINSTANCE, ctypes.c_void_p,
        ]
        u32.RegisterClassExW.restype = wintypes.ATOM
        u32.RegisterClassExW.argtypes = [ctypes.POINTER(_WNDCLASSEXW)]
        u32.DestroyWindow.argtypes = [wintypes.HWND]
        u32.DestroyWindow.restype = wintypes.BOOL
        _RAW_WINDOW_USER32 = u32
    return _RAW_WINDOW_USER32


def _raw_window_proc_type():
    global _RAW_WINDOW_PROC
    if _RAW_WINDOW_PROC is None:
        _RAW_WINDOW_PROC = ctypes.WINFUNCTYPE(
            ctypes.c_ssize_t, wintypes.HWND, wintypes.UINT,
            wintypes.WPARAM, wintypes.LPARAM)
    return _RAW_WINDOW_PROC


def _raw_window_wndproc():
    """进程内唯一、永久保活的 Raw Input 窗口回调（模块级强引用，永不释放）。

    窗口类 ``DshPetRawInputSink`` 的 ``lpfnWndProc`` 只在首次注册时写一次，之后
    ``_create_raw_input_window`` 每次新建的窗口都沿用类里那份函数指针。原先每个
    窗口各建一个 ctypes 回调、只存在 ``_RAW_WINDOW_HANDLERS[hwnd]``，窗口销毁时
    随 ``pop`` 释放——窗口类却仍指向首次注册的那个回调：第二次重装热键起，所有
    Raw Input 窗口都在调用已释放的 thunk（use-after-free），迟早原生崩在 WndProc
    （2026-12-22 实测：重复重装热键后主线程 unknown 模块 0xc0000005/0xc000001d，
    崩溃地址低 12 位 0xfc1 与 ctypes thunk 槽 0xfc0 一致）。回调只按 hwnd 查
    ``_RAW_WINDOW_HANDLERS`` 的当前 handler，各窗口互不串。
    """
    global _RAW_WINDOW_WNDPROC
    if _RAW_WINDOW_WNDPROC is None:
        proto = _raw_window_proc_type()
        u32 = _raw_window_user32()

        def _wndproc(hwnd, msg, wparam, lparam):
            try:
                if msg == WM_INPUT:
                    handler = _RAW_WINDOW_HANDLERS.get(int(hwnd))
                    if handler is not None:
                        handler(int(lparam))
                    return 0
            except Exception:
                logging.debug("处理键盘原始输入窗口消息异常", exc_info=True)
            return u32.DefWindowProcW(hwnd, msg, wparam, lparam)

        _RAW_WINDOW_WNDPROC = proto(_wndproc)
    return _RAW_WINDOW_WNDPROC


def _create_raw_input_window(handler) -> int:
    """建一个从不显示的原生顶层窗口承载 Raw Input；返回 HWND（失败 0）。

    为什么不用 Qt 窗口 + 原生事件过滤器：实测 Windows 上 Qt 的
    ``QAbstractNativeEventFilter`` 收不到隐藏 Qt 窗口的 ``WM_INPUT``（自己在 WndProc
    里处理才稳）；原生窗口的消息仍由 Qt 主事件循环取来并 DispatchMessage 到本
    WndProc，回调发生在 GUI 线程。窗口用 ``WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE``、
    ``style=0`` 隐藏，不进任务栏/Alt-Tab、不夺焦点。
    """
    if os.name != "nt":
        return 0
    global _RAW_WINDOW_CLASS_REGISTERED
    u32 = _raw_window_user32()
    proc = _raw_window_wndproc()
    k32 = ctypes.WinDLL("kernel32")
    k32.GetModuleHandleW.restype = wintypes.HMODULE
    k32.GetModuleHandleW.argtypes = [wintypes.LPCWSTR]
    hinst = k32.GetModuleHandleW(None)
    if not _RAW_WINDOW_CLASS_REGISTERED:
        cls = _WNDCLASSEXW()
        cls.cbSize = ctypes.sizeof(_WNDCLASSEXW)
        cls.lpfnWndProc = ctypes.cast(proc, ctypes.c_void_p)
        cls.hInstance = hinst
        cls.lpszClassName = _RAW_WINDOW_CLASS
        u32.RegisterClassExW(ctypes.byref(cls))  # 失败多为类已存在（同进程多实例）
        _RAW_WINDOW_CLASS_REGISTERED = True
    hwnd = u32.CreateWindowExW(
        0x00000080 | 0x08000000,  # WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE
        _RAW_WINDOW_CLASS, "pet-hotkey-raw-input",
        0,  # 不显示
        0, 0, 0, 0, None, None, hinst, None)
    if not hwnd:
        logging.warning("键盘原始输入隐藏窗口创建失败 err=%s", ctypes.get_last_error())
        return 0
    _RAW_WINDOW_HANDLERS[int(hwnd)] = handler
    return int(hwnd)


def _destroy_raw_input_window(hwnd: int) -> None:
    """销毁承载 Raw Input 的隐藏窗口（幂等）。

    先 DestroyWindow 再摘 handler：销毁过程本身会回调 WM_DESTROY/WM_NCDESTROY，
    窗口还活着时先摘掉 handler 会让同一时刻到达的 WM_INPUT 找不到处理者。WndProc
    本身是模块级稳定回调（``_raw_window_wndproc``），不随窗口销毁释放。
    """
    if os.name != "nt" or not hwnd:
        _RAW_WINDOW_HANDLERS.pop(int(hwnd), None)
        return
    try:
        u32 = _raw_window_user32()
        u32.DestroyWindow(int(hwnd))
    except Exception:
        logging.debug("销毁键盘原始输入窗口异常", exc_info=True)
    _RAW_WINDOW_HANDLERS.pop(int(hwnd), None)


def _read_raw_keyboard(l_param, user32=None):
    """从 ``WM_INPUT`` 的 ``lParam``（``HRAWINPUT``）解出 ``(vk, down)``；非键盘返回 None。"""
    if user32 is None:
        if os.name != "nt":
            return None
        user32 = _real_raw_user32()
    try:
        handle = ctypes.c_void_p(int(l_param))
        size = wintypes.UINT(0)
        header_size = ctypes.sizeof(_RAWINPUTHEADER)
        # 第一次传 pData=NULL 只为取所需大小：按文档此时返回值为 0 也算成功
        user32.GetRawInputData(handle, RID_INPUT, None, ctypes.byref(size), header_size)
        if size.value < ctypes.sizeof(_RAWINPUTHEADER) or size.value > 4096:
            return None
        buf = ctypes.create_string_buffer(size.value)
        got = user32.GetRawInputData(handle, RID_INPUT, buf, ctypes.byref(size), header_size)
        if int(got) != int(size.value):
            return None
        hdr = ctypes.cast(ctypes.addressof(buf), ctypes.POINTER(_RAWINPUTHEADER)).contents
        if int(hdr.dwType) != RIM_TYPEKEYBOARD:
            return None
        kb = ctypes.cast(ctypes.addressof(buf) + header_size,
                         ctypes.POINTER(_RAWKEYBOARD)).contents
        return int(kb.VKey), not bool(int(kb.Flags) & RI_KEY_BREAK)
    except Exception:
        logging.debug("解析键盘原始输入异常", exc_info=True)
        return None
