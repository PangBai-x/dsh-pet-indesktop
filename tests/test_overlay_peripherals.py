# -*- coding: utf-8 -*-
"""Phase 3b/3c offscreen 单测（QT_QPA_PLATFORM=offscreen 可跑）。

覆盖：
- OverlayWindow 位置监听（add/remove_position_listener）：rect 变化触发 /
  视觉无变化（advance 返回 None）不触发 / 仅帧变化（rect 未动）不触发 /
  remove 后不再触发 / remove_sprite 连带清理；
- 气泡锚点换算纯函数 sprite_anchor_rect_global（overlay 局部 → 全局）；
- 真实 PetSpeechBubble 经 SpriteBubbleFollower 跟随 sprite 位移。

D52：灵动岛整体退役，本文件原「岛静态成员 / 撞岛反馈 / 真实岛构造接线」四例同批删除。

whale.10：可见性闸门 ``OverlayVisibilityGate`` 随「光标隐藏自动穿透」一并退役
（它只服务 20Hz 光标探测表），本文件的 O2 用例同批删除。

纪律：同步直调 _on_tick(dt=...) / 事件处理器，不启动真实 QTimer、不固定
sleep 赌时序（AGENTS.md 时序测试纪律）。
"""
from __future__ import annotations

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QPoint, QPointF, QRect, Qt
from PySide6.QtGui import QImage
from PySide6.QtWidgets import QApplication

from pet.config import Config
from pet.overlay_window import OverlayWindow
from pet.sprite_bubble import SpriteBubbleFollower, sprite_anchor_rect_global

app = QApplication.instance() or QApplication([])


# ---------------------------------------------------------------- 假件
class FakeSprite:
    """纯 QImage 假 sprite：与 PetSprite 同一组协议方法（同 test_overlay_window）。"""

    def __init__(self, pos, size=(40, 30), *, movable=False):
        self.pos = QPointF(*pos)
        self._size = size
        self.image = QImage(size[0], size[1], QImage.Format.Format_ARGB32)
        self.image.fill(0xFF336699)
        self.velocity = QPointF(0, 0)
        self.movable = movable
        self.frame_dirty = False
        self.scale = 1.0

    def rect(self):
        return QRect(int(self.pos.x()), int(self.pos.y()), self._size[0], self._size[1])

    def alpha_at(self, local):
        return 255

    def advance(self, dt):
        old = self.rect()
        if self.movable:
            self.pos += self.velocity * dt
        new = self.rect()
        if new != old or self.frame_dirty:
            self.frame_dirty = False
            return (old, new)
        return None

    def paint(self, painter):
        pass



def _overlay() -> OverlayWindow:
    return OverlayWindow()



# ---------------------------------------------------------------- 位置监听
def test_position_listener_fires_on_rect_change():
    overlay = _overlay()
    sprite = FakeSprite((10, 10), movable=True)
    sprite.velocity = QPointF(100, 0)
    overlay.add_sprite(sprite)
    seen = []
    overlay.add_position_listener(sprite, seen.append)
    overlay._on_tick(dt=0.1)
    assert seen == [sprite]


def test_position_listener_not_fired_without_visual_change():
    overlay = _overlay()
    sprite = FakeSprite((10, 10), movable=True)  # velocity 为 0 → advance 返回 None
    overlay.add_sprite(sprite)
    seen = []
    overlay.add_position_listener(sprite, seen.append)
    overlay._on_tick(dt=0.1)
    assert seen == []


def test_position_listener_not_fired_when_only_frame_changes():
    overlay = _overlay()
    sprite = FakeSprite((10, 10), movable=False)
    sprite.frame_dirty = True  # advance 返回 (old, new) 但 old == new
    overlay.add_sprite(sprite)
    seen = []
    overlay.add_position_listener(sprite, seen.append)
    overlay._on_tick(dt=0.1)
    assert seen == []


def test_remove_position_listener_stops_callbacks():
    overlay = _overlay()
    sprite = FakeSprite((10, 10), movable=True)
    sprite.velocity = QPointF(100, 0)
    overlay.add_sprite(sprite)
    seen = []
    overlay.add_position_listener(sprite, seen.append)
    overlay.remove_position_listener(sprite, seen.append)
    overlay.remove_position_listener(sprite, seen.append)  # 重复注销是 no-op
    overlay._on_tick(dt=0.1)
    assert seen == []


def test_remove_sprite_drops_position_listeners():
    overlay = _overlay()
    sprite = FakeSprite((10, 10), movable=True)
    overlay.add_sprite(sprite)
    overlay.add_position_listener(sprite, lambda s: None)
    overlay.remove_sprite(sprite)
    assert sprite not in overlay._position_listeners


# ---------------------------------------------------------------- 气泡锚点换算（纯函数）
def test_sprite_anchor_rect_global_converts_origin():
    sprite = FakeSprite((100, 50), size=(80, 60))
    anchor = sprite_anchor_rect_global(sprite, QPoint(10, 20))
    assert anchor == QRect(110, 70, 80, 60)


def test_sprite_anchor_rect_global_zero_origin():
    sprite = FakeSprite((7, 9), size=(40, 30))
    anchor = sprite_anchor_rect_global(sprite, QPoint(0, 0))
    assert anchor == QRect(7, 9, 40, 30)


# ---------------------------------------------------------------- 真实气泡跟随
def test_bubble_follower_real_bubble_follows_sprite():
    overlay = _overlay()
    sprite = FakeSprite((100, 200), movable=True)
    overlay.add_sprite(sprite)
    follower = SpriteBubbleFollower(overlay, sprite)
    try:
        assert follower.bubble is not None
        assert follower.say("测试一句") is True
        assert follower.bubble.isVisible()
        before = follower.bubble.pos()
        sprite.velocity = QPointF(100, 0)
        overlay._on_tick(dt=0.2)  # sprite 右移 20px → 位置监听 → 气泡直移跟随
        after = follower.bubble.pos()
        assert after.x() - before.x() == 20
        assert after.y() == before.y()
        assert follower.say("") is False  # 空文案静默降级
    finally:
        follower.close()
    assert sprite not in overlay._position_listeners


