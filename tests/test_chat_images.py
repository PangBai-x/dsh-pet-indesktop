# -*- coding: utf-8 -*-
"""AI 对话图片回显（4.4.69）：用户发送的图片要留在消息里，点击可放大。"""
from __future__ import annotations

from pathlib import Path

import pytest
from PySide6.QtCore import Qt
from PySide6.QtGui import QColor, QImage
from PySide6.QtTest import QTest
from PySide6.QtWidgets import QApplication

from pet.chat.models import ChatMessage
from pet.chat import widgets as w


@pytest.fixture
def qapp():
    app = QApplication.instance() or QApplication([])
    w._THUMB_CACHE.clear()
    yield app
    w._THUMB_CACHE.clear()


def _make_png(path) -> str:
    image = QImage(32, 24, QImage.Format.Format_RGB32)
    image.fill(QColor("#ff0000"))
    assert image.save(str(path), "PNG")
    return str(path)


def test_chat_message_images_roundtrip_and_old_format_unchanged():
    message = ChatMessage("user", "看这张", images=["a.png", "b.png"])
    data = message.to_dict()
    assert data["images"] == ["a.png", "b.png"]
    assert ChatMessage.from_dict(data).images == ["a.png", "b.png"]
    # 没图片的旧消息不落 images 键：旧版本读到新文件也只会忽略它
    assert "images" not in ChatMessage("user", "纯文本").to_dict()


def test_bubble_renders_thumbnails_and_click_opens_viewer(tmp_path, qapp, monkeypatch):
    path = _make_png(tmp_path / "shot.png")
    opened: list[str] = []

    class _FakeViewer:
        def show(self):
            pass

        def raise_(self):
            pass

        def activateWindow(self):
            pass

    def fake_viewer(p, parent=None):
        opened.append(str(p))
        return _FakeViewer()

    monkeypatch.setattr(w, "ChatImageViewer", fake_viewer)
    bubble = w.MessageBubble("user", "看这张图", images=[path])
    thumbs = bubble.findChildren(w.ChatImageThumb)
    assert len(thumbs) == 1
    assert thumbs[0].path == path
    QTest.mouseClick(thumbs[0], Qt.MouseButton.LeftButton)
    assert opened == [path]


def test_store_images_for_message_copies_into_session_dir(tmp_path, qapp):
    from pet.config import Config

    path = _make_png(tmp_path / "paste.png")
    win = w.ChatWindow(Config(tmp_path), "shenshen")
    stored = win._store_images_for_message([path])
    assert len(stored) == 1
    assert stored[0] != path
    root = Path(win.config.dir) / "chat_attachments" / win.session.session_id
    assert root.exists()
    assert (root / Path(stored[0]).name).is_file()
    win.deleteLater()


def test_thumb_decode_is_cached_per_file_version(tmp_path, qapp):
    """缩略图解码带 LRU：时间线重建（换主题 / 重开会话）不重复解码同一张图。

    PNG 解码器不支持缩放解码，一张 1080p 图约 10 ms 且在 GUI 线程上；缓存键带
    mtime 与大小——图片被覆盖后不会命中旧缩略图。
    """
    path = tmp_path / "a.png"
    _make_png(path)
    first = w._decode_thumb(str(path))
    assert (first.width(), first.height()) == (32, 24), "小图原样显示，不放大到 180"
    assert w._decode_thumb(str(path)) is first, "同一个文件：命中缓存（QImage 隐式共享，零拷贝）"

    bigger = QImage(400, 200, QImage.Format.Format_RGB32)
    bigger.fill(QColor("#00ff00"))
    assert bigger.save(str(path), "PNG")
    second = w._decode_thumb(str(path))
    assert second is not first, "文件变了：不命中旧缩略图"
    assert (second.width(), second.height()) == (180, 90), "最长边 180，保持宽高比"

    assert w._decode_thumb(str(tmp_path / "missing.png")).isNull(), "读不到的图返回空 QImage"
    assert len(w._THUMB_CACHE) == 2, "读不到的图不占缓存"

    for index in range(w._THUMB_CACHE_MAX + 1):
        w._decode_thumb(str(_make_png(tmp_path / f"t{index}.png")))
    assert len(w._THUMB_CACHE) == w._THUMB_CACHE_MAX, "超出上限时最旧的先淘汰"
