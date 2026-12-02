# -*- coding: utf-8 -*-
"""D81：视觉管线走 DSH（截图提问 / 看看屏幕）。

背景：whale.8 删掉本地 LLM 配置后，本地视觉只剩空 API Key（实测 401）——
截图提问「发送失败」、看看屏幕「看不清啊…」。DSH 模型支持图片输入，
``chat.dsh.enabled`` 时视觉改走 DSH（附件协议 + 会话 prompt），本地路径
保留为未连 DSH 的兜底。

本文件用 ``test_chat_dsh_backend`` 的 fake /pet/v1 服务钉住：
- 图确实走附件协议、文本随消息；
- 看屏话术（含前台窗口/自我识别提示）与本地路径同源；
- 截图问答首轮带图、后续轮次纯文本（历史在 DSH 会话里）；
- DSH 未启用 → 不碰 DSH（调用方走本地路径，既有测试覆盖）。
"""
from __future__ import annotations

from types import SimpleNamespace

import pytest
from PySide6.QtGui import QImage

from pet.chat.models import ChatSettings, DshSettings
from pet.screen_capture.vision_bridge import VisionConversation
from pet.vision import (
    ask_about_screen_via_dsh,
    ask_via_dsh,
    build_look_user_text,
    dsh_vision_settings,
)

from tests.test_chat_dsh_backend import _FakeDshServer


@pytest.fixture()
def dsh_server():
    server = _FakeDshServer()
    yield server
    server.stop()


def _dsh(server: _FakeDshServer, entry: str = "pet-shot") -> DshSettings:
    return DshSettings(enabled=True, base_url=server.url, token="whale-dev-token", entry=entry)


def _settings(dsh: DshSettings) -> ChatSettings:
    return ChatSettings(dsh=dsh)


def test_dsh_vision_settings_only_when_enabled():
    assert dsh_vision_settings(SimpleNamespace()) is None
    assert dsh_vision_settings(_settings(DshSettings(enabled=False))) is None
    enabled = _settings(DshSettings(enabled=True))
    assert dsh_vision_settings(enabled) is enabled.dsh


def test_build_look_user_text_has_metadata_and_identity():
    text = build_look_user_text("code.exe | main.py", pet_name="大肥鱼")
    assert "code.exe | main.py" in text
    assert "那就是你自己「大肥鱼」" in text
    # 空前台信息用占位，不抛
    assert "拿不到前台窗口信息" in build_look_user_text("")


def test_ask_via_dsh_uploads_image_and_returns_reply(dsh_server):
    reply = ask_via_dsh(
        b"\xff\xd8fake-jpeg",
        user_text="看看这块",
        dsh=_dsh(dsh_server),
        entry="pet-shot",
    )
    assert reply == "你好呀"
    body = dsh_server.last_message_body
    assert body["text"] == "看看这块"
    assert len(body.get("attachments") or []) == 1
    assert body["attachments"][0]["kind"] == "image"
    assert len(dsh_server.attachment_posts) == 1
    assert dsh_server.attachment_posts[0]["kind"] == "image"


def test_ask_about_screen_via_dsh_uses_look_wording(dsh_server):
    reply = ask_about_screen_via_dsh(
        b"\xff\xd8jpeg",
        "chrome.exe | 文档",
        _dsh(dsh_server, entry="pet-screen"),
        pet_name="小鲸鱼",
    )
    assert reply == "你好呀"
    body = dsh_server.last_message_body
    assert "chrome.exe | 文档" in body["text"]
    assert "那就是你自己「小鲸鱼」" in body["text"]
    assert len(body.get("attachments") or []) == 1


def test_dsh_failure_is_explicit(dsh_server):
    dsh_server.session_title = None
    bad = DshSettings(enabled=True, base_url=dsh_server.url, token="wrong", entry="pet-shot")
    with pytest.raises(Exception) as exc:
        ask_via_dsh(b"\xff\xd8jpeg", user_text="看看", dsh=bad)
    assert "DSH" in str(exc.value)


def test_vision_conversation_dsh_first_turn_image_then_text(dsh_server):
    conv = VisionConversation(SimpleNamespace(chat_settings=lambda: _settings(_dsh(dsh_server))))
    image = QImage(16, 16, QImage.Format.Format_RGB32)
    image.fill(0xFFFFFFFF)
    conv.start(image, context_text="OCR：42")
    assert conv.ready

    assert conv.ask("这是什么") == "你好呀"
    first = dsh_server.last_message_body
    assert "OCR：42" in first["text"]
    assert len(first.get("attachments") or []) == 1

    assert conv.ask("再细说") == "你好呀"
    second = dsh_server.last_message_body
    assert second["text"] == "再细说"
    assert not second.get("attachments")  # 第二轮不重复传图（历史在 DSH 会话）