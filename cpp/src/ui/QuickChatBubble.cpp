// 快速对话气泡（M4-T25）：无边框圆角卡片浮窗，输入框 + 流式回复预览。
#include "ui/QuickChatBubble.h"

#include <QGuiApplication>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QApplication>
#include <QCloseEvent>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QScreen>
#include <QVBoxLayout>

#include "core/MarkdownView.h"

namespace pet {

namespace {

/// 独立窗口形态的旗标（直播捕获兼容切回时复位用）。
constexpr Qt::WindowFlags kTopLevelFlags =
    Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;

/// 按 Unicode 码点截断（对齐旧版 Python `str(text).strip()[:30]` 的计数口径；
/// QString::left 按 UTF-16 码元数，emoji 会多算一位）。
QString leftCodePoints(const QString &text, int maxCodePoints) {
    int count = 0;
    int index = 0;
    while (index < text.size() && count < maxCodePoints) {
        if (text.at(index).isHighSurrogate() && index + 1 < text.size()
            && text.at(index + 1).isLowSurrogate())
            index += 2;
        else
            index += 1;
        ++count;
    }
    return text.left(index);
}

}  // namespace

QuickChatBubble::QuickChatBubble(const uitheme::Theme &theme, QWidget *parent)
    : QFrame(parent), m_theme(theme) {
    setObjectName(QStringLiteral("quickChat"));
    setWindowFlags(kTopLevelFlags);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setFrameShape(QFrame::NoFrame);
    setFixedWidth(kCardWidth);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout();
    header->setSpacing(8);
    m_title = new QLabel(QStringLiteral("快速对话"), this);
    m_title->setObjectName(QStringLiteral("quickChatTitle"));
    header->addWidget(m_title);
    m_hint = new QLabel(this);
    m_hint->setObjectName(QStringLiteral("quickChatHint"));
    m_hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    header->addWidget(m_hint, 1);
    m_close = new QPushButton(QStringLiteral("×"), this);
    m_close->setObjectName(QStringLiteral("quickChatClose"));
    m_close->setFixedSize(22, 22);
    m_close->setCursor(Qt::PointingHandCursor);
    connect(m_close, &QPushButton::clicked, this, &QWidget::hide);
    header->addWidget(m_close);
    layout->addLayout(header);

    // 回复区：预览 ≤150 字，固定 360 宽下不超过 220 高（旧版滚动/分页由截断
    // 预览 + 「去聊天窗」替代；长回答一律引导到完整聊天窗看）。
    m_output = new QLabel(this);
    m_output->setObjectName(QStringLiteral("quickChatOutput"));
    m_output->setWordWrap(true);
    m_output->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    m_output->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_output->setTextFormat(Qt::RichText);
    m_output->setMinimumHeight(60);
    m_output->setMaximumHeight(220);
    layout->addWidget(m_output);

    auto *openRow = new QHBoxLayout();
    openRow->setContentsMargins(0, 0, 0, 0);
    openRow->addStretch(1);
    m_openChat = new QPushButton(QStringLiteral("去聊天窗"), this);
    m_openChat->setObjectName(QStringLiteral("quickChatOpen"));
    m_openChat->setCursor(Qt::PointingHandCursor);
    connect(m_openChat, &QPushButton::clicked, this,
            &QuickChatBubble::openFullChatRequested);
    openRow->addWidget(m_openChat);
    layout->addLayout(openRow);

    auto *inputRow = new QHBoxLayout();
    inputRow->setSpacing(8);
    m_input = new QLineEdit(this);
    m_input->setObjectName(QStringLiteral("quickChatInput"));
    // 4.4.69：快速对话输入框同样补一手显式 caret 定位（与 AI 对话输入框同因：
    // 某些 Windows/输入法组合首击只激活窗口，不移动光标）。4.4.197 补齐。
    m_input->installEventFilter(this);
    m_input->setPlaceholderText(QStringLiteral("输入消息，回车发送…"));
    connect(m_input, &QLineEdit::returnPressed, this, &QuickChatBubble::submit);
    inputRow->addWidget(m_input, 1);
    m_send = new QPushButton(QStringLiteral("发送"), this);
    m_send->setObjectName(QStringLiteral("quickChatSend"));
    m_send->setCursor(Qt::PointingHandCursor);
    connect(m_send, &QPushButton::clicked, this, &QuickChatBubble::submit);
    inputRow->addWidget(m_send);
    layout->addLayout(inputRow);

    applyTheme(theme);
}

void QuickChatBubble::applyTheme(const uitheme::Theme &theme) {
    m_theme = theme;
    const bubblestyle::Preset preset = bubblestyle::preset(m_bubbleStyle);
    setStyleSheet(QStringLiteral(
        "QFrame#quickChat { background: transparent; border: none; }"
        "QLabel#quickChatTitle, QLabel#quickChatHint, QLabel#quickChatOutput,"
        " QLabel#quickChatPage { color: %3; background: transparent; }"
        "QLabel#quickChatTitle { font-size: 13px; font-weight: 700; }"
        "QLabel#quickChatHint { font-size: 11px; }"
        "QLabel#quickChatOutput { font-size: 13px; }"
        "QPushButton#quickChatClose, QPushButton#quickChatOpen, QPushButton#quickChatSend {"
        " background: %2; color: %3; border: none; border-radius: 8px; padding: 4px 10px;"
        " font-size: 12px; }"
        "QPushButton#quickChatClose:hover, QPushButton#quickChatOpen:hover,"
        " QPushButton#quickChatSend:hover { background: %3; color: %1; }"
        "QPushButton#quickChatSend:disabled { background: %2; color: %3; }"
        "QLineEdit#quickChatInput { background: %1; color: %3; border: 1px solid %2;"
        " border-radius: 8px; padding: 5px 8px; font-size: 13px; }")
        .arg(preset.background, preset.border, preset.foreground));
}

void QuickChatBubble::setBubbleStyle(const QString &styleId) {
    const QString cleaned = bubblestyle::cleanStyle(styleId);
    if (cleaned == m_bubbleStyle)
        return;
    m_bubbleStyle = cleaned;
    applyTheme(m_theme);
    update();
}

void QuickChatBubble::setBackground(const chatbg::Background &background, int cardOpacity) {
    m_background = background;
    m_cardOpacity = chatbg::clampCardOpacity(cardOpacity);
    m_bgSource = QPixmap();
    if (m_background.hasImage()) {
        const QPixmap pixmap(m_background.imagePath);
        if (!pixmap.isNull())
            m_bgSource = pixmap;
    }
    m_bgCache = chatbg::PaintCache();
    update();
}

QString QuickChatBubble::displayText() const {
    return m_shownText;
}

QString QuickChatBubble::hintText() const {
    return m_hint != nullptr ? m_hint->text() : QString();
}

void QuickChatBubble::submit() {
    if (m_busy) {
        // 旧版 _send：生成中再点发送 = 停止当前回合。
        emit stopRequested();
        return;
    }
    const QString text = m_input->text().trimmed();
    if (text.isEmpty())
        return;
    emit sendRequested(text);
}

void QuickChatBubble::setBusy(bool busy) {
    m_busy = busy;
    m_input->setEnabled(!busy);
    m_send->setText(busy ? QStringLiteral("停止") : QStringLiteral("发送"));
}

void QuickChatBubble::renderReply() {
    QString shown = m_replyFull;
    if (shown.size() > kPreviewLimit)
        shown = shown.left(kPreviewLimit) + QStringLiteral("…（全文见聊天窗）");
    m_shownText = shown;
    // 助手回复按 Markdown 渲染（M4-T31，旧版 quick_chat._set_output_markdown）。
    m_output->setText(mdview::markdownToHtml(shown));
    adjustSize();
}

void QuickChatBubble::beginReply(const QString & /*userText*/) {
    m_replyFull.clear();
    m_shownText.clear();
    m_output->clear();
    m_hint->setText(QStringLiteral("思考中…"));
    m_input->clear();
    setBusy(true);
    adjustSize();
}

void QuickChatBubble::appendDelta(const QString &delta) {
    if (delta.isEmpty())
        return;
    m_replyFull += delta;
    if (!m_hint->text().isEmpty())
        m_hint->clear();
    renderReply();
}

void QuickChatBubble::showActivity(const QString &kind, const QString &text) {
    // 旧版 quick_chat._activity：只在本回合尚未出字时显示；reasoning → 深度思考中…，
    // 其它（工具活动 status）→ 原文 trim 后最多 30 字。
    if (!m_busy || !m_replyFull.isEmpty())
        return;
    if (kind == QLatin1String("reasoning"))
        m_hint->setText(QStringLiteral("深度思考中…"));
    else
        m_hint->setText(leftCodePoints(text.trimmed(), 30));
}

void QuickChatBubble::finishReply(const QString &reason) {
    if (reason == QLatin1String("completed")) {
        m_hint->clear();
    } else if (reason.isEmpty() || reason == QLatin1String("cancelled")) {
        m_hint->setText(QStringLiteral("已停止"));
    } else {
        m_hint->setText(QStringLiteral("已停止（%1）").arg(reason));
    }
    setBusy(false);
    m_input->setFocus();
}

void QuickChatBubble::showError(const QString &message) {
    m_hint->clear();
    setBusy(false);
    m_shownText = QStringLiteral("请求失败：%1").arg(message.trimmed().left(300));
    m_output->setText(m_shownText.toHtmlEscaped());
    adjustSize();
    m_input->setFocus();
}

void QuickChatBubble::showNear(const QRect &petGlobalRect) {
    m_lastPetRect = petGlobalRect;
    place();
    show();
    raise();
    // 子控件形态下要激活的是它所在的主窗（window() 对顶层窗就是自己）
    window()->activateWindow();
    m_input->setFocus();
}

void QuickChatBubble::place() {
    adjustSize();
    const int h = height();
    QRect anchor = m_lastPetRect;
    const QScreen *screen = QGuiApplication::screenAt(anchor.center());
    if (screen == nullptr)
        screen = QGuiApplication::primaryScreen();
    const QRect screenAvail = screen != nullptr ? screen->availableGeometry()
                                                : QRect(0, 0, 1920, 1080);
    if (!anchor.isValid() || anchor.isEmpty())
        anchor = QRect(screenAvail.center().x(), screenAvail.center().y() - 60, 1, 1);
    // 子控件形态：可用区收窄为主窗矩形，坐标落到主窗的局部系。
    QWidget *host = m_captureCompat ? m_captureHost.data() : nullptr;
    if (host != nullptr && host->geometry().isEmpty())
        host = nullptr;
    QRect avail = screenAvail;
    if (host != nullptr)
        avail = host->geometry();
    int x = anchor.center().x() - width() / 2;
    int y = anchor.top() - h - 8;
    if (host != nullptr && y < avail.top()) {
        // 子模式默认只允许落在主窗内，会把气泡挤到下方 / 遮挡桌宠。先向主窗申请
        // 透明头顶空间，尽量恢复「向上生成」的原生位置（旧版 position_near_pet 口径）；
        // 想要的上沿已经高过屏幕，就申请不到。
        const int desiredTop = y - 4;
        if (desiredTop >= screenAvail.top()) {
            const int desiredHeadroom = avail.top() - desiredTop;
            if (desiredHeadroom > 0 && m_headroom && m_headroom(desiredHeadroom))
                avail = host->geometry();
        }
    }
    if (y < avail.top())
        y = anchor.bottom() + 8;  // 上方空间不够（旧版 _tail_up 口径）落桌宠下方
    x = qBound(avail.left() + 4, x, qMax(avail.left() + 4, avail.right() - width() - 3));
    y = qBound(avail.top() + 4, y, qMax(avail.top() + 4, avail.bottom() - h - 3));
    move(host != nullptr ? host->mapFromGlobal(QPoint(x, y)) : QPoint(x, y));
}

void QuickChatBubble::setCaptureCompat(bool on, QWidget *host) {
    on = on && host != nullptr;
    if (on == m_captureCompat && (!on || m_captureHost == host))
        return;
    const bool wasVisible = isVisible();
    // 先清形态再重挂：重挂引发的隐藏不该再去动旧宿主的余量（由宿主自己收回）
    m_captureCompat = on;
    m_captureHost = on ? host : nullptr;
    if (on) {
        setWindowFlags(Qt::Widget);
        setParent(host);
    } else {
        setParent(nullptr);
        setWindowFlags(kTopLevelFlags);
        setAttribute(Qt::WA_TranslucentBackground, true);
    }
    if (wasVisible && m_lastPetRect.isValid()) {
        // 原本可见才重落位：隐藏着的气泡去落位会替主窗申请头顶余量——
        // 一开捕获兼容就凭空把主窗撑高一截。
        place();
        show();
        raise();
        window()->activateWindow();
        m_input->setFocus();
    } else {
        hide();  // 子模式重挂主窗后不能随父窗显示而自动弹出空白窗
    }
}

void QuickChatBubble::hideEvent(QHideEvent *event) {
    // 捕获兼容下气泡是主窗子控件：一隐藏就把申请来的头顶余量还给主窗
    // （旧版在 closeEvent 里收回；这里连 Esc / 控制器 hide() 一起覆盖）。
    if (m_captureCompat && m_headroom)
        m_headroom(0);
    QFrame::hideEvent(event);
}

void QuickChatBubble::paintEvent(QPaintEvent *event) {
    // 无边框半透明窗体：自绘圆角卡片（QSS 背景在 WA_TranslucentBackground
    // 顶层 QFrame 上不落；子控件样式仍由 QSS 负责）。
    // M4-T32：配了对话窗背景时在卡片圆角内绘制背景图 + 半透明白色覆层，
    // 保证正文可读。
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const bubblestyle::Preset preset = bubblestyle::preset(m_bubbleStyle);
    const qreal radius = preset.breath ? 22.0 : qMax<qreal>(0.0, preset.radius);
    if (!m_bgSource.isNull()) {
        QPainterPath clip;
        clip.addRoundedRect(card, radius, radius);
        painter.save();
        painter.setClipPath(clip);
        chatbg::paintBackground(painter, card, m_bgSource, m_background, m_bgCache, radius);
        const int veil = qBound(120, 60 + m_cardOpacity, 220);
        painter.fillPath(clip, QColor(255, 255, 255, veil));
        painter.restore();
        painter.setPen(QPen(QColor(255, 255, 255, 170), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(card, radius, radius);
    } else {
        painter.setPen(QPen(QColor(preset.border), 1.0));
        painter.setBrush(QColor(preset.background));
        painter.drawRoundedRect(card, radius, radius);
    }
    QFrame::paintEvent(event);
}

bool QuickChatBubble::event(QEvent *event) {
    // 旧版 quick_chat._close_if_still_inactive：焦点切走后下一轮确认确实不是活跃窗再收起，
    // 避免 Cocoa 首次 show/activate 的过渡性 WindowDeactivate 误关空白窗。
    if (event->type() == QEvent::WindowDeactivate && isVisible()) {
        QTimer::singleShot(0, this, [this]() {
            if (isVisible() && QApplication::activeWindow() != this)
                close();
        });
    }
    return QWidget::event(event);
}

void QuickChatBubble::closeEvent(QCloseEvent *event) {
    if (m_busy) {
        emit stopRequested();  // 关窗即停当前请求（旧版 closeEvent）
        setBusy(false);
    }
    QWidget::closeEvent(event);
}

void QuickChatBubble::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        hide();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

bool QuickChatBubble::eventFilter(QObject *watched, QEvent *event) {
    // 4.4.69：显式 caret 定位（与 ChatInputEdit 同口径；双击选词 / Shift·Ctrl 扩选不抢）。
    if (watched == m_input && event->type() == QEvent::MouseButtonPress) {
        auto *mouse = static_cast<QMouseEvent *>(event);
        if (mouse->button() == Qt::LeftButton
            && !mouse->modifiers().testFlag(Qt::ShiftModifier)
            && !mouse->modifiers().testFlag(Qt::ControlModifier)) {
            m_input->setCursorPosition(
                m_input->cursorPositionAt(mouse->position().toPoint()));
        }
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace pet
