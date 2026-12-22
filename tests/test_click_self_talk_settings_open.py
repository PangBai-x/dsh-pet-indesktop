# -*- coding: utf-8 -*-
"""点击回应 vs 设置页抑制位（2026-12-21 用户实测：设置页开着时点桌宠只响不出话）。

用户口径：「点击桌宠为什么点击只有音效和动作不会自言自语了，这会儿又恢复了」。
日志对上了：07:43 设置页进程起来 → 之后几十次点击只有点击音效；08:15:49 设置页
保存关闭 → 之后每次点击都跟着一条语音合成。也就是说不是偶发——``bubble_blocked``
把「设置页抑制位」也当成拦点击回应的理由。设置页抑制的本意是别让**提醒**盖住
设置界面（上游 9fcbe04），而点击回应是用户亲手点出来的交互应答（与「免打扰期间
必须照常冒」同一个道理，issue #208），不该被它吞掉，更不该吞得一声不吭。

契约：
- 点击回应（``show_click_self_talk`` 的同步调用链内）：设置页抑制位不拦；
- 飞行态照拦（飞行中冒泡是穿帮，与抑制位无关）；
- 周期自言自语 / 直接调用 ``_show_random_self_talk`` / ``_show_self_talk_text``：
  行为逐字不变——设置页开着照旧不出泡；
- 放行只在那一串同步调用内有效：调用返回（含抛异常）后门禁复原；
- legacy（PetWindow）与 overlay（壳 / 子宠宿主）两种宿主同一口径。
"""
from __future__ import annotations

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest

from PySide6.QtCore import QRect
from PySide6.QtWidgets import QApplication

from pet import window_alerts
from pet.window import PetWindow

app = QApplication.instance() or QApplication([])


class _Cfg(dict):
    def __init__(self, values, bound=()):
        super().__init__(values)
        self._bound = list(bound)

    def click_talk_texts_for(self, character_id, click_name):
        return list(self._bound)


class _Bubble:
    def __init__(self):
        self.shown: list[str] = []

    def show_text(self, text, anchor, duration_ms, *, pet_scale=1.0):
        self.shown.append(text)
        return True

    def isVisible(self):  # noqa: N802 - 点击门禁轮询会问「点击气泡还在吗」
        return False


class _LegacyPet:
    """PetWindow 的最小宿主：文本 / 随机两条都走**真实** seam（PetWindow 的薄委托）。"""

    def __init__(self, *, suppressed=True, bound=()):
        self.cfg = _Cfg({"character": "dafeiyu", "self_talk_image_chance": 0}, bound)
        self._bubble_suppressed = suppressed
        self._speech_bubble = _Bubble()
        self.scale = 1.0
        self._self_talk_texts = ["再陪你一会儿。"]
        self._self_talk_images = []
        self._self_talk_duration_seconds = 3.0
        self._last_self_talk_text = None
        self._sticky_bubble_active = False
        self._alert_current = None

    def visible_content_rect(self):
        return QRect(10, 20, 180, 240)

    _show_self_talk_text = PetWindow._show_self_talk_text
    _show_random_self_talk = PetWindow._show_random_self_talk


# ---------------------------------------------------------------- legacy 宿主
def test_click_response_passes_settings_suppression_legacy():
    pet = _LegacyPet(suppressed=True)
    # 基线：设置页开着，周期自言自语 / 直接落地照旧被抑制（上游语义不动）
    assert PetWindow._show_random_self_talk(pet) is False
    assert PetWindow._show_self_talk_text(pet, "直接调用") is False
    assert pet._speech_bubble.shown == []

    assert window_alerts.show_click_self_talk(pet, "click-1") is True
    assert pet._speech_bubble.shown == ["再陪你一会儿。"]

    # 放行只在点击那串同步调用内：返回后门禁复原
    assert window_alerts.click_response_active() is False
    assert PetWindow._show_random_self_talk(pet) is False
    assert len(pet._speech_bubble.shown) == 1


def test_click_response_with_bound_line_passes_settings_suppression():
    """绑定了台词的点击动画走文本落地那条（``_show_self_talk_text``），同一口径。"""
    pet = _LegacyPet(suppressed=True, bound=["今天也要好好吃饭。"])
    assert PetWindow._show_self_talk_text(pet, "直接调用") is False

    assert window_alerts.show_click_self_talk(pet, "click-1") is True
    assert pet._speech_bubble.shown == ["今天也要好好吃饭。"]


def test_click_response_without_settings_still_works():
    """没开设置页时行为不变（回归护栏：放行逻辑不许把正常路径改坏）。"""
    pet = _LegacyPet(suppressed=False)
    assert window_alerts.show_click_self_talk(pet, "click-1") is True
    assert pet._speech_bubble.shown == ["再陪你一会儿。"]


# ---------------------------------------------------------------- 飞行态照拦
class _FlyingPet(_LegacyPet):
    """带 sprite 级飞行态的宿主（overlay 口径：``_bubble_blocked`` = 抑制位 或 飞行）。"""

    def _sprite_in_flight(self, sprite=None):
        return True

    def _bubble_blocked(self, sprite=None):
        return bool(self._bubble_suppressed) or self._sprite_in_flight(sprite)


def test_click_response_still_blocked_while_flying():
    pet = _FlyingPet(suppressed=False)
    assert window_alerts.show_click_self_talk(pet, "click-1") is False
    assert pet._speech_bubble.shown == []
    assert window_alerts.click_response_active() is False


# ---------------------------------------------------------------- 异常复原
def test_response_pass_is_reset_when_host_raises():
    pet = _LegacyPet(suppressed=True)

    def boom(text):
        raise RuntimeError("bubble gone")

    pet._show_self_talk_text = boom
    with pytest.raises(RuntimeError):
        window_alerts.show_click_self_talk(pet, "click-1")

    assert window_alerts.click_response_active() is False
    assert PetWindow._show_random_self_talk(pet) is False


# ---------------------------------------------------------------- overlay 宿主
def test_click_response_passes_settings_suppression_overlay(tmp_path):
    """overlay 壳：设置页抑制位置位后点 sprite，照常冒泡；周期自言自语照旧被抑制。"""
    import tests.test_overlay_self_talk as talk

    shell, _config = talk._make_shell(
        tmp_path, talk._talk_values(click_show_self_talk=True))
    try:
        shell.overlay.show()
        shell.set_bubble_suppressed(True)
        assert shell._show_random_self_talk() is False, "周期自言自语照旧被设置页抑制"

        talk._click_sprite(shell)

        assert shell._speech_bubble is not None
        assert shell._speech_bubble._raw_text == "自言自语台词"
        assert shell._show_random_self_talk() is False, "点击返回后门禁必须复原"
    finally:
        shell.set_bubble_suppressed(False)
        talk._cleanup(shell)


def test_overlay_click_still_blocked_while_flying(tmp_path):
    """overlay：飞行集合里那只照旧不出点击回应（放行的只是抑制位那一位）。"""
    import tests.test_overlay_self_talk as talk

    shell, _config = talk._make_shell(
        tmp_path, talk._talk_values(click_show_self_talk=True))
    try:
        shell.overlay.show()
        shell._flying_sprites.add(shell.sprite)
        talk._click_sprite(shell)
        assert shell._speech_bubble is None or not shell._speech_bubble.isVisible()
        assert window_alerts.click_response_active() is False
    finally:
        shell._flying_sprites.discard(shell.sprite)
        talk._cleanup(shell)
