# -*- coding: utf-8 -*-
"""设置页「网络信息」菜单入口（右键菜单那一项显隐）。

D52（2026-11-27，用户口径「灵动岛全删」）之前本模块还承载灵动岛指标段
（CPU / 内存 / GPU / 网络 / 游戏帧率）、探测间隔与帧率采集授权行；岛整体退役后
只剩这一行——它属于「菜单 → 内容与布局」，与岛无关（`network_info_menu_enabled`
决定右键菜单里那一项显不显示）。
"""
from __future__ import annotations

from .settings_widgets import SettingRow, ToggleSwitch


def create_network_controls(dialog) -> None:
    """建「网络信息」菜单入口开关（幂等）。"""
    if getattr(dialog, "network_info_menu_check", None) is not None:
        return
    dialog.network_info_menu_check = ToggleSwitch(dialog)
    dialog.network_info_menu_check.setChecked(
        bool(dialog.config.get("network_info_menu_enabled", True)))


def build_menu_rows(dialog) -> list[SettingRow]:
    """菜单侧一行：右键菜单「网络信息」入口显隐。"""
    create_network_controls(dialog)
    return [
        SettingRow(
            "network_info_menu",
            "「网络信息」菜单入口",
            "右键菜单里显示「网络信息」：公网 IP、IP 属地（及是否在中国大陆）、"
            "Google / GitHub 可达性。只在打开弹窗时取一次（约 1 KB），不轮询；"
            "关掉后菜单里保留该入口并置灰，悬停能看到关闭原因。",
            dialog.network_info_menu_check,
        ),
    ]


def save_network_settings(dialog) -> None:
    """_write_config 委托：只写「网络信息」菜单入口这一键。"""
    check = getattr(dialog, "network_info_menu_check", None)
    if check is None:
        return
    dialog.config.set("network_info_menu_enabled", bool(check.isChecked()))
