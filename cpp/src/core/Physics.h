#pragma once

#include <QList>
#include <QString>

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

}  // namespace pet::physics
