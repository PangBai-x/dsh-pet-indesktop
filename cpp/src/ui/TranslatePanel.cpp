// 截图翻译结果面板（M4-T20）：无边框圆角卡片浮窗，展示原文/译文/状态/语言行。
#include "ui/TranslatePanel.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QShowEvent>
#include <QSizeGrip>
#include <QTimer>
#include <QVBoxLayout>

namespace pet {

namespace {
constexpr int kPanelWidth = 440;
constexpr int kHeaderDragHeight = 46;

/// 按文本估算高度并夹在 [minH, maxH] 之间（一行结果不撑出满高卡片）。
void setViewText(QPlainTextEdit *view, const QString &text, int maxH) {
    view->setPlainText(text);
    const QFontMetrics fm(view->font());
    const int textWidth = kPanelWidth - 32;
    int lines = 0;
    const QStringList paras = text.split(QLatin1Char('\n'));
    for (const QString &para : paras) {
        const int w = fm.horizontalAdvance(para);
        lines += qMax(1, (w + textWidth - 1) / textWidth);
    }
    const int h = lines * fm.lineSpacing() + 14;
    view->setFixedHeight(qBound(34, h, maxH));
}
}  // namespace

void TranslatePanel::keyPressEvent(QKeyEvent *event) {
    // 旧版 result_panel.py：Esc 关闭翻译浮层。
    if (event->key() == Qt::Key_Escape) {
        close();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

TranslatePanel::TranslatePanel(const uitheme::Theme &theme, QWidget *parent)
    : QFrame(parent) {
    setObjectName(QStringLiteral("translatePanel"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAttribute(Qt::WA_DeleteOnClose, false);
    setAttribute(Qt::WA_ShowWithoutActivating, true);
#if defined(Q_OS_MACOS)
    setAttribute(Qt::WA_MacAlwaysShowToolWindow, true);
#endif
    setMinimumSize(300, 110);
    setStyleSheet(uitheme::translatePanelStyleSheet(theme));

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(8);

    auto *header = new QHBoxLayout();
    header->setSpacing(8);
    m_title = new QLabel(QStringLiteral("截图翻译"), this);
    m_title->setObjectName(QStringLiteral("translateTitle"));
    m_title->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    header->addWidget(m_title);
    m_status = new QLabel(this);
    m_status->setObjectName(QStringLiteral("translateStatus"));
    m_status->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    m_status->setWordWrap(true);
    m_status->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);  // 长提示换行不挤按钮
    header->addWidget(m_status, 1);
    m_copyPrimary = new QPushButton(QStringLiteral("复制"), this);
    m_copyPrimary->setObjectName(QStringLiteral("translateCopy"));
    m_copyPrimary->setCursor(Qt::PointingHandCursor);
    connect(m_copyPrimary, &QPushButton::clicked, this, [this]() {
        const QString text = m_primaryView->toPlainText();
        if (text.trimmed().isEmpty())
            return;
        QApplication::clipboard()->setText(text);
        // M4-T77/T78：只改文案不关窗，1.8s 后复原（浮层非模态，可继续读/继续提问）。
        const QString normal = m_copyNormalText;
        m_copyPrimary->setText(QStringLiteral("已复制"));
        QTimer::singleShot(1800, m_copyPrimary, [this, normal]() {
            if (m_copyPrimary != nullptr)
                m_copyPrimary->setText(normal);
        });
    });
    header->addWidget(m_copyPrimary);
    m_copySecondary = new QPushButton(QStringLiteral("复制译文"), this);
    m_copySecondary->setObjectName(QStringLiteral("translateCopySecondary"));
    m_copySecondary->setCursor(Qt::PointingHandCursor);
    connect(m_copySecondary, &QPushButton::clicked, this, [this]() {
        QApplication::clipboard()->setText(m_secondaryView->toPlainText());
    });
    m_copySecondary->setVisible(false);
    header->addWidget(m_copySecondary);
    m_close = new QPushButton(QStringLiteral("×"), this);
    m_close->setObjectName(QStringLiteral("translateClose"));
    m_close->setCursor(Qt::PointingHandCursor);
    m_close->setFixedSize(22, 22);
    connect(m_close, &QPushButton::clicked, this, &QWidget::hide);
    header->addWidget(m_close);
    layout->addLayout(header);

    m_primaryLabel = new QLabel(QStringLiteral("原文"), this);
    m_primaryLabel->setObjectName(QStringLiteral("translateSlot"));
    m_primaryLabel->setVisible(false);
    layout->addWidget(m_primaryLabel);
    m_primaryView = new QPlainTextEdit(this);
    m_primaryView->setObjectName(QStringLiteral("translateView"));
    m_primaryView->setReadOnly(true);
    m_primaryView->setFrameShape(QFrame::NoFrame);
    m_primaryView->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_primaryView->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    layout->addWidget(m_primaryView);

    m_divider = new QFrame(this);
    m_divider->setObjectName(QStringLiteral("translateDivider"));
    m_divider->setFixedHeight(1);
    m_divider->setVisible(false);
    layout->addWidget(m_divider);

    m_secondaryLabel = new QLabel(QStringLiteral("译文"), this);
    m_secondaryLabel->setObjectName(QStringLiteral("translateSlot"));
    m_secondaryLabel->setVisible(false);
    layout->addWidget(m_secondaryLabel);
    m_secondaryView = new QPlainTextEdit(this);
    m_secondaryView->setObjectName(QStringLiteral("translateView"));
    m_secondaryView->setReadOnly(true);
    m_secondaryView->setFrameShape(QFrame::NoFrame);
    m_secondaryView->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_secondaryView->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_secondaryView->setVisible(false);
    layout->addWidget(m_secondaryView);

    // 「译为」语言行（仅翻译结果出现）：自动检测 / 中文 / English / 日本語
    m_languageRow = new QWidget(this);
    auto *langLayout = new QHBoxLayout(m_languageRow);
    langLayout->setContentsMargins(0, 0, 0, 0);
    langLayout->setSpacing(6);
    auto *langLabel = new QLabel(QStringLiteral("译为"), m_languageRow);
    langLabel->setObjectName(QStringLiteral("translateSlot"));
    langLayout->addWidget(langLabel);
    m_language = new QComboBox(m_languageRow);
    m_language->setObjectName(QStringLiteral("translateLang"));
    m_language->addItem(QStringLiteral("自动检测"), QStringLiteral("auto"));
    m_language->addItem(QStringLiteral("中文"), QStringLiteral("中文"));
    m_language->addItem(QStringLiteral("English"), QStringLiteral("English"));
    m_language->addItem(QStringLiteral("日本語"), QStringLiteral("日本語"));
    connect(m_language, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
            [this](int) {
                if (!m_languageRow->isHidden())
                    emit languageChanged(m_language->currentData().toString());
            });
    langLayout->addWidget(m_language);
    langLayout->addStretch(1);
    m_languageRow->setVisible(false);
    layout->addWidget(m_languageRow);

    // 终态「继续提问…」：带着这张选区图转去截图问答浮窗（M4-T54）。
    auto *askRow = new QHBoxLayout();
    askRow->setContentsMargins(0, 0, 0, 0);
    askRow->addStretch(1);
    m_askMore = new QPushButton(QStringLiteral("继续提问…"), this);
    m_askMore->setObjectName(QStringLiteral("translateAskMore"));
    m_askMore->setCursor(Qt::PointingHandCursor);
    connect(m_askMore, &QPushButton::clicked, this, &TranslatePanel::askRequested);
    askRow->addWidget(m_askMore);
    m_askMore->setVisible(false);
    layout->addLayout(askRow);

    // 右下角缩放手柄（旧版 result_panel.py 的 QSizeGrip；用户拉过的尺寸进程内记忆）
    auto *gripRow = new QHBoxLayout();
    gripRow->setContentsMargins(0, 0, 0, 0);
    gripRow->addStretch(1);
    m_grip = new QSizeGrip(this);
    m_grip->setObjectName(QStringLiteral("translateGrip"));
    m_grip->setFixedSize(14, 14);
    gripRow->addWidget(m_grip, 0, Qt::AlignRight | Qt::AlignBottom);
    layout->addLayout(gripRow);
}

void TranslatePanel::resetLanguageToAuto() {
    m_language->blockSignals(true);
    m_language->setCurrentIndex(0);
    m_language->blockSignals(false);
}

void TranslatePanel::fitPanel() {
    m_applyingSize = true;
    const int w = m_userSize.isValid() ? m_userSize.width() : kPanelWidth;
    const int h = m_userSize.isValid() ? m_userSize.height()
                                       : qMax(80, sizeHint().height());
    resize(w, h);
    m_applyingSize = false;
}

void TranslatePanel::showOcrResult(const QString &text, const QString &status) {
    m_title->setText(QStringLiteral("截图提取文字"));
    const bool hasText = !text.trimmed().isEmpty();
    m_primaryLabel->setVisible(false);
    setViewText(m_primaryView, text, 420);
    m_primaryView->setVisible(hasText);
    m_copyNormalText = QStringLiteral("复制全文");
    m_copyPrimary->setText(m_copyNormalText);
    m_copyPrimary->setVisible(hasText);
    m_divider->setVisible(false);
    m_secondaryLabel->setVisible(false);
    m_secondaryView->setVisible(false);
    m_secondaryView->setPlainText(QString());
    m_copySecondary->setVisible(false);
    m_languageRow->setVisible(false);
    m_askMore->setVisible(hasText);
    resetLanguageToAuto();
    m_status->setText(status);
    m_status->setVisible(!status.isEmpty());
    fitPanel();
}

void TranslatePanel::showLoading(const QString &primary) {
    m_title->setText(QStringLiteral("截图翻译"));
    m_primaryLabel->setVisible(!primary.trimmed().isEmpty());
    setViewText(m_primaryView, primary, 150);
    m_copyPrimary->setVisible(false);
    m_divider->setVisible(false);
    m_secondaryLabel->setVisible(false);
    m_secondaryView->setVisible(false);
    m_secondaryView->setPlainText(QString());
    m_copySecondary->setVisible(false);
    m_languageRow->setVisible(false);
    m_askMore->setVisible(false);
    resetLanguageToAuto();
    m_status->setText(QStringLiteral("正在翻译…"));
    m_status->setVisible(true);
    fitPanel();
}

void TranslatePanel::showResult(const QString &primary, const QString &secondary,
                                const QString &status, bool languageSelector) {
    m_title->setText(QStringLiteral("截图翻译"));
    const bool hasPrimary = !primary.trimmed().isEmpty();
    m_primaryLabel->setVisible(hasPrimary);
    setViewText(m_primaryView, primary, 150);
    m_copyNormalText = QStringLiteral("复制原文");
    m_copyPrimary->setText(m_copyNormalText);
    m_copyPrimary->setVisible(hasPrimary);

    const bool hasSecondary = !secondary.trimmed().isEmpty();
    m_divider->setVisible(hasSecondary);
    m_secondaryLabel->setVisible(hasSecondary);
    setViewText(m_secondaryView, secondary, 190);
    m_secondaryView->setVisible(hasSecondary);
    m_copySecondary->setVisible(hasSecondary);

    m_status->setText(status);
    m_status->setVisible(!status.isEmpty());
    m_languageRow->setVisible(languageSelector);
    m_askMore->setVisible(hasSecondary);
    if (languageSelector)
        resetLanguageToAuto();
    fitPanel();
}

void TranslatePanel::showStatus(const QString &primary, const QString &status,
                                bool languageSelector) {
    m_title->setText(QStringLiteral("截图翻译"));
    const bool hasPrimary = !primary.trimmed().isEmpty();
    m_primaryLabel->setVisible(hasPrimary);
    setViewText(m_primaryView, primary, 150);
    m_copyNormalText = QStringLiteral("复制");
    m_copyPrimary->setText(m_copyNormalText);
    m_copyPrimary->setVisible(hasPrimary);
    m_divider->setVisible(false);
    m_secondaryLabel->setVisible(false);
    m_secondaryView->setVisible(false);
    m_secondaryView->setPlainText(QString());
    m_copySecondary->setVisible(false);
    m_status->setText(status);
    m_status->setVisible(!status.isEmpty());
    m_languageRow->setVisible(languageSelector);
    m_askMore->setVisible(true);
    fitPanel();
}

void TranslatePanel::showBelow(const QRect &anchorGlobal) {
    fitPanel();
    QScreen *screen = QGuiApplication::screenAt(anchorGlobal.isValid()
                                                    ? anchorGlobal.center()
                                                    : QPoint());
    if (screen == nullptr)
        screen = QGuiApplication::primaryScreen();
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
}

QString TranslatePanel::statusText() const {
    return m_status->text();
}

QString TranslatePanel::primaryText() const {
    return m_primaryView->toPlainText();
}

QString TranslatePanel::secondaryText() const {
    return m_secondaryView->toPlainText();
}

bool TranslatePanel::languageRowVisible() const {
    return !m_languageRow->isHidden();
}

void TranslatePanel::paintEvent(QPaintEvent *event) {
    // 无边框半透明窗体：自绘圆角白卡片（QSS 背景在 WA_TranslucentBackground 的
    // 顶层 QFrame 上不落；子控件样式仍由 QSS 负责）。
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(QPen(QColor(223, 228, 238), 1.0));
    painter.setBrush(QColor(255, 255, 255, 250));
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 14, 14);
    QFrame::paintEvent(event);
}

void TranslatePanel::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && event->position().y() <= kHeaderDragHeight) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QFrame::mousePressEvent(event);
}

void TranslatePanel::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging) {
        move(event->globalPosition().toPoint() - m_dragOffset);
        event->accept();
        return;
    }
    QFrame::mouseMoveEvent(event);
}

void TranslatePanel::mouseReleaseEvent(QMouseEvent *event) {
    if (m_dragging) {
        m_dragging = false;
        event->accept();
        return;
    }
    QFrame::mouseReleaseEvent(event);
}

void TranslatePanel::showEvent(QShowEvent *event) {
    QFrame::showEvent(event);
    // 面板不抢焦点（WA_ShowWithoutActivating），所以自身的 keyPressEvent 收不到 Esc；
    // 仅在可见期挂应用级过滤器，让用户任何时候按 Esc 都能关掉浮层（旧版同口径）。
    if (qApp != nullptr) {
        qApp->removeEventFilter(this);
        qApp->installEventFilter(this);
    }
}

void TranslatePanel::hideEvent(QHideEvent *event) {
    if (qApp != nullptr)
        qApp->removeEventFilter(this);
    QFrame::hideEvent(event);
}

void TranslatePanel::resizeEvent(QResizeEvent *event) {
    QFrame::resizeEvent(event);
    if (!m_applyingSize && isVisible())
        m_userSize = size();
}

bool TranslatePanel::eventFilter(QObject *watched, QEvent *event) {
    if (watched == qApp && event->type() == QEvent::KeyPress) {
        const auto *keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Escape) {
            hide();
            return true;
        }
    }
    return QFrame::eventFilter(watched, event);
}

}  // namespace pet
