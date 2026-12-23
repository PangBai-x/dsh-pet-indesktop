#pragma once

#include <QList>
#include <QString>

#include <cmath>

namespace pet::physics {

/// 拖拽物理纯函数（从旧 Python `pet/physics.py` 移植，常量口径保持一致）。
///
/// 只做数学：弹簧跟随 / 松手初速估算 / 抛掷积分与边界反弹 / 静止判定；
/// 窗口位置与定时器的搬运在 `PetWindow`。

// ---- 拖拽弹簧 ----
inline constexpr double kSpringK = 200.0;
inline constexpr double kSpringC = 30.0;

// ---- 松手初速估算 ----
inline constexpr double kTrailKeepSeconds = 0.15;
inline constexpr double kReleaseWindowSeconds = 0.12;
inline constexpr double kReleaseStaleSeconds = 0.15;
inline constexpr double kMinSpanSeconds = 0.02;
inline constexpr double kSegMinDt = 0.008;
inline constexpr double kDeadZoneSpeed = 500.0;
inline constexpr double kMaxThrowSpeed = 6000.0;
inline constexpr double kPeakWeight = 0.5;
inline constexpr double kAccelRef = 8000.0;
inline constexpr double kAccelGainMax = 0.6;

// ---- 抛掷 ----
inline constexpr double kGravity = 1400.0;
inline constexpr double kRestitution = 0.68;
inline constexpr double kGroundFriction = 2.5;
inline constexpr double kRestVy = 40.0;
inline constexpr double kGroundBounceStopVy = 120.0;
inline constexpr double kRestVx = 15.0;
inline constexpr double kWallBounceStopVx = 60.0;

// ---- 弹弓（不可配置常量，M4-T10-4 自旧 Python `pet/physics.py` 弹弓段移植）----
inline constexpr double kSlingshotMinDistance = 24.0;
inline constexpr double kSlingshotMaxDistance = 160.0;
inline constexpr double kSlingshotBaseSpeed = 900.0;
inline constexpr double kSlingshotMaxDeformation = 1.3;

// ---- 扔蛋彩蛋（M4-T10-4，自旧 Python `pet/throw_egg.py` 移植）----
// 速度低于该阈值且触碰边界时结束旋转（贴地防抖；不设飞行时间上限）。
inline constexpr double kThrowEggRecoverSpeed = 780.0;
// 空中继续跟随速度方向的最低速度（空中无连续碰撞，阈值低得多）。
inline constexpr double kThrowEggAirFollowSpeed = 150.0;

/// 拖拽轨迹采样点（时间秒 / 窗口左上角物理坐标）。
struct TrailSample {
    double t = 0.0;
    double x = 0.0;
    double y = 0.0;
};

struct Velocity {
    double vx = 0.0;
    double vy = 0.0;
    double speed() const;
};

struct ThrowBounds {
    double left = 0.0;
    double top = 0.0;
    double right = 0.0;
    double bottom = 0.0;
};

struct ThrowState {
    double px = 0.0;
    double py = 0.0;
    double vx = 0.0;
    double vy = 0.0;
    bool bounced = false;
};

/// 力度档位归一：`gentle / standard / strong / crazy`，不认识回落 `standard`。
QString normalizeThrowStrength(const QString &value);
/// 甩出速度上限（px/s，软上限的 cap）。
double throwSpeedCap(const QString &strength);
/// 软上限：`cap*(1-e^(-s/cap))`，任意力度仍可区分、渐近不超过 cap。
double softClampSpeed(double speed, double cap = kMaxThrowSpeed);
/// 过阻尼弹簧单轴速度步进（调用方随后 `x += v*dt`）。
double springVelocity(double v, double x, double target, double dt,
                      double k = kSpringK, double c = kSpringC);
/// 由拖拽轨迹估算松手初速：短窗口端点均速与峰值分段速度加权 + 末段加速增益。
Velocity estimateReleaseVelocity(const QList<TrailSample> &trail, double now,
                                 double cap = kMaxThrowSpeed);
/// 抛掷单步积分 + 边界反弹（重力、地面摩擦、碰边恢复系数、低速截止）。
ThrowState throwStep(const ThrowState &state, double dt, const ThrowBounds &bounds);
/// 抛掷终止判定：贴地且双轴低速，或碰边后整体低速。
bool isAtRest(const ThrowState &state, double bottom);

// ---- 弹弓（M4-T10-4）----

/// 弹弓瞄准各向异性形变：拉伸/压缩轴投影到 widget 轴，任意拉拽角度连续无分支。
struct SlingshotDeformation {
    double sx = 1.0;
    double sy = 1.0;
};
SlingshotDeformation slingshotDeformation(double pullX, double pullY, double progress,
                                          double maximum = kSlingshotMaxDeformation);
/// 拉拽距离 → ease-out 发射速度（低于最小距离返回 0；上限由调用方力度档决定）。
double slingshotSpeed(double distance, double minimum, double maximum, double cap);
struct SlingshotPoint {
    double x = 0.0;
    double y = 0.0;
};
/// 首飞抛物线采样（相对发射起点的偏移列表；轨迹预览用）。
QList<SlingshotPoint> slingshotTrajectory(double vx, double vy, double duration = 0.8,
                                          int points = 12, double gravity = kGravity);
/// 抛掷飞行期动画播放倍率：1.0 + min(speed/1400, 1) * 0.75（高速频闪修法）。
double flightAnimSpeed(double speedPxS);
/// 扔蛋旋转角：屏幕坐标 y 朝下——向右飞=90°、向下=180°、向上=0°、向左=270°。
inline double throwEggAngle(double vx, double vy) {
    return 90.0 + std::atan2(vy, vx) * 57.295779513082320877;
}

}  // namespace pet::physics
