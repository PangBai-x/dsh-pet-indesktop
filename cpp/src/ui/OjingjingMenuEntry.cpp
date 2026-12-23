#include "ui/OjingjingMenuEntry.h"

#include <QCursor>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QShowEvent>

namespace pet {

namespace {

constexpr int kAvatarSize = 27;
constexpr int kTitleWidth = 105;
constexpr int kAccessoryWidth = 54;
constexpr int kAccessoryHeight = 20;

QPixmap circlePhoto(const QString &path) {
    if (path.isEmpty())
        return QPixmap();
    const QPixmap source(path);
    if (source.isNull())
        return QPixmap();
    const qreal dpr = qApp != nullptr ? qApp->devicePixelRatio() : 1.0;
    const QSize physical(qRound(kAvatarSize * dpr), qRound(kAvatarSize * dpr));
    QPixmap canvas(physical);
    canvas.setDevicePixelRatio(dpr);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    QPainterPath clip;
    clip.addEllipse(QRectF(0.5, 0.5, kAvatarSize - 1.0, kAvatarSize - 1.0));
    painter.setClipPath(clip);
    const int crop = qMin(source.width(), source.height());
    const QRectF sourceRect((source.width() - crop) / 2.0, (source.height() - crop) / 2.0,
                            crop, crop);
    painter.drawPixmap(QRectF(0, 0, kAvatarSize, kAvatarSize), source, sourceRect);
    painter.end();
    return canvas;
}

}  // namespace

OjingjingMenuEntry::OjingjingMenuEntry(const QString &title, const QString &hint,
                                       const QString &avatarPath, const QColor &foreground,
                                       const QColor &hover, const QFont &font, QWidget *parent)
    : QWidget(parent),
      m_avatar(circlePhoto(avatarPath)),
      m_title(title.trimmed().isEmpty() ? QStringLiteral("厉害了我的鲸") : title.trimmed().left(40)),
      m_hint(hint.trimmed().isEmpty() ? QStringLiteral("请点击") : hint.trimmed().left(20)),
      m_foreground(foreground),
      m_hover(hover),
      m_entryFont(font) {
    setFixedHeight(39);
    setMinimumWidth(224);
    setCursor(Qt::PointingHandCursor);
    setMouseTracking(true);
}

void OjingjingMenuEntry::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (m_hovered) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(m_hover);
        painter.drawRoundedRect(QRectF(0, 0, width(), height()), 9, 9);
    }

    const int avatarX = 8;
    const int avatarY = (height() - kAvatarSize) / 2;
    if (!m_avatar.isNull())
        painter.drawPixmap(QPointF(avatarX, avatarY), m_avatar);

    const int titleX = avatarX + kAvatarSize + 6;
    painter.setFont(m_entryFont);
    painter.setPen(m_foreground);
    const QString titleText =
        QFontMetrics(m_entryFont).elidedText(m_title, Qt::ElideRight, kTitleWidth);
    painter.drawText(QRectF(titleX, 0, kTitleWidth, height()),
                     Qt::AlignVCenter | Qt::AlignLeft, titleText);

    // 右侧提示：手型指针轮廓 + 短提示（54×20，旧版 ClickAccessory 口径）。
    const QRectF accessory(width() - 8 - kAccessoryWidth, (height() - kAccessoryHeight) / 2.0,
                           kAccessoryWidth, kAccessoryHeight);
    QColor accessoryColor = m_foreground;
    accessoryColor.setAlpha(150);
    QPen pen(accessoryColor, 1.25, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    QPainterPath pointer;
    const qreal ox = accessory.left();
    const qreal oy = accessory.top();
    pointer.moveTo(ox + 2.5, oy + 3.0);
    pointer.lineTo(ox + 10.5, oy + 10.0);
    pointer.lineTo(ox + 7.0, oy + 10.7);
    pointer.lineTo(ox + 9.2, oy + 15.2);
    pointer.lineTo(ox + 6.8, oy + 16.4);
    pointer.lineTo(ox + 4.7, oy + 11.9);
    pointer.lineTo(ox + 2.5, oy + 14.5);
    pointer.closeSubpath();
    painter.drawPath(pointer);

    QFont hintFont = m_entryFont;
    const int pixelSize = hintFont.pixelSize() > 0 ? hintFont.pixelSize() : 13;
    hintFont.setPixelSize(qMax(9, pixelSize - 2));
    painter.setFont(hintFont);
    painter.setPen(accessoryColor);
    const QString hintText =
        QFontMetrics(hintFont).elidedText(m_hint, Qt::ElideRight, 39);
    painter.drawText(QRectF(ox + 15, oy, 39, kAccessoryHeight),
                     Qt::AlignVCenter | Qt::AlignLeft, hintText);
}

void OjingjingMenuEntry::enterEvent(QEnterEvent *event) {
    m_hovered = true;
    update();
    QWidget::enterEvent(event);
}

void OjingjingMenuEntry::leaveEvent(QEvent *event) {
    m_hovered = rect().contains(mapFromGlobal(QCursor::pos()));
    update();
    QWidget::leaveEvent(event);
}

void OjingjingMenuEntry::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    QRect r = rect();
    if (r.isEmpty())
        r = QRect(0, 0, 224, 39);
    m_hovered = r.contains(mapFromGlobal(QCursor::pos()));
    update();
}

void OjingjingMenuEntry::mouseMoveEvent(QMouseEvent *event) {
    if (!m_hovered) {
        m_hovered = true;
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void OjingjingMenuEntry::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && rect().contains(event->position().toPoint())) {
        emit activated();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

}  // namespace pet
