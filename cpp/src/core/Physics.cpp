#include "core/Physics.h"

#include <QtGlobal>

#include <cmath>

namespace pet::physics {

double Velocity::speed() const {
    return std::hypot(vx, vy);
}

QString normalizeThrowStrength(const QString &value) {
    const QString s = value.trimmed().toLower();
    if (s == QLatin1String("gentle") || s == QLatin1String("standard") ||
        s == QLatin1String("strong") || s == QLatin1String("crazy"))
        return s;
    return QStringLiteral("standard");
}

double throwSpeedCap(const QString &strength) {
    const QString s = normalizeThrowStrength(strength);
    if (s == QLatin1String("gentle"))
        return 3600.0;
    if (s == QLatin1String("strong"))
        return 7200.0;
    if (s == QLatin1String("crazy"))
        return 9000.0;
    return 4800.0;
}

double softClampSpeed(double speed, double cap) {
    if (speed <= 0.0 || cap <= 0.0)
        return 0.0;
    return cap * (1.0 - std::exp(-speed / cap));
}

double springVelocity(double v, double x, double target, double dt, double k, double c) {
    return v + ((target - x) * k - v * c) * dt;
}

Velocity estimateReleaseVelocity(const QList<TrailSample> &trail, double now, double cap) {
    Velocity out;
    if (trail.isEmpty())
        return out;
    if (now - trail.last().t > kReleaseStaleSeconds)
        return out;  // 松手前停顿 = 原地放下

    const double cutoff = now - kReleaseWindowSeconds;
    QList<TrailSample> win;
    for (const TrailSample &sample : trail) {
        if (sample.t >= cutoff)
            win.append(sample);
    }
    if (win.size() < 2)
        return out;
    const TrailSample &first = win.first();
    const TrailSample &last = win.last();
    const double span = last.t - first.t;
    if (span < kMinSpanSeconds)
        return out;

    const double dx = last.x - first.x;
    const double dy = last.y - first.y;
    const double baseVx = dx / span;
    const double baseVy = dy / span;
    const double baseSpeed = std::hypot(baseVx, baseVy);

    // 分段速度（过密采样向前合并，dt 下限 kSegMinDt）
    struct SegSpeed {
        double speed;
        double tEnd;
    };
    QList<SegSpeed> segs;
    double px = first.x;
    double py = first.y;
    double pt = first.t;
    for (int i = 1; i < win.size(); ++i) {
        const TrailSample &s = win.at(i);
        const double dt = s.t - pt;
        if (dt >= kSegMinDt) {
            segs.append(SegSpeed{std::hypot(s.x - px, s.y - py) / dt, s.t});
            px = s.x;
            py = s.y;
            pt = s.t;
        }
    }
    double peakSpeed = baseSpeed;
    for (const SegSpeed &seg : segs)
        peakSpeed = qMax(peakSpeed, seg.speed);

    double accel = 0.0;
    if (segs.size() >= 2) {
        const SegSpeed &lastSeg = segs.last();
        const SegSpeed &firstSeg = segs.first();
        accel = (lastSeg.speed - firstSeg.speed) /
                qMax(lastSeg.tEnd - firstSeg.tEnd, kMinSpanSeconds);
    }

    double speed = (1.0 - kPeakWeight) * baseSpeed + kPeakWeight * peakSpeed;
    const double gain = 1.0 + qMin(qMax(accel, 0.0) / kAccelRef, 1.0) * kAccelGainMax;
    speed = softClampSpeed(speed * gain, cap);

    if (baseSpeed < 1e-6) {
        out.vx = 0.0;
        out.vy = speed;
        return out;
    }
    out.vx = baseVx / baseSpeed * speed;
    out.vy = baseVy / baseSpeed * speed;
    return out;
}

ThrowState throwStep(const ThrowState &state, double dt, const ThrowBounds &bounds) {
    ThrowState next = state;
    next.vy += kGravity * dt;
    next.px += next.vx * dt;
    next.py += next.vy * dt;
    next.bounced = false;
    if (next.px < bounds.left) {
        next.px = bounds.left;
        next.vx = std::abs(next.vx) < kWallBounceStopVx ? 0.0 : std::abs(next.vx) * kRestitution;
        next.bounced = true;
    } else if (next.px > bounds.right) {
        next.px = bounds.right;
        next.vx = std::abs(next.vx) < kWallBounceStopVx ? 0.0 : -std::abs(next.vx) * kRestitution;
        next.bounced = true;
    }
    if (next.py < bounds.top) {
        next.py = bounds.top;
        next.vy = std::abs(next.vy) * kRestitution;
        next.bounced = true;
    } else if (next.py >= bounds.bottom) {
        next.py = bounds.bottom;
        next.vx *= qMax(0.0, 1.0 - kGroundFriction * dt);
        if (std::abs(next.vy) < kGroundBounceStopVy)
            next.vy = 0.0;
        else
            next.vy = -std::abs(next.vy) * kRestitution;
        next.bounced = true;
    }
    return next;
}

bool isAtRest(const ThrowState &state, double bottom) {
    const double speed = std::hypot(state.vx, state.vy);
    if (state.py >= bottom - 1.0 && std::abs(state.vy) < 1.0 && std::abs(state.vx) < kRestVx)
        return true;
    return state.bounced && speed < kRestVy && std::abs(state.vy) < 1.0;
}

// ---- 弹弓（M4-T10-4，自旧 Python `pet/physics.py` 弹弓段移植，口径一致）----

SlingshotDeformation slingshotDeformation(double pullX, double pullY, double progress,
                                          double maximum) {
    progress = qBound(0.0, progress, 1.0);
    maximum = qMax(1.0, maximum);
    const double distance = std::hypot(pullX, pullY);
    if (distance <= 1e-6 || progress <= 0.0)
        return {1.0, 1.0};
    const double ux = pullX / distance;
    const double uy = pullY / distance;
    const double stretch = 1.0 + (maximum - 1.0) * progress;
    const double squeeze = 1.0 - (1.0 - 1.0 / maximum) * progress;
    return {std::hypot(stretch * ux, squeeze * uy),
            std::hypot(stretch * uy, squeeze * ux)};
}

double slingshotSpeed(double distance, double minimum, double maximum, double cap) {
    if (distance < minimum || maximum <= minimum || cap <= 0.0)
        return 0.0;
    const double u = qBound(0.0, (distance - minimum) / (maximum - minimum), 1.0);
    const double eased = 1.0 - (1.0 - u) * (1.0 - u);
    const double raw = kSlingshotBaseSpeed + (3.0 * cap - kSlingshotBaseSpeed) * eased;
    return softClampSpeed(raw, cap);
}

QList<SlingshotPoint> slingshotTrajectory(double vx, double vy, double duration,
                                          int points, double gravity) {
    QList<SlingshotPoint> out;
    if (duration <= 0.0 || points <= 0)
        return out;
    if (points == 1) {
        out.append({0.0, 0.0});
        return out;
    }
    const double step = duration / (points - 1);
    for (int i = 0; i < points; ++i) {
        const double t = i * step;
        out.append({vx * t, vy * t + 0.5 * gravity * t * t});
    }
    return out;
}

double flightAnimSpeed(double speedPxS) {
    const double s = qMax(0.0, speedPxS);
    return 1.0 + qMin(s / 1400.0, 1.0) * 0.75;
}

}  // namespace pet::physics
