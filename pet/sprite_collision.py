# -*- coding: utf-8 -*-
"""进程内碰撞世界（单合成窗架构 Phase 2）：多 sprite 碰撞的每 tick 直调结算。

架构背景见 .scratch/single-overlay-window/spec.md：碰撞从"跨进程 QLocal
协调者（选举/心跳/快照/冲量编解码转发）"退化为进程内直调——overlay 的
before_sprites_advance 钩子里调用 tick(sprites, dt)，无 IPC、无选举、
无快照版本协商，数学全部复用 pet/collision.py（零 Qt 纯 Python）。

与已退役的旧多进程实现（collision_ipc 协调者 tick + collision_client 冲量应用，
4.4b 已删除）的语义对照：

保留：
- 拖拽中的 sprite 视为无限质量（撞得动别人，自己不动；FLAG_DRAGGING 语义）；
- 隐藏（``visible`` 为假）的 sprite 整只退出成员快照（判据与 overlay 逐像素
  命中同源），不作隐形障碍物；
- 高速防穿透：帧间圆链扫掠（swept_circle_chain_collision，TOI 语义）；
- 纯位置分离（j==0 且 sep>0）按 pair 去抖 0.24s（秒基，= T0 15 tick 的墙钟
  等价；tick 口径在 M-1 降档后会被放大 15~60 倍，见 SEPARATION_DEBOUNCE_SECS）；
- 位移分离按求解器的 per-sprite **累计**记账一次写回（``combined`` 的
  total_dx/total_dy），不透支到下一 tick，每只 sprite 只 set_pos 一次；
- 真撞击阈值：dv >= 300px/s、已 thrown 成员继续吸收冲量的下限 50px/s
  （对齐 window.py 的 COLLISION_HIT_MIN_DV / COLLISION_CONTACT_DV_FLOOR）；
- 速度写回过 soft_clamp_speed 软上限（对齐旧实现的限速分支）。

简化（进程内直调后自然消亡）：
- 无 epoch/watermark 去重、无 seq 版本化扫掠（每 tick 全量重算，N 很小）、
  无 contact deviation 偏差豁免（协调者与客户端不再有时序差）、
  无 predicted bounce 对账、无快照发布/编解码。

D124：静态成员接口（``add_static_member`` / ``remove_static_member``，为灵动岛
预留；灵动岛 D52 退役后产品侧再无注册者）整体删除——果冻墙恢复系数
（``collision.STATIC_RESTITUTION``）、岛速时效、落岛落定与「探头 × 岛」豁免
随之不在，碰撞世界只剩宠-宠 pair。

本模块刻意保持零 Qt：交互状态协议字面量（"normal"/"drag"/"thrown"）与
pet/pet_sprite.py 的 INTERACTION_* 常量保持一致，但不 import pet_sprite
（它依赖 PySide6）；sprite 按鸭子类型消费（pos/set_pos/velocity/set_velocity/
rect()/interaction_state/dragging/scale/visible/collision_enabled），纯逻辑可
脱离 QApplication 单测。``collision_enabled`` 缺省 True = 该 sprite 参与宠-宠
碰撞（per-sprite 资格位，见 G4）。
``visible`` 缺省 True，为假即整只退出碰撞世界（判据与 overlay_window.sprite_at
的隐藏排除同源：``getattr(sprite, "visible", True)``）。
"""

from __future__ import annotations

import math
import time
from dataclasses import dataclass
from typing import Callable, Dict, List, Sequence, Tuple

from . import collision
from . import physics

# 交互状态协议字面量：与 pet/pet_sprite.py 的 INTERACTION_NORMAL/DRAG/THROWN
# 一一对应（不 import 以保持零 Qt，见模块 docstring）。
INTERACTION_NORMAL = "normal"
INTERACTION_DRAG = "drag"
INTERACTION_THROWN = "thrown"

# 真撞击阈值（语义对齐 window.py:147-150 与已退役碰撞客户端的判定分支）
HIT_MIN_DV = 300.0          # COLLISION_HIT_MIN_DV：普通对 |dv| 阈值 (px/s)
CONTACT_DV_FLOOR = 50.0     # 已 thrown 成员继续吸收冲量的下限 (px/s)

# 纯位置分离去抖窗口（秒基：0.24s = T0 15 tick 的墙钟等价）。
# 旧口径按 tick 计数（协调者固定 T0，15 tick 就是 0.24s）；M-1 闲置降档后
# tick 间隔被拉到 T2 的 250ms / T3 的 1000ms，同一「15 tick」在墙钟上放大
# 15~60 倍（T3 下 15 秒不分离）——贴贴抖动抑制反而变成"长时间不分开"。
SEPARATION_DEBOUNCE_SECS = 0.24
# 拖拽成员速度上限（px/s）：拖拽中的 sprite 自身 velocity 恒 0（on_press
# 清零、on_move 只 set_pos），碰撞世界按相邻 tick 位置差估速度喂给求解器
# ——否则拖鱼撞鱼 vn≈0 只剩位置平推。上限防光标瞬移把速度放大成荒诞值。
DRAG_VELOCITY_CAP = 3000.0


@dataclass(frozen=True)
class CollisionEvent:
    """一次真撞击事件（on_collision 回调负载）。

    只对冲量非零且至少一侧达到真撞击阈值的 pair 触发；轻触（仅位置分离）
    不触发（对齐现架构"只有有分量的撞击才响"的音效纪律）。
    """
    tick: int
    pair: str           # "a|b"（字典序）
    a: str
    b: str
    j: float            # 法向冲量大小
    nx: float           # 碰撞法线（从 a 指向 b）
    ny: float
    contact_x: float    # 接触点（世界/overlay 局部坐标）
    contact_y: float


class SpriteCollisionWorld:
    """进程内碰撞世界：每 tick 把 sprites 快照成 MemberState，求解后写回。"""

    def __init__(
        self,
        *,
        restitution: float = collision.DEFAULT_RESTITUTION,
        friction: float = collision.DEFAULT_FRICTION,
        impulse_cap: float = collision.DEFAULT_IMPULSE_CAP,
        mass_scale: float = collision.DEFAULT_MASS_SCALE,
        hit_min_dv: float = HIT_MIN_DV,
        contact_dv_floor: float = CONTACT_DV_FLOOR,
        speed_cap: float = physics.MAX_THROW_SPEED,
        separation_debounce_secs: float = SEPARATION_DEBOUNCE_SECS,
        max_separation_iterations: int = 4,
        clock: Callable[[], float] = time.monotonic,
    ) -> None:
        self.restitution = float(restitution)
        self.friction = float(friction)
        self.impulse_cap = float(impulse_cap)
        self.mass_scale = float(mass_scale)
        self.hit_min_dv = float(hit_min_dv)
        self.contact_dv_floor = float(contact_dv_floor)
        self.speed_cap = float(speed_cap)
        self.separation_debounce_secs = max(0.0, float(separation_debounce_secs))
        self.max_separation_iterations = int(max_separation_iterations)
        # 时钟可注入（测试用假钟推进去抖窗口，不 sleep 赌时序）
        self._clock = clock if callable(clock) else time.monotonic

        self._tick = 0
        self._overlap_history: Dict[str, int] = {}
        # 上一 tick 的圆链快照（member_id -> circles），供帧间扫掠防穿透
        self._prev_circles: Dict[str, Sequence[Sequence[float]]] = {}
        # 纯位置分离去抖：pair -> 最近一次实际应用分离的**墙钟时刻**（秒基；
        # 旧实现记 tick 号，降档后窗口按墙钟放大）
        self._position_only_at: Dict[str, float] = {}
        # 拖拽成员速度估计：member_id -> (vx, vy)。拖拽中的 sprite 自身
        # velocity 恒 0（on_press 清零、on_move 只 set_pos），碰撞世界按相邻
        # tick 位置差估出真实拖拽速度喂给求解器——拖鱼撞鱼才有冲量。
        self._drag_velocities: Dict[str, Tuple[float, float]] = {}
        # 位置差分采样点：member_id -> (x, y, 时刻)
        self._prev_sprite_pos: Dict[str, Tuple[float, float, float]] = {}
        self._listeners: List[Callable[[CollisionEvent], None]] = []
        # 静止豁免（P1/③-1）：上 tick 的运动签名。
        # 签名一致且无未结清交互时，求解结果可证不变，整 tick 跳过
        self._last_motion_sig: tuple | None = None

    # ---------------------------------------------------------------- 事件回调
    def add_collision_listener(self, listener: Callable[[CollisionEvent], None]) -> None:
        """注册 on_collision 监听器（音效/UI 反馈由集成层接线）；重复注册是 no-op。"""
        if listener not in self._listeners:
            self._listeners.append(listener)

    def remove_collision_listener(self, listener: Callable[[CollisionEvent], None]) -> None:
        if listener in self._listeners:
            self._listeners.remove(listener)

    # ---------------------------------------------------------------- 主入口
    def tick(self, sprites: Sequence, dt: float) -> List[collision.ImpulseResult]:
        """结算一 tick：sprites → MemberState → 扫掠+多体求解 → 写回 sprite。

        在 overlay 的 before_sprites_advance 阶段调用（行为控制器之后、抛掷
        物理控制器之前）；本方法只改 sprite 的 velocity/pos/interaction_state，
        位置积分仍由 sprite.advance(dt) 统一完成。dt 当前不直接参与结算
        （扫掠用帧间位置快照而非速度外推），保留在签名里对齐 tick 协议。
        """
        del dt  # 见 docstring：结算不依赖 dt
        sig = self._motion_signature(sprites)
        if (sig == self._last_motion_sig
                and not self._overlap_history
                and not self._position_only_at):
            # 静止豁免（P1/③-1）：无任何成员运动（位置/速度/交互态/缩放/
            # 成员集合全未变）、无未结清的重叠/分离去抖——求解结果可证与上
            # tick 相同，整 tick 跳过。外部 set_pos 经签名唤醒。
            return []
        self._tick += 1
        self._sample_drag_velocities(sprites)
        members: List[collision.MemberState] = []
        sprite_by_id: Dict[str, object] = {}
        # G4：宠物间总碰撞开关（per-sprite 资格位，默认 True = 老行为）。关掉的
        # sprite 退出**宠-宠** pair。
        disabled_ids: set = set()
        for sprite in sprites:
            # M14 隐藏成员整只退出碰撞世界（判据与 overlay_window.sprite_at 的
            # 逐像素命中同源）：否则隐藏的宠是隐形障碍墙，照样推开/撞飞可见的
            # 宠、照样触发碰撞反馈。退出快照即自动退出 _prev_circles（帧末按
            # 成员重建）与连续重叠记账（求解器按当前 pair 重建 history）。
            if not getattr(sprite, "visible", True):
                continue
            member = self._member_from_sprite(sprite)
            members.append(member)
            sprite_by_id[member.runtime_id] = sprite
            if not getattr(sprite, "collision_enabled", True):
                disabled_ids.add(member.runtime_id)
        self._prune_position_only_members({m.runtime_id for m in members})

        results: List[collision.ImpulseResult] = []
        if len(members) >= 2:
            swept = self._swept_collisions(members)
            results, combined, self._overlap_history = collision.solve_multi_body_collision(
                members,
                tick=self._tick,
                overlap_history=self._overlap_history,
                restitution=self.restitution,
                friction=self.friction,
                impulse_cap=self.impulse_cap,
                max_separation_iterations=self.max_separation_iterations,
                swept_collisions=swept,
                ignored_pairs=self._ignored_pet_pairs(disabled_ids, sprite_by_id),
            )
            self._apply_results(results, sprite_by_id, combined)
        # 帧末快照：下一 tick 扫掠的 prev（存的是本 tick 结算前的真实位置，
        # 与 coordinator 比较连续客户端快照的语义一致——位移/积分的实际
        # 轨迹段整体被下一帧扫掠覆盖，方向保守，绝不提前穿透）
        self._prev_circles = {
            m.runtime_id: m.circles for m in members if m.circles is not None
        }
        self._prune_position_only_ticks()
        self._last_motion_sig = sig
        return results

    # ---------------------------------------------------------------- 内部：快照构造
    @staticmethod
    def _field(obj, name: str) -> float:
        """读数值字段（QPointF/FakePoint 的 x()/y() 方法或裸属性）。"""
        v = getattr(obj, name, None)
        if callable(v):
            return float(v())
        return float(v) if v is not None else 0.0

    @classmethod
    def _motion_signature(cls, sprites: Sequence) -> tuple:
        """成员运动签名（静止豁免判据）：成员集合 + 位置 + 速度 + 交互态 +
        缩放 + 宠-宠碰撞资格 + 可见性——结算读取的全部动态输入；任一变化即
        重新求解。

        ``collision_enabled`` 必须入签名：开关热切本身不改变位置/速度，若不入
        签名，「全静止时切开关」会被静止豁免当成"结果不变"整 tick 跳过（旧
        多进程层对同一件事是 ``update_policy`` 里置 membership_dirty + 清求解
        历史，见 collision_ipc._clear_solver_history）。``visible`` 同理：隐藏
        让成员整只退出快照（成员集合变了），不入签名时"全静止 + 切可见性"会被
        当成结果不变跳过。
        """
        items = []
        for sprite in sprites:
            pos = getattr(sprite, "pos", None)
            vel = getattr(sprite, "velocity", None)
            items.append((
                cls._member_id(sprite),
                cls._field(pos, "x"), cls._field(pos, "y"),
                cls._field(vel, "x"), cls._field(vel, "y"),
                getattr(sprite, "interaction_state", None),
                cls._is_dragging(sprite),
                float(getattr(sprite, "scale", 0.0) or 0.0),
                bool(getattr(sprite, "collision_enabled", True)),
                bool(getattr(sprite, "visible", True)),
            ))
        return tuple(items)

    @staticmethod
    def _member_id(sprite) -> str:
        """sprite 的碰撞世界成员 id：优先用 sprite.collision_id（若暴露），
        否则回退对象身份（进程内生命周期内稳定）。"""
        override = getattr(sprite, "collision_id", None)
        return str(override) if override else f"sprite-{id(sprite)}"

    @staticmethod
    def _is_dragging(sprite) -> bool:
        return bool(getattr(sprite, "dragging", False)) or \
            getattr(sprite, "interaction_state", INTERACTION_NORMAL) == INTERACTION_DRAG

    def _sample_drag_velocities(self, sprites: Sequence) -> None:
        """按相邻 tick 位置差估拖拽成员速度（喂求解器的相对法向速度）。

        拖拽中的 sprite 自身 velocity 恒 0（on_press 清零、on_move 只
        set_pos），不估速度拖鱼撞鱼只剩位置平推。
        只对拖拽成员计算；退出拖拽即清（松手后的抛掷速度由
        estimate_release_velocity 写回 sprite.velocity，不走本通道）。
        """
        now = self._clock()
        new_prev: Dict[str, Tuple[float, float, float]] = {}
        for sprite in sprites:
            mid = self._member_id(sprite)
            pos = getattr(sprite, "pos", None)
            if pos is None:
                continue
            x, y = float(pos.x()), float(pos.y())
            dragging = self._is_dragging(sprite)
            prev = self._prev_sprite_pos.get(mid)
            if dragging and prev is not None:
                dtw = now - prev[2]
                if dtw > 1e-3:
                    vx = (x - prev[0]) / dtw
                    vy = (y - prev[1]) / dtw
                    speed = math.hypot(vx, vy)
                    if speed > DRAG_VELOCITY_CAP:
                        vx *= DRAG_VELOCITY_CAP / speed
                        vy *= DRAG_VELOCITY_CAP / speed
                    self._drag_velocities[mid] = (vx, vy)
            elif not dragging:
                self._drag_velocities.pop(mid, None)
            new_prev[mid] = (x, y, now)
        self._prev_sprite_pos = new_prev

    def _member_from_sprite(self, sprite) -> collision.MemberState:
        # V-2：碰撞体口径 = 稳定身体框（body_box×scale），与旧架构
        # 7ee8a34「鱼-鱼碰撞体改用身体框」一致；此前用整 canvas 矩形，
        # 含透明边，两鱼隔一个画布边距就弹开。无 body_rect 的鸭式
        # sprite（测试假对象/未声明 body_box 角色）回退整矩形。
        rect = sprite.rect()
        body = sprite.body_rect() if hasattr(sprite, "body_rect") else rect
        left, top = float(body.x()), float(body.y())
        w, h = float(body.width()), float(body.height())
        circles = collision.circles_from_rect(left, top, w, h)
        dragging = self._is_dragging(sprite)
        flags = collision.FLAG_VISIBLE | collision.FLAG_COLLISION_ENABLED
        if dragging:
            flags |= collision.FLAG_DRAGGING
        # 交互态随快照透出（同 FLAG_DRAGGING；纯数学层目前不读这一位）
        if getattr(sprite, "interaction_state", INTERACTION_NORMAL) == INTERACTION_THROWN:
            flags |= collision.FLAG_THROWN
        scale = float(getattr(sprite, "scale", 0.0) or collision.DEFAULT_BASE_SCALE)
        velocity = sprite.velocity
        vx, vy = float(velocity.x()), float(velocity.y())
        if dragging:
            # 拖拽成员：自身 velocity 恒 0，用位置差分估计的真实拖拽速度
            # （拖鱼撞鱼的相对速度来源；未拖拽成员不受本通道影响）。
            vx, vy = self._drag_velocities.get(
                self._member_id(sprite), (0.0, 0.0))
        return collision.MemberState(
            runtime_id=self._member_id(sprite),
            x=left + w / 2.0,
            y=top + h / 2.0,
            radius_x=w / 2.0,
            radius_y=h / 2.0,
            vx=vx,
            vy=vy,
            mass=collision.calculate_mass(
                w / 2.0, h / 2.0, scale=scale,
                collision_mass_scale=self.mass_scale),
            is_infinite_mass=dragging,  # 拖拽中 = 无限质量（FLAG_DRAGGING 语义）
            flags=flags,
            scale=scale,
            w=w,
            h=h,
            circles=circles,
        )

    # ---------------------------------------------------------------- 内部：扫掠
    def _swept_collisions(self, members: Sequence[collision.MemberState]
                          ) -> Dict[str, tuple]:
        """帧间圆链扫掠（高速防穿透）。

        coordinator 用 seq 版本号跳过未变 pair 的扫掠重算；进程内 N 很小，
        每 tick 全量重算（语义等价，省掉版本簿记）。pair key 与
        solve_multi_body_collision 内部的排序口径一致（runtime_id 字典序）。
        """
        prev = self._prev_circles
        if not prev:
            return {}
        ordered = sorted(members, key=lambda m: m.runtime_id)
        swept: Dict[str, tuple] = {}
        for i, a in enumerate(ordered):
            if a.circles is None:
                continue
            prev_a = prev.get(a.runtime_id)
            if prev_a is None:
                continue
            for b in ordered[i + 1:]:
                if b.circles is None:
                    continue
                prev_b = prev.get(b.runtime_id)
                if prev_b is None:
                    continue
                hit = collision.swept_circle_chain_collision(
                    prev_a, a.circles, prev_b, b.circles)
                if hit[0]:
                    swept[f"{a.runtime_id}|{b.runtime_id}"] = hit
        return swept

    def _ignored_pet_pairs(self, disabled_ids: set,
                           sprite_by_id: Dict[str, object]) -> "set | None":
        """关掉宠物间碰撞的 sprite 参与的 **宠-宠** pair 键集合。

        复用 ``collision.solve_multi_body_collision`` 既有的 ``ignored_pairs`` 参数
        （旧多进程层同一件事靠成员 ``FLAG_COLLISION_ENABLED`` 的 pair 过滤；
        进程内世界改成世界侧显式点名 pair，不改纯数学层）。pair 键口径必须与
        求解器内部一致：按 runtime_id 字符串序拼接（求解器先 sort 再取键）。

        成本：没有 sprite 被关时返回 ``None``——不构造 pair 表，求解器侧
        ``if ignored_pairs and ...`` 直接短路（``tick`` 仍会传一个空 ``set``，
        属顺手分配，不做微优化）。有被关的 sprite 时 O(被关数 × 成员数) 建表，
        与求解器自身的 pair 枚举同阶、O(1) 每 pair，不引入 I/O / 线程 / 定时器。
        """
        if not disabled_ids:
            return None
        ignored: set = set()
        for disabled in disabled_ids:
            for other in sprite_by_id:
                if other == disabled:
                    continue
                ignored.add(f"{disabled}|{other}" if disabled < other
                            else f"{other}|{disabled}")
        return ignored

    # ---------------------------------------------------------------- 内部：结果写回
    def _apply_results(self, results: Sequence[collision.ImpulseResult],
                       sprite_by_id: Dict[str, object],
                       combined: Dict[str, tuple[float, float, float, float]]) -> None:
        # sprite 身份 -> [sprite, dvx 累加, dvy 累加]：多 pair 冲量向量合并后
        # 一次性写回并限速（对齐 coordinator 的 combined 语义 + 客户端单点限速）
        dv_acc: Dict[int, list] = {}
        fired: List[collision.ImpulseResult] = []
        # 本轮被去抖抑制位置写回的 pair 的 per-member 累计位移（member_id ->
        # [dx, dy]）：这些 pair 的位移不许进合并累计，见下面的位置写回段
        suppressed_by_member: Dict[str, list[float]] = {}

        for res in results:
            sprite_a = sprite_by_id.get(res.a)
            sprite_b = sprite_by_id.get(res.b)
            if sprite_a is None and sprite_b is None:
                continue  # 防御：两侧都不在本 tick 的成员表（理论不发生）
            # 纯位置分离去抖（秒基 0.24s ≈ 旧协调者 15 tick 的墙钟等价；降档后
            # 不被放大）：j==0 且 sep>0 的 pair 在去抖窗口内整条跳过，防贴贴抖动
            if res.j == 0.0 and res.sep > 0.0:
                now = self._clock()
                last = self._position_only_at.get(res.pair)
                if last is not None and now - last < self.separation_debounce_secs:
                    for member_id, dx, dy in ((res.a, res.sep_dx_a, res.sep_dy_a),
                                              (res.b, res.sep_dx_b, res.sep_dy_b)):
                        cut = suppressed_by_member.setdefault(member_id, [0.0, 0.0])
                        cut[0] += dx
                        cut[1] += dy
                    continue
                self._position_only_at[res.pair] = now

            real_hit = False
            for sprite, dvx, dvy in (
                (sprite_a, res.dvx_a, res.dvy_a),
                (sprite_b, res.dvx_b, res.dvy_b),
            ):
                if sprite is None or self._is_dragging(sprite):
                    continue  # 拖拽中无限质量：求解器本就给 0，这里双保险
                hit_dv = math.hypot(dvx, dvy)
                is_real_hit = hit_dv >= self.hit_min_dv
                already_thrown = getattr(
                    sprite, "interaction_state", INTERACTION_NORMAL) == INTERACTION_THROWN
                # dv 应用口径对齐客户端：真撞击才吸收；已 thrown 的放宽到
                # contact 下限（静置接触的微冲量不吸收，防自供能原地抖动）
                if is_real_hit or (already_thrown and hit_dv >= self.contact_dv_floor):
                    acc = dv_acc.setdefault(id(sprite), [sprite, 0.0, 0.0])
                    acc[1] += dvx
                    acc[2] += dvy
                if is_real_hit:
                    real_hit = True
                    if not already_thrown:
                        # 真撞击 → 抛掷态：抛掷物理控制器接管后续重力/反弹/
                        # 落地，落地后由它切回 "normal"
                        sprite.interaction_state = INTERACTION_THROWN

            if real_hit:
                fired.append(res)

        # 位置写回：按求解器 per-sprite 的**累计**位移（combined 的 total_dx/
        # total_dy，覆盖全部迭代轮）一次到位。每只 sprite 只 set_pos 一次：
        # ① 逐 pair 只能拿到末轮增量，多轮迭代的分离量被整块丢弃、大部分重叠
        # 留到下一 tick（与连续重叠记账/去抖互相打架）；② 分次 set_pos 会被
        # body_box 钳制（非线性）逐次截断，累计口径与求解器记账不符。拖拽中
        # 位置由光标驱动 → 跳过；被去抖抑制的 pair 从累计里扣掉（该 pair 的
        # 位移不许进写回，逐 pair 时代它整条被跳过，语义保持）。
        for member_id, (_dvx, _dvy, total_dx, total_dy) in combined.items():
            sprite = sprite_by_id.get(member_id)
            if sprite is None or self._is_dragging(sprite):
                continue
            cut = suppressed_by_member.get(member_id)
            if cut is not None:
                total_dx -= cut[0]
                total_dy -= cut[1]
            self._translate(sprite, total_dx, total_dy)

        # 速度写回 + 软限速（对齐旧实现：超过 cap 才过软膝曲线）
        for sprite, dvx, dvy in dv_acc.values():
            velocity = sprite.velocity
            vx = float(velocity.x()) + dvx
            vy = float(velocity.y()) + dvy
            speed = math.hypot(vx, vy)
            if self.speed_cap > 0.0 and speed > self.speed_cap:
                clamped = physics.soft_clamp_speed(speed, self.speed_cap)
                vx *= clamped / speed
                vy *= clamped / speed
            sprite.set_velocity(type(velocity)(vx, vy))

        if self._listeners:
            for res in fired:
                event = CollisionEvent(
                    tick=res.tick, pair=res.pair, a=res.a, b=res.b, j=res.j,
                    nx=res.nx, ny=res.ny,
                    contact_x=res.contact_x, contact_y=res.contact_y)
                for listener in list(self._listeners):
                    listener(event)

    @staticmethod
    def _translate(sprite, dx: float, dy: float) -> None:
        if abs(dx) < 1e-9 and abs(dy) < 1e-9:
            return
        pos = sprite.pos
        sprite.set_pos(type(pos)(float(pos.x()) + dx, float(pos.y()) + dy))

    def _prune_position_only_ticks(self) -> None:
        """去抖表防漏：远超窗口的陈旧条目清掉（sprite 进出/churn 不积累）。"""
        if not self._position_only_at:
            return
        cutoff = self._clock() - self.separation_debounce_secs * 4
        stale = [p for p, t in self._position_only_at.items() if t < cutoff]
        for pair in stale:
            del self._position_only_at[pair]

    def _prune_position_only_members(self, present: set) -> None:
        """去抖表防漏：成员离场（隐藏退出快照/回收）即清掉它名下的条目。

        纯按墙钟清理（``_prune_position_only_ticks``）会让离场成员在窗口内
        "留着号"：它重新入场后新接触撞上旧条目，第一次分离被当成"贴贴抖动"
        抑制掉。配对键口径与求解器一致（``{runtime_id}|{runtime_id}``）。
        表空时 O(1) 早退（稳态零成本）。
        """
        if not self._position_only_at:
            return
        gone = [p for p in self._position_only_at
                if not all(part in present for part in p.split("|"))]
        for pair in gone:
            del self._position_only_at[pair]
