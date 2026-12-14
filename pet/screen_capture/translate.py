# -*- coding: utf-8 -*-
"""截图翻译引擎：OCR 原文 → 官方翻译 API（D87）。

为什么走官方翻译 API：D15 定的是「百度/阿里云官方机器翻译」，D87 落地为
百度通用文本翻译 + 阿里云机器翻译通用版；R20 追加可再加百度大模型文本翻译
（通用额度不够时用它，或两条一起挂在链上）。截图 OCR 文本量小、手动触发，
通用文本接口的免费额度通常够用；只发**纯文本**（不碰图像、不碰视觉端点），
原图不出本机（隐私口径与本地 OCR 一致）。

**兜底规则**：官方 API 一家都没配置 → 显式报「还没有添加翻译服务」；已配置但
调用失败 → 显式报错，不换路（用户选了翻译这条路，失败是这条路的失败）。
D124 之前这里还有一条「一家都没配 → 用本地聊天模型直调」的兜底——本地 LLM
配置面早在 whale.8 就删了，那条路只会 401，随本地路径一并删除。

同步阻塞（官方 API 20s 超时）；调用方（``actions``）负责放后台线程，
GUI 线程不许直接调。
"""

from __future__ import annotations

from .reasons import TRANSLATION_UNAVAILABLE_REASON

__all__ = ["TranslateError", "translate_text"]


class TranslateError(RuntimeError):
    """翻译失败（消息是可直接给用户看的人话）。"""


def translate_text(text: str, config, *, target: str | None = None) -> str:
    """把 ``text`` 翻译成目标语言。失败抛 :class:`TranslateError`。

    ``target``：``None``/``"auto"`` = 自动判定（中日韩占多数 → 英文，否则中文）；
    给具体语言名（"中文"/"English"/"日本語"…）则按用户选择译——选择态来自结果
    面板的语言行，每次切换都用已识别的原文重翻（不重跑 OCR）。
    """
    source = str(text or "").strip()
    if not source:
        raise TranslateError("没有可翻译的文字")

    from .translate_api import TranslateApiError, translate_with_api

    try:
        api_result = translate_with_api(source, config, target=target)
    except TranslateApiError as exc:
        # 已配置但失败：显式报错不换路（D15）。不把底层 URL/密钥带进用户文案。
        raise TranslateError(str(exc)) from exc
    if api_result is None:
        # 与动作条置灰提示同一句话（reasons.py：同一句有多个出口，措辞必须一致）
        raise TranslateError(TRANSLATION_UNAVAILABLE_REASON)
    return api_result
