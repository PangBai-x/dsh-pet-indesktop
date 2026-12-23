#include "ui/ChatWindow.h"

#include <QBuffer>
#include <QClipboard>
#include <QColor>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

#include "core/FileInterpret.h"

namespace pet {

ChatWindow::ChatWindow(const uitheme::Theme &theme, QWidget *parent)
    : QDialog(parent), m_theme(theme) {
    applyTheme(m_theme);
    setWindowTitle(QStringLiteral("鲸鱼娘 · 对话"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    resize(580, 660);
    setMinimumSize(420, 380);
    setAcceptDrops(true);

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

    m_attachLabel = new QLabel(this);
    m_attachLabel->setWordWrap(true);
    m_attachLabel->setStyleSheet(QStringLiteral("color: #6e7781;"));
    m_attachLabel->setVisible(false);
    root->addWidget(m_attachLabel);

    auto *inputRow = new QHBoxLayout;
    m_input = new QLineEdit(this);
    m_input->setPlaceholderText(QStringLiteral("对鲸鱼娘说点什么…（Enter 发送；可拖入图片/文本文件）"));
    m_input->installEventFilter(this);
    m_pickImage = new QPushButton(QStringLiteral("图片…"), this);
    m_send = new QPushButton(QStringLiteral("发送"), this);
    m_send->setDefault(true);
    m_stop = new QPushButton(QStringLiteral("停止"), this);
    m_stop->setEnabled(false);
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(m_pickImage);
    inputRow->addWidget(m_send);
    inputRow->addWidget(m_stop);
    root->addLayout(inputRow);

    auto *bottomRow = new QHBoxLayout;
    m_status = new QLabel(QStringLiteral("空闲"), this);
    bottomRow->addWidget(m_status, 1);
    m_readAloud = new QPushButton(QStringLiteral("朗读"), this);
    m_readAloud->setToolTip(QStringLiteral("朗读最近一条 AI 回复（不受自动朗读开关影响）"));
    m_readAloud->setEnabled(false);
    m_stopRead = new QPushButton(QStringLiteral("停止朗读"), this);
    m_stopRead->setEnabled(false);
    bottomRow->addWidget(m_readAloud);
    bottomRow->addWidget(m_stopRead);
    root->addLayout(bottomRow);

    connect(m_send, &QPushButton::clicked, this, &ChatWindow::submitInput);
    connect(m_input, &QLineEdit::returnPressed, this, &ChatWindow::submitInput);
    connect(m_stop, &QPushButton::clicked, this, &ChatWindow::stopRequested);
    connect(m_readAloud, &QPushButton::clicked, this, &ChatWindow::readAloudRequested);
    connect(m_stopRead, &QPushButton::clicked, this, &ChatWindow::stopReadRequested);
    connect(m_pickImage, &QPushButton::clicked, this, [this]() {
        const QStringList paths = QFileDialog::getOpenFileNames(
            this, QStringLiteral("选择图片"),
            QString(),
            QStringLiteral("图片 (*.png *.jpg *.jpeg *.webp *.gif);;文本文件 (*.txt *.md *.json *.csv *.log *.py *.js *.ts *.cpp *.h);;所有文件 (*)"));
        if (!paths.isEmpty())
            handlePaths(paths);
    });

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

void ChatWindow::applyTheme(const uitheme::Theme &theme) {
    m_theme = theme;
    // 二次元底座（浅灰白整窗 + 白卡片 + 主题色点缀）+ 对话窗专属（消息白卡/输入聚焦描边）
    setStyleSheet(uitheme::dialogStyleSheet(theme) + uitheme::chatStyleSheet(theme));
    // 连接状态/会话标签的颜色随主题点缀（保持可读性用 accentDark）
    if (m_connLabel != nullptr)
        m_connLabel->setStyleSheet(QStringLiteral("color: #6e7781;"));
}

void ChatWindow::clearTranscript() {
    m_view->clear();
    m_hasContent = false;
    m_replyOpen = false;
    m_lastAssistantText.clear();
    updateReadButtons();
}

void ChatWindow::updateReadButtons() {
    if (m_readAloud == nullptr || m_stopRead == nullptr)
        return;
    m_readAloud->setEnabled(!m_reading && !m_lastAssistantText.trimmed().isEmpty());
    m_stopRead->setEnabled(m_reading);
}

void ChatWindow::setReadingState(bool reading) {
    m_reading = reading;
    updateReadButtons();
}

bool ChatWindow::readAloudEnabled() const {
    return m_readAloud != nullptr && m_readAloud->isEnabled();
}

bool ChatWindow::stopReadEnabled() const {
    return m_stopRead != nullptr && m_stopRead->isEnabled();
}

void ChatWindow::appendUserMessage(const QString &text) {
    m_replyOpen = false;
    const QString body = text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    appendBlock(uitheme::userBubbleHtml(m_theme, body));
}

void ChatWindow::appendAssistantMessage(const QString &text) {
    m_replyOpen = false;
    m_lastAssistantText = text;
    updateReadButtons();
    const QString body = text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    appendBlock(uitheme::assistantBubbleHtml(m_theme, QStringLiteral("鲸鱼娘"), body));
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
    m_lastAssistantText.clear();
    updateReadButtons();
    QTextCursor cursor(m_view->document());
    cursor.movePosition(QTextCursor::End);
    if (m_hasContent)
        cursor.insertBlock();
    cursor.insertHtml(QStringLiteral("<span style=\"color:%1;\"><b>鲸鱼娘：</b></span>")
                          .arg(m_theme.accentDark));
    m_hasContent = true;
    m_replyOpen = true;
    m_view->verticalScrollBar()->setValue(m_view->verticalScrollBar()->maximum());
}

void ChatWindow::appendAssistantDelta(const QString &text) {
    if (text.isEmpty())
        return;
    if (!m_replyOpen)
        beginAssistantReply();
    m_lastAssistantText += text;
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
    updateReadButtons();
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
    m_pickImage->setEnabled(!busy);
    m_stop->setEnabled(busy);
    m_status->setText(busy ? QStringLiteral("正在回复…") : QStringLiteral("空闲"));
    if (!busy)
        m_input->setFocus();
}

// ── 待发送图片与文件拖放（M2b-2）────────────────────────────────────────

bool ChatWindow::addImageData(const QString &name, const QByteArray &bytes, QString *error) {
    if (bytes.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("图片内容为空：%1").arg(name);
        return false;
    }
    if (bytes.size() > fileinterpret::kMaxImageBytes) {
        if (error != nullptr)
            *error = QStringLiteral("图片超过 10 MB 上限：%1").arg(name);
        return false;
    }
    if (m_pendingImages.size() >= fileinterpret::kMaxImagesPerMessage) {
        if (error != nullptr)
            *error = QStringLiteral("单条消息最多附带 %1 张图片").arg(fileinterpret::kMaxImagesPerMessage);
        return false;
    }
    dsh::ImageAttachment image;
    image.name = name.trimmed().isEmpty() ? QStringLiteral("image.png") : name.trimmed().left(200);
    image.data = bytes;
    m_pendingImages.append(image);
    updateAttachLabel();
    return true;
}

bool ChatWindow::addImageFile(const QString &path, QString *error) {
    if (!fileinterpret::isSupportedImageFile(path)) {
        if (error != nullptr)
            *error = QStringLiteral("不支持的图片类型：%1").arg(QFileInfo(path).fileName());
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error != nullptr)
            *error = QStringLiteral("读取图片失败：%1").arg(file.errorString());
        return false;
    }
    const QByteArray bytes = file.read(fileinterpret::kMaxImageBytes + 1);
    return addImageData(QFileInfo(path).fileName(), bytes, error);
}

void ChatWindow::clearPendingImages() {
    m_pendingImages.clear();
    updateAttachLabel();
}

void ChatWindow::updateAttachLabel() {
    if (m_pendingImages.isEmpty()) {
        m_attachLabel->clear();
        m_attachLabel->setVisible(false);
        return;
    }
    QStringList names;
    for (const dsh::ImageAttachment &image : m_pendingImages)
        names.append(image.name);
    m_attachLabel->setText(QStringLiteral("已附加图片：%1（发送时上传）")
                               .arg(names.join(QStringLiteral("、"))));
    m_attachLabel->setVisible(true);
}

void ChatWindow::handlePaths(const QStringList &paths) {
    QStringList textFiles;
    for (const QString &path : paths) {
        const QFileInfo info(path);
        if (!info.isFile()) {
            appendNotice(QStringLiteral("⚠ 跳过不存在的文件：%1").arg(path));
            continue;
        }
        if (fileinterpret::isSupportedImageFile(path)) {
            QString error;
            if (!addImageFile(path, &error))
                appendNotice(QStringLiteral("⚠ ").append(error));
            continue;
        }
        if (fileinterpret::isInterpretableTextFile(path)) {
            textFiles.append(path);
            continue;
        }
        appendNotice(QStringLiteral("⚠ 不支持的文件类型：%1（可拖入图片或文本类文件）").arg(info.fileName()));
    }
    if (!textFiles.isEmpty())
        emit interpretFilesRequested(textFiles);
}

void ChatWindow::dragEnterEvent(QDragEnterEvent *event) {
    const QMimeData *mime = event->mimeData();
    if (mime != nullptr && (mime->hasUrls() || mime->hasImage()))
        event->acceptProposedAction();
}

void ChatWindow::dropEvent(QDropEvent *event) {
    const QMimeData *mime = event->mimeData();
    if (mime == nullptr)
        return;
    if (mime->hasUrls()) {
        QStringList paths;
        for (const QUrl &url : mime->urls()) {
            if (url.isLocalFile())
                paths.append(url.toLocalFile());
        }
        handlePaths(paths);
        event->acceptProposedAction();
        return;
    }
    if (mime->hasImage()) {
        const QImage image = qvariant_cast<QImage>(mime->imageData());
        if (!image.isNull()) {
            QBuffer buffer;
            buffer.open(QIODevice::WriteOnly);
            image.save(&buffer, "PNG");
            QString error;
            if (!addImageData(QStringLiteral("拖入图片.png"), buffer.data(), &error))
                appendNotice(QStringLiteral("⚠ ").append(error));
        }
        event->acceptProposedAction();
    }
}

bool ChatWindow::eventFilter(QObject *watched, QEvent *event) {
    if (watched == m_input && event->type() == QEvent::KeyPress) {
        auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_V && keyEvent->modifiers().testFlag(Qt::ControlModifier)) {
            const QClipboard *clipboard = QGuiApplication::clipboard();
            if (clipboard != nullptr && clipboard->mimeData() != nullptr &&
                clipboard->mimeData()->hasImage()) {
                const QImage image = qvariant_cast<QImage>(clipboard->mimeData()->imageData());
                if (!image.isNull()) {
                    QBuffer buffer;
                    buffer.open(QIODevice::WriteOnly);
                    image.save(&buffer, "PNG");
                    QString error;
                    if (!addImageData(QStringLiteral("粘贴图片.png"), buffer.data(), &error))
                        appendNotice(QStringLiteral("⚠ ").append(error));
                    return true;
                }
            }
        }
    }
    return QDialog::eventFilter(watched, event);
}

void ChatWindow::clearInput() {
    m_input->clear();
    clearPendingImages();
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
    if (m_busy)
        return;
    const QString text = m_input->text().trimmed();
    if (text.isEmpty() && m_pendingImages.isEmpty())
        return;
    emit sendRequested(text, m_pendingImages);
}

}  // namespace pet
