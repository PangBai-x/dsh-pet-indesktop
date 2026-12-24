#include "core/BubbleStyle.h"

#include <QSet>

namespace pet::bubblestyle {

QList<Preset> presets() {
    return {
        {QStringLiteral("classic_top"), QStringLiteral("经典暖黄 · 正上方"),
         QStringLiteral("top"), QStringLiteral("#fffaf0"), QStringLiteral("#efc261"),
         QStringLiteral("#403725"), QStringLiteral("#6b542b"), 14, false},
        {QStringLiteral("paper_left"), QStringLiteral("纸感卡片 · 左上方"),
         QStringLiteral("top_left"), QStringLiteral("#ffffff"), QStringLiteral("#dce1e7"),
         QStringLiteral("#252a32"), QStringLiteral("#374151"), 11, false},
        {QStringLiteral("glass_right"), QStringLiteral("深色玻璃 · 右上方"),
         QStringLiteral("top_right"), QStringLiteral("#292d36"), QStringLiteral("#4d5360"),
         QStringLiteral("#f7f8fb"), QStringLiteral("#111318"), 18, false},
        {QStringLiteral("soft_blue_top"), QStringLiteral("柔蓝对话 · 正上方"),
         QStringLiteral("top"), QStringLiteral("#eef6ff"), QStringLiteral("#a9c9ef"),
         QStringLiteral("#24466f"), QStringLiteral("#315f91"), 16, false},
        {QStringLiteral("breath_bubble"), QStringLiteral("吐气水泡 · 左上方"),
         QStringLiteral("top_left"), QStringLiteral("#fbfeff"), QStringLiteral("#0e5968"),
         QStringLiteral("#23444d"), QStringLiteral("#0e5968"), 0, true},
    };
}

QString cleanStyle(const QString &raw) {
    const QString trimmed = raw.trimmed();
    for (const Preset &p : presets()) {
        if (p.id == trimmed)
            return p.id;
    }
    return QString::fromLatin1(kDefaultId);
}

Preset preset(const QString &id) {
    const QString wanted = cleanStyle(id);
    for (const Preset &p : presets()) {
        if (p.id == wanted)
            return p;
    }
    return presets().first();
}

QRect bubbleRectForAnchor(const QRect &anchorRect, const QSize &bubbleSize,
                          const QRect &available, const QString &placement, int gap) {
    const int width = bubbleSize.width();
    const int height = bubbleSize.height();
    if (width <= 0 || height <= 0)
        return QRect(available.topLeft(), bubbleSize);

    const int centeredX = anchorRect.center().x() - width / 2;
    const int leftX = anchorRect.left() - width + qMax(24, anchorRect.width() / 3);
    const int rightX = anchorRect.right() - qMax(24, anchorRect.width() / 3);
    const int aboveY = anchorRect.top() - height - gap;
    const QString place = placement == QLatin1String("top_left") ||
                                  placement == QLatin1String("top_right")
                              ? placement
                              : QStringLiteral("top");
    const QPoint preferred = place == QLatin1String("top_left")
                                 ? QPoint(leftX, aboveY)
                                 : (place == QLatin1String("top_right")
                                        ? QPoint(rightX, aboveY)
                                        : QPoint(centeredX, aboveY));
    const QList<QPoint> candidates{
        preferred,
        QPoint(centeredX, aboveY),
        QPoint(leftX, aboveY),
        QPoint(rightX, aboveY),
        QPoint(anchorRect.right() + gap, anchorRect.center().y() - height / 2),
        QPoint(anchorRect.left() - width - gap, anchorRect.center().y() - height / 2),
        QPoint(centeredX, anchorRect.bottom() + gap),
    };
    for (const QPoint &point : candidates) {
        const QRect candidate(point, bubbleSize);
        if (available.contains(candidate) && !candidate.intersects(anchorRect))
            return candidate;
    }
    QRect best;
    int bestOverlap = -1;
    for (const QPoint &point : candidates) {
        const int x = qBound(available.left(), point.x(), available.right() - width + 1);
        const int y = qBound(available.top(), point.y(), available.bottom() - height + 1);
        const QRect candidate(QPoint(x, y), bubbleSize);
        const QRect overlap = candidate.intersected(anchorRect);
        const int area = qMax(0, overlap.width()) * qMax(0, overlap.height());
        if (bestOverlap < 0 || area < bestOverlap) {
            best = candidate;
            bestOverlap = area;
        }
    }
    return best.isValid() ? best : QRect(available.topLeft(), bubbleSize);
}

}  // namespace pet::bubblestyle
