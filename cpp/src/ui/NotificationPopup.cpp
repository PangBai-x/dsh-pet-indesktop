// 桌面右下角自绘通知（M4-T10-2，移植自旧 Python `pet/desktop_notify.py`）。
// 口径：高 68px、右下角 16px 边距、堆叠间距 10px、深色底(30,32,38,242)、
// 白字(240,244,250)、次级灰(160,170,190)、圆角 13、下方 3px 偏移阴影、
// 宽度 240–420 自适应文本、最短存活 1500ms。

#include "ui/NotificationPopup.h"

#include <QGuiApplication>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QTimer>

namespace pet {

namespace {
constexpr int kHeight = 68;
constexpr int kMargin = 16;
constexpr int kGap = 10;
}  // namespace

NotificationPopup::NotificationPopup(const QString &title, const QString &message,
                                     int durationMs, QWidget *parent)
    : QWidget(parent), m_title(title), m_message(message) {
    setObjectName(QStringLiteral("desktop-notification"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
    // 4.4.195（旧版 desktop_notify.py）：macOS 上工具窗切到别的应用也要留在屏幕上。
    setAttribute(Qt::WA_MacAlwaysShowToolWindow, true);

    m_closeTimer = new QTimer(this);
    m_closeTimer->setSingleShot(true);
    connect(m_closeTimer, &QTimer::timeout, this, &QWidget::close);
    m_closeTimer->start(qMax(1500, durationMs));

    resizeForText();
}

void NotificationPopup::positionBottomRight(int stackIndex) {
    QScreen *screen = QGuiApplication::primaryScreen();
    if (screen == nullptr)
        return;
    const QRect available = screen->availableGeometry();
    int x = available.right() - width() - kMargin;
    int y = available.bottom() - height() - kMargin;
    if (stackIndex > 0)
        y -= (height() + kGap) * stackIndex;
    y = qMax(available.top() + kMargin, y);
    move(x, y);
}

void NotificationPopup::resizeForText() {
    const QFontMetrics fm = fontMetrics();
    const int titleW = m_title.isEmpty() ? 0 : fm.horizontalAdvance(m_title);
    const int messageW = m_message.isEmpty() ? 0 : fm.horizontalAdvance(m_message);
    const int width = qBound(240, qMax(titleW, messageW) + 48, 420);
    setFixedSize(width, kHeight);
}

void NotificationPopup::paintEvent(QPaintEvent *) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF rect(1, 1, width() - 2.0, height() - 2.0);
    const QColor bg(30, 32, 38, 242);
    const QColor fg(240, 244, 250);
    const QColor secondary(160, 170, 190);

    // 下方 3px 偏移的阴影层
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0, 0, 0, 70));
    painter.drawRoundedRect(QRectF(0, 3, width(), height()), 14, 14);

    painter.setBrush(bg);
    painter.setPen(QPen(QColor(255, 255, 255, 26), 1));
    painter.drawRoundedRect(rect, 13, 13);

    qreal y = 12.0;
    const qreal textLeft = 16.0;
    const qreal textWidth = width() - 32.0;
    const QFontMetrics fm = fontMetrics();
    painter.setPen(fg);
    if (!m_title.isEmpty()) {
        painter.drawText(QRectF(textLeft, y, textWidth, fm.height()),
                         Qt::AlignLeft | Qt::AlignVCenter, m_title);
        y += fm.height() + 2;
    }
    if (!m_message.isEmpty()) {
        painter.setPen(secondary);
        painter.drawText(QRectF(textLeft, y, textWidth, fm.height() * 2.0),
                         Qt::AlignLeft | Qt::AlignTop, m_message);
    }
    painter.end();
}

void NotificationPopup::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        emit clicked();
        close();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

}  // namespace pet
