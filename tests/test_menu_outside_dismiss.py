# -*- coding: utf-8 -*-
"""右键菜单「点外部不自动关闭」的兜底守卫（D54）。

用户口径：桌宠右键与托盘右键弹出的菜单，点击菜单外（本应用其它窗口 / 切到别的
程序）时应自动关闭。Windows 上 modern 菜单的半透明 + 无边框链路下 Qt 的 popup
抓取不可靠（事件派给被点的窗口而不是 popup），Qt 自带的「点外关闭」不触发。

守卫 = ``common.install_outside_click_dismiss``：应用级过滤器，菜单可见期间
「按下落在菜单树外」或「应用失活」→ close 整棵树。这里用 offscreen 可复现的
合成事件锁行为；Qt 原生抓取正常时守卫是 no-op（目标总在树内），不改变正常路径。
"""

from __future__ import annotations

import ast
import ctypes
import sys
from pathlib import Path

import pytest

pytest.importorskip("PySide6.QtWidgets")

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))


def test_hookproc_type_is_guarded_for_non_windows_import():
    """Linux 没有 ctypes.WINFUNCTYPE；模块级构造会让全仓收集期 123 errors。

    实测 4.4.61 的 Linux tag run：所有失败调用链都收敛到 common.py 那一处
    模块级 `_HOOKPROC = ctypes.WINFUNCTYPE(...)`。这里用 AST 钉住「必须放在
    sys.platform == 'win32' 分支里」，Windows 上也能守住这条跨平台约束。
    """
    source = (Path(__file__).resolve().parents[1]
              / "pet" / "context_menus" / "menu_styles" / "common.py").read_text(
                  encoding="utf-8")
    tree = ast.parse(source)
    guarded = []
    for node in tree.body:
        if isinstance(node, ast.If) and "win32" in ast.unparse(node.test):
            for stmt in node.body:
                if isinstance(stmt, ast.Assign) and any(
                    isinstance(t, ast.Name) and t.id == "_HOOKPROC"
                    for t in stmt.targets
                ):
                    guarded.append(stmt)
    assert guarded, "_HOOKPROC 必须在 sys.platform == 'win32' 分支中构造"
    for node in tree.body:
        if isinstance(node, ast.Assign) and any(
            isinstance(t, ast.Name) and t.id == "_HOOKPROC" for t in node.targets
        ):
            pytest.fail("_HOOKPROC 不得在模块顶层无条件构造（Linux 无 WINFUNCTYPE）")


def _qapp():
    from PySide6.QtWidgets import QApplication

    return QApplication.instance() or QApplication([])


def _press(widget, app):
    """把一次「菜单外左键按下」按真实派发路径送进应用（notify → 应用级过滤器）。"""
    from PySide6.QtCore import QEvent, QPoint, QPointF, Qt
    from PySide6.QtGui import QMouseEvent

    event = QMouseEvent(
        QEvent.Type.MouseButtonPress,
        QPointF(5, 5),
        QPointF(5, 5),
        Qt.MouseButton.LeftButton,
        Qt.MouseButton.LeftButton,
        Qt.KeyboardModifier.NoModifier,
    )
    app.notify(widget, event)


def _deactivate(app):
    from PySide6.QtCore import QEvent

    app.notify(app, QEvent(QEvent.Type.ApplicationDeactivate))


@pytest.fixture
def menu_env():
    from PySide6.QtWidgets import QMenu, QWidget

    app = _qapp()
    other = QWidget()
    other.resize(300, 200)
    other.show()
    yield app, other
    # 兜底卫生：老用例（如「菜单内按下保持打开」）故意不收菜单；钩子单例是
    # 进程级的，泄漏的可见菜单会污染后续用例的句柄簿记——统一收干净。
    for widget in list(app.allWidgets()):
        if isinstance(widget, QMenu):
            try:
                widget.close()
            except RuntimeError:
                pass
    app.processEvents()
    app.processEvents()


def _modern_menu():
    from PySide6.QtWidgets import QMenu

    from pet.context_menus.menu_styles.common import install_outside_click_dismiss
    from pet.context_menus.menu_styles.modern import apply_modern_menu_style

    menu = QMenu()
    menu.addAction("动作一")
    menu.addAction("动作二")
    apply_modern_menu_style(menu)
    install_outside_click_dismiss(menu)  # 幂等：apply_modern_menu_style 已挂过
    assert getattr(menu, "_outside_click_dismiss", None) is not None
    return menu


def test_outside_press_closes_the_modern_menu(menu_env):
    app, other = menu_env
    menu = _modern_menu()
    menu.popup(other.mapToGlobal(__import__("PySide6.QtCore", fromlist=["QPoint"]).QPoint(10, 10)))
    app.processEvents()
    assert menu.isVisible()

    _press(other, app)
    app.processEvents()
    assert not menu.isVisible(), "点菜单外的本应用窗口必须收菜单（D54）"


def test_deactivation_closes_the_menu(menu_env):
    app, other = menu_env
    menu = _modern_menu()
    menu.popup(other.mapToGlobal(__import__("PySide6.QtCore", fromlist=["QPoint"]).QPoint(10, 10)))
    app.processEvents()

    _deactivate(app)
    app.processEvents()
    assert not menu.isVisible(), "切到别的程序（应用失活）必须收菜单"


def test_press_inside_the_menu_keeps_it_open(menu_env):
    app, other = menu_env
    menu = _modern_menu()
    menu.popup(other.mapToGlobal(__import__("PySide6.QtCore", fromlist=["QPoint"]).QPoint(10, 10)))
    app.processEvents()

    _press(menu, app)
    app.processEvents()
    assert menu.isVisible(), "菜单树内的按下不许被守卫吞掉（stay-open 交互仍在）"


def test_closing_the_root_closes_submenus_too(menu_env):
    from PySide6.QtCore import QPoint
    from PySide6.QtWidgets import QMenu

    app, other = menu_env
    root = _modern_menu()
    sub = QMenu("子菜单", root)
    sub.addAction("子动作")
    root.addMenu(sub)
    root.popup(other.mapToGlobal(QPoint(10, 10)))
    sub.popup(other.mapToGlobal(QPoint(60, 10)))
    app.processEvents()
    assert root.isVisible() and sub.isVisible()

    _press(other, app)
    app.processEvents()
    assert not root.isVisible() and not sub.isVisible(), "子菜单随根一起收"


def test_tray_menu_gets_the_guard(menu_env):
    """托盘菜单（不走 modern 样式）在 _build_tray 里单独挂了同一个守卫。"""
    import inspect

    import pet.app as app_mod

    source = inspect.getsource(app_mod.AppShell._build_tray)
    assert "install_outside_click_dismiss(menu)" in source, (
        "托盘菜单必须挂「点外部关闭」守卫（D54）"
    )
    # 行为面：普通 QMenu + 守卫也要能被菜单外按下收掉
    from PySide6.QtCore import QPoint
    from PySide6.QtWidgets import QMenu

    from pet.context_menus.menu_styles.common import install_outside_click_dismiss

    app, other = menu_env
    menu = QMenu()
    menu.addAction("托盘项")
    install_outside_click_dismiss(menu)
    menu.popup(other.mapToGlobal(QPoint(10, 10)))
    app.processEvents()
    _press(other, app)
    app.processEvents()
    assert not menu.isVisible()


def test_filter_survives_a_destroyed_menu_without_touching_the_app(menu_env):
    """菜单销毁后守卫从应用上摘除，后续事件不再触碰失效的 Python 引用。"""
    from PySide6.QtCore import QPoint
    from PySide6.QtWidgets import QMenu

    from pet.context_menus.menu_styles.common import OutsideClickDismissFilter

    app, other = menu_env
    menu = QMenu()
    menu.addAction("项")
    filter_obj = OutsideClickDismissFilter(menu)
    menu.popup(other.mapToGlobal(QPoint(10, 10)))
    app.processEvents()
    menu.close()
    menu.deleteLater()
    app.processEvents()
    app.processEvents()

    _press(other, app)  # 不许抛 RuntimeError
    app.processEvents()
    assert filter_obj._menu is not None  # noqa: SLF001 —— 测试明确探内部状态


# ---------------------------------------------------------------------------
# D55：WH_MOUSE_LL 原生钩子——桌面/其他程序的点击不进本进程，应用级过滤器
# （D54）看不见，只有全系统低级钩子看得见。用可编程 user32 替身锁行为；
# offscreen 测试进程本身不装真钩子（platformName 门控），不打扰真实鼠标。
# ---------------------------------------------------------------------------


class _FakeUser32:
    """可编程 user32 替身：鼠标点下落在预设的窗口句柄上。"""

    def __init__(self, hwnd_at_point: int, root: int | None = None) -> None:
        self.hwnd_at_point = hwnd_at_point
        self.root = root if root is not None else hwnd_at_point
        self.passed_through: list[tuple[int, int]] = []

    def WindowFromPoint(self, pt):  # noqa: N802 - Win32 API 同名
        return self.hwnd_at_point

    def GetAncestor(self, hwnd, flag):  # noqa: N802 - Win32 API 同名
        return self.root

    def CallNextHookEx(self, hook, n_code, w_param, l_param):  # noqa: N802
        self.passed_through.append((w_param, l_param))
        return 0


def _hook_event(pt_x: int = 123, pt_y: int = 456):
    from pet.context_menus.menu_styles.common import _MSLLHOOKSTRUCT

    info = _MSLLHOOKSTRUCT()
    info.pt.x = pt_x
    info.pt.y = pt_y
    return ctypes.byref(info)


def _opened_modern_menu(app, other):
    from PySide6.QtCore import QPoint
    from PySide6.QtWidgets import QMenu

    from pet.context_menus.menu_styles.common import (
        _menu_dismiss_hook,
        install_outside_click_dismiss,
    )
    from pet.context_menus.menu_styles.modern import apply_modern_menu_style

    menu = QMenu()
    menu.addAction("动作一")
    menu.addAction("动作二")
    apply_modern_menu_style(menu)
    install_outside_click_dismiss(menu)
    menu.popup(other.mapToGlobal(QPoint(10, 10)))
    app.processEvents()
    app.processEvents()  # aboutToShow 的 singleShot(0) 复核
    return menu, _menu_dismiss_hook()


def test_native_hook_closes_menu_on_a_desktop_click(menu_env, monkeypatch):
    """点桌面（本进程之外）的按下必须经原生钩子收菜单——D54 过滤器看不见它。"""
    from pet.context_menus.menu_styles import common as menu_common

    app, other = menu_env
    menu, hook = _opened_modern_menu(app, other)
    try:
        assert hook._menu_hwnds, "菜单可见期间必须缓存整棵树的原生句柄"  # noqa: SLF001
        assert hook._hook is None, "offscreen 平台绝不装真钩子（门控）"  # noqa: SLF001

        fake = _FakeUser32(hwnd_at_point=0xDE5100)  # “桌面”根窗口
        monkeypatch.setattr(menu_common, "_user32", lambda: fake)
        hook._hook_proc(0, 0x0201, _hook_event())  # WM_LBUTTONDOWN
        app.processEvents()
        assert not menu.isVisible(), "点桌面的按下必须经钩子收菜单（D55）"
        assert fake.passed_through, "钩子必须直通（CallNextHookEx），不吞点击"
    finally:
        menu.close()
        app.processEvents()


def test_native_hook_lets_clicks_on_the_menu_itself_through(menu_env, monkeypatch):
    """点在菜单自己（含子菜单）的原生窗口上不许触发收菜单。"""
    from pet.context_menus.menu_styles import common as menu_common

    app, other = menu_env
    menu, hook = _opened_modern_menu(app, other)
    try:
        menu_id = int(menu.winId())
        fake = _FakeUser32(hwnd_at_point=menu_id, root=menu_id)
        monkeypatch.setattr(menu_common, "_user32", lambda: fake)
        hook._hook_proc(0, 0x0201, _hook_event())
        app.processEvents()
        assert menu.isVisible(), "菜单内的按下不许被钩子吞掉"
    finally:
        menu.close()
        app.processEvents()


def test_native_hook_ignores_moves_scroll_and_negative_ncode(menu_env, monkeypatch):
    """移动/滚轮/松开以及 nCode<0 一律直通，绝不误伤点击链路。"""
    from pet.context_menus.menu_styles import common as menu_common

    app, other = menu_env
    menu, hook = _opened_modern_menu(app, other)
    try:
        fake = _FakeUser32(hwnd_at_point=0xDE5100)  # 全都“落在菜单外”
        monkeypatch.setattr(menu_common, "_user32", lambda: fake)
        hook._hook_proc(0, 0x0200, _hook_event())  # WM_MOUSEMOVE
        hook._hook_proc(0, 0x020A, _hook_event())  # WM_MOUSEWHEEL
        hook._hook_proc(0, 0x0205, _hook_event())  # WM_LBUTTONUP
        hook._hook_proc(-1, 0x0201, _hook_event())  # nCode<0：不许处理
        app.processEvents()
        assert menu.isVisible(), "非按下消息不许关菜单"
    finally:
        menu.close()
        app.processEvents()


def test_hook_bookkeeping_clears_when_the_tree_closes(menu_env):
    """菜单树全关后句柄簿记清零、钩子卸载——不留常驻的全系统钩子。"""
    app, other = menu_env
    menu, hook = _opened_modern_menu(app, other)
    assert hook._menu_hwnds  # noqa: SLF001

    menu.close()
    app.processEvents()
    app.processEvents()  # aboutToHide 的 singleShot(0) 复核
    assert not hook._menu_hwnds, "树全关后句柄簿记必须清零"  # noqa: SLF001
    assert hook._hook is None, "树全关后不许留常驻钩子"  # noqa: SLF001
