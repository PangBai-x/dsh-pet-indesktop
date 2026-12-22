#include "ui/ChatWindow.h"

#include <QColor>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QVBoxLayout>

namespace pet {

ChatWindow::ChatWindow(QWidget *parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("鲸鱼娘 · 对话"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    resize(580, 640);
    setMinimumSize(420, 380);

    auto *root = new QVBoxLayout(this);

    m_connLabel = new QLabel(this);
    m_connLabel->setWordWrap(true);
    m_connLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(m_connLabel);

    m_sessionLabel = new QLabel(this);
    m_sessionLabel->setWordWrap(true);
    m_sessionLabel->setVisible(false);
    root->addWidget(m_sessionLabel);

    m_view = new QTextBrowser(this);
    m_view->setOpenExternalLinks(false);
    m_view->setReadOnly(true);
    root->addWidget(m_view, 1);

    auto *inputRow = new QHBoxLayout;
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(QStringLiteral("对鲸鱼娘说点什么…（Enter 发送）"));
    m_send = new QPushButton(QStringLiteral("发送"), this);
    m_send->setDefault(true);
    m_stop = new QPushButton(QStringLiteral("停止"), this);
    m_stop->setEnabled(false);
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(m_send);
    inputRow->addWidget(m_stop);
    root->addLayout(inputRow);

    m_status = new QLabel(QStringLiteral("空闲"), this);
    root->addWidget(m_status);

    connect(m_send, &QPushButton::clicked, this, &ChatWindow::submitInput);
    connect(m_input, &QLineEdit::returnPressed, this, &ChatWindow::submitInput);
    connect(m_stop, &QPushButton::clicked, this, &ChatWindow::stopRequested);

    setConnectionState(false, QString(), QString());
}

void ChatWindow::showEvent(QShowEvent *event) {
    QDialog::showEvent(event);
    m_input->setFocus();
}

void ChatWindow::setConnectionState(bool enabled, const QString &baseUrl, const QString &entry) {
    m_connLabel->setVisible(true);
    if (enabled) {
        m_connLabel->setText(QStringLiteral("已连接 DSH：%1（入口 %2）").arg(baseUrl, entry));
        m_connLabel->setStyleSheet(QStringLiteral("color: #1a7f37;"));
    } else {
        m_connLabel->setText(QStringLiteral("未连接 DSH：到「设置 → DSH 连接」打开「启用 DSH 原生后端」后可用对话"));
        m_connLabel->setStyleSheet(QStringLiteral("color: #b45309;"));
    }
}

void ChatWindow::setSessionContext(const QString &slotName, const QString &cardName,
                                   const QString &title) {
    QStringList parts;
    if (!slotName.isEmpty())
        parts.append(QStringLiteral("档：%1").arg(slotName));
    if (!cardName.isEmpty())
        parts.append(QStringLiteral("角色：%1").arg(cardName));
    if (!title.isEmpty())
        parts.append(QStringLiteral("会话：%1").arg(title));
    if (parts.isEmpty()) {
        clearSessionContext();
        return;
    }
    m_sessionLabel->setText(parts.join(QStringLiteral("　·　")));
    m_sessionLabel->setVisible(true);
}

void ChatWindow::clearSessionContext() {
    m_sessionLabel->clear();
    m_sessionLabel->setVisible(false);
}

void ChatWindow::appendBlock(const QString &html) {
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    if (m_hasContent)
        cursor.insertBlock();
    cursor.insertHtml(html);
    m_hasContent = true;
    m_view->verticalScrollBar()->setValue(m_view->verticalScrollBar()->maximum());
}

void ChatWindow::clearTranscript() {
    m_view->clear();
    m_hasContent = false;
    m_replyOpen = false;
}

void ChatWindow::appendUserMessage(const QString &text) {
    m_replyOpen = false;
    const QString body = text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    appendBlock(QStringLiteral("<span style=\"color:#1f6feb;\"><b>你：</b></span>%1").arg(body));
}

void ChatWindow::appendAssistantMessage(const QString &text) {
    m_replyOpen = false;
    const QString body = text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    appendBlock(QStringLiteral("<span style=\"color:#8e44ad;\"><b>鲸鱼娘：</b></span>%1").arg(body));
}

void ChatWindow::appendHistory(const QList<dsh::HistoryRow> &rows) {
    clearTranscript();
    for (const dsh::HistoryRow &row : rows) {
        if (row.role == QLatin1String("user"))
            appendUserMessage(row.text);
        else
            appendAssistantMessage(row.text);
    }
}

void ChatWindow::beginAssistantReply() {
    m_replyOpen = false;
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    if (m_hasContent)
        cursor.insertBlock();
    cursor.insertHtml(QStringLiteral("<span style=\"color:#8e44ad;\"><b>鲸鱼娘：</b></span>"));
    m_hasContent = true;
    m_replyOpen = true;
    m_view->verticalScrollBar()->setValue(m_view->verticalScrollBar()->maximum());
}

void ChatWindow::appendAssistantDelta(const QString &text) {
    if (text.isEmpty())
        return;
    if (!m_replyOpen)
        beginAssistantReply();
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    QTextCharFormat format;
    format.setForeground(QColor(QStringLiteral("#1f2328")));
    cursor.insertText(text, format);
    m_view->verticalScrollBar()->setValue(m_view->verticalScrollBar()->maximum());
}

void ChatWindow::appendActivity(const QString &label) {
    appendNoticeWithColor(label, QStringLiteral("#6e7781"));
}

void ChatWindow::appendNoticeWithColor(const QString &text, const QString &color) {
    m_replyOpen = false;
    appendBlock(QStringLiteral("<span style=\"color:%1;\">%2</span>")
                    .arg(color, text.toHtmlEscaped()));
}

void ChatWindow::appendNotice(const QString &text) {
    appendNoticeWithColor(text, QStringLiteral("#6e7781"));
}

void ChatWindow::finishAssistantReply(const QString &reason) {
    m_replyOpen = false;
    if (reason == QLatin1String("duplicate"))
        appendNotice(QStringLiteral("（这条消息之前已发送过，DSH 未重复处理）"));
    else if (reason == QLatin1String("cancelled"))
        appendNotice(QStringLiteral("（已停止回复）"));
    else if (!reason.isEmpty() && reason != QLatin1String("completed") &&
             reason != QLatin1String("aborted"))
        appendNotice(QStringLiteral("（DSH 回合结束：%1）").arg(reason));
}

void ChatWindow::showError(const QString &message) {
    m_replyOpen = false;
    appendNoticeWithColor(QStringLiteral("⚠ ").append(message), QStringLiteral("#cf222e"));
    m_status->setText(QStringLiteral("出错"));
}

void ChatWindow::showStatus(const QString &message) {
    m_status->setText(message);
}

void ChatWindow::setBusy(bool busy) {
    m_busy = busy;
    m_send->setEnabled(!busy);
    m_input->setEnabled(!busy);
    m_stop->setEnabled(busy);
    m_status->setText(busy ? QStringLiteral("正在回复…") : QStringLiteral("空闲"));
    if (!busy)
        m_input->setFocus();
}

void ChatWindow::clearInput() {
    m_input->clear();
}

void ChatWindow::restoreInput(const QString &text) {
    m_input->setText(text);
    m_input->setFocus();
}

QString ChatWindow::inputText() const {
    return m_input->text();
}

QString ChatWindow::transcriptPlainText() const {
    return m_view->toPlainText();
}

QString ChatWindow::connectionText() const {
    return m_connLabel->text();
}

QString ChatWindow::sessionContextText() const {
    return m_sessionLabel->text();
}

bool ChatWindow::sendEnabled() const {
    return m_send->isEnabled() && m_input->isEnabled();
}

void ChatWindow::submitInput() {
    const QString text = m_input->text().trimmed();
    if (text.isEmpty() || m_busy)
        return;
    emit sendRequested(text);
}

}  // namespace pet
