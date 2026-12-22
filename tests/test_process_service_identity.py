# -*- coding: utf-8 -*-
"""进程级服务的角色身份 = **每宠真值**（slot 档案），不是全局配置的默认残留。

回归（2026-10-19）：换完角色后身体与头像已换，灵动岛名、托盘「切换角色」勾选、
主动识屏发给模型的 ``pet_name`` 却都停在默认角色。三处都在**进程级**服务上，
读的是进程级 ``config``（全局面），而 ``character`` 是 ``PER_PET_KEYS`` 里的每宠键：
真值在 ``config-slot-N.json``。全局面那个 ``character`` 只是出厂默认的残留——
slot0 迁移与 ``Config.save`` 都会把每宠键从 ``config.json`` 清掉——所以这些读点
不是「没值」，是稳定读到**错的默认值**。

修法口径：进程级配置继续给全局设置用，角色身份另走一条明确的 provider
（``AppShell._identity_config``：当前呈现身份的每宠视图），不把共享服务的
``config`` 换成某只宠的配置。断言因此落在三处**公开面的真实取值**上。
"""
from __future__ import annotations

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest  # noqa: E402
from PySide6.QtWidgets import QApplication, QWidget  # noqa: E402

from pet import catalog, pet_profiles  # noqa: E402
from pet.app import AppShell  # noqa: E402
from pet.config import Config  # noqa: E402

app = QApplication.instance() or QApplication([])


class _TrayWin:
    """建托盘所需的最小窗口桩（``_build_tray`` 只用到这几个面）。"""

    def __init__(self):
        self._speech_bubble = QWidget()

    def icon_pixmap(self, _size: int = 64):
        from PySide6.QtGui import QPixmap

        return QPixmap(2, 2)

    def hide_speech_bubble(self) -> None:
        pass

    def go_default_corner(self) -> None:
        pass

    def set_mouse_through(self, on: bool) -> None:
        pass

    def isVisible(self) -> bool:  # noqa: N802 (Qt 命名)
        return True

    def show(self) -> None:
        pass

    def hide(self) -> None:
        pass


@pytest.fixture
def shell_with_slot_role(tmp_path):
    """真 AppShell：slot0 档案角色 = ``other``，全局面仍是出厂默认。

    刻意走真 ``AppShell``（不是 ``__new__`` 桩）：本缺陷要证明的正是「进程级服务
    经哪条路径取角色」，桩掉构造等于把被验的接线一起桩掉。
    """
    global_cfg = Config(base=tmp_path)
    assert pet_profiles.write_profile_settings(
        global_cfg.dir, 0, {"character": "other"}).status == "ok"
    shell = AppShell(app, global_cfg, enable_chat=False)
    try:
        yield shell
    finally:
        shell._shared.proactive.stop_all()


def test_global_config_only_carries_the_default_role(shell_with_slot_role):
    """前提：全局面读到的是出厂默认（本缺陷不是「缺值」，是读到错值）。"""
    shell = shell_with_slot_role
    assert shell.config.get("character") == catalog.DEFAULT_CHARACTER
    assert shell.instance.config.get("character") == "other", (
        "前提：每宠真值在 slot0 档案里")



def test_tray_character_check_follows_the_slot_role(shell_with_slot_role, monkeypatch):
    """托盘「切换角色」勾选态标当前身份；素材只有随包一只时可注入第二只 id。"""
    shell = shell_with_slot_role
    monkeypatch.setattr(
        catalog, "list_available_characters", lambda: ["dafeiyu", "other"])

    tray = shell._build_tray(_TrayWin())
    menu = tray.contextMenu()
    assert menu is not None
    char_menu = next(action.menu() for action in menu.actions()
                     if action.text() == "切换角色" and action.menu() is not None)
    checked = [action.text() for action in char_menu.actions() if action.isChecked()]

    assert checked == ["other"]


def _tray_character_menu(tray):
    menu = tray.contextMenu()
    assert menu is not None
    return next(action.menu() for action in menu.actions()
                if action.text() == "切换角色" and action.menu() is not None)


def test_tray_character_labels_match_context_menu(shell_with_slot_role, monkeypatch):
    """托盘「切换角色」的条目名字与桌宠右键菜单同一口径：用户重命名（别名）优先。

    用户口径（2026-12-21）：「系统托盘-切换角色的角色名为什么是 dafeiyu，这里应该和
    桌宠右键-切换角色里的角色名一致，首次安装改名已经叫海沫了」。改前托盘那段是
    另写的一份，条目文字直接用角色 id，绕开了 ``build_character_menu`` 的取名。
    """
    from types import SimpleNamespace

    from PySide6.QtWidgets import QMenu

    from pet.context_menus.shared import build_character_menu

    shell = shell_with_slot_role
    monkeypatch.setattr(
        catalog, "list_available_characters", lambda: ["dafeiyu", "other"])
    shell.config.set("character_aliases", {"dafeiyu": "海沫", "other": "小克"})

    tray = shell._build_tray(_TrayWin())      # 托盘要留住引用：它一被回收，菜单随之销毁
    char_menu = _tray_character_menu(tray)
    tray_labels = [action.text() for action in char_menu.actions()]

    # 桌宠右键菜单的那一份（同一份配置视图）；根菜单要留住引用，否则 PySide6
    # 回收临时 QMenu 时会把它的子菜单一起带走
    root_menu = QMenu()
    context_menu = build_character_menu(
        root_menu, SimpleNamespace(cfg=shell.instance.config,
                                   request_switch_character=lambda cid: None),
        icons=False)
    context_labels = [action.text() for action in context_menu.actions()
                      if action.isCheckable()]

    assert tray_labels == ["海沫", "小克"], tray_labels
    assert tray_labels == context_labels, "托盘与右键菜单必须是同一个名字"
    # 名字变了，勾选态仍按**角色 id** 标当前身份
    assert [a.text() for a in char_menu.actions() if a.isChecked()] == ["小克"]


def test_tray_character_labels_follow_rename_without_rebuild(shell_with_slot_role, monkeypatch):
    """右键「重命名当前角色…」之后托盘菜单不重建：下次弹出前名字必须跟上。"""
    shell = shell_with_slot_role
    monkeypatch.setattr(catalog, "list_available_characters", lambda: ["dafeiyu", "other"])
    tray = shell._build_tray(_TrayWin())
    char_menu = _tray_character_menu(tray)
    assert [a.text() for a in char_menu.actions()] == ["dafeiyu", "other"]

    shell.config.set("character_aliases", {"dafeiyu": "海沫"})
    tray.contextMenu().aboutToShow.emit()      # 托盘弹出前的同步钩子

    assert [a.text() for a in char_menu.actions()] == ["海沫", "other"]


def test_proactive_pet_name_follows_the_slot_role(shell_with_slot_role):
    """主动识屏注入模型的宠物名同样是当前身份（共享 watcher 的 cfg 是全局面）。"""
    shell = shell_with_slot_role
    watcher = shell._shared.proactive

    assert watcher.cfg is shell.config, "前提：共享 watcher 持进程级配置"
    assert watcher.pet_name() == "other"


def test_identity_config_prefers_the_main_sprite_view_in_overlay():
    """overlay 拓扑：身份取**主 sprite** 的每宠视图（不是进程级配置，也不能传 None）。

    传 ``None`` 会落进 ``_SpriteConfig`` 的"无 slot"分支，全线回落主配置——正是
    本缺陷的错值来源，故把"传的是主 sprite"这一条也钉住。
    """
    from types import SimpleNamespace

    main_sprite = object()
    sprite_view = SimpleNamespace(character="child-of-the-view")

    class _Overlay:
        sprite = main_sprite

        def __init__(self):
            self.asked: list = []

        def _sprite_config(self, sprite):
            self.asked.append(sprite)
            return sprite_view

    overlay = _Overlay()
    shell = AppShell.__new__(AppShell)
    shell.config = SimpleNamespace()
    shell.instance = SimpleNamespace(config=SimpleNamespace())
    shell._overlay_shell = overlay

    assert shell._identity_config() is sprite_view
    assert overlay.asked == [main_sprite]
