#include "core/CollisionSettings.h"

#include <algorithm>
#include <cmath>

namespace pet::collision {
namespace {

double clampDouble(const QJsonValue &value, double fallback, double lo, double hi) {
    if (!value.isDouble())
        return fallback;
    const double x = value.toDouble();
    if (!std::isfinite(x))
        return fallback;
    return std::clamp(x, lo, hi);
}

}  // namespace

Settings clean(const Settings &raw) {
    Settings out;
    out.enabled = raw.enabled;
    out.restitution = std::clamp(raw.restitution, 0.0, 1.0);
    out.friction = std::clamp(raw.friction, 0.0, 0.30);
    out.massScale = std::clamp(raw.massScale, 0.5, 2.0);
    out.impulseCap = std::clamp(raw.impulseCap, 1000.0, 12000.0);
    out.soundEnabled = raw.soundEnabled;
    out.soundVolume = std::clamp(raw.soundVolume, 0.0, 1.0);
    if (!std::isfinite(out.restitution)) out.restitution = kDefaultRestitution;
    if (!std::isfinite(out.friction)) out.friction = kDefaultFriction;
    if (!std::isfinite(out.massScale)) out.massScale = kDefaultMassScale;
    if (!std::isfinite(out.impulseCap)) out.impulseCap = kDefaultImpulseCap;
    if (!std::isfinite(out.soundVolume)) out.soundVolume = kDefaultSoundVolume;
    return out;
}

Settings fromJson(const QJsonObject &obj) {
    Settings raw;
    if (obj.value(QStringLiteral("collision_enabled")).isBool())
        raw.enabled = obj.value(QStringLiteral("collision_enabled")).toBool();
    raw.restitution = clampDouble(obj.value(QStringLiteral("collision_restitution")),
                                  kDefaultRestitution, 0.0, 1.0);
    raw.friction = clampDouble(obj.value(QStringLiteral("collision_friction")),
                               kDefaultFriction, 0.0, 0.30);
    raw.massScale = clampDouble(obj.value(QStringLiteral("collision_mass_scale")),
                                kDefaultMassScale, 0.5, 2.0);
    raw.impulseCap = clampDouble(obj.value(QStringLiteral("collision_impulse_cap")),
                                 kDefaultImpulseCap, 1000.0, 12000.0);
    if (obj.value(QStringLiteral("collision_sound_enabled")).isBool())
        raw.soundEnabled = obj.value(QStringLiteral("collision_sound_enabled")).toBool();
    raw.soundVolume = clampDouble(obj.value(QStringLiteral("collision_sound_volume")),
                                  kDefaultSoundVolume, 0.0, 1.0);
    return clean(raw);
}

QJsonObject toJson(const Settings &raw) {
    const Settings s = clean(raw);
    QJsonObject obj;
    obj.insert(QStringLiteral("collision_enabled"), s.enabled);
    obj.insert(QStringLiteral("collision_restitution"), s.restitution);
    obj.insert(QStringLiteral("collision_friction"), s.friction);
    obj.insert(QStringLiteral("collision_mass_scale"), s.massScale);
    obj.insert(QStringLiteral("collision_impulse_cap"), s.impulseCap);
    obj.insert(QStringLiteral("collision_sound_enabled"), s.soundEnabled);
    obj.insert(QStringLiteral("collision_sound_volume"), s.soundVolume);
    return obj;
}

double massForScale(double scale, double massScale) {
    const double s = std::isfinite(scale) && scale > 0.0 ? scale : kDefaultBaseScale;
    const double m = std::isfinite(massScale) ? massScale : kDefaultMassScale;
    const double ratio = s / kDefaultBaseScale;
    return std::clamp(m * ratio * ratio, 0.5, 2.5);
}

Impulse solveImpulse(const Body &a, const Body &b, double nx, double ny,
                     const Settings &raw) {
    Impulse out;
    const Settings s = clean(raw);
    const double invMa = (a.infiniteMass || a.mass <= 0.0) ? 0.0 : 1.0 / a.mass;
    const double invMb = (b.infiniteMass || b.mass <= 0.0) ? 0.0 : 1.0 / b.mass;
    const double sumInvM = invMa + invMb;
    if (sumInvM <= 0.0)
        return out;

    const double vrx = b.vx - a.vx;
    const double vry = b.vy - a.vy;
    const double vn = vrx * nx + vry * ny;
    if (vn >= 0.0)
        return out;  // 已分离

    double e = s.restitution;
    if (a.infiniteMass || b.infiniteMass || vn >= -kMinApproachSpeed)
        e = 0.0;
    double jn = -(1.0 + e) * vn / sumInvM;
    const double maxInv = std::max(invMa, invMb);
    const double maxJ = maxInv > 0.0 ? s.impulseCap / maxInv : s.impulseCap;
    jn = std::min(jn, maxJ);

    const double tx = -ny;
    const double ty = nx;
    const double vt = vrx * tx + vry * ty;
    double jt = 0.0;
    if (std::abs(vt) > 1e-6 && s.friction > 0.0) {
        const double jtIdeal = -vt / sumInvM;
        const double muMax = s.friction * std::abs(jn);
        jt = std::clamp(jtIdeal, -muMax, muMax);
    }

    const double jx = jn * nx + jt * tx;
    const double jy = jn * ny + jt * ty;
    out.jn = jn;
    out.dvxA = -jx * invMa;
    out.dvyA = -jy * invMa;
    out.dvxB = jx * invMb;
    out.dvyB = jy * invMb;
    return out;
}

}  // namespace pet::collision
