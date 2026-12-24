#pragma once

#include <QJsonObject>

namespace pet::collision {

/// 旧版 `pet/config.py` `_clean_collision_data` 的 7 键设置与 `pet/collision.py`
/// 两体碰撞冲量纯函数（M4-T63）。
///
/// C++ 版沿用单宠拓扑，不会在同一桌面派生第二只桌宠；本模块把旧版仍存活的
/// 碰撞设置组与纯数学求解完整保留，供配置导入/导出、设置页与后续多宠拓扑复用。
inline constexpr double kDefaultBaseScale = 0.72;
inline constexpr double kMinApproachSpeed = 80.0;
inline constexpr bool kDefaultEnabled = true;
inline constexpr double kDefaultRestitution = 0.82;
inline constexpr double kDefaultFriction = 0.08;
inline constexpr double kDefaultMassScale = 1.0;
inline constexpr double kDefaultImpulseCap = 9000.0;
inline constexpr bool kDefaultSoundEnabled = true;
inline constexpr double kDefaultSoundVolume = 0.70;

struct Settings {
    bool enabled = kDefaultEnabled;
    double restitution = kDefaultRestitution;
    double friction = kDefaultFriction;
    double massScale = kDefaultMassScale;
    double impulseCap = kDefaultImpulseCap;
    bool soundEnabled = kDefaultSoundEnabled;
    double soundVolume = kDefaultSoundVolume;
};

/// 逐项按旧版范围钳制；非有限数/类型不符回出厂默认。
Settings clean(const Settings &raw);
Settings fromJson(const QJsonObject &obj);
QJsonObject toJson(const Settings &s);

/// 质量按体型/缩放加权并限定 0.5~2.5，全局倍率照常参与。
double massForScale(double scale, double massScale);

struct Body {
    double vx = 0.0;
    double vy = 0.0;
    double mass = 1.0;
    bool infiniteMass = false;
};

struct Impulse {
    double jn = 0.0;
    double dvxA = 0.0;
    double dvyA = 0.0;
    double dvxB = 0.0;
    double dvyB = 0.0;
};

/// 求解两体碰撞冲量（nx, ny 为从 A 指向 B 的单位法线）；
/// 低速接触 e=0、无限质量体吸能 e=0、库仑摩擦上限与每质量冲量上限同旧版。
Impulse solveImpulse(const Body &a, const Body &b, double nx, double ny,
                     const Settings &settings);

}  // namespace pet::collision
