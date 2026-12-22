#include "ui/PetWindow.h"

#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDir>
#include <QFileInfo>
#include <QFont>
#include <QGuiApplication>
#include <QHideEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRandomGenerator>
#include <QScreen>
#include <QShowEvent>
#include <QStyle>
#include <QStyleOption>

#include "core/ClipPlayer.h"
#include "core/Logging.h"
#include "platform/SoundPlayer.h"
#include "ui/SpeechBubble.h"

namespace pet {

namespace {
constexpr int kCornerMarginX = 64;
constexpr int kCornerMarginY = 96;
constexpr int kDragThreshold = 5;
constexpr int kHeadTopY = 60;  // 画布坐标（640×360）；manifest 缺失时的气泡锚点

int displayWidth() {
    return qRound(CharacterLibrary::kCanvasWidth * CharacterLibrary::kDefaultScale);
}
int displayHeight() {
    return qRound(CharacterLibrary::kCanvasHeight * CharacterLibrary::kDefaultScale);
}
}  // namespace

PetWindow::PetWindow(QString assetsDir, QWidget *parent)
    : QWidget(parent), m_assetsDir(std::move(assetsDir)), m_player(new ClipPlayer(this)) {
    // 无边框 + 置顶 + 工具窗（Windows 上是 WS_EX_TOOLWINDOW，不进任务栏/Alt-Tab）
    // + 不抢焦点（点击桌宠不应把用户正在用的窗口顶掉前台）。
    setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint | Qt::Tool |
                   Qt::WindowDoesNotAcceptFocus);
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_ShowWithoutActivating);
    setAutoFillBackground(false);
    setFixedSize(displayWidth(), displayHeight());
    setWindowTitle(QStringLiteral("鲸鱼娘 · C++"));

    const QString iconPath = QDir(m_assetsDir).filePath(QStringLiteral("icon.ico"));
    if (!m_assetsDir.isEmpty() && QFileInfo::exists(iconPath))
        m_icon = QPixmap(iconPath);
    m_clickSoundPath = QDir(m_assetsDir).filePath(QStringLiteral("sounds/click.wav"));

    connect(m_player, &ClipPlayer::frameReady, this, &PetWindow::onClipFrame);
    connect(m_player, &ClipPlayer::clipFinished, this, &PetWindow::onClipFinished);
    connect(m_player, &ClipPlayer::failed, this, &PetWindow::onClipFailed);

    QString error;
    if (!m_library.load(m_assetsDir, m_cfg.character, &error))
        qWarning().noquote() << "角色动画素材加载失败：" << error;
}

PetWindow::~PetWindow() {
    shutdown();
    if (m_bubble != nullptr) {
        m_bubble->disconnect(this);
        delete m_bubble;
        m_bubble = nullptr;
    }
}

void PetWindow::shutdown() {
    if (m_bubble != nullptr)
        m_bubble->dismiss();
    if (m_player != nullptr)
        m_player->stop();
}

void PetWindow::applyConfig(const Config &cfg) {
    m_cfg = cfg;
    // 换角色时重扫素材（并存期只在启动时应用一次）。
    if (CharacterLibrary::canonicalId(cfg.character) != m_library.characterId()) {
        QString error;
        if (!m_library.load(m_assetsDir, cfg.character, &error))
            qWarning().noquote() << "切换角色素材失败：" << error;
        m_frame = QImage();
        m_started = false;
        if (isVisible()) {
            m_started = true;
            playIdle();
        }
        update();
    }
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

    if (!m_frame.isNull()) {
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        painter.drawImage(rect(), m_frame);
        return;
    }

    // 动画未就绪/素材缺失时的显式占位（不假装有角色）。
    if (!m_icon.isNull()) {
        const int size = qMin(width(), height()) - 40;
        const QPixmap scaled =
            m_icon.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        painter.drawPixmap((width() - scaled.width()) / 2, 20, scaled);
    } else {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(90, 160, 220, 200));
        painter.drawEllipse(rect().center() - QPoint(50, 40), 50, 50);
    }
    painter.setPen(QColor(70, 90, 110, 180));
    QFont caption = font();
    caption.setPointSizeF(qMax(8.0, caption.pointSizeF() - 1.0));
    painter.setFont(caption);
    painter.drawText(QRect(0, height() - 28, width(), 22), Qt::AlignCenter,
                     QStringLiteral("C++ 重构版 · 动画未加载"));
}

QIcon PetWindow::trayIcon() const {
    if (!m_icon.isNull())
        return QIcon(m_icon);
    return style()->standardIcon(QStyle::SP_ComputerIcon);
}

bool PetWindow::alphaHit(const QPoint &widgetPos) const {
    if (m_frame.isNull())
        return true;
    if (widgetPos.x() < 0 || widgetPos.y() < 0 || widgetPos.x() >= width() ||
        widgetPos.y() >= height())
        return false;
    const int fx = qBound(0, widgetPos.x() * m_frame.width() / width(), m_frame.width() - 1);
    const int fy = qBound(0, widgetPos.y() * m_frame.height() / height(), m_frame.height() - 1);
    return qAlpha(m_frame.pixel(fx, fy)) >= 16;
}

bool PetWindow::playClip(const QString &path, bool loop, Mode mode) {
    if (path.isEmpty())
        return false;
    QString error;
    if (!m_player->playFile(path, loop, 0, &error)) {
        qWarning().noquote() << "播放动画失败：" << error;
        emit animationError(error);
        return false;
    }
    m_mode = mode;
    return true;
}

void PetWindow::playIdle() {
    if (m_library.idleClip().path.isEmpty())
        return;
    if (!playClip(m_library.idleClip().path, true, Mode::Idle))
        qWarning() << "待机动画无法播放，保留当前画面";
}

void PetWindow::onClipFrame(const QImage &frame) {
    m_frame = frame;
    update();
}

void PetWindow::onClipFinished() {
    if (m_mode == Mode::Click) {
        m_mode = Mode::Idle;
        playIdle();
        if (!m_clickBubbleActive || m_bubble == nullptr || !m_bubble->isVisible())
            m_clickReactionActive = false;
        return;
    }
    if (m_mode == Mode::Drag) {
        // 拖拽动画正常是循环的；万一被当成一次性播完，回待机。
        m_mode = Mode::Idle;
        if (!m_dragging)
            playIdle();
    }
}

void PetWindow::onClipFailed(const QString &error) {
    qWarning().noquote() << "动画解码失败：" << error;
    emit animationError(error);
    if (m_mode == Mode::Click) {
        m_mode = Mode::Idle;
        m_clickReactionActive = false;
        playIdle();
    } else if (m_mode == Mode::Drag) {
        m_mode = Mode::Idle;
        if (!m_dragging)
            playIdle();
    }
}

SpeechBubble *PetWindow::ensureBubble() {
    if (m_bubble == nullptr) {
        m_bubble = new SpeechBubble(nullptr);
        connect(m_bubble, &SpeechBubble::hidden, this, &PetWindow::onBubbleHidden);
    }
    return m_bubble;
}

SpeechBubble *PetWindow::bubble() {
    return ensureBubble();
}

void PetWindow::dismissBubble() {
    if (m_bubble != nullptr)
        m_bubble->dismiss();
}

QPoint PetWindow::bubbleAnchorGlobal() const {
    const int headTop = m_library.headBox().isValid() ? m_library.headBox().top() : kHeadTopY;
    const int localY = qRound(headTop * CharacterLibrary::kDefaultScale);
    return mapToGlobal(QPoint(width() / 2, qBound(0, localY, height() - 1)));
}

void PetWindow::onBubbleHidden() {
    m_clickBubbleActive = false;
    if (m_mode != Mode::Click && m_mode != Mode::Drag)
        m_clickReactionActive = false;
}

bool PetWindow::triggerClickReaction() {
    if (m_clickReactionActive)
        return false;
    if (m_library.clickClips().isEmpty())
        return false;

    const QList<CharacterClip> &clips = m_library.clickClips();
    int index = QRandomGenerator::global()->bounded(static_cast<int>(clips.size()));
    if (clips.size() > 1 && index == m_lastClickIndex)
        index = (index + 1) % static_cast<int>(clips.size());
    m_lastClickIndex = index;
    const CharacterClip clip = clips.at(index);

    m_clickReactionActive = true;
    m_clickBubbleActive = false;
    const bool clipStarted = playClip(clip.path, false, Mode::Click);
    if (clipStarted)
        emit clickReactionStarted(clip.name);

    if (m_cfg.clickSoundEnabled)
        SoundPlayer::playWav(m_clickSoundPath);

    bool bubbleShown = false;
    if (m_cfg.clickShowSelfTalk && !m_cfg.selfTalkTexts.isEmpty()) {
        const QString text = m_cfg.selfTalkTexts.at(
            QRandomGenerator::global()->bounded(static_cast<int>(m_cfg.selfTalkTexts.size())));
        const int durationMs = qRound(m_cfg.selfTalkDurationSeconds * 1000.0);
        SpeechBubble *speech = ensureBubble();
        m_clickBubbleActive = true;
        speech->showText(text, bubbleAnchorGlobal(), durationMs);
        bubbleShown = true;
    }

    if (!clipStarted && !bubbleShown) {
        m_clickReactionActive = false;
        m_mode = Mode::Idle;
        return false;
    }
    return true;
}

void PetWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        if (!alphaHit(event->position().toPoint())) {
            event->ignore();  // 透明区域不响应点击（右键菜单仍可用）
            return;
        }
        m_dragging = true;
        m_dragMoved = false;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        m_pressGlobal = event->globalPosition().toPoint();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void PetWindow::updateModeForDrag() {
    if (m_mode == Mode::Drag)
        return;
    const bool hadClick = m_mode == Mode::Click;
    m_clickReactionActive = false;
    m_clickBubbleActive = false;
    if (!m_library.dragClip().path.isEmpty()) {
        if (!playClip(m_library.dragClip().path, true, Mode::Drag))
            m_mode = Mode::Idle;
        return;
    }
    if (hadClick)
        playIdle();  // 没有拖拽素材：把正在播的点击回应换回待机
}

void PetWindow::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        const QPoint global = event->globalPosition().toPoint();
        if (!m_dragMoved && (global - m_pressGlobal).manhattanLength() < kDragThreshold) {
            event->accept();
            return;
        }
        if (!m_dragMoved) {
            m_dragMoved = true;
            updateModeForDrag();
        }
        const QPoint target = global - m_dragOffset;
        if (target != pos()) {
            move(target);
            if (m_bubble != nullptr && m_bubble->isVisible())
                m_bubble->moveAnchor(bubbleAnchorGlobal());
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
            m_dragMoved = false;
            m_suggestedPos = pos();
            emit positionCommitted(pos());
            m_mode = Mode::Idle;
            playIdle();
            return;
        }
        triggerClickReaction();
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

void PetWindow::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    if (!m_started) {
        m_started = true;
        if (!m_library.isValid()) {
            QString error;
            m_library.load(m_assetsDir, m_cfg.character, &error);
        }
        if (m_library.isValid())
            playIdle();
        else
            qWarning() << "没有可播放的角色素材，显示占位";
    }
    if (m_bubble != nullptr && m_bubble->isVisible())
        m_bubble->moveAnchor(bubbleAnchorGlobal());
}

void PetWindow::hideEvent(QHideEvent *event) {
    if (m_bubble != nullptr)
        m_bubble->dismiss();
    QWidget::hideEvent(event);
}

void PetWindow::moveEvent(QMoveEvent *event) {
    QWidget::moveEvent(event);
    if (m_bubble != nullptr && m_bubble->isVisible())
        m_bubble->moveAnchor(bubbleAnchorGlobal());
}

void PetWindow::closeEvent(QCloseEvent *event) {
    shutdown();
    QWidget::closeEvent(event);
}

}  // namespace pet
