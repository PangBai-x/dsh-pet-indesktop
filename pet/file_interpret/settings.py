# -*- coding: utf-8 -*-
"""设置页「文件识别」域：拖文件解读的控件创建 / 行装配 / 保存。

modern_settings_dialog.py 行数预算已无余量，本域的控件与行全部在本模块
构建，对话框只做三处接线：控件安装（_build_file_interpret_controls）、
域导航挂页（_rebuild_domain_navigation）、保存委托（_write_config）。
"""
from __future__ import annotations

from typing import Any

from PySide6.QtWidgets import QVBoxLayout, QWidget

from .. import feature_activation as _fa
from ..config import _default_file_interpret_data
from ..settings_widgets import BrowserDoubleSpinBox, SettingRow, SettingsSection, ToggleSwitch

# 与 Config 归一化区间同源（config.py file_interpret 段）
_PROGRESS_INTERVAL_RANGE = (5.0, 120.0)
_PROGRESS_INTERVAL_DEFAULT = 15.0


def _clamp_interval(value: Any) -> float:
    try:
        number = float(value)
    except (TypeError, ValueError):
        return _PROGRESS_INTERVAL_DEFAULT
    return max(_PROGRESS_INTERVAL_RANGE[0], min(_PROGRESS_INTERVAL_RANGE[1], number))


def create_file_interpret_controls(dialog) -> None:
    """在对话框上创建本域控件（幂等；行由 build_file_interpret_rows 装配）。

    文件解读模块未激活（含硬依赖 chat 缺失）：**控件不创建**——「文件识别」域
    随之整域不出现，``save_file_interpret_settings`` 据「控件不存在」跳过写回。
    """
    if not _fa.is_active("file_interpret"):
        return
    if getattr(dialog, "file_interpret_enabled_check", None) is not None:
        return
    defaults = _default_file_interpret_data()
    cfg = dialog.config.get("file_interpret") or {}
    if not isinstance(cfg, dict):
        cfg = {}

    dialog.file_interpret_enabled_check = ToggleSwitch(dialog)
    dialog.file_interpret_enabled_check.setChecked(bool(cfg.get("enabled", defaults["enabled"])))

    dialog.file_interpret_interval_spin = BrowserDoubleSpinBox(dialog)
    dialog.file_interpret_interval_spin.setRange(*_PROGRESS_INTERVAL_RANGE)
    dialog.file_interpret_interval_spin.setDecimals(0)
    dialog.file_interpret_interval_spin.setSuffix(" 秒")
    dialog.file_interpret_interval_spin.setValue(
        _clamp_interval(cfg.get("progress_interval_seconds", defaults["progress_interval_seconds"]))
    )


def build_file_interpret_rows(dialog) -> list[SettingRow]:
    """本域的设置行（objectName 前缀 settingRow_file_interpret_，可被设置搜索索引）。

    每次域导航重建时重新构造（控件对象复用，行壳随旧页 deleteLater），
    与 island/proactive 行的重建口径一致。
    """
    return [
        SettingRow(
            "file_interpret_enabled",
            "拖文件后询问解读",
            "桌宠吃掉文件后弹气泡询问是否交给 AI 解读；关闭则只播吃动画，不询问。",
            dialog.file_interpret_enabled_check,
        ),
        SettingRow(
            "file_interpret_progress_interval",
            "进度汇报间隔",
            "解读进行中每隔多少秒冒泡汇报一次进度（5–120 秒）。",
            dialog.file_interpret_interval_spin,
        ),
    ]


def build_file_interpret_page(dialog, cards=None) -> QWidget:
    """「文件识别」页内容（_rebuild_domain_navigation 直接挂到域导航）。

    ``cards``（D89）：从「功能模块」挪来的文件解读激活卡；仍由 FeaturesPage
    统一 staged/write_to_config，这里只负责呈现。页面**恒存在**：模块本次未
    激活时也保留页与激活卡（否则用户找不到重新打开的入口），设置行只在激活时
    装配——未激活时不呈现、不写回。
    """
    # D89：激活卡挪进本页后，即使模块本次未激活也要保留这一页——否则用户
    # 在功能页找不到任何入口把它重新打开。设置行仍只在激活时装配。
    rows = (
        build_file_interpret_rows(dialog)
        if getattr(dialog, "file_interpret_enabled_check", None) is not None
        else []
    )
    content = QWidget(dialog)
    layout = QVBoxLayout(content)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(18)
    for card in cards or ():
        layout.addWidget(card)
        card.setVisible(True)
    if rows:
        layout.addWidget(SettingsSection("拖文件解读", rows, content))
    layout.addStretch(1)
    return content


def save_file_interpret_settings(dialog) -> None:
    """_write_config 委托：把本域控件写回 config（在既有 dict 上合并，保未来键）。

    只写内存、**不落盘**：落盘是 ``ModernSettingsDialog._write_config`` 末尾那一次
    ``config.save()`` 的职责（D90 起唯一写盘时机 = 点「保存并退出」）。这里自带的
    ``config.save()`` 会让「改一下控件就写盘」，绕过显式保存语义（已删）。
    模块未激活时控件整批没创建，这里整段跳过——不写回未挂出的域（写回就是拿默认值
    盖掉用户原值）。
    """
    if getattr(dialog, "file_interpret_enabled_check", None) is None:
        return
    data = dialog.config.get("file_interpret") or {}
    data = dict(data) if isinstance(data, dict) else {}
    data["enabled"] = bool(dialog.file_interpret_enabled_check.isChecked())
    data["progress_interval_seconds"] = float(dialog.file_interpret_interval_spin.value())
    dialog.config.set("file_interpret", data)
