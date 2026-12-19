# -*- coding: utf-8 -*-
"""打包脚本的纯函数单测（不跑 ffmpeg / 不写 zip）。"""
from __future__ import annotations

from scripts import build_character_pack as bp


def test_pack_name_prefers_display_name_then_name():
    """fork 素材写 display_name；上游格式（如 xiaoke）写 name；都没有才用目录名。

    改前只认 ``display_name``——xiaoke 的 manifest 写的是 ``name: 小克``，包名
    会被写成目录名 ``xiaoke``，下载页卡片也就跟着显示英文目录名。
    """
    assert bp._pack_name({"display_name": "深深", "name": "shenshen"}, "x") == "深深"
    assert bp._pack_name({"name": "小克"}, "xiaoke") == "小克"
    assert bp._pack_name({}, "xiaoke") == "xiaoke"
    assert bp._pack_name({"display_name": "", "name": ""}, "xiaoke") == "xiaoke"
