# -*- coding: utf-8 -*-
"""TTS 提供者包：注册表 + 内置 provider。

接入新 TTS 的流程见 ``pet/tts/base.py`` 的模块文档。内置 provider 在这里 import
即完成注册（模块顶层无重量级依赖，import 成本可忽略）。
"""

from __future__ import annotations

from .base import (
    FIELD_KINDS,
    REFUSED_DISABLED,
    REFUSED_MARK,
    TtsAttempt,
    TtsField,
    TtsProvider,
    TtsRefused,
    TtsUnavailable,
    fallback_ids,
    get,
    labels,
    settings_providers,
    provider_ids,
    providers,
    register,
    secret_fields,
    unregister,
)
from . import dsh, edge, sapi  # noqa: F401 —— import 即注册（dsh = DSH 主链，见 voice_chime.synth_attempts；edge 为默认后备；sapi 离线本地）

__all__ = [
    "FIELD_KINDS",
    "REFUSED_DISABLED",
    "REFUSED_MARK",
    "TtsAttempt",
    "TtsField",
    "TtsProvider",
    "TtsRefused",
    "TtsUnavailable",
    "dsh",
    "edge",
    "fallback_ids",
    "get",
    "labels",
    "provider_ids",
    "providers",
    "register",
    "sapi",
    "secret_fields",
    "settings_providers",
    "unregister",
]
