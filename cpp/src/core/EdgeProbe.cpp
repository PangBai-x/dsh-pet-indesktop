#include "core/EdgeProbe.h"

#include <QtGlobal>
#include <QtMath>

#include <cmath>

namespace pet {
namespace edgeprobe {

QRectF rotatedBounds(const QRectF &region, const QRectF &pivotRect, double angleDeg) {
    if (std::abs(angleDeg) < 1e-6)
        return region;
    const double cx = pivotRect.x() + pivotRect.width() / 2.0;
    const double cy = pivotRect.y() + pivotRect.height() / 2.0;
    const double rad = qDegreesToRadians(angleDeg);
    const double cosA = std::cos(rad);
    const double sinA = std::sin(rad);
    const double xs[4] = {region.x(), region.x() + region.width(), region.x(),
                          region.x() + region.width()};
    const double ys[4] = {region.y(), region.y(), region.y() + region.height(),
                          region.y() + region.height()};
    double minX = 0.0, maxX = 0.0, minY = 0.0, maxY = 0.0;
    for (int i = 0; i < 4; ++i) {
        const double dx = xs[i] - cx;
        const double dy = ys[i] - cy;
        const double rx = cx + dx * cosA - dy * sinA;
        const double ry = cy + dx * sinA + dy * cosA;
        if (i == 0) {
            minX = maxX = rx;
            minY = maxY = ry;
        } else {
            minX = qMin(minX, rx);
            maxX = qMax(maxX, rx);
            minY = qMin(minY, ry);
            maxY = qMax(maxY, ry);
        }
    }
    return QRectF(minX, minY, maxX - minX, maxY - minY);
}

QString edgeSideAtRest(const QRect &bodyGlobal, const QRect &bounds) {
    if (bodyGlobal.width() <= 0 || bounds.isEmpty())
        return QString();
    if (bodyGlobal.left() <= bounds.left() + kTolerancePx)
        return QStringLiteral("left");
    if (bodyGlobal.right() >= bounds.right() - kTolerancePx)
        return QStringLiteral("right");
    return QString();
}

double probeTargetX(const QString &side, double exposure, const QRectF &projected,
                    const QRect &bounds) {
    exposure = qBound(0.0, exposure, 1.0);
    const double offscreen = (1.0 - exposure) * projected.width();
    if (side == QLatin1String("left"))
        return bounds.x() - offscreen - projected.x();
    if (side == QLatin1String("right"))
        return (bounds.x() + bounds.width()) + offscreen - (projected.x() + projected.width());
    return projected.x();  // 未知侧：保持原位（不抛异常）
}

EdgeProbeState::EdgeProbeState(bool enabled) : m_enabled(enabled) {}

void EdgeProbeState::setEnabled(bool on) {
    m_enabled = on;
    if (!on)
        reset();
}

void EdgeProbeState::reset() {
    m_mode = Mode::Off;
    m_side.clear();
    m_angle = 0.0;
    m_exposure = 1.0;
    m_transitionStart = 0.0;
    m_transitionMs = 0;
    m_fromAngle = m_toAngle = 0.0;
    m_fromExposure = m_toExposure = 1.0;
    m_lastTick = 0.0;
    m_idleRemaining = 0.0;
    m_restSeconds = 0.0;
    m_restTracking = false;
    m_reentry = 0.0;
}

bool EdgeProbeState::tick(double now, const QString &side, bool atRest, bool thrown) {
    if (!m_enabled) {
        if (m_mode != Mode::Off) {
            reset();
            return true;
        }
        return false;
    }
    const Mode beforeMode = m_mode;
    const double beforeAngle = m_angle;
    const double beforeExposure = m_exposure;
    const QString beforeSide = m_side;

    if (m_mode != Mode::Off) {
        if (thrown) {
            // 兜底：抛掷态即使没走 onThrow 入口也必须打断会话并 arm 重进倒计时。
            clearPose(/*armReentry=*/true, now);
        } else if (m_mode == Mode::Entering || m_mode == Mode::Straightening ||
                   m_mode == Mode::Returning) {
            tickTransition(now);
        } else if (m_mode == Mode::Straightened) {
            const double dt = qMax(0.0, now - m_lastTick);
            m_lastTick = now;
            m_idleRemaining = qMax(0.0, m_idleRemaining - dt);
            if (m_idleRemaining <= 0.0)
                beginReturn(now);
        }
        // PEEKING 稳态：不推进，等点击/取消
    } else if (m_reentry > 0.0) {
        const double dt = qMax(0.0, now - m_lastTick);
        m_lastTick = now;
        m_reentry = qMax(0.0, m_reentry - dt);
        if (m_reentry <= 0.0) {
            if (atRest && !thrown && !side.isEmpty())
                enter(now, side);
            // 否则保持 m_reentry==0 的 OFF，下次 tick 走预进入累计
        }
    } else {
        // 预进入：贴边静止累计（拖着经过边缘不算静止）
        if (!atRest || thrown || side.isEmpty()) {
            m_restSeconds = 0.0;
            m_restTracking = false;
        } else {
            if (!m_restTracking) {
                m_restTracking = true;
                m_restSeconds = 0.0;
                m_lastTick = now;
            }
            const double dt = qMax(0.0, now - m_lastTick);
            m_lastTick = now;
            m_restSeconds += dt;
            if (m_restSeconds >= kRestSeconds) {
                m_restTracking = false;
                enter(now, side);
            }
        }
    }

    return beforeMode != m_mode || beforeSide != m_side ||
           std::abs(beforeAngle - m_angle) > 1e-6 ||
           std::abs(beforeExposure - m_exposure) > 1e-6;
}

bool EdgeProbeState::onDragStarted() {
    if (!m_enabled)
        return false;
    const bool had = m_mode != Mode::Off || m_restTracking || m_reentry > 0.0;
    reset();
    return had;
}

bool EdgeProbeState::onThrow(double now) {
    if (!m_enabled)
        return false;
    if (m_mode == Mode::Off) {
        m_restSeconds = 0.0;
        m_restTracking = false;
        m_reentry = 0.0;
        return false;
    }
    clearPose(/*armReentry=*/true, now);
    return true;
}

bool EdgeProbeState::onClicked(double now) {
    if (!m_enabled || m_mode == Mode::Off)
        return false;
    if (m_mode == Mode::Peeking || m_mode == Mode::Returning) {
        startStraighten(now);
    } else if (m_mode == Mode::Straightened) {
        m_idleRemaining = kIdleSeconds;
        m_lastTick = now;
    }
    return true;  // ENTERING/STRAIGHTENING 期间不重复打断，但点击仍被消费
}

bool EdgeProbeState::enter(double now, const QString &side) {
    m_side = side;
    m_restSeconds = 0.0;
    m_restTracking = false;
    m_reentry = 0.0;
    m_idleRemaining = 0.0;
    m_mode = Mode::Entering;
    m_transitionStart = now;
    m_transitionMs = kEnterMs;
    m_lastTick = now;
    m_fromAngle = m_angle;
    m_fromExposure = m_exposure;
    const double sign = side == QLatin1String("left") ? 1.0 : -1.0;
    m_toAngle = sign * kProbeAngle;
    m_toExposure = kPeekExposure;
    return true;
}

void EdgeProbeState::startStraighten(double now) {
    m_mode = Mode::Straightening;
    m_transitionStart = now;
    m_transitionMs = kStraightenMs;
    m_lastTick = now;
    m_fromAngle = m_angle;
    m_fromExposure = m_exposure;
    m_toAngle = 0.0;
    m_toExposure = kEngageExposure;
}

void EdgeProbeState::beginReturn(double now) {
    m_mode = Mode::Returning;
    m_transitionStart = now;
    m_transitionMs = kReturnMs;
    m_lastTick = now;
    m_fromAngle = m_angle;
    m_fromExposure = m_exposure;
    const double sign = m_side == QLatin1String("left") ? 1.0 : -1.0;
    m_toAngle = sign * kProbeAngle;
    m_toExposure = kPeekExposure;
}

void EdgeProbeState::clearPose(bool armReentry, double now) {
    const bool wasActive = m_mode != Mode::Off;
    m_mode = Mode::Off;
    m_side.clear();
    m_angle = 0.0;
    m_exposure = 1.0;
    m_transitionStart = 0.0;
    m_transitionMs = 0;
    m_fromAngle = m_toAngle = 0.0;
    m_fromExposure = m_toExposure = 1.0;
    m_idleRemaining = 0.0;
    m_restSeconds = 0.0;
    m_restTracking = false;
    if (armReentry && wasActive) {
        m_reentry = kReentrySeconds;
        m_lastTick = now;
    } else {
        m_reentry = 0.0;
    }
}

void EdgeProbeState::tickTransition(double now) {
    const double elapsedMs = qMax(0.0, (now - m_transitionStart) * 1000.0);
    double progress = 1.0;
    if (m_transitionMs > 0)
        progress = qBound(0.0, elapsedMs / static_cast<double>(m_transitionMs), 1.0);
    // QEasingCurve OutCubic：1 - (1 - t)^3
    const double eased = 1.0 - (1.0 - progress) * (1.0 - progress) * (1.0 - progress);
    m_angle = m_fromAngle + (m_toAngle - m_fromAngle) * eased;
    m_exposure = m_fromExposure + (m_toExposure - m_fromExposure) * eased;
    if (progress < 1.0)
        return;
    if (m_mode == Mode::Entering) {
        m_mode = Mode::Peeking;
    } else if (m_mode == Mode::Straightening) {
        m_mode = Mode::Straightened;
        m_idleRemaining = kIdleSeconds;
        m_lastTick = now;
    } else if (m_mode == Mode::Returning) {
        m_mode = Mode::Peeking;
    }
}

}  // namespace edgeprobe
}  // namespace pet
