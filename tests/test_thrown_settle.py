# -*- coding: utf-8 -*-
"""全向抛掷落定回归：thrown sprite 必须回到 normal，且全程不凭空长能量。

本文件是 ``test_thrown_static_member_settle.py``（thrown × 灵动岛）去掉岛之后的
留存部分：D124 删除碰撞世界的静态成员接口（灵动岛 D52 退役后产品侧再无注册者），
岛泵能 / 落岛收尾那几条用例随机制一起删除；下面三条只依赖「宠-宠碰撞 e≤1 +
抛掷物理」这对仍然成立的组合，继续作为回归网。

时序纪律（AGENTS.md）：全部确定性同步驱动——碰撞世界与抛掷物理控制器都是
纯 ``tick`` 函数（无 QTimer、无线程、无 sleep），每例按固定 dt 推进固定
tick 数，不赌墙钟、不赌目录枚举顺序。
"""

from __future__ import annotations

import math

from PySide6.QtCore import QPointF, QRect

from pet import physics
from pet.sprite_collision import SpriteCollisionWorld
from pet.sprite_physics import ThrowPhysicsController

INTERACTION_NORMAL = "normal"
INTERACTION_THROWN = "thrown"

TICK_DT = 0.006
# 与原复现脚本同口径：2560×1440 活动区、sprite 从 (1100, 200) 抛出
BOUNDS = QRect(0, 0, 2560, 1440)
START_X, START_Y = 1100.0, 200.0
BODY_W, BODY_H = 120, 150
# 抛掷物理的"地板"（ThrowPhysicsController._sprite_bounds：身体框贴 bounds 底）
FLOOR_Y = float(BOUNDS.bottom()) - BODY_H
# 观察窗口（10s）——下面所有"落定"断言都按它收紧
REPRO_BUDGET_TICKS = int(10.0 / TICK_DT)

ANGLES = tuple(range(0, 360, 20))
SPEEDS = (200.0, 500.0, 900.0)


class FakeSprite:
    """鸭子类型 sprite（pos/velocity/rect/body_rect/状态），零 Qt 控件。"""

    def __init__(self, x: float, y: float, *, vx: float = 0.0, vy: float = 0.0,
                 cid: str = "fake-1") -> None:
        self.pos = QPointF(x, y)
        self.velocity = QPointF(vx, vy)
        self.interaction_state = INTERACTION_NORMAL
        self.collision_id = cid

    def rect(self) -> QRect:
        return QRect(int(self.pos.x()), int(self.pos.y()), BODY_W, BODY_H)

    def body_rect(self) -> QRect:
        return self.rect()

    def set_pos(self, p) -> None:
        self.pos = QPointF(p)

    def set_velocity(self, v) -> None:
        self.velocity = QPointF(v)

    def speed(self) -> float:
        return math.hypot(self.velocity.x(), self.velocity.y())


class Case:
    """一例抛掷的轨迹记录：落定 tick、峰值速度。"""

    def __init__(self) -> None:
        self.settle_tick: int | None = None
        self.peak_speed = 0.0


def _run_throw(angle_deg: float, speed: float, *,
               max_ticks: int = REPRO_BUDGET_TICKS) -> Case:
    """单 sprite 抛掷一例：同步推进 world.tick + physics.tick 至回 normal。"""
    world = SpriteCollisionWorld()
    controller = ThrowPhysicsController(BOUNDS)
    a = FakeSprite(START_X, START_Y)
    a.interaction_state = INTERACTION_THROWN
    ang = math.radians(angle_deg)
    a.set_velocity(QPointF(speed * math.cos(ang), speed * math.sin(ang)))
    case = Case()
    sprites = [a]
    for tick in range(max_ticks):
        world.tick(sprites, TICK_DT)
        controller.tick(sprites, TICK_DT)
        case.peak_speed = max(case.peak_speed, a.speed())
        if a.interaction_state == INTERACTION_NORMAL:
            case.settle_tick = tick
            return case
    return case


def _energy_ceiling(speed: float) -> float:
    """出手 + 重力能给出的速度物理上限：sqrt(v0² + 2g·最大落差)。

    墙体是 e≤1 的反弹面（不产能量），所以任何时刻的速率都不该超过它。
    """
    drop = FLOOR_Y - START_Y
    return math.sqrt(speed * speed + 2.0 * physics.GRAVITY * drop)


# ---------------------------------------------------------------- 落定矩阵
def test_thrown_matrix_all_settle_within_repro_budget():
    """18 角度 × 3 速度全向抛掷：每一例都在 10s 内回 normal（地板物理没被改坏）。"""
    stuck = [(ang, speed) for ang in ANGLES for speed in SPEEDS
             if _run_throw(ang, speed).settle_tick is None]
    assert stuck == [], f"thrown 未落定：{stuck}"


def test_thrown_speed_never_exceeds_throw_plus_gravity_ceiling():
    """无能量增长：整段飞行的速率不超过出手 + 重力的物理上限。"""
    bad = []
    for ang in ANGLES:
        for speed in SPEEDS:
            case = _run_throw(ang, speed)
            if case.peak_speed > _energy_ceiling(speed) + 1e-6:
                bad.append((ang, speed, case.peak_speed, _energy_ceiling(speed)))
    assert bad == [], f"峰值速度越过物理上限：{bad}"


# ---------------------------------------------------------------- 多 sprite fuzz
def _fuzz_sprites(count: int, seed: int) -> list[FakeSprite]:
    """确定性伪随机（线性同余）：角度/速度/起点都可复现，不依赖 random 实现。

    起点按 260px 横向错开（身体框 120 宽），避免出生即重叠——重叠开局的
    冲量会把能量在 sprites 之间搬来搬去，干扰"无能量增长"的系统能断言。
    """
    out = []
    state = seed
    for i in range(count):
        state = (1103515245 * state + 12345) % (1 << 31)
        angle = (state % 36000) / 100.0
        state = (1103515245 * state + 12345) % (1 << 31)
        speed = 200.0 + (state % 700)
        x = 860.0 + 260.0 * i
        sprite = FakeSprite(x, START_Y, cid=f"fuzz-{i}")
        sprite.interaction_state = INTERACTION_THROWN
        ang = math.radians(angle)
        sprite.set_velocity(QPointF(speed * math.cos(ang), speed * math.sin(ang)))
        out.append(sprite)
    return out


def _system_energy(sprites) -> float:
    """系统机械能（地板为零势面）之和：½v² + g·(地板 - y)。"""
    return sum(0.5 * s.speed() ** 2
               + physics.GRAVITY * (FLOOR_Y - s.pos.y())
               for s in sprites)


def test_multi_sprite_throw_fuzz_settles_without_energy_growth():
    """2~3 只 sprite 混合场景：全部落定，系统能量不增长。

    纯 e≤1 的宠-宠碰撞 + 重力 + 地板不会创生机械能：全过程系统能量不得超过
    出手时刻的总能量。
    """
    for count in (2, 3):
        for seed in (1, 7, 99):
            world = SpriteCollisionWorld()
            controller = ThrowPhysicsController(BOUNDS)
            sprites = _fuzz_sprites(count, seed)
            budget = _system_energy(sprites)
            peak = budget
            settled_at = None
            for tick in range(REPRO_BUDGET_TICKS * 2):   # 混合场景给 2× 预算
                world.tick(sprites, TICK_DT)
                controller.tick(sprites, TICK_DT)
                peak = max(peak, _system_energy(sprites))
                if all(s.interaction_state == INTERACTION_NORMAL for s in sprites):
                    settled_at = tick
                    break
            stuck = [s.collision_id for s in sprites
                     if s.interaction_state != INTERACTION_NORMAL]
            assert stuck == [], f"多 sprite 未落定 n={count} seed={seed}: {stuck}"
            assert settled_at is not None
            assert peak <= budget + 1e-6, (
                f"系统能量增长 n={count} seed={seed}: peak={peak} budget={budget}")
            for s in sprites:
                assert s.velocity == QPointF(0, 0)
