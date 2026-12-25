// 截图翻译结果面板（M4-T20）：无边框圆角卡片浮窗，展示原文/译文/状态/语言行。
#include "ui/TranslatePanel.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFontMetrics>
#include <QGuiApplication>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QRandomGenerator>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QShowEvent>
#include <QSizeGrip>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

namespace pet {

namespace {
constexpr int kPanelWidth = 440;
constexpr int kHeaderDragHeight = 46;
constexpr double kIconBox = 48.0;
constexpr double kPi = 3.14159265358979323846;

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

QPixmap loadBrandIcon(const QString &assetsDir, const QString &name) {
    QStringList roots;
    if (!assetsDir.trimmed().isEmpty())
        roots << assetsDir;
    roots << QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("assets"));
    for (const QString &root : roots) {
        const QString path = QDir(root).filePath(QStringLiteral("chat/") + name);
        QPixmap icon(path);
        if (!icon.isNull())
            return icon;
    }
    return QPixmap();
}
}  // namespace

/// 品牌图标浮动 + 喷泡泡（移植自旧版 `result_panel.py` 的 `_LoadingFish`）。
/// 每轮只抽一次图标（鲸蛙 10% 彩蛋、其余 DS logo），整轮保持不变；素材全缺席
/// 回退三点跳动，绝不让加载动画自己成为故障点。 owning panel 的 hideEvent 负责停表。
class LoadingFish : public QWidget {
public:
    explicit LoadingFish(QWidget *parent = nullptr) : QWidget(parent) {
        setObjectName(QStringLiteral("translateLoadingFish"));
        setFixedHeight(64);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_timer.setInterval(50);  // 20fps，顺滑且省电
        connect(&m_timer, &QTimer::timeout, this, [this]() {
            m_phase += 0.13;
            update();
        });
    }

    void start(int roundKey, const QString &assetsDir) {
        if (!m_hasRound || roundKey != m_roundKey) {
            m_roundKey = roundKey;
            m_hasRound = true;
            m_phase = 0.0;
            const QPixmap whale = loadBrandIcon(assetsDir, QStringLiteral("ds_whale.png"));
            const QPixmap jingwa = loadBrandIcon(assetsDir, QStringLiteral("jingwa.png"));
            const bool whaleOk = !whale.isNull();
            const bool jingwaOk = !jingwa.isNull();
            if (whaleOk && jingwaOk)
                m_icon = (QRandomGenerator::global()->generateDouble() < 0.1) ? jingwa : whale;
            else
                m_icon = whaleOk ? whale : jingwa;
        }
        setVisible(true);
        if (!m_timer.isActive())
            m_timer.start();
    }

    bool stop(int roundKey) {
        if (!m_hasRound || roundKey != m_roundKey)
            return false;
        m_hasRound = false;
        m_icon = QPixmap();
        m_timer.stop();
        setVisible(false);
        return true;
    }

    bool isLoading() const { return m_hasRound; }
    int roundKey() const { return m_roundKey; }

protected:
    void hideEvent(QHideEvent *event) override {
        // 只停表、留着轮次身份：被收起不是换了件事，终态/endLoading 才收口。
        m_timer.stop();
        QWidget::hideEvent(event);
    }

    void paintEvent(QPaintEvent *event) override {
        Q_UNUSED(event);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
        const double cx = width() / 2.0;
        const double cy = height() / 2.0 + 10.0;
        const double phase = m_phase;

        if (m_icon.isNull()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(QStringLiteral("#1677e8")));
            for (int i = 0; i < 3; ++i) {
                const double lift = qMax(0.0, std::sin(phase * 2.2 - i * 0.9)) * 8.0;
                painter.drawEllipse(QPointF(cx + (i - 1) * 22, cy - 6 - lift), 5, 5);
            }
            return;
        }

        // 泡泡：从图标头顶往上升、越来越淡（新生实心 accent 蓝，避免小尺寸被抗锯齿糊掉）
        for (int i = 0; i < 3; ++i) {
            const double t = std::fmod(phase * 0.5 + i / 3.0, 1.0);
            const double bx = cx - 6 + std::sin(t * kPi * 2 + i) * 4;
            const double by = cy - 24 - t * 30;
            const double r = 2.2 + t * 1.8;
            if (t < 0.2) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(QStringLiteral("#1677e8")));
            } else {
                const int alpha = static_cast<int>(220 * (1.0 - t * 0.75));
                painter.setPen(QPen(QColor(22, 119, 232, alpha), 1.4));
                painter.setBrush(Qt::NoBrush);
            }
            painter.drawEllipse(QPointF(bx, by), r, r);
        }

        const double bob = std::sin(phase) * 2.4;
        const double tilt = std::sin(phase * 0.7) * 0.06;
        const double scale = qMin(kIconBox / m_icon.width(), kIconBox / m_icon.height());
        const QRectF box(-m_icon.width() * scale / 2.0, -m_icon.height() * scale / 2.0,
                         m_icon.width() * scale, m_icon.height() * scale);
        painter.save();
        painter.translate(cx, cy + bob);
        painter.rotate(tilt * 180.0 / kPi);
        painter.drawPixmap(box, m_icon, QRectF(m_icon.rect()));
        painter.restore();
    }

private:
    QTimer m_timer;
    QPixmap m_icon;
    double m_phase = 0.0;
    int m_roundKey = 0;
    bool m_hasRound = false;
};

void TranslatePanel::keyPressEvent(QKeyEvent *event) {
    // 旧版 result_panel.py：Esc 关闭翻译浮层。
    if (event->key() == Qt::Key_Escape) {
        close();
        event->accept();
        return;
    }
    QFrame::keyPressEvent(event);
}

TranslatePanel::TranslatePanel(const uitheme::Theme &theme, const QString &assetsDir,
                               QWidget *parent)
    : QFrame(parent), m_assetsDir(assetsDir) {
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

    // 过程态加载动画（品牌图标浮动喷泡泡；素材缺席回退三点跳动）
    m_loading = new LoadingFish(this);
    m_loading->setVisible(false);
    layout->addWidget(m_loading);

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
    m_loading->stop(m_roundKey);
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

void TranslatePanel::startLoading(int roundKey) {
    m_roundKey = roundKey;
    m_title->setText(QStringLiteral("截图翻译"));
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
    // 旧版实机反馈：加载态动画即可，摆「正在识别…」文字像卡死说明。
    m_status->setVisible(false);
    m_loading->start(m_roundKey, m_assetsDir);
    fitPanel();
}

void TranslatePanel::showOcrLoading(int roundKey) {
    m_roundKey = roundKey;
    m_title->setText(QStringLiteral("截图提取文字"));
    m_primaryLabel->setVisible(false);
    m_primaryView->setPlainText(QString());
    m_primaryView->setVisible(false);
    m_copyPrimary->setVisible(false);
    m_divider->setVisible(false);
    m_secondaryLabel->setVisible(false);
    m_secondaryView->setVisible(false);
    m_secondaryView->setPlainText(QString());
    m_copySecondary->setVisible(false);
    m_languageRow->setVisible(false);
    m_askMore->setVisible(false);
    m_status->setText(QString());
    m_status->setVisible(false);
    m_loading->start(m_roundKey, m_assetsDir);
    fitPanel();
}

void TranslatePanel::endLoading(int roundKey) {
    if (m_loading->stop(roundKey))
        fitPanel();
}

bool TranslatePanel::isLoading() const {
    return m_loading != nullptr && m_loading->isLoading();
}

void TranslatePanel::showLoading(const QString &primary) {
    startLoading(m_roundKey);
    const bool hasPrimary = !primary.trimmed().isEmpty();
    m_primaryLabel->setVisible(hasPrimary);
    m_primaryView->setVisible(hasPrimary);
    setViewText(m_primaryView, primary, 150);
    fitPanel();
}

void TranslatePanel::showResult(const QString &primary, const QString &secondary,
                                const QString &status, bool languageSelector) {
    m_loading->stop(m_roundKey);
    m_title->setText(QStringLiteral("截图翻译"));
    const bool hasPrimary = !primary.trimmed().isEmpty();
    m_primaryLabel->setVisible(hasPrimary);
    m_primaryView->setVisible(hasPrimary);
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
    m_loading->stop(m_roundKey);
    m_title->setText(QStringLiteral("截图翻译"));
    const bool hasPrimary = !primary.trimmed().isEmpty();
    m_primaryLabel->setVisible(hasPrimary);
    m_primaryView->setVisible(hasPrimary);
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
