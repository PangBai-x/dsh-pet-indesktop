#include "ui/SpeechBubble.h"

#include <QCursor>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QFont>
#include <QList>
#include <QHideEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>

namespace pet {

namespace {
constexpr int kMaxTextWidth = 240;
constexpr int kPadX = 12;
constexpr int kPadY = 8;
constexpr int kTailHeight = 10;
constexpr int kRadius = 14;
constexpr int kMinBubbleWidth = 56;
constexpr int kButtonRowHeight = 24;
constexpr int kButtonGap = 6;
}  // namespace

SpeechBubble::SpeechBubble(QWidget *parent) : QWidget(parent) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);
    QFont f = font();
    f.setPixelSize(16);
    setFont(f);
    // 普通气泡可点开快捷对话（M4-T25）：手型光标提示可点。
    setCursor(Qt::PointingHandCursor);

    m_hideTimer.setSingleShot(true);
    connect(&m_hideTimer, &QTimer::timeout, this, [this]() {
        if (!m_held)
            dismiss();
    });
}

void SpeechBubble::layoutForText() {
    const QFontMetrics fm(font());
    const int maxTextWidth = qMax(1, qRound(kMaxTextWidth * m_textScalePercent / 100.0));
    const QRect bounds = fm.boundingRect(QRect(0, 0, maxTextWidth, 10000),
                                         Qt::TextWordWrap | Qt::AlignLeft, m_text);
    const int textW = qBound(kMinBubbleWidth - 2 * kPadX, bounds.width(), maxTextWidth);
    const int textH = qMax(fm.height(), bounds.height());
    m_textRect = QRect(kPadX, kPadY, textW, textH);
    m_buttonRects.clear();
    int contentW = textW;
    int extraH = 0;
    if (!m_buttonLabels.isEmpty()) {
        QFont btnFont = font();
        btnFont.setPixelSize(12);
        const QFontMetrics bfm(btnFont);
        int totalW = kButtonGap * (m_buttonLabels.size() - 1);
        QList<int> widths;
        for (const QString &label : m_buttonLabels) {
            const int w = qMax(48, bfm.horizontalAdvance(label) + 16);
            widths.append(w);
            totalW += w;
        }
        contentW = qMax(textW, totalW);
        extraH = 6 + kButtonRowHeight;
        int x = kPadX + (contentW - totalW) / 2;
        const int y = kPadY + textH + 6;
        for (int i = 0; i < widths.size(); ++i) {
            m_buttonRects.append(QRect(x, y, widths.at(i), kButtonRowHeight));
            x += widths.at(i) + kButtonGap;
        }
    }
    setFixedSize(contentW + 2 * kPadX,
                 textH + 2 * kPadY + kTailHeight + extraH);
}

void SpeechBubble::layoutForImage() {
    // 基准宽与文本气泡上限一致（240）；scale 100% = 基准宽，等比缩放。
    constexpr int kBaseImageWidth = 240;
    const int targetW = qBound(60, kBaseImageWidth * qBound(50, m_imageScale, 300) / 100, 720);
    const int imgH = qMax(1, qRound(double(targetW) * m_image.height() / qMax(1, m_image.width())));
    m_imageRect = QRect(kPadX, kPadY, targetW, imgH);
    setFixedSize(targetW + 2 * kPadX, imgH + 2 * kPadY + kTailHeight);
}

void SpeechBubble::setButtons(const QStringList &labels) {
    m_buttonLabels = labels;
    if (!m_text.isEmpty()) {
        layoutForText();
        if (isVisible() && !m_anchor.isNull())
            moveAnchor(m_anchor);
        update();
    }
}

void SpeechBubble::setTextScalePercent(int percent) {
    // 旧版 clamp_bubble_text_scale：系数钳 0.5–3.0（50–300%），非法值回落 100。
    percent = qBound(50, percent, 300);
    if (percent == m_textScalePercent)
        return;
    m_textScalePercent = percent;
    QFont f = font();
    f.setPixelSize(qMax(1, qRound(16.0 * m_textScalePercent / 100.0)));
    setFont(f);
    if (!m_text.isEmpty()) {
        layoutForText();
        if (isVisible() && !m_anchor.isNull())
            moveAnchor(m_anchor);
        update();
    }
}

void SpeechBubble::setStyleId(const QString &id) {
    const bubblestyle::Preset next = bubblestyle::preset(id);
    if (next.id == m_preset.id)
        return;
    m_preset = next;
    if (isVisible() && !m_anchor.isNull())
        moveAnchor(m_anchor);
    update();
}

void SpeechBubble::moveAnchor(const QPoint &anchorBottomCenter) {
    m_anchor = anchorBottomCenter;
    // 未给桌宠矩形（纯点锚点的兼容调用）维持旧式「正上方居中 + 夹回屏内」。
    if (!m_anchorRect.isValid()) {
        QPoint topLeft(anchorBottomCenter.x() - width() / 2,
                       anchorBottomCenter.y() - height());
        if (const QScreen *screen = QGuiApplication::screenAt(anchorBottomCenter)) {
            const QRect avail = screen->availableGeometry();
            topLeft.setX(qBound(avail.left(), topLeft.x(), avail.right() - width() + 1));
            topLeft.setY(qBound(avail.top(), topLeft.y(), avail.bottom() - height() + 1));
        }
        m_tailX = width() / 2;
        move(topLeft);
        return;
    }
    const QRect anchor = m_anchorRect;
    const QScreen *screen = QGuiApplication::screenAt(anchorBottomCenter);
    const QRect avail = screen != nullptr
                            ? screen->availableGeometry()
                            : QRect(0, 0, 1920, 1080);
    const QRect target = bubblestyle::bubbleRectForAnchor(
        anchor, size(), avail, m_preset.placement);
    m_tailX = qBound(16, anchor.center().x() - target.left(), qMax(16, width() - 16));
    move(target.topLeft());
}

void SpeechBubble::showText(const QString &text, const QPoint &anchorBottomCenter,
                            int durationMs) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        dismiss();
        return;
    }
    m_text = trimmed;
    m_image = QPixmap();
    m_totalMs = qMax(200, durationMs);
    m_remainingMs = m_totalMs;
    m_held = false;
    layoutForText();

    moveAnchor(anchorBottomCenter);
    show();
    raise();
    m_anchor = anchorBottomCenter;
    m_elapsed.restart();
    m_hideTimer.start(m_totalMs);
}

void SpeechBubble::showImage(const QPixmap &image, const QPoint &anchorBottomCenter,
                             int durationMs, int scalePercent) {
    if (image.isNull()) {
        dismiss();
        return;
    }
    m_text.clear();
    m_image = image;
    m_imageScale = scalePercent;
    m_anchor = anchorBottomCenter;
    m_totalMs = qMax(200, durationMs);
    m_remainingMs = m_totalMs;
    m_held = false;
    layoutForImage();

    moveAnchor(anchorBottomCenter);
    show();
    raise();
    m_elapsed.restart();
    m_hideTimer.start(m_totalMs);
}

void SpeechBubble::dismiss() {
    m_hideTimer.stop();
    m_held = false;
    m_remainingMs = 0;
    if (isVisible())
        hide();
}

int SpeechBubble::remainingAutoHideMs() const {
    if (m_held)
        return m_remainingMs;
    if (!m_hideTimer.isActive())
        return 0;
    return qMax(0, m_remainingMs - static_cast<int>(m_elapsed.elapsed()));
}

bool SpeechBubble::holdAutoHide() {
    if (m_held)
        return true;
    if (!m_hideTimer.isActive())
        return false;
    const int elapsed = static_cast<int>(m_elapsed.elapsed());
    m_remainingMs = qMax(0, m_remainingMs - elapsed);
    m_hideTimer.stop();
    m_held = true;
    return true;
}

bool SpeechBubble::releaseAutoHide() {
    if (!m_held)
        return false;
    m_held = false;
    if (m_remainingMs <= 0) {
        dismiss();
        return true;
    }
    m_elapsed.restart();
    m_hideTimer.start(m_remainingMs);
    return true;
}

void SpeechBubble::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    const qreal bubbleBottom = height() - kTailHeight;
    const qreal radius = m_preset.breath
                             ? qMin<qreal>(bubbleBottom / 2.2, width() / 2.2)
                             : qMin<qreal>(m_preset.radius, bubbleBottom / 2.0);
    QPainterPath path;
    if (m_preset.breath) {
        // 吐气水泡：有机椭圆轮廓 + 底部小尾巴 + 两枚小水泡点缀。
        const QRectF body(0.75, 0.75, width() - 1.5, bubbleBottom - 1.5);
        path.addEllipse(body);
        const qreal cx = m_tailX > 0 ? m_tailX : width() / 2.0;
        QPainterPath tail;
        tail.moveTo(cx - 7.0, bubbleBottom - 3.0);
        tail.lineTo(cx + 7.0, bubbleBottom - 3.0);
        tail.lineTo(cx + 3.0, height() - 0.5);
        tail.closeSubpath();
        path = path.united(tail);
        painter.setPen(QPen(QColor(m_preset.border), 1.6));
        painter.setBrush(QColor(m_preset.background));
        painter.drawPath(path);
        painter.setPen(QPen(QColor(m_preset.border), 1.1));
        painter.setBrush(QColor(m_preset.background));
        painter.drawEllipse(QRectF(width() - 12.0, 3.0, 7.0, 7.0));
        painter.drawEllipse(QRectF(width() - 4.0, 12.0, 4.0, 4.0));
    } else {
        path.addRoundedRect(QRectF(0.75, 0.75, width() - 1.5, bubbleBottom - 1.5),
                            radius, radius);
        // 尾巴指向桌宠（top_left / top_right 时随锚点偏移）。
        const qreal cx = m_tailX > 0 ? m_tailX : width() / 2.0;
        QPainterPath tail;
        tail.moveTo(cx - 8.0, bubbleBottom - 2.0);
        tail.lineTo(cx + 8.0, bubbleBottom - 2.0);
        tail.lineTo(cx, height() - 0.5);
        tail.closeSubpath();
        path = path.united(tail);
        QColor shadow(m_preset.shadow);
        shadow.setAlpha(45);
        painter.setPen(Qt::NoPen);
        painter.setBrush(shadow);
        painter.drawPath(path.translated(0, 2));
        painter.setPen(QPen(QColor(m_preset.border), 1.4));
        painter.setBrush(QColor(m_preset.background));
        painter.drawPath(path);
    }

    if (!m_image.isNull()) {
        // 配图气泡：圆角裁剪绘制，白底衬边（彩蛋图片多为深底，白衬边统一观感）。
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        QPainterPath clip;
        clip.addRoundedRect(QRectF(m_imageRect), 8, 8);
        painter.setClipPath(clip);
        painter.drawPixmap(m_imageRect, m_image);
        painter.setClipping(false);
        return;
    }

    painter.setPen(QColor(m_preset.foreground));
    painter.setFont(font());
    painter.drawText(m_textRect, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignVCenter, m_text);
    if (!m_buttonRects.isEmpty()) {
        QFont btnFont = font();
        btnFont.setPixelSize(12);
        painter.setFont(btnFont);
        for (int i = 0; i < m_buttonRects.size(); ++i) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(45, 120, 220, 215));
            painter.drawRoundedRect(m_buttonRects.at(i), 6, 6);
            painter.setPen(Qt::white);
            painter.drawText(m_buttonRects.at(i), Qt::AlignCenter, m_buttonLabels.at(i));
        }
    }
}

void SpeechBubble::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        const QPoint pos = event->position().toPoint();
        for (int i = 0; i < m_buttonRects.size(); ++i) {
            if (m_buttonRects.at(i).contains(pos)) {
                emit buttonClicked(i);
                event->accept();
                return;
            }
        }
    }
    // M4-T25：普通气泡左键点击发 clicked（旧版窗口 _on_speech_bubble_clicked 口径：
    // 常驻交互/告警气泡——这里以 holdAutoHide 暂停态等价——点击必须 no-op）。
    if (event->button() == Qt::LeftButton && !m_held &&
        rect().contains(event->position().toPoint())) {
        emit clicked();
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void SpeechBubble::hideEvent(QHideEvent *event) {
    m_hideTimer.stop();
    m_held = false;
    m_remainingMs = 0;
    QWidget::hideEvent(event);
    emit hidden();
}

}  // namespace pet
