#include "ui/PetWindow.h"

#include <QContextMenuEvent>
#include <QDir>
#include <QFont>
#include <QFileInfo>
#include <QGuiApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QStyle>
#include <QStyleOption>

namespace pet {

namespace {
constexpr int kWindowWidth = 280;
constexpr int kWindowHeight = 320;
constexpr int kIconSize = 200;
constexpr int kCornerMarginX = 64;
constexpr int kCornerMarginY = 96;
}  // namespace

PetWindow::PetWindow(QString assetsDir, QWidget *parent)
    : QWidget(parent), m_assetsDir(std::move(assetsDir)) {
    // 无边框 + 置顶 + 工具窗（Windows 上是 WS_EX_TOOLWINDOW，不进任务栏/Alt-Tab）
    // + 不抢焦点（点击桌宠不应把用户正在用的窗口顶掉前台）。
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);
    setFixedSize(kWindowWidth, kWindowHeight);
    setWindowTitle(QStringLiteral("鲸鱼娘 · C++"));

    const QString iconPath = QDir(m_assetsDir).filePath(QStringLiteral("icon.ico"));
    if (!m_assetsDir.isEmpty() && QFileInfo::exists(iconPath))
        m_icon = QPixmap(iconPath);
}

QPoint PetWindow::defaultCornerPos() const {
    const QScreen *screen = QGuiApplication::primaryScreen();
    if (screen == nullptr)
        return QPoint(kCornerMarginX, kCornerMarginY);
    const QRect avail = screen->availableGeometry();
    const int x = avail.x() + avail.width() - width() - kCornerMarginX;
    const int y = avail.y() + avail.height() - height() - kCornerMarginY;
    return QPoint(qMax(avail.x(), x), qMax(avail.y(), y));
}

bool PetWindow::isOnSomeScreen(const QPoint &topLeft) const {
    const QPoint center = topLeft + QPoint(width() / 2, height() / 2);
    for (const QScreen *screen : QGuiApplication::screens()) {
        if (screen->availableGeometry().contains(center))
            return true;
    }
    return false;
}

void PetWindow::restorePosition(const QPoint &saved) {
    if (saved.x() >= 0 && saved.y() >= 0 && isOnSomeScreen(saved)) {
        move(saved);
        m_suggestedPos = saved;
        return;
    }
    resetToDefaultCorner();
}

void PetWindow::resetToDefaultCorner() {
    move(defaultCornerPos());
    m_suggestedPos = pos();
}

void PetWindow::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (!m_icon.isNull()) {
        const QPixmap scaled =
            m_icon.scaled(kIconSize, kIconSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const int x = (width() - scaled.width()) / 2;
        const int y = 24 + (kIconSize - scaled.height()) / 2;
        painter.drawPixmap(x, y, scaled);
    } else {
        // 素材目录缺失时的占位（显式可见，不假装有角色）。
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(90, 160, 220, 200));
        painter.drawEllipse(rect().center() - QPoint(60, 100), 60, 60);
        painter.setPen(QColor(40, 60, 80));
        painter.drawText(QRect(0, height() / 2, width(), 40), Qt::AlignCenter,
                         QStringLiteral("assets 缺失"));
    }

    painter.setPen(QColor(70, 90, 110, 180));
    QFont caption = font();
    caption.setPointSizeF(qMax(8.0, caption.pointSizeF() - 1.0));
    painter.setFont(caption);
    painter.drawText(QRect(0, height() - 30, width(), 22), Qt::AlignCenter,
                     QStringLiteral("C++ 重构底座 · M0"));
}

QIcon PetWindow::trayIcon() const {
    if (!m_icon.isNull())
        return QIcon(m_icon);
    return style()->standardIcon(QStyle::SP_ComputerIcon);
}

void PetWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragMoved = false;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PetWindow::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        const QPoint target = event->globalPosition().toPoint() - m_dragOffset;
        if (target != pos()) {
            move(target);
            m_dragMoved = true;
        }
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void PetWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_dragging) {
        m_dragging = false;
        event->accept();
        if (m_dragMoved) {
            m_suggestedPos = pos();
            emit positionCommitted(pos());
        }
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void PetWindow::contextMenuEvent(QContextMenuEvent *event) {
    showContextMenu(event->globalPos());
    event->accept();
}

void PetWindow::showContextMenu(const QPoint &globalPos) {
    QMenu menu(this);
    QAction *toggleAct = menu.addAction(QStringLiteral("隐藏到托盘"));
    QAction *cornerAct = menu.addAction(QStringLiteral("回到右下角"));
    menu.addSeparator();
    QAction *quitAct = menu.addAction(QStringLiteral("退出"));
    QAction *picked = menu.exec(globalPos);
    if (picked == toggleAct) {
        emit hideRequested();
    } else if (picked == cornerAct) {
        resetToDefaultCorner();
        emit positionCommitted(pos());
    } else if (picked == quitAct) {
        emit quitRequested();
    }
}

}  // namespace pet
