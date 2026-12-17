# -*- coding: utf-8 -*-
"""Read-only author information shown at the bottom of the Updates page.

4.4.61：账号换成机主自己的（BiliBili 367752855 / 抖音 64694387318 / GitHub
PangBai-x），第二个 BiliBili 留空不显示；上游只保留原作者的 GitHub（@MerZlin）
并明确标注「原作者」。账号都做成可点击链接（点账号名或行尾外链按钮都打开主页）；
抖音按机主要求**不做链接**——纯文本账号 + 复制按钮，不给外链按钮。
"""
from __future__ import annotations

from PySide6.QtCore import QPoint, Qt, QUrl
from PySide6.QtGui import QDesktopServices
from PySide6.QtWidgets import (
    QApplication, QHBoxLayout, QLabel, QPushButton, QToolTip, QVBoxLayout, QWidget,
)

from .context_menus.icons import vector_widget_icon
from .settings_widgets import SettingsSection

#: (平台, 显示账号, 主页链接, 标注)。标注非空时追加在平台名后（如「GitHub（原作者）」）。
#: 第二个 BiliBili 按机主口径留空——不占一行。链接为空串表示该行不做链接
#: （抖音：纯文本账号 + 复制按钮，不显示外链按钮）。
AUTHOR_ACCOUNTS = (
    ("BiliBili", "@367752855", "https://space.bilibili.com/367752855", ""),
    ("抖音", "@64694387318", "", ""),
    ("GitHub", "@PangBai-x", "https://github.com/PangBai-x", ""),
    ("GitHub", "@MerZlin", "https://github.com/MerZlin", "原作者"),
)


def build_author_section(parent: QWidget | None = None) -> SettingsSection:
    """作者账号分区，挂在「更新」页底部。

    深浅不在本模块钉死：``vector_widget_icon`` 会把渲染请求记在按钮上，设置窗开窗与
    切主题时按**它自己的**主题（``settingsDark``）重画（``refresh_settings_icons``）——
    若在这里钉 ``modernDark``，跟随系统主题就会盖掉设置窗自己选的那一档。
    分区不写入 Config，也不参与重置写回。
    """
    rows = [
        _account_row(platform, handle, url, note)
        for platform, handle, url, note in AUTHOR_ACCOUNTS
    ]
    return SettingsSection("作者账号", rows, parent)


class AuthorRow(QWidget):
    """作者账号行（读只读面，写入 Config 无关）。

    刻意**不是** ``SettingRow``：这一行没有配置键、没有「已修改 / 改回默认」，两行
    文字的主次也与标准行相反。但搜索只读 ``label`` / ``hint_label`` / ``objectName``
    和祖先组标题（见 ``settings_search._row_text``），所以按同一个形状暴露这两个属性
    就够被索引到，不必为"可搜"改掉这里的排版。
    """

    def __init__(self, platform: str, handle: str, url: str, note: str = "", parent=None) -> None:
        super().__init__(parent)
        self.setObjectName(f"authorRow_{platform}")
        self.label = QLabel(f"{platform}（{note}）" if note else platform, self)
        self.hint_label = QLabel(self)
        self.url = url
        if url:
            self.hint_label.setTextFormat(Qt.TextFormat.RichText)
            self.hint_label.setText(f'<a href="{url}">{handle}</a>')
            self.hint_label.setOpenExternalLinks(True)
        else:
            # 不做链接的行（抖音）：纯文本，仍可选中复制。
            self.hint_label.setTextFormat(Qt.TextFormat.PlainText)
            self.hint_label.setText(handle)


def _account_row(platform: str, handle: str, url: str, note: str = "") -> QWidget:
    row = AuthorRow(platform, handle, url, note)
    layout = QHBoxLayout(row)
    layout.setContentsMargins(16, 10, 16, 10)
    layout.setSpacing(12)
    text = QVBoxLayout()
    text.setSpacing(3)
    for label, role in ((row.label, "settingHint"), (row.hint_label, "settingLabel")):
        label.setObjectName(role)
        label.setWordWrap(True)
        label.setTextInteractionFlags(
            Qt.TextInteractionFlag.LinksAccessibleByMouse
            | Qt.TextInteractionFlag.TextSelectableByMouse
            | Qt.TextInteractionFlag.TextSelectableByKeyboard)
        label.setFocusPolicy(Qt.FocusPolicy.ClickFocus)
        text.addWidget(label)
    layout.addLayout(text, 1)
    copy = _button(row, "copy", f"复制 {platform} 账号 {handle}")
    copy.clicked.connect(lambda: _copy_account(handle, copy))
    layout.addWidget(copy)
    if url:
        link = _button(row, "external_link", f"打开 {platform} 主页 {handle}")
        link.clicked.connect(lambda: QDesktopServices.openUrl(QUrl(url)))
        layout.addWidget(link)
    return row


def _button(parent: QWidget, icon: str, name: str) -> QPushButton:
    button = QPushButton(parent)
    button.setIcon(vector_widget_icon(button, icon))
    button.setFixedSize(32, 32)
    button.setToolTip(name)
    button.setAccessibleName(name)
    button.setFocusPolicy(Qt.FocusPolicy.StrongFocus)
    button.setCursor(Qt.CursorShape.PointingHandCursor)
    return button


def _copy_account(handle: str, button: QPushButton) -> None:
    QApplication.clipboard().setText(handle)
    QToolTip.showText(button.mapToGlobal(QPoint(0, button.height())), "已复制", button)
