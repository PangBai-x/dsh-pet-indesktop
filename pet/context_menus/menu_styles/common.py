# -*- coding: utf-8 -*-
"""Shared style tokens and submenu inheritance without layout assumptions."""
from __future__ import annotations

import ctypes
import ctypes.wintypes as wt
import sys

from PySide6.QtCore import QEvent, QMetaObject, QObject, Qt, QTimer, Slot
from PySide6.QtGui import QFont, QFontDatabase
from PySide6.QtWidgets import QMenu, QProxyStyle, QStyle, QWidget

# 右键菜单样式表的 font-family 在 Windows 上必须是**单族**，而且该族要覆盖菜单里的中文。
# 2026-09-28 真 Qt(Windows 6.11) 分步实测：QFontDatabase 的族枚举本身只要 ~16MB，但只要
# 用一个「请求族覆盖不了待测文本」或「多族列表」的 QFont 去测量中文条目，Qt 就会为缺失
# 字形做回退搜索而枚举整个字体库，把 C:\Windows\Fonts 的 528 个字体文件（~831MB）映射进
# 进程——菜单弹出一次后 msyh.ttc 37.6MB、StaticCache.dat 19.2MB、simhei/arial 等常驻，
# RSS +70~150MB 不回。旧 macOS 三族栈、把它换成 Windows 三族栈、单族但不存在，三种写法
# 实测都触发，所以 Windows 直接给一个覆盖中文的系统 UI 单族。
if sys.platform == "win32":
    SYSTEM_FONT_STACK = '"Microsoft YaHei UI"'
elif sys.platform == "darwin":
    SYSTEM_FONT_STACK = '"SF Pro Text", ".AppleSystemUIFont", "PingFang SC"'
else:
    SYSTEM_FONT_STACK = '"Noto Sans CJK SC", "WenQuanYi Micro Hei", "sans-serif"'


class ResponsiveMenuStyle(QProxyStyle):
    """Keep submenu aim protection without its one-second sibling stall."""

    def styleHint(self, hint, option=None, widget=None, return_data=None):  # noqa: N802 - Qt API
        overrides = {
            QStyle.StyleHint.SH_Menu_Scrollable: 1,
            QStyle.StyleHint.SH_Menu_SubMenuPopupDelay: 60,
            QStyle.StyleHint.SH_Menu_SubMenuSloppyCloseTimeout: 120,
            QStyle.StyleHint.SH_Menu_SubMenuSloppySelectOtherActions: 1,
            QStyle.StyleHint.SH_Menu_SubMenuUniDirection: 0,
            QStyle.StyleHint.SH_Menu_SubMenuUniDirectionFailCount: 1,
        }
        if hint in overrides:
            return overrides[hint]
        return super().styleHint(hint, option, widget, return_data)

def install_responsive_menu_style(menu: QMenu) -> None:
    for action in menu.actions():
        submenu = action.menu()
        if submenu is not None:
            install_responsive_menu_style(submenu)
    proxy = ResponsiveMenuStyle()
    proxy.setParent(menu)
    menu.setStyle(proxy)
    menu._responsive_menu_style = proxy


class StayOpenMenuFilter(QObject):
    """Trigger leaf commands without treating the click as a menu dismissal.

    Opening another window or clicking away still closes the popup naturally;
    local toggles and animation commands remain available for rapid adjustment.
    """

    def eventFilter(self, watched, event):  # noqa: N802 - Qt API
        if isinstance(watched, QMenu) and event.type() == QEvent.Type.MouseButtonRelease:
            if event.button() != Qt.MouseButton.LeftButton:
                return False
            action = watched.actionAt(event.position().toPoint())
            if action is None or action.isSeparator() or action.menu() is not None or not action.isEnabled():
                return False
            if bool(action.property("closeOnTrigger")):
                return False
            action.trigger()
            event.accept()
            return True
        return False


def install_stay_open_interaction(menu: QMenu) -> None:
    filters = []
    for action in menu.actions():
        submenu = action.menu()
        if submenu is not None:
            install_stay_open_interaction(submenu)
    event_filter = StayOpenMenuFilter(menu)
    menu.installEventFilter(event_filter)
    filters.append(event_filter)
    menu._stay_open_filters = filters


class OutsideClickDismissFilter(QObject):
    """菜单外点击 → 关掉整棵菜单树（「点外部不自动关闭」的兜底，D54）。

    Windows 上 modern 菜单带 ``WA_TranslucentBackground`` + ``FramelessWindowHint``
    （圆角逐像素 alpha 需要，见 ``modern.apply_modern_menu_style``），这条链路下
    Qt 的 popup 鼠标抓取不可靠：点击菜单外的**本应用窗口**时，按下事件直接派给了
    那个窗口而不是被 popup 吃掉，Qt 自带的「点外关闭」不触发，菜单就赖着不走。

    对策：应用级事件过滤器——菜单可见期间收到 ``MouseButtonPress`` 且目标不在菜单
    树内，或应用整体失活（点到别的程序），就把**根菜单 + 全部子菜单**一起 close。
    Qt 抓取正常的环境里（点外部的事件本就派给 popup 自身），本过滤器看到的目标在
    树内，自然无事发生——所以它是纯兜底，不改正常路径的任何行为。

    D55 实测补充：本过滤器只看得见**本进程**的点击；点桌面/点别的程序的事件不进
    本进程，且只有弹窗可见时应用本就 Inactive（失活不构成状态跳变、无事件）——
    那两个最常见的场景由 :class:`NativeMenuDismissHook` 的原生钩子兜住，这里是
    本进程那一半的兜底 + 测试环境的可复现面。

    生命周期：filter 以菜单为 parent（菜单销毁即销毁）；再挂 ``destroyed`` 显式从
    应用上摘除，双保险。

    D56 起生产路径改用 :class:`_AppOutsideClickGuard` 进程级单例（每菜单一个
    应用级过滤器 = 每个事件过 N 个过滤器，菜单构建期是二次方税）；本类保留
    给测试直造与语义参考，不再被 ``install_outside_click_dismiss`` 使用。
    """

    def __init__(self, menu: QMenu) -> None:
        super().__init__(menu)
        self._menu = menu
        from PySide6.QtWidgets import QApplication

        self._app = QApplication.instance()
        if self._app is not None:
            self._app.installEventFilter(self)
        menu.destroyed.connect(self._on_menu_destroyed)

    def _on_menu_destroyed(self) -> None:
        if self._app is not None:
            self._app.removeEventFilter(self)

    def _root(self) -> QMenu:
        """回到根菜单（子菜单的 parent 链上全是 QMenu；与 shared._menu_tree 同口径）。"""
        node = self._menu
        while isinstance(node.parentWidget(), QMenu):
            node = node.parentWidget()
        return node

    def _tree(self) -> list[QMenu]:
        try:
            root = self._root()
            return [root, *root.findChildren(QMenu)]
        except RuntimeError:
            return []

    def _inside_tree(self, widget) -> bool:
        ids = {id(item) for item in self._tree()}
        node = widget
        while node is not None:
            if id(node) in ids:
                return True
            node = node.parentWidget()
        return False

    def _close_tree(self) -> None:
        for item in self._tree():
            try:
                item.close()
            except RuntimeError:
                pass

    def eventFilter(self, watched, event):  # noqa: N802 - Qt API
        etype = event.type()
        if etype not in (QEvent.Type.MouseButtonPress, QEvent.Type.ApplicationDeactivate):
            return False
        menu = self._menu
        try:
            if not menu.isVisible():
                return False
        except RuntimeError:
            return False
        if etype == QEvent.Type.ApplicationDeactivate:
            # 点到别的程序：本应用整体失活，菜单没有理由继续挂着
            self._close_tree()
            return False
        if isinstance(watched, QWidget) and not self._inside_tree(watched):
            self._close_tree()
        return False


# ---------------------------------------------------------------------------
# WH_MOUSE_LL 低级鼠标钩子（D55）：跨进程兜底
# ---------------------------------------------------------------------------
# 应用级过滤器（D54）只能看到派进本进程的 Qt 事件——点桌面/点别的程序时事件
# 根本不进本进程；ApplicationDeactivate 在「只有弹窗可见」时也不触发（弹窗不是
# 激活窗口，应用本就 Inactive，没有状态跳变就没有事件）。所以 D54 在真机上覆盖
# 不了最常见的两个场景，测试绿但实测无效。
# 补法：菜单可见期间装 WH_MOUSE_LL 低级钩子——全系统鼠标事件都会先进本进程的
# 回调一次；按下落在可见菜单的原生窗口之外 → 排队 close 所有可见菜单，点击本身
# 照常放行（CallNextHookEx），绝不吞点击、不改其他程序的行为。
# 结构体/常量无条件定义（cross-platform 可导入），装钩子本体由 platformName 门控：
# offscreen 测试进程永远不真装，不打扰测试期间的真实鼠标。

_WH_MOUSE_LL = 14
_GA_ROOT = 2
# 只拦「按下」：点外的按下 = 关菜单；移动/滚轮/松开一律直通（热路径零负担）。
_DOWN_MESSAGES = frozenset({
    0x0201,  # WM_LBUTTONDOWN
    0x0203,  # WM_MBUTTONDOWN
    0x0204,  # WM_RBUTTONDOWN
    0x020B,  # WM_XBUTTONDOWN
    0x00A1,  # WM_NCLBUTTONDOWN（其他窗口标题栏/边框）
    0x00A4,  # WM_NCRBUTTONDOWN
    0x00A7,  # WM_NCMBUTTONDOWN
    0x00AB,  # WM_NCXBUTTONDOWN
})


class _MSLLHOOKSTRUCT(ctypes.Structure):
    """``LowLevelMouseProc`` 的 ``lParam`` 指向结构（我们只读 ``pt``）。"""

    _fields_ = [
        ("pt", wt.POINT),
        ("mouseData", wt.DWORD),
        ("flags", wt.DWORD),
        ("time", wt.DWORD),
        ("extraInfo", ctypes.c_void_p),
    ]


# Linux 的 ctypes 没有 WINFUNCTYPE：模块级构造会让任何 import 到右键菜单的
# 测试在收集期整体炸掉（4.4.61 的 Linux tag run 就是 123 errors）。回调原型
# 只在 Windows 建，且只有 _user32()/装钩子路径会用到。
if sys.platform == "win32":
    _HOOKPROC = ctypes.WINFUNCTYPE(
        ctypes.c_ssize_t, ctypes.c_int, wt.WPARAM, wt.LPARAM
    )
else:
    _HOOKPROC = None

_user32_cached = None


def _user32():
    """按需加载并缓存 user32（64 位句柄原型只立一次）；测试可整体替换本函数。"""
    global _user32_cached
    if _user32_cached is None:
        user32 = ctypes.WinDLL("user32")
        # 不立原型的话 HHOOK/LRESULT 按 c_int 截断，Unhook 会拿错句柄。
        user32.SetWindowsHookExW.restype = ctypes.c_void_p
        user32.SetWindowsHookExW.argtypes = [
            ctypes.c_int, _HOOKPROC, ctypes.c_void_p, wt.DWORD,
        ]
        user32.UnhookWindowsHookEx.argtypes = [ctypes.c_void_p]
        user32.CallNextHookEx.restype = ctypes.c_ssize_t
        user32.CallNextHookEx.argtypes = [
            ctypes.c_void_p, ctypes.c_int, wt.WPARAM, wt.LPARAM,
        ]
        user32.WindowFromPoint.restype = ctypes.c_void_p
        user32.GetAncestor.restype = ctypes.c_void_p
        user32.GetAncestor.argtypes = [ctypes.c_void_p, wt.DWORD]
        _user32_cached = user32
    return _user32_cached


class NativeMenuDismissHook(QObject):
    """菜单可见期间的 WH_MOUSE_LL 守卫（进程级单例）。

    生命周期自愈：不数 show/hide 配对（异常路径会漏配对导致钩子常驻），同步由
    :class:`_AppOutsideClickGuard` 的 Show/Hide 分支触发（进程级单例、零额外
    过滤器税），``singleShot(0)`` 复核「还有没有可见 QMenu」——有则缓存整棵树的
    原生窗口句柄并装钩子，没有则卸。滞后一格复核到的都是终态；子菜单的开合同样
    走事件，句柄集始终覆盖整棵打开的树。（不用 ``aboutToShow``/``aboutToHide``：
    实测 ``popup()+close()`` 链路里 ``aboutToHide`` 不可靠。）

    钩子回调跑在 GUI 线程（低级钩子随安装线程的消息泵分发），"关菜单"仍走
    ``QueuedConnection`` 落回事件循环再执行，避免在原生回调栈里直接改 Qt 状态。
    """

    def __init__(self) -> None:
        super().__init__()
        self._hook = None  # HHOOK（c_void_p → int | None）
        self._proc = None  # HOOKPROC 回调；保引用防 GC
        self._menu_hwnds: frozenset[int] = frozenset()
        self._sync_pending = False

    # -- 生命周期 ------------------------------------------------------------

    def schedule_sync(self) -> None:
        if self._sync_pending:
            return
        self._sync_pending = True
        QTimer.singleShot(0, self._sync)

    def _sync(self) -> None:
        from PySide6.QtWidgets import QApplication

        # pending 必须无条件复位：卡 True = 钩子永远不再同步（异常也不能豁免）。
        try:
            app = QApplication.instance()
            if app is None:
                return
            menus = [
                widget for widget in app.allWidgets()
                if isinstance(widget, QMenu) and widget.isVisible()
            ]
            if menus:
                self._menu_hwnds = frozenset(int(menu.winId()) for menu in menus)
                self._install()
            else:
                self._menu_hwnds = frozenset()
                self._uninstall()
        finally:
            self._sync_pending = False

    def _install(self) -> None:
        from PySide6.QtGui import QGuiApplication

        if self._hook is not None or QGuiApplication.platformName() != "windows":
            return  # offscreen/其他 QPA（含全部单测进程）不装真钩子
        try:
            self._proc = _HOOKPROC(self._hook_proc)
            self._hook = _user32().SetWindowsHookExW(
                _WH_MOUSE_LL, self._proc, None, 0,
            )
            if self._hook is None:
                self._proc = None  # 装失败：保留 D54 应用级过滤器兜底
        except Exception:
            self._hook = None
            self._proc = None

    def _uninstall(self) -> None:
        if self._hook is None:
            return
        try:
            _user32().UnhookWindowsHookEx(self._hook)
        except Exception:
            pass
        self._hook = None
        self._proc = None

    # -- 钩子回调 --------------------------------------------------------------

    def _hook_proc(self, n_code, w_param, l_param):  # noqa: N802 - Win32 回调
        try:
            if n_code >= 0 and w_param in _DOWN_MESSAGES:
                self._on_button_down(l_param)
        except Exception:
            pass  # 兜底永不打扰点击链路
        return _user32().CallNextHookEx(self._hook, n_code, w_param, l_param)

    def _on_button_down(self, l_param) -> None:
        if not self._menu_hwnds:
            return
        info = ctypes.cast(l_param, ctypes.POINTER(_MSLLHOOKSTRUCT)).contents
        if self._inside_menu_native_window(info.pt):
            return
        QMetaObject.invokeMethod(
            self, "dismissVisibleMenus", Qt.ConnectionType.QueuedConnection,
        )

    def _inside_menu_native_window(self, pt) -> bool:
        user32 = _user32()
        hwnd = user32.WindowFromPoint(pt)
        if not hwnd:
            return False
        root = user32.GetAncestor(hwnd, _GA_ROOT) or hwnd
        return int(root) in self._menu_hwnds

    @Slot()
    def dismissVisibleMenus(self) -> None:
        """钩子命中的实际收菜单动作（Queued 落回事件循环后执行）。"""
        from PySide6.QtWidgets import QApplication

        app = QApplication.instance()
        if app is None:
            return
        for widget in app.allWidgets():
            if isinstance(widget, QMenu) and widget.isVisible():
                try:
                    widget.close()
                except RuntimeError:
                    pass
        self.schedule_sync()


_dismiss_hook_singleton: NativeMenuDismissHook | None = None


def _menu_dismiss_hook() -> NativeMenuDismissHook:
    global _dismiss_hook_singleton
    if _dismiss_hook_singleton is None:
        _dismiss_hook_singleton = NativeMenuDismissHook()
    return _dismiss_hook_singleton


class _AppOutsideClickGuard(QObject):
    """进程级单例的应用级守卫（D56 重构，接替「每菜单一个过滤器」）。

    为什么必须单例：D54 起初给**每个**菜单各挂一个应用级过滤器——modern 菜单树
    有 ~17 个 QMenu，构建期内每个事件最多要过 17 个过滤器（二次方税），实测
    一次菜单构建 38K 次过滤调用 ≈ 45ms，正是右键弹出卡顿的主项之一。单例后
    每个事件只过这一个过滤器。

    口径从「关自己的树」放宽为「关全部可见菜单树」：生产同一时刻只有一棵
    菜单树可见（Qt 弹窗链独占），两者等价；托盘菜单复用不销毁，单例不受
    菜单寿命影响。Show/Hide 分支同时驱动 D55 钩子的生命周期自愈复核
    （替代原来每菜单的 eventFilter 注册——那是白付的第二份税）。
    """

    def __init__(self) -> None:
        super().__init__()
        from PySide6.QtWidgets import QApplication

        self._app = QApplication.instance()
        if self._app is not None:
            self._app.installEventFilter(self)

    def _visible_menus(self) -> list[QMenu]:
        from PySide6.QtWidgets import QApplication

        app = QApplication.instance()
        if app is None:
            return []
        return [
            widget for widget in app.allWidgets()
            if isinstance(widget, QMenu) and widget.isVisible()
        ]

    def _inside_any_visible_tree(self, widget) -> bool:
        for menu in self._visible_menus():
            if widget is menu or menu.isAncestorOf(widget):
                return True
        return False

    def eventFilter(self, watched, event):  # noqa: N802 - Qt API
        etype = event.type()
        if etype not in (
            QEvent.Type.MouseButtonPress,
            QEvent.Type.ApplicationDeactivate,
            QEvent.Type.Show,
            QEvent.Type.Hide,
        ):
            return False
        if etype in (QEvent.Type.Show, QEvent.Type.Hide):
            # D55 钩子的生命周期自愈源：任何 QMenu 的开/关都要复核一次钩子装卸
            if isinstance(watched, QMenu):
                _menu_dismiss_hook().schedule_sync()
            return False
        if not self._visible_menus():
            return False
        if etype is QEvent.Type.ApplicationDeactivate:
            self._request_dismiss()
            return False
        if isinstance(watched, QWidget) and not self._inside_any_visible_tree(watched):
            self._request_dismiss()
        return False

    def _request_dismiss(self) -> None:
        QMetaObject.invokeMethod(
            _menu_dismiss_hook(),
            "dismissVisibleMenus",
            Qt.ConnectionType.QueuedConnection,
        )


_outside_click_guard: _AppOutsideClickGuard | None = None


def _app_outside_click_guard() -> _AppOutsideClickGuard:
    global _outside_click_guard
    if _outside_click_guard is None:
        _outside_click_guard = _AppOutsideClickGuard()
    return _outside_click_guard


def install_outside_click_dismiss(menu: QMenu) -> None:
    """给菜单挂「点外部关闭」双保险（幂等；D54/D55/D56）。

    进程级单例守卫管**本进程**的点击与 Show/Hide 自愈（D54+D56），原生钩子管
    **桌面与其他程序**（D55）。菜单上的 `_outside_click_dismiss` 只作「挂过了」
    的标记位（测试断言用），不再创建每菜单过滤器。
    """
    _app_outside_click_guard()
    _menu_dismiss_hook()
    menu._outside_click_dismiss = _outside_click_guard


def system_ui_font(pixel_size: int, weight: QFont.Weight = QFont.Weight.Normal) -> QFont:
    font = QFontDatabase.systemFont(QFontDatabase.SystemFont.GeneralFont)
    font.setPixelSize(pixel_size)
    font.setWeight(weight)
    return font


def inherit_menu_style(parent: QMenu, submenu: QMenu) -> None:
    """把父菜单的现代外观原样套到子菜单上。

    旧版样式（``menuStyle == "legacy"``）随旧版菜单退役后不复存在：本函数
    永远落现代分支，``menuStyle`` 缺失/为空时也按现代处理——否则任何
    "父菜单还没打上 modern 属性"的子菜单都会静默掉样式（树里一处没套上，
    那棵子树就露原生外观）。
    """
    from .modern import apply_modern_menu_style

    apply_modern_menu_style(submenu, {
        "theme": parent.property("modernTheme") or "system",
        "density": parent.property("modernDensity") or "standard",
        "corner_radius": parent.property("modernCornerRadius") or 12,
        **dict(parent.property("modernAppearance") or {}),
    })
