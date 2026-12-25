// 框选覆盖层（M4-T17，移植自旧 Python pet/screen_capture/overlay.py 的
// SelectionOverlay + _ActionBar）：冻结帧铺底、非选区压暗、白虚线选区框 +
// 尺寸标签、松手浮出动作条（提取文字/问问肥鱼/复制图像/取消）。
// 与旧版的差异：动作条图标不搬（旧版走 context_menus.icons，C++ 无对应模块）。
// 「翻译」动作（M4-T20 补齐）：引擎在 core/TranslateService.h；没配好翻译服务时
// 按钮置灰并写原因 tooltip（旧版盲审 m10 口径）。
// 选区记忆（M4-T77）：按屏幕逻辑尺寸分槽记住最近一次**确认使用**的选区，
// 下次打开覆盖层直接预选并亮出动作条（对齐旧版 SelectionMemory）。
#include "ui/SelectionOverlay.h"

#include <QGuiApplication>
#include <QHash>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScreen>

#include "core/TranslateService.h"

namespace pet {

namespace {
constexpr int kBarGap = 8;  // 动作条与选区的间距（逻辑像素，旧版同值）

/// 两点归一化矩形（旧版 `_normalize`：宽 = |x2−x1|，非闭区间 +1 口径）。
QRect normalizedSelection(int x1, int y1, int x2, int y2) {
    const int left = qMin(x1, x2);
    const int top = qMin(y1, y2);
    return QRect(left, top, qAbs(x2 - x1), qAbs(y2 - y1));
}

/// 进程内共享的选区记忆：键 = 屏幕逻辑宽高（对齐旧版 SelectionMemory 的
/// (width, height) 分槽口径；换分辨率后旧坐标越界自动作废，不偷偷挪进屏内）。
QHash<QSize, QRect> &selectionMemory() {
    static QHash<QSize, QRect> memory;
    return memory;
}

/// 动作条 pill 视觉令牌（旧版同款：浅底深字、圆角 8）。
const char *kActionBarStyle =
    "#screen-capture-action-bar { background: rgba(250, 250, 252, 245);"
    " border: 1px solid rgba(0, 0, 0, 60); border-radius: 8px; }"
    "#screen-capture-action-bar QPushButton { background: transparent; border: none;"
    " border-radius: 5px; color: #1d2129; font-size: 12px; padding: 4px 10px; }"
    "#screen-capture-action-bar QPushButton:hover { background: rgba(0, 0, 0, 18); }"
    "#screen-capture-action-bar QPushButton:disabled { color: rgba(29, 33, 41, 90); }";
}  // namespace

SelectionOverlay::SelectionOverlay(const QImage &freezeFrame, QWidget *parent)
    : QWidget(parent), m_frame(freezeFrame) {
    setObjectName(QStringLiteral("screen-capture-overlay"));
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_DeleteOnClose, true);
    setCursor(Qt::CrossCursor);
    setMouseTracking(true);
    QScreen *screen = QGuiApplication::primaryScreen();
    if (screen != nullptr)
        setGeometry(screen->geometry());
    buildActionBar();
    // 预选上次用过的那块（同尺寸屏幕才命中；命中即待选状态，动作条直接摆出来）。
    if (screen != nullptr) {
        const QRect remembered = selectionMemory().value(screen->size());
        if (remembered.width() >= kMinSelectionSide &&
            remembered.height() >= kMinSelectionSide && rect().contains(remembered)) {
            m_selection = remembered;
            positionActionBar();
            m_actionBar->show();
            m_actionBar->raise();
        }
    }
}

void SelectionOverlay::clearSelectionMemory() {
    selectionMemory().clear();
}

void SelectionOverlay::confirmAction(Action action) {
    if (!selectionUsable())
        return;
    // 用过的才配当默认值（旧版 _confirm_with：仅确认动作时记忆，取消不记）。
    if (QScreen *screen = QGuiApplication::primaryScreen())
        selectionMemory().insert(screen->size(), m_selection);
    emit actionTriggered(action, m_selection);
    close();
}

void SelectionOverlay::buildActionBar() {
    m_actionBar = new QWidget(this);
    m_actionBar->setObjectName(QStringLiteral("screen-capture-action-bar"));
    m_actionBar->setCursor(Qt::ArrowCursor);
    m_actionBar->setAutoFillBackground(true);
    auto *layout = new QHBoxLayout(m_actionBar);
    layout->setContentsMargins(8, 4, 8, 4);
    layout->setSpacing(2);
    // 按钮清单对齐旧版 _BUTTONS：提取文字 / 翻译 / 问问肥鱼 / 复制图像 / 取消。
    const std::initializer_list<
        std::tuple<SelectionOverlay::Action, const char *, const char *, QPushButton **>>
        buttons = {
            {Action::Ocr, "action-ocr", "提取文字", &m_ocrButton},
            {Action::Translate, "action-translate", "翻译", &m_translateButton},
            {Action::Ask, "action-ask", "问问肥鱼", &m_askButton},
            {Action::Copy, "action-copy", "复制图像", &m_copyButton},
        };
    for (const auto &[action, name, label, slot] : buttons) {
        auto *button = new QPushButton(QString::fromUtf8(label), m_actionBar);
        button->setObjectName(QString::fromLatin1(name));
        button->setCursor(Qt::PointingHandCursor);
        button->setFlat(true);
        connect(button, &QPushButton::clicked, this,
                [this, action]() { confirmAction(action); });
        layout->addWidget(button);
        *slot = button;
    }
    auto *cancel = new QPushButton(QStringLiteral("取消"), m_actionBar);
    cancel->setObjectName(QStringLiteral("action-cancel"));
    cancel->setCursor(Qt::PointingHandCursor);
    cancel->setFlat(true);
    connect(cancel, &QPushButton::clicked, this, [this]() { cancelled(QStringLiteral("toolbar")); });
    layout->addWidget(cancel);
    m_actionBar->setStyleSheet(QString::fromLatin1(kActionBarStyle));
    m_actionBar->hide();
}

void SelectionOverlay::setCapabilities(bool ocrAvailable, bool askAvailable,
                                       bool translateAvailable) {
    if (m_ocrButton != nullptr) {
        m_ocrButton->setEnabled(ocrAvailable);
        if (!ocrAvailable)
            m_ocrButton->setToolTip(QStringLiteral("本地 OCR 服务不可用"));
    }
    if (m_translateButton != nullptr) {
        m_translateButton->setEnabled(translateAvailable);
        if (!translateAvailable)
            m_translateButton->setToolTip(translate::unavailableReason());
    }
    if (m_askButton != nullptr) {
        m_askButton->setEnabled(askAvailable);
        if (!askAvailable)
            m_askButton->setToolTip(QStringLiteral("DSH 未连接或还在处理上一条消息"));
    }
    if (m_copyButton != nullptr)
        m_copyButton->setEnabled(true);
}

bool SelectionOverlay::selectionUsable() const {
    return !m_selection.isEmpty() && m_selection.width() >= kMinSelectionSide
           && m_selection.height() >= kMinSelectionSide;
}

QRectF SelectionOverlay::selectionPhysicalRect() const {
    const qreal dpr = m_frame.devicePixelRatio() > 0 ? m_frame.devicePixelRatio() : 1.0;
    return QRectF(m_selection.x() * dpr, m_selection.y() * dpr, m_selection.width() * dpr,
                  m_selection.height() * dpr);
}

void SelectionOverlay::paintEvent(QPaintEvent * /*event*/) {
    QPainter painter(this);
    // 冻结帧铺满（物理像素帧 → 组件逻辑尺寸）。
    painter.drawImage(rect(), m_frame,
                      QRectF(0, 0, m_frame.width(), m_frame.height()));
    // 非选区压暗（旧版 DIM_ALPHA=80：选区内外一眼可分，底下内容照常可读）。
    painter.fillRect(rect(), QColor(0, 0, 0, kDimAlpha));
    if (m_selection.isEmpty())
        return;
    // 选区回贴未压暗帧 + 白虚线框（深色实线垫底，亮/暗内容上都立得住）。
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
    painter.drawImage(m_selection, m_frame, selectionPhysicalRect());
    QPen dark(QColor(0, 0, 0, 130));
    dark.setWidth(3);
    painter.setPen(dark);
    painter.drawRect(m_selection.adjusted(-1, -1, 1, 1));
    QPen light(QColor(255, 255, 255, 235));
    light.setWidth(1);
    light.setStyle(Qt::DashLine);
    painter.setPen(light);
    painter.drawRect(m_selection.adjusted(-1, -1, 1, 1));
    // 左上角尺寸标签（深色 pill 白字，压在冻结帧任意内容上都可读）。
    const QString sizeText = QStringLiteral("%1 × %2")
                                 .arg(m_selection.width())
                                 .arg(m_selection.height());
    QFont font = painter.font();
    font.setPointSize(9);
    painter.setFont(font);
    const QRect textRect = painter.boundingRect(QRect(), Qt::AlignCenter, sizeText)
                               .adjusted(6, 2, 6, 2);
    QPoint labelPos(m_selection.x(), m_selection.y() - textRect.height() - 2);
    if (labelPos.y() < 0)
        labelPos.setY(m_selection.y() + 2);
    const QRect pillRect(labelPos, textRect.size());
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(20, 22, 26, 200));
    painter.drawRoundedRect(pillRect, 4, 4);
    painter.setPen(QColor(255, 255, 255, 235));
    painter.drawText(pillRect, Qt::AlignCenter, sizeText);
}

void SelectionOverlay::mousePressEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton)
        return;
    // 空白处重新按下 = 丢弃旧选区重框，动作条收起（旧版口径）。
    m_selecting = true;
    m_startPoint = event->position().toPoint();
    m_selection = QRect();
    if (m_actionBar != nullptr)
        m_actionBar->hide();
    update();
}

void SelectionOverlay::mouseMoveEvent(QMouseEvent *event) {
    if (!m_selecting)
        return;
    m_selection = normalizedSelection(m_startPoint.x(), m_startPoint.y(),
                                      int(event->position().x()),
                                      int(event->position().y()));
    update();
}

void SelectionOverlay::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() != Qt::LeftButton || !m_selecting)
        return;
    m_selecting = false;
    m_selection = normalizedSelection(m_startPoint.x(), m_startPoint.y(),
                                      int(event->position().x()),
                                      int(event->position().y()));
    // 拖到太小（含原地点击）等于没框住东西：清成空选区如实显示「还没选」，
    // 不留一个 1px 亮框骗用户选好了（旧版同口径）。
    if (!selectionUsable()) {
        m_selection = QRect();
        if (m_actionBar != nullptr)
            m_actionBar->hide();
    } else if (m_actionBar != nullptr) {
        positionActionBar();
        m_actionBar->show();
        m_actionBar->raise();
    }
    update();
}

void SelectionOverlay::positionActionBar() {
    if (m_actionBar == nullptr)
        return;
    m_actionBar->adjustSize();
    const QSize barSize = m_actionBar->sizeHint();
    int x = m_selection.center().x() - barSize.width() / 2;
    x = qBound(0, x, width() - barSize.width());
    int y = m_selection.bottom() + 1 + kBarGap;
    if (y + barSize.height() > height())
        y = m_selection.top() - kBarGap - barSize.height();
    y = qMax(0, y);
    m_actionBar->move(x, y);
}

void SelectionOverlay::keyPressEvent(QKeyEvent *event) {
    if (event->key() == Qt::Key_Escape) {
        emit cancelled(QStringLiteral("esc"));
        close();
        return;
    }
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
        && selectionUsable()) {
        // Enter = 默认动作（提取文字，旧版口径）；没框住东西时 Enter 无效。
        confirmAction(Action::Ocr);
        return;
    }
    QWidget::keyPressEvent(event);
}

}  // namespace pet
