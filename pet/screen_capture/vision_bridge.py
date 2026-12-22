# -*- coding: utf-8 -*-
"""截图问答的通道：选区图 → 内存 JPEG → DSH 会话（``pet/vision.py`` 的视觉入口）。

为什么要有这一层（而不是在编排里直接发请求）：**网络边界要能一眼看全**。
整条链路只有 ``pet/vision.py`` 碰网络，这里只做三件事——把图缩到 ``MAX_EDGE``、
取 DSH 连接、组好 messages 交给 ``ask_via_dsh`` / ``post_messages_via_dsh``。
不新开 HTTP 路径、不自己拼 payload、不碰密钥存储。D124 起没有本地视觉兜底：
没连 DSH 就显式报「还没连接 DSH」（``vision.not_connected_error``）。

隐私（与 ``pet/vision.py`` 同一约定）：图像全程只在内存里，不落盘；发出去的
唯一出口是主人自己连上的 DSH，且**发送动作只发生在问答浮窗里用户亲手点
「发送」那一刻**（浮窗本身即确认面：发不发、发什么，用户都看得见）。
"""

from __future__ import annotations

import logging

from PySide6.QtCore import QBuffer, QIODevice, Qt
from PySide6.QtGui import QImage

log = logging.getLogger("dsh-pet-standalone")

__all__ = ["SELECTION_PROMPT", "ChatVisionChannel", "VisionConversation", "image_to_jpeg_bytes"]

#: 框选区域的问题文本：默认那条「这是主人当前的屏幕截图，回应一两句」是给
#: **整屏**看的（重在陪伴式反应），对一块被框选的图文不对题，所以问答通道自带
#: 一条点名的问法，其余口径（人设、模型、附件协议）全部由 DSH 会话负责。
SELECTION_PROMPT = (
    "主人从自己的屏幕上框选了一块区域发给你。请看看这块区域里是什么，"
    "用你的人设口吻回答主人：说清你看到的内容，能给出判断或建议时就直接给。"
    "不要罗列画面元素，也不要评价截图这件事本身。"
)


def image_to_jpeg_bytes(image: QImage, *, max_edge: int, quality: int) -> bytes:
    """选区图 → 内存 JPEG bytes（缩到最长边 ``max_edge``）。

    纯 Qt 编码（``QImage.save`` 到 ``QBuffer``）：不必把选区再绕一趟 PIL，
    也就不会在无图片依赖的构建里引入新的导入路径。图是 slice-1 已经统一过的
    8-bit sRGB，这里只做缩放与编码。
    """
    if image is None or image.isNull():
        raise ValueError("选区图为空，没有可发送的画面")
    scaled = image
    longest = max(int(image.width()), int(image.height()))
    if max_edge > 0 and longest > max_edge:
        scaled = image.scaled(
            int(max_edge), int(max_edge),
            Qt.AspectRatioMode.KeepAspectRatio,
            Qt.TransformationMode.SmoothTransformation,
        )
        if scaled.isNull():
            raise RuntimeError("选区图缩放失败")
    buffer = QBuffer()
    if not buffer.open(QIODevice.OpenModeFlag.WriteOnly):
        raise RuntimeError("无法打开内存缓冲用于编码截图")
    try:
        if not scaled.save(buffer, "JPEG", int(quality)):
            raise RuntimeError("截图编码 JPEG 失败")
        return bytes(buffer.data())
    finally:
        buffer.close()


class ChatVisionChannel:
    """默认的问答通道：把选区交给 DSH 视觉会话，返回人设口吻的答复。

    ``__call__`` 是**同步阻塞**的（真实实现在内部走 DSH 的 SSE 流）；调用方
    （``ScreenCaptureActions``）负责把它放到后台线程，GUI 线程不许直接调。
    """

    def __init__(self, config, *, prompt: str | None = None) -> None:
        self._config = config
        self._prompt = SELECTION_PROMPT if prompt is None else str(prompt)
        from .. import vision as vision_mod

        # 构造期取一次连接快照：没连 DSH 的宿主上调用即显式报错
        self._dsh = vision_mod.dsh_vision_settings(config.chat_settings())

    def __call__(self, image: QImage) -> str:
        from .. import vision as vision_mod

        if self._dsh is None:
            raise vision_mod.not_connected_error()
        payload = image_to_jpeg_bytes(
            image, max_edge=vision_mod.MAX_EDGE, quality=vision_mod.JPEG_QUALITY,
        )
        return vision_mod.ask_via_dsh(
            payload, user_text=self._prompt, dsh=self._dsh, entry='pet-shot',
        )


class VisionConversation:
    """截图问答浮窗的多轮会话：首条用户消息带图，后续轮次纯文本。

    历史由 DSH 会话自带——桌宠这边只记「图还没发过」和首轮的参考资料，
    不保存对话副本（红线 6：真相在 DSH）。

    ``ask`` 是**同步阻塞**的；调用方（问答浮窗）负责放后台线程。

    隐私不变量：图只在 :meth:`start` 时编码进内存（JPEG bytes），不落盘；
    每次 ``ask`` 发出的内容 = 本轮文字（首轮另带图与参考文字）——调用方（浮窗）
    把每一次发送都呈现在消息列表里，用户看得见自己发出去过什么。
    """

    def __init__(self, config) -> None:
        from .. import vision as vision_mod

        self._dsh = vision_mod.dsh_vision_settings(config.chat_settings())
        self._jpeg: bytes | None = None
        self._context_text = ""
        self._first_turn = True

    def start(self, image: QImage, context_text: str = "") -> None:
        """开新会话：换图即从头开始（旧对话配新图是语义错乱）。

        ``context_text``：随首轮一起发出的参考资料（现在是 OCR 已识别出的文字——
        图小字糊时它能救场），只进首轮用户消息，不占后续轮次。
        """
        from .. import vision as vision_mod

        self._jpeg = image_to_jpeg_bytes(
            image, max_edge=vision_mod.MAX_EDGE, quality=vision_mod.JPEG_QUALITY,
        )
        self._context_text = str(context_text or "").strip()[:4000]
        self._first_turn = True

    @property
    def ready(self) -> bool:
        return self._jpeg is not None

    def ask(self, text: str) -> str:
        """发一轮：首轮把图一起带上，之后纯文本。返回模型答复（同步阻塞）。"""
        import base64

        from .. import vision as vision_mod

        if self._jpeg is None:
            raise RuntimeError("会话还没有图（先 start）")
        if self._dsh is None:
            raise vision_mod.not_connected_error()
        question = str(text or "").strip() or SELECTION_PROMPT
        # DSH 会话自带历史——首轮带图+参考文字，之后只发本轮文字。
        if self._first_turn and self._context_text:
            question += f"\n\n（附图的文字识别参考：{self._context_text}）"
        content: list[dict] = [{"type": "text", "text": question}]
        if self._first_turn:
            b64 = base64.b64encode(self._jpeg).decode("ascii")
            content.append({"type": "image_url", "image_url": {"url": f"data:image/jpeg;base64,{b64}"}})
        reply = str(vision_mod.post_messages_via_dsh(
            [{"role": "user", "content": content}], self._dsh, 'pet-shot',
        ) or "").strip()
        self._first_turn = False
        return reply
