#include "ui/FileInterpretPrompt.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

namespace pet {

namespace {
constexpr int kTailHeight = 10;
constexpr int kRadius = 14;
}  // namespace

FileInterpretPrompt::FileInterpretPrompt(QWidget *parent) : QWidget(parent) {
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 10, 14, 10 + kTailHeight);
    layout->setSpacing(6);

    m_title = new QLabel(this);
    m_title->setWordWrap(true);
    m_title->setStyleSheet(QStringLiteral("color: #2a3646; font-weight: 600;"));
    layout->addWidget(m_title);

    m_subtitle = new QLabel(this);
    m_subtitle->setWordWrap(true);
    m_subtitle->setStyleSheet(QStringLiteral("color: #5a6575;"));
    layout->addWidget(m_subtitle);

    auto *buttons = new QHBoxLayout();
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(8);
    m_confirm = new QPushButton(QStringLiteral("解读"), this);
    m_confirm->setObjectName(QStringLiteral("fileInterpretConfirm"));
    m_decline = new QPushButton(QStringLiteral("不用了"), this);
    m_decline->setObjectName(QStringLiteral("fileInterpretDecline"));
    m_confirm->setCursor(Qt::PointingHandCursor);
    m_decline->setCursor(Qt::PointingHandCursor);
    m_confirm->setStyleSheet(QStringLiteral(
        "QPushButton{background:#4a90d9;color:white;border:none;border-radius:7px;"
        "padding:4px 14px;}QPushButton:hover{background:#3b7fc6;}"));
    m_decline->setStyleSheet(QStringLiteral(
        "QPushButton{background:#e8edf3;color:#2a3646;border:none;border-radius:7px;"
        "padding:4px 12px;}QPushButton:hover{background:#dbe2ea;}"));
    buttons->addStretch(1);
    buttons->addWidget(m_decline);
    buttons->addWidget(m_confirm);
    layout->addLayout(buttons);

    connect(m_confirm, &QPushButton::clicked, this, [this]() {
        dismiss();
        emit confirmed();
    });
    connect(m_decline, &QPushButton::clicked, this, [this]() {
        dismiss();
        emit declined();
    });
}

void FileInterpretPrompt::moveAnchor(const QPoint &anchorBottomCenter) {
    m_anchor = anchorBottomCenter;
    QPoint topLeft(anchorBottomCenter.x() - width() / 2, anchorBottomCenter.y() - height());
    if (const QScreen *screen = QGuiApplication::screenAt(anchorBottomCenter)) {
        const QRect avail = screen->availableGeometry();
        topLeft.setX(qBound(avail.left(), topLeft.x(), avail.right() - width() + 1));
        topLeft.setY(qBound(avail.top(), topLeft.y(), avail.bottom() - height() + 1));
    }
    move(topLeft);
}

void FileInterpretPrompt::showPrompt(const QString &text, const QString &subtitle,
                                     const QPoint &anchorBottomCenter) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        dismiss();
        return;
    }
    m_title->setText(trimmed);
    m_subtitle->setText(subtitle.trimmed());
    m_subtitle->setVisible(!subtitle.trimmed().isEmpty());
    m_pending = true;
    layout()->activate();
    adjustSize();
    setFixedSize(sizeHint());
    moveAnchor(anchorBottomCenter);
    show();
    raise();
    m_anchor = anchorBottomCenter;
}

void FileInterpretPrompt::dismiss() {
    m_pending = false;
    if (isVisible())
        hide();
}

void FileInterpretPrompt::hideEvent(QHideEvent *event) {
    m_pending = false;
    QWidget::hideEvent(event);
}

void FileInterpretPrompt::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const qreal bubbleBottom = height() - kTailHeight;
    const qreal radius = qMin<qreal>(kRadius, height() / 2.0);
    QPainterPath path;
    path.addRoundedRect(QRectF(0.75, 0.75, width() - 1.5, bubbleBottom - 1.5), radius, radius);
    const qreal cx = width() / 2.0;
    QPainterPath tail;
    tail.moveTo(cx - 8.0, bubbleBottom - 2.0);
    tail.lineTo(cx + 8.0, bubbleBottom - 2.0);
    tail.lineTo(cx, height() - 0.5);
    tail.closeSubpath();
    path = path.united(tail);
    painter.setPen(QPen(QColor(110, 132, 158, 200), 1.4));
    painter.setBrush(QColor(255, 255, 255, 248));
    painter.drawPath(path);
}

}  // namespace pet
