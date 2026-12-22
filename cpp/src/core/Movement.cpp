#include "core/Movement.h"

#include <QRandomGenerator>
#include <QtGlobal>

#include <cmath>

namespace pet::movement {

Reach bodyReach(double availLeft, double availRight, double bodyLeft, double bodyWidth,
                double margin) {
    const double halfW = bodyWidth / 2.0;
    Reach reach;
    reach.cx = bodyLeft + halfW;
    reach.leftBound = availLeft + margin + halfW;
    reach.rightBound = availRight - margin - halfW;
    return reach;
}

int chooseMoveDirection(double cx, double leftBound, double rightBound, double minDistance,
                        const std::function<double()> &rand01) {
    const double leftRoom = cx - leftBound;
    const double rightRoom = rightBound - cx;
    const bool canLeft = leftRoom >= minDistance;
    const bool canRight = rightRoom >= minDistance;
    if (canLeft && canRight) {
        const double roll = rand01 ? rand01()
                                   : QRandomGenerator::global()->generateDouble();
        return roll < 0.5 ? -1 : 1;
    }
    if (canLeft)
        return -1;
    if (canRight)
        return 1;
    return 0;
}

QString inwardFacing(double cx, double leftBound, double rightBound, double ratio) {
    const double center = (leftBound + rightBound) / 2.0;
    const double band = (rightBound - leftBound) * ratio;
    if (cx < center - band)
        return QStringLiteral("right");
    if (cx > center + band)
        return QStringLiteral("left");
    return QString();
}

QuantizedMove quantizeMove(double distancePx, double stridePx, double roomPx,
                           double loopDuration) {
    const double stride = qMax(1.0, stridePx);
    int loops = qMax(1, static_cast<int>(std::lround(distancePx / stride)));
    while (loops > 1 && loops * stride > roomPx)
        --loops;
    QuantizedMove out;
    out.loops = loops;
    out.distance = qMin(loops * stride, roomPx);
    out.duration = loops * loopDuration;
    return out;
}

double moveProgressAtFrames(const QVector<double> &curve, int framesPerLoop, int loops,
                            double framesElapsed) {
    const int perLoop = qMax(1, framesPerLoop);
    const int totalLoops = qMax(1, loops);
    const int total = perLoop * totalLoops;
    if (framesElapsed >= total - 1)
        return 1.0;
    if (framesElapsed <= 0.0)
        return 0.0;
    if (curve.isEmpty())
        return qBound(0.0, framesElapsed / static_cast<double>(total), 1.0);

    const double f = qBound(0.0, framesElapsed, static_cast<double>(total));
    const int loopIdx = qMin(static_cast<int>(f / perLoop), totalLoops - 1);
    const double intra = f - loopIdx * perLoop;
    const int last = static_cast<int>(curve.size()) - 1;
    const double pos = qMin(static_cast<double>(last),
                            intra * last / static_cast<double>(qMax(1, perLoop - 1)));
    const int lo = static_cast<int>(pos);
    const double frac = pos - lo;
    const double intraProgress =
        curve.at(lo) + (curve.at(qMin(lo + 1, last)) - curve.at(lo)) * frac;
    return qBound(0.0, (loopIdx + intraProgress) / static_cast<double>(totalLoops), 1.0);
}

int wanderTargetY(double startBodyTopY, double top, double bottom, double height,
                  double margin, const std::function<int(int, int)> &randInt) {
    const double yLo = top + margin;
    const double yHi = bottom - height - margin;
    if (yHi <= yLo)
        return static_cast<int>(startBodyTopY);
    const int maxDy = qMax(40, static_cast<int>((yHi - yLo) * 0.25));
    int delta = 0;
    if (randInt)
        delta = randInt(-maxDy, maxDy);
    else
        delta = QRandomGenerator::global()->bounded(-maxDy, maxDy + 1);
    const double target = startBodyTopY + delta;
    return static_cast<int>(qMax(yLo, qMin(yHi, target)));
}

}  // namespace pet::movement
