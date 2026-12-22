# -*- coding: utf-8 -*-
"""视觉入口（D124 之后）：截图不落盘 + 「没连 DSH 就当场说清楚」。

本地视觉请求路径（模型推导 / 端点拼装 / Key 纪律 / 重试）已随桌宠本地 LLM 路径整体
删除——视觉只走 DSH（D81，见 ``test_vision_dsh.py``）。这里守两件仍然成立的事：
① 截图只在内存里；② 「看看屏幕」在未连接 DSH 时显式报错、不起线程、不进忙态。
"""
from __future__ import annotations

from types import SimpleNamespace

import pytest

from pet import vision
from pet.chat.dsh_backend import DSH_NOT_ENABLED_MESSAGE


def test_capture_screen_bytes_in_memory(tmp_path):
    import os
    if os.environ.get('QT_QPA_PLATFORM') == 'offscreen':
        pytest.skip('无显示环境下不截屏')
    from pet.vision import capture_screen_bytes
    data = capture_screen_bytes()
    assert isinstance(data, bytes) and data[:2] == b'\xff\xd8'  # JPEG SOI
    from PIL import Image
    import io
    with Image.open(io.BytesIO(data)) as img:
        assert max(img.size) <= 768
    # 铁律：截图不落盘——调用后目标目录不得出现任何截图文件
    assert not list(tmp_path.glob('screen-*.jpg'))


def test_not_connected_message_is_the_single_source_for_every_vision_entry():
    """「还没连接 DSH」这句话只有一份：视觉各入口与聊天后端说的是同一句（红线 7）。"""
    assert vision.not_connected_message() == DSH_NOT_ENABLED_MESSAGE
    err = vision.not_connected_error()
    assert isinstance(err, vision.VisionError)
    assert str(err) == DSH_NOT_ENABLED_MESSAGE


def _offline_settings():
    return SimpleNamespace(dsh=SimpleNamespace(enabled=False))


def test_window_look_screen_says_not_connected_and_starts_nothing(monkeypatch):
    """PetWindow._on_look_screen：未连接 DSH → 当场冒一句「还没连接 DSH」，
    不进忙态、不占冷却、不起线程（没有后台线程可起，连 Thread 都不该被碰）。"""
    from pet.window import PetWindow

    bubbles: list[str] = []

    def _boom(*args, **kwargs):
        raise AssertionError("未连接 DSH 时不该起识屏线程")

    monkeypatch.setattr("pet.window.threading.Thread", _boom)
    win = SimpleNamespace(
        cfg=SimpleNamespace(chat_settings=lambda: _offline_settings()),
        _look_busy=False, _last_look_ts=0.0,
        show_bubble=lambda text, **kw: bubbles.append(text),
    )

    PetWindow._on_look_screen(win)

    assert bubbles == [DSH_NOT_ENABLED_MESSAGE]
    assert win._look_busy is False
    assert win._last_look_ts == 0.0  # 冷却没被占用：连上 DSH 后立刻就能用


def test_overlay_look_screen_says_not_connected_for_the_initiator(monkeypatch):
    """OverlayShell.look_at_screen：同上，话落在**发起者**头顶（子宠发起就归子宠）。"""
    from pet.overlay_shell import OverlayShell

    shown: list[tuple[object, str]] = []

    def _boom(*args, **kwargs):
        raise AssertionError("未连接 DSH 时不该起识屏线程")

    monkeypatch.setattr("pet.overlay_shell.threading.Thread", _boom)
    main, child = object(), object()
    shell = SimpleNamespace(
        sprite=main, _config=SimpleNamespace(chat_settings=lambda: _offline_settings()),
        _look_busy=False, _last_look_ts=0.0,
        _all_sprites=lambda: [main, child],
        _show_bubble_text_for=lambda target, text, ms: shown.append((target, text)),
    )

    OverlayShell.look_at_screen(shell, child)

    assert [(t is child, text) for t, text in shown] == [(True, DSH_NOT_ENABLED_MESSAGE)]
    assert shell._look_busy is False
