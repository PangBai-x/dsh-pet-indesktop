// 快速对话气泡（M4-T25）：无边框圆角卡片浮窗，输入框 + 流式回复预览。
#include "ui/QuickChatBubble.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QApplication>
#include <QCloseEvent>
#include <QEvent>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QTimer>
#include <QScreen>
#include <QVBoxLayout>

#include "core/MarkdownView.h"

namespace pet {

QuickChatBubble::QuickChatBubble(const uitheme::Theme &theme, QWidget *parent)
    : QFrame(parent), m_theme(theme) {
    setObjectName(QStringLiteral("quickChat"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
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
    setStyleSheet(uitheme::quickChatStyleSheet(theme));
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
    adjustSize();
    const int h = height();
    QRect anchor = petGlobalRect;
    const QScreen *screen = QGuiApplication::screenAt(anchor.center());
    if (screen == nullptr)
        screen = QGuiApplication::primaryScreen();
    const QRect avail = screen != nullptr ? screen->availableGeometry()
                                          : QRect(0, 0, 1920, 1080);
    if (!anchor.isValid() || anchor.isEmpty())
        anchor = QRect(avail.center().x(), avail.center().y() - 60, 1, 1);
    int x = anchor.center().x() - width() / 2;
    int y = anchor.top() - h - 8;
    if (y < avail.top())
        y = anchor.bottom() + 8;  // 上方空间不够（旧版 _tail_up 口径）落桌宠下方
    x = qBound(avail.left() + 4, x, qMax(avail.left() + 4, avail.right() - width() - 3));
    y = qBound(avail.top() + 4, y, qMax(avail.top() + 4, avail.bottom() - h - 3));
    move(x, y);
    show();
    raise();
    activateWindow();
    m_input->setFocus();
}

void QuickChatBubble::paintEvent(QPaintEvent *event) {
    // 无边框半透明窗体：自绘圆角卡片（QSS 背景在 WA_TranslucentBackground
    // 顶层 QFrame 上不落；子控件样式仍由 QSS 负责）。
    // M4-T32：配了对话窗背景时在卡片圆角内绘制背景图 + 半透明白色覆层，
    // 保证正文可读。
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF card = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    if (!m_bgSource.isNull()) {
        QPainterPath clip;
        clip.addRoundedRect(card, 14.0, 14.0);
        painter.save();
        painter.setClipPath(clip);
        chatbg::paintBackground(painter, card, m_bgSource, m_background, m_bgCache, 14.0);
        const int veil = qBound(120, 60 + m_cardOpacity, 220);
        painter.fillPath(clip, QColor(255, 255, 255, veil));
        painter.restore();
        painter.setPen(QPen(QColor(255, 255, 255, 170), 1.0));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(card, 14.0, 14.0);
    } else {
        painter.setPen(QPen(QColor(223, 228, 238), 1.0));
        painter.setBrush(QColor(255, 255, 255, 250));
        painter.drawRoundedRect(card, 14.0, 14.0);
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

}  // namespace pet
