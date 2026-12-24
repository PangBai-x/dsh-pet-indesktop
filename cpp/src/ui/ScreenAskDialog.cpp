#include "ui/ScreenAskDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QShowEvent>
#include <QSizeGrip>
#include <QVBoxLayout>

namespace pet {

namespace {
constexpr int kMinWidth = 340;
constexpr int kMinHeight = 380;
constexpr int kThumbSide = 40;
constexpr int kMargin = 12;
}  // namespace

ScreenAskDialog::ScreenAskDialog(const uitheme::Theme &theme, QWidget *parent)
    : QFrame(parent), m_theme(theme) {
    setObjectName(QStringLiteral("screenAskDialog"));
    setWindowTitle(QStringLiteral("截图问答"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setMinimumSize(kMinWidth, kMinHeight);
    resize(380, 440);
    buildUi();
    m_grip = new QSizeGrip(this);
    m_grip->setFixedSize(16, 16);
    m_grip->move(width() - 16, height() - 16);
}

void ScreenAskDialog::buildUi() {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout();
    header->setSpacing(8);
    auto *title = new QLabel(QStringLiteral("截图问答"), this);
    title->setObjectName(QStringLiteral("screenAskTitle"));
    title->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    header->addWidget(title);
    auto *note = new QLabel(QStringLiteral("点「发送」才会把图发给你配置的 AI 服务"), this);
    note->setObjectName(QStringLiteral("screenAskNote"));
    note->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    header->addWidget(note, 1);
    auto *closeButton = new QPushButton(QStringLiteral("×"), this);
    closeButton->setObjectName(QStringLiteral("screenAskClose"));
    closeButton->setFixedSize(24, 24);
    closeButton->setCursor(Qt::PointingHandCursor);
    connect(closeButton, &QPushButton::clicked, this, &QWidget::close);
    header->addWidget(closeButton);
    layout->addLayout(header);

    // 缩略图 chip：图在输入栏上方一小条，发不发、发什么由用户决定。
    auto *chip = new QFrame(this);
    chip->setObjectName(QStringLiteral("screenAskChip"));
    auto *chipRow = new QHBoxLayout(chip);
    chipRow->setContentsMargins(6, 4, 8, 4);
    chipRow->setSpacing(8);
    m_thumb = new QLabel(chip);
    m_thumb->setObjectName(QStringLiteral("screenAskThumb"));
    m_thumb->setFixedSize(kThumbSide, kThumbSide);
    m_thumb->setAlignment(Qt::AlignCenter);
    chipRow->addWidget(m_thumb);
    m_chipText = new QLabel(QStringLiteral("截图已就位 · 发送时随问题一起给 AI"), chip);
    m_chipText->setObjectName(QStringLiteral("screenAskChipText"));
    m_chipText->setWordWrap(true);
    chipRow->addWidget(m_chipText, 1);
    layout->addWidget(chip);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("screenAskScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_messagesHost = new QWidget();
    m_messagesHost->setObjectName(QStringLiteral("screenAskMessages"));
    m_messages = new QVBoxLayout(m_messagesHost);
    m_messages->setContentsMargins(2, 2, 2, 2);
    m_messages->setSpacing(6);
    m_messages->addStretch(1);
    m_scroll->setWidget(m_messagesHost);
    layout->addWidget(m_scroll, 1);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("screenAskStatus"));
    m_statusLabel->setVisible(false);
    layout->addWidget(m_statusLabel);

    auto *row = new QHBoxLayout();
    row->setSpacing(8);
    m_input = new QLineEdit(this);
    m_input->setObjectName(QStringLiteral("screenAskInput"));
    m_input->setPlaceholderText(QStringLiteral("问问这张截图…（回车发送）"));
    connect(m_input, &QLineEdit::returnPressed, this, &ScreenAskDialog::onSendRequested);
    row->addWidget(m_input, 1);
    m_sendButton = new QPushButton(QStringLiteral("发送"), this);
    m_sendButton->setObjectName(QStringLiteral("screenAskSend"));
    m_sendButton->setCursor(Qt::PointingHandCursor);
    connect(m_sendButton, &QPushButton::clicked, this, &ScreenAskDialog::onSendRequested);
    row->addWidget(m_sendButton);
    layout->addLayout(row);

    setStyleSheet(QStringLiteral(
        "QFrame#screenAskDialog { background: transparent; border: none; }"
        "QLabel#screenAskTitle { color: %2; font-size: 14px; font-weight: 700;"
        "    background: transparent; }"
        "QLabel#screenAskNote, QLabel#screenAskStatus { color: #8a8f99; font-size: 11px;"
        "    background: transparent; }"
        "QFrame#screenAskChip { background: #f6f8fc; border: 1px solid %4;"
        "    border-radius: 8px; }"
        "QLabel#screenAskThumb { background: #e9edf5; border-radius: 6px; }"
        "QLabel#screenAskChipText { color: #6d7482; font-size: 11px; background: transparent; }"
        "QScrollArea#screenAskScroll { background: #ffffff; border: none; border-radius: 8px; }"
        "QScrollArea#screenAskScroll QWidget#qt_scrollarea_viewport,"
        "QWidget#screenAskMessages { background: #ffffff; }"
        "QScrollArea#screenAskScroll QScrollBar:vertical { background: transparent;"
        "    width: 8px; margin: 2px; }"
        "QScrollArea#screenAskScroll QScrollBar::handle:vertical { background: #d5dbe6;"
        "    border-radius: 4px; min-height: 24px; }"
        "QScrollArea#screenAskScroll QScrollBar::add-line:vertical,"
        "QScrollArea#screenAskScroll QScrollBar::sub-line:vertical { height: 0; }"
        "QLabel#screenAskUserBubble { background: #1677e8; color: #ffffff;"
        "    border-radius: 10px; padding: 7px 10px; font-size: 13px; }"
        "QLabel#screenAskAssistantBubble { background: %3; color: #22252b;"
        "    border-radius: 10px; padding: 7px 10px; font-size: 13px; }"
        "QLineEdit#screenAskInput { background: #ffffff; color: #22252b;"
        "    border: 1px solid #d9dfeb; border-radius: 8px; padding: 6px 10px;"
        "    font-size: 13px; }"
        "QLineEdit#screenAskInput:focus { border-color: %1; }"
        "QPushButton#screenAskSend { background: %1; color: #ffffff; border: none;"
        "    border-radius: 8px; padding: 6px 16px; font-size: 13px; font-weight: 600; }"
        "QPushButton#screenAskSend:hover { background: %2; }"
        "QPushButton#screenAskSend:disabled { background: #e9edf5; color: #9aa1ad; }"
        "QPushButton#screenAskClose { background: transparent; border: none;"
        "    color: #8a8f99; font-size: 15px; padding: 0; }"
        "QPushButton#screenAskClose:hover { color: #22252b; }"
    ).arg(m_theme.accent, m_theme.accentDark, m_theme.accentSoft,
          QStringLiteral("#dfe4ee")));
}

bool ScreenAskDialog::startWithImage(const QImage &image, const QString &contextText,
                                     const QRect &belowGlobal) {
    if (image.isNull())
        return false;
    m_session.start(image, contextText);
    const QPixmap thumb = QPixmap::fromImage(image).scaled(
        kThumbSide, kThumbSide, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    m_thumb->setPixmap(thumb);
    QString chip = QStringLiteral("截图已就位 · 发送时随问题一起给 AI");
    if (!m_session.contextText().isEmpty())
        chip += QStringLiteral("（附识别文字 %1 字）").arg(m_session.contextText().size());
    m_chipText->setText(chip);
    clearMessages();
    setStatus(QString());
    setBusy(false);
    m_pendingAnchor = belowGlobal;
    m_pendingBelow = belowGlobal.isValid();
    if (isVisible() && !m_userMoved && m_pendingBelow) {
        showBelow(m_pendingAnchor);
        m_pendingBelow = false;
    } else {
        show();
        raise();
        activateWindow();
    }
    m_input->setFocus(Qt::ActiveWindowFocusReason);
    return true;
}

void ScreenAskDialog::onSendRequested() {
    sendCurrent();
}

bool ScreenAskDialog::sendCurrent() {
    if (m_sending || !m_session.ready())
        return false;
    QString text;
    QList<dsh::ImageAttachment> images;
    const int gen = m_session.generation();
    if (!m_session.buildRequest(m_input->text(), &text, &images))
        return false;
    // 消息列表如实呈现每次发出去的内容（首轮 = 图 + 问题）。
    const QString shown = m_input->text().trimmed().isEmpty()
                              ? screenask::defaultQuestion()
                              : m_input->text().trimmed();
    appendBubble(shown, QStringLiteral("user"));
    m_input->clear();
    setBusy(true);
    setStatus(QStringLiteral("正在看图…"));
    emit sendRequested(text, images, gen);
    return true;
}

void ScreenAskDialog::appendReply(const QString &text, int generation) {
    if (generation != m_session.generation())
        return;
    setBusy(false);
    setStatus(QString());
    const QString reply = text.trimmed();
    appendBubble(reply.isEmpty() ? QStringLiteral("（模型没说话，再试一次？）") : reply,
                 QStringLiteral("assistant"));
}

void ScreenAskDialog::setError(const QString &reason, int generation) {
    if (generation != m_session.generation())
        return;
    setBusy(false);
    setStatus(QStringLiteral("发送失败：%1").arg(reason));
}

void ScreenAskDialog::setBusy(bool busy) {
    m_sending = busy;
    m_sendButton->setEnabled(!busy);
    m_input->setEnabled(!busy);
}

void ScreenAskDialog::appendBubble(const QString &text, const QString &role) {
    // 模型输出/OCR 文本可能带 HTML 残片：一律纯文本渲染，可选中可复制。
    auto *bubble = new QLabel(m_messagesHost);
    bubble->setObjectName(role == QLatin1String("user")
                              ? QStringLiteral("screenAskUserBubble")
                              : QStringLiteral("screenAskAssistantBubble"));
    bubble->setTextFormat(Qt::PlainText);
    bubble->setText(text);
    bubble->setWordWrap(true);
    bubble->setTextInteractionFlags(Qt::TextSelectableByMouse
                                    | Qt::TextSelectableByKeyboard);
    bubble->setFocusPolicy(Qt::ClickFocus);
    bubble->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    auto *row = new QHBoxLayout();
    row->setContentsMargins(0, 0, 0, 0);
    if (role == QLatin1String("user")) {
        row->addStretch(1);
        row->addWidget(bubble, 4);
    } else {
        row->addWidget(bubble, 4);
        row->addStretch(1);
    }
    m_messages->insertLayout(m_messages->count() - 1, row);
    QScrollBar *bar = m_scroll->verticalScrollBar();
    bar->setValue(bar->maximum());
}

void ScreenAskDialog::clearMessages() {
    while (m_messages->count() > 1) {
        QLayoutItem *item = m_messages->takeAt(0);
        if (QLayout *layout = item->layout()) {
            while (layout->count()) {
                QLayoutItem *child = layout->takeAt(0);
                if (QWidget *widget = child->widget())
                    widget->deleteLater();
                delete child;
            }
            delete layout;
        } else {
            if (QWidget *widget = item->widget())
                widget->deleteLater();
            delete item;
        }
    }
}

void ScreenAskDialog::setStatus(const QString &text) {
    m_statusLabel->setText(text);
    m_statusLabel->setVisible(!text.isEmpty());
}

QString ScreenAskDialog::statusText() const {
    return m_statusLabel->text();
}

QString ScreenAskDialog::chipText() const {
    return m_chipText->text();
}

int ScreenAskDialog::messageCount() const {
    return m_messages->count() - 1;
}

void ScreenAskDialog::showBelow(const QRect &anchorGlobal) {
    QScreen *screen = QGuiApplication::primaryScreen();
    const QRect avail = screen != nullptr ? screen->availableGeometry()
                                          : QRect(0, 0, 1920, 1080);
    QRect anchor = anchorGlobal;
    if (!anchor.isValid() || anchor.isEmpty())
        anchor = QRect(avail.center().x(), avail.center().y() - 60, 1, 1);
    const int w = width();
    const int h = height();
    int x = anchor.center().x() - w / 2;
    int y = anchor.bottom() + 8;
    if (y + h > avail.bottom() + 1)
        y = anchor.top() - 8 - h;
    x = qBound(avail.left(), x, qMax(avail.left(), avail.right() + 1 - w));
    y = qBound(avail.top(), y, qMax(avail.top(), avail.bottom() + 1 - h));
    move(x, y);
    show();
    raise();
    activateWindow();
}

void ScreenAskDialog::paintEvent(QPaintEvent *event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRect rect = this->rect().adjusted(0, 0, -1, -1);
    QPainterPath path;
    path.addRoundedRect(rect, 14.0, 14.0);
    painter.fillPath(path, QColor(QStringLiteral("#ffffff")));
    painter.setPen(QColor(QStringLiteral("#dfe4ee")));
    painter.drawPath(path);
    painter.end();
    QFrame::paintEvent(event);
}

void ScreenAskDialog::showEvent(QShowEvent *event) {
    QFrame::showEvent(event);
    if (m_userSize.isValid())
        resize(m_userSize);
    if (m_userMoved) {
        move(m_userPos);
        return;
    }
    if (m_pendingBelow) {
        const QRect anchor = m_pendingAnchor;
        m_pendingBelow = false;
        showBelow(anchor);
        return;
    }
    QScreen *screen = this->screen() != nullptr ? this->screen()
                                                : QGuiApplication::primaryScreen();
    if (screen == nullptr)
        return;
    const QRect avail = screen->availableGeometry();
    move(qMax(avail.left(), avail.right() - width() - kMargin),
         qMax(avail.top(), avail.bottom() - height() - kMargin));
}

void ScreenAskDialog::resizeEvent(QResizeEvent *event) {
    QFrame::resizeEvent(event);
    m_grip->move(width() - 16, height() - 16);
    if (isVisible())
        m_userSize = event->size();
}

void ScreenAskDialog::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_dragOffset = event->globalPosition().toPoint() - pos();
        event->accept();
        return;
    }
    QFrame::mousePressEvent(event);
}

void ScreenAskDialog::mouseMoveEvent(QMouseEvent *event) {
    if (!m_dragOffset.isNull() && (event->buttons() & Qt::LeftButton)) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }
    QFrame::mouseMoveEvent(event);
}

void ScreenAskDialog::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && !m_dragOffset.isNull()) {
        m_dragOffset = QPoint();
        m_userMoved = true;
        m_userPos = pos();
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}

void ScreenAskDialog::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape && m_input->text().trimmed().isEmpty()) {
        close();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

}  // namespace pet
