# -*- coding: utf-8 -*-
"""聊天输入框光标定位（4.4.69）：点击任意字间都要能把 caret 放过去。"""
from __future__ import annotations

import pytest
from PySide6.QtCore import QPoint, Qt
from PySide6.QtGui import QTextCursor
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication


@pytest.fixture
def qapp():
    app = QApplication.instance() or QApplication([])
    yield app


def test_chat_window_input_click_places_caret(tmp_path, qapp):
    from pet.chat.widgets import ChatWindow
    from pet.config import Config

    win = ChatWindow(Config(tmp_path), "shenshen")
    win.resize(960, 700)
    win.show()
    qapp.processEvents()
    inp = win.composer.input
    text = "你好呀，今天天气怎么样"
    inp.setPlainText(text)
    qapp.processEvents()
    cursor = QTextCursor(inp.document())
    cursor.setPosition(5)              # 「今」之后
    center = inp.cursorRect(cursor).center()
    QTest.mouseClick(inp.viewport(), Qt.MouseButton.LeftButton,
                     Qt.KeyboardModifier.NoModifier, center)
    qapp.processEvents()
    assert inp.textCursor().position() == 5
    win.close()
    qapp.processEvents()


def test_quick_chat_input_click_places_caret(tmp_path, qapp):
    from pet.config import Config
    from pet.quick_chat import QuickChatBubble

    bubble = QuickChatBubble(Config(tmp_path))
    bubble.show()
    qapp.processEvents()
    bubble.input.setText("你好呀，今天天气怎么样")
    fm = bubble.input.fontMetrics()
    x = fm.horizontalAdvance("你好呀，今") + 8
    QTest.mouseClick(bubble.input, Qt.MouseButton.LeftButton,
                     Qt.KeyboardModifier.NoModifier, QPoint(x, bubble.input.height() // 2))
    qapp.processEvents()
    assert bubble.input.cursorPosition() == 5
    bubble.close()
    qapp.processEvents()
