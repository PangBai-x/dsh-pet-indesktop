"""Author accounts are a read-only section on the Updates page, in both settings variants."""
from __future__ import annotations

import copy
import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest
from PySide6.QtCore import Qt
from PySide6.QtGui import QDesktopServices
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication, QLabel, QPushButton, QVBoxLayout, QWidget

from pet.config import Config
from pet.context_menus.icons import THEMED_ICON_REQUEST
from pet.modern_settings_dialog import ModernSettingsDialog
from pet.settings_about import build_author_section
from pet.settings_widgets import refresh_settings_icons

app = QApplication.instance() or QApplication([])


def test_author_actions_take_the_settings_surface_theme():
    """按钮登记主题重画请求，由设置窗按自己的主题重画（深色档下必须是浅色墨）。

    这里不钉 ``modernDark`` 也能验证同一件事：入口记请求、``refresh_settings_icons``
    按宿主当时的主题重画——正是设置窗开窗/切主题走的路径。
    """
    section = build_author_section()
    host = QWidget()
    host.setProperty("menuStyle", "modern")
    host.setProperty("modernDark", True)
    QVBoxLayout(host).addWidget(section)
    try:
        app.processEvents()
        button = section.findChild(QPushButton)
        assert button.property(THEMED_ICON_REQUEST), "按钮没有登记主题重画请求"
        refresh_settings_icons(host)
        image = button.icon().pixmap(24, 24).toImage()
        pixels = [image.pixelColor(x, y) for y in range(image.height()) for x in range(image.width())]
        assert any(color.alpha() > 200 and color.lightness() > 180 for color in pixels)
    finally:
        host.deleteLater()
        app.processEvents()


@pytest.mark.parametrize("include_ai", [True, False])
def test_author_section_sits_on_the_updates_page(tmp_path, monkeypatch, include_ai):
    cfg = Config(base=tmp_path)
    dialog = ModernSettingsDialog(cfg, include_ai=include_ai)
    opened = []
    monkeypatch.setattr(QDesktopServices, "openUrl", lambda url: opened.append(url.toString()) or True)
    previous_clipboard = app.clipboard().text()
    try:
        dialog.show()
        app.processEvents()
        labels = [dialog.sidebar.item(i).text() for i in range(dialog.sidebar.count())]
        # 作者账号不是侧栏能力域：它并进「更新」页，侧栏域清单不含「关于」。
        assert labels[-1] == "更新"
        assert "关于" not in labels
        assert dialog.select_page("更新") is True
        app.processEvents()
        page = dialog.pages.currentWidget()
        before = copy.deepcopy(cfg.data)
        expected = [
            ("BiliBili", "@367752855", "https://space.bilibili.com/367752855"),
            ("抖音", "@64694387318", None),
            ("GitHub", "@PangBai-x", "https://github.com/PangBai-x"),
            ("GitHub", "@MerZlin", "https://github.com/MerZlin"),
        ]
        for platform, handle, url in expected:
            label = next(label for label in page.findChildren(QLabel)
                         if label.objectName() == "settingLabel" and handle in label.text())
            if url is None:
                # 抖音按机主要求不做链接：纯文本账号、无外链按钮，复制按钮仍在。
                assert label.textFormat() == Qt.TextFormat.PlainText
                assert label.openExternalLinks() is False
                assert "<a " not in label.text()
                assert not [button for button in page.findChildren(QPushButton)
                            if button.accessibleName() == f"打开 {platform} 主页 {handle}"]
            else:
                assert label.openExternalLinks() is True, "账号名必须是可点击链接"
                assert label.textFormat() == Qt.TextFormat.RichText
                link = next(button for button in page.findChildren(QPushButton)
                            if button.accessibleName() == f"打开 {platform} 主页 {handle}")
                QTest.mouseClick(link, Qt.MouseButton.LeftButton)
                assert opened[-1] == url
            button = next(button for button in page.findChildren(QPushButton)
                          if button.accessibleName() == f"复制 {platform} 账号 {handle}")
            QTest.mouseClick(button, Qt.MouseButton.LeftButton)
            assert app.clipboard().text() == handle
        assert opened == [url for _platform, _handle, url in expected if url]
        # 旧上游账号全部替换；第二个 BiliBili 留空不显示；上游只保留原作者 GitHub
        page_text = " ".join(label.text() for label in page.findChildren(QLabel))
        for gone in ("張墨林", "快乐小咸鱼", "Eager"):
            assert gone not in page_text
        assert "原作者" in page_text, "上游 GitHub 必须明确标注为原作者"
        author_labels = [label.text() for label in page.findChildren(QLabel)
                         if label.objectName() == "settingHint"]
        assert author_labels.count("BiliBili") == 1, "第二个 BiliBili 留空（不占一行）"
        assert cfg.data == before
    finally:
        app.clipboard().setText(previous_clipboard)
        dialog.deleteLater()
        app.processEvents()
