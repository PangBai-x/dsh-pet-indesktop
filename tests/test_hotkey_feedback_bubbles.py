# -*- coding: utf-8 -*-
"""热键/通道反馈气泡的拓扑无关性（D85，2026-12-02 用户实测回归）。

背景：用户跑的是 legacy 单窗拓扑（``stream_capture_mode=true``），按
Ctrl+1/2/3（F9/F10/F11 等价动作）录音/发送时**没有任何气泡**。根因：
``_voice_bubble`` / ``_voice_bubble_hold`` / ``_present_live_reply`` 都只拿
``_hotkey_overlay()``（= ``_overlay_shell``，legacy 恒 None），legacy 下气泡
全部静默丢失；日志也无痕（"按了没反应"）。

守卫口径：``_bubble_host()`` 必须覆盖两种拓扑——overlay 走壳、legacy 退回
``self.win``（PetWindow），且录音常驻提示的时长参数照旧送达；live 回复气泡
同理。用 ``object.__new__(AppShell)`` 的最小壳，不建真窗口。
"""

from __future__ import annotations

import os
import types

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from pet.app import AppShell
from pet.live_relay import LiveReplyEvent


class _BubbleHost:
    def __init__(self) -> None:
        self.calls: list[dict] = []

    def show_bubble(self, text, duration_ms=3200, **kwargs):
        self.calls.append({"text": text, "duration_ms": duration_ms, **kwargs})
        return True


def _shell(*, overlay=None, window=None):
    """最小 AppShell：只提供气泡宿主判定需要的属性。"""
    shell = object.__new__(AppShell)
    shell._overlay_shell = overlay
    shell.instance = types.SimpleNamespace(win=window)
    shell.config = {"voice_input_max_seconds": 60}
    return shell


def test_bubble_host_prefers_overlay_when_present():
    overlay, window = _BubbleHost(), _BubbleHost()
    shell = _shell(overlay=overlay, window=window)
    assert AppShell._bubble_host(shell) is overlay


def test_bubble_host_falls_back_to_legacy_window():
    overlay, window = _BubbleHost(), _BubbleHost()
    shell = _shell(overlay=None, window=window)
    assert AppShell._bubble_host(shell) is window, "legacy 拓扑必须退回主窗，否则气泡静默丢失"


def test_bubble_host_without_window_is_safe_noop():
    """没有 overlay 也没有主窗：``self.win`` 给 _EmptyPetHost（show_bubble=False），
    调用方照旧安全调用——绝不能抛。"""
    shell = _shell(overlay=None, window=None)
    host = AppShell._bubble_host(shell)
    assert host is not None
    assert host.show_bubble("不会上屏") is False


def test_voice_bubble_reaches_legacy_window():
    window = _BubbleHost()
    shell = _shell(overlay=None, window=window)
    AppShell._voice_bubble(shell, "再按一次录音键开始录音（防误触）")
    assert window.calls == [
        {"text": "再按一次录音键开始录音（防误触）", "duration_ms": 3200}
    ]


def test_voice_bubble_hold_reaches_legacy_window_with_max_seconds():
    window = _BubbleHost()
    shell = _shell(overlay=None, window=window)
    shell.config = {"voice_input_max_seconds": 30}
    AppShell._voice_bubble_hold(shell, "🎤 录音中…")
    assert len(window.calls) == 1
    assert window.calls[0]["text"] == "🎤 录音中…"
    assert window.calls[0]["duration_ms"] == (30 + 5) * 1000, "常驻时长 = 上限 + 5s"


def test_voice_bubble_still_uses_overlay_topology():
    overlay, window = _BubbleHost(), _BubbleHost()
    shell = _shell(overlay=overlay, window=window)
    AppShell._voice_bubble(shell, "已取消录音（录音已丢弃）")
    assert overlay.calls and not window.calls, "overlay 拓扑行为不变"


def test_live_reply_bubble_reaches_legacy_window():
    """live 回复（D67）与语音提示同族：legacy 下也必须上屏。"""
    window = _BubbleHost()
    shell = _shell(overlay=None, window=window)
    shell.live_relay = None
    shell.chat_reply_reader = None
    event = LiveReplyEvent("live:1:p2", "s2", "弹幕内容", 1, 2, "弹幕·回复", speak=False)
    AppShell._present_live_reply(shell, event)
    assert len(window.calls) == 1
    assert window.calls[0]["text"] == "弹幕内容"
    assert window.calls[0]["subtitle"] == "弹幕·回复"
    assert window.calls[0]["duration_ms"] == 8000


def test_petwindow_show_bubble_accepts_accent_kwarg(tmp_path):
    """legacy 主窗气泡与 overlay 壳同参数契约：``accent`` 必须被接受并透传。

    修复前 ``PetWindow.show_bubble`` 没有 ``accent`` 形参——live 回复走 legacy
    宿主时会在 GUI 线程抛 TypeError（比静默丢更糟）。这条钉住两宿主契约一致。
    """
    from PySide6.QtWidgets import QApplication

    from tests.pet_window_fakes import make_pet_window
    from tests.test_sprite_bubble import FakeBubble

    _app = QApplication.instance() or QApplication([])
    win = make_pet_window(tmp_path)
    bubble = FakeBubble()
    win._speech_bubble = bubble
    try:
        assert win.show_bubble(
            "弹幕内容", duration_ms=8000, subtitle="弹幕·回复", accent="#123456")
    finally:
        win.close()
    text, _anchor, duration, kwargs = bubble.texts[-1]
    assert text == "弹幕内容"
    assert duration == 8000
    assert kwargs.get("accent") == "#123456"