// 「厉害了我的鲸」趣图弹窗（M4-T10-3，移植自旧 Python `pet/fun_image_popup.py`）。
// 口径：frameless + 置顶 + 半透明白卡片（圆角 16 / 边框 #d8d8d8）+ 图片
// KeepAspectRatio 平滑缩放 + 关闭/全部关闭按钮；可拖拽；窗尺寸 side+36 ×
// side+82（Cocoa 注释见旧版）；级联偏移 (count % 7) * 24 居中堆叠；
// 图片目录支持 jpg/jpeg/png/webp/bmp/gif/tif/tiff，目录失效回退内置
// big_blue_fat_fish（旧版 popup_image_paths 口径）。

#include "ui/FunImageWindow.h"

#include <QCloseEvent>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QImageReader>
#include <QLabel>
#include <QMouseEvent>
#include <QRandomGenerator>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

namespace pet {

namespace {

/// 内置彩蛋图目录名（相对 assets 根；与旧版 fallback 一致）。
const QString kFallbackDir = QStringLiteral("big_blue_fat_fish");
const QStringList kSupportedSuffixes = {
    QStringLiteral("jpg"),  QStringLiteral("jpeg"), QStringLiteral("png"),
    QStringLiteral("webp"), QStringLiteral("bmp"),   QStringLiteral("gif"),
    QStringLiteral("tif"),  QStringLiteral("tiff"),
};

/// 列出目录下可读图片（排序稳定）；目录不存在或全不可读返回空。
QStringList readableImagePaths(const QString &directory) {
    QDir dir(directory);
    if (!dir.exists())
        return {};
    QStringList paths;
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files, QDir::Name | QDir::LocaleAware);
    for (const QFileInfo &info : entries) {
        if (!kSupportedSuffixes.contains(info.suffix().toLower()))
            continue;
        QImageReader reader(info.absoluteFilePath());
        if (reader.canRead())
            paths.append(info.absoluteFilePath());
    }
    return paths;
}

}  // namespace

// ------------------------------------------------------------ FunImageWindow

FunImageWindow::FunImageWindow(const QString &imagePath, const QString &title,
                               QWidget *parent)
    : QWidget(parent) {
    setWindowTitle(title.isEmpty() ? QStringLiteral("厉害了我的鲸") : title);
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_DeleteOnClose, true);
    setAttribute(Qt::WA_TranslucentBackground, true);

    QPixmap source(imagePath);
    if (source.isNull())
        return;  // isValid() false：显式失败不静默

    QScreen *screen = QGuiApplication::primaryScreen();
    const QSize available = screen != nullptr ? screen->availableGeometry().size()
                                              : QSize(1080, 720);
    const int side = qBound(280, static_cast<int>(available.height() * 0.64), 560);

    auto *card = new QWidget(this);
    card->setObjectName(QStringLiteral("funCard"));
    card->setStyleSheet(QStringLiteral(
        "#funCard { background: white; border: 1px solid #d8d8d8; "
        "border-radius: 16px; }"
        "QPushButton { min-height: 30px; padding: 0 16px; border: 1px solid #d5d5d5; "
        "border-radius: 8px; background: #f7f7f7; color: #222; font-size: 13px; }"
        "QPushButton:hover { background: #ececec; }"
        "QPushButton#closeAllButton { background: #202020; color: white; "
        "border-color: #202020; }"));

    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(10, 10, 10, 10);
    cardLayout->setSpacing(10);

    m_image = new QLabel(card);
    m_image->setObjectName(QStringLiteral("funFullImage"));
    m_image->setAlignment(Qt::AlignCenter);
    m_image->setPixmap(source.scaled(side, side, Qt::KeepAspectRatio,
                                     Qt::SmoothTransformation));
    m_image->setFixedSize(side, side);
    m_image->setAttribute(Qt::WA_TransparentForMouseEvents, true);
    cardLayout->addWidget(m_image);

    auto *controls = new QHBoxLayout();
    controls->addStretch(1);
    m_closeButton = new QPushButton(QStringLiteral("关闭"), card);
    m_closeAllButton = new QPushButton(QStringLiteral("全部关闭"), card);
    m_closeAllButton->setObjectName(QStringLiteral("closeAllButton"));
    controls->addWidget(m_closeButton);
    controls->addWidget(m_closeAllButton);
    cardLayout->addLayout(controls);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->addWidget(card);
    setFixedSize(side + 36, side + 82);

    connect(m_closeButton, &QPushButton::clicked, this, &QWidget::close);
    connect(m_closeAllButton, &QPushButton::clicked, this,
            &FunImageWindow::closeAllRequested);

    m_valid = true;
}

void FunImageWindow::mousePressEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_dragStart = event->globalPosition().toPoint();
        m_windowStart = pos();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void FunImageWindow::mouseMoveEvent(QMouseEvent *event) {
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        move(m_windowStart + event->globalPosition().toPoint() - m_dragStart);
        event->accept();
        return;
    }
    QWidget::mouseMoveEvent(event);
}

void FunImageWindow::mouseReleaseEvent(QMouseEvent *event) {
    if (event->button() == Qt::LeftButton && m_dragging) {
        move(m_windowStart + event->globalPosition().toPoint() - m_dragStart);
        m_dragging = false;
        event->accept();
        return;
    }
    QWidget::mouseReleaseEvent(event);
}

void FunImageWindow::closeEvent(QCloseEvent *event) {
    emit closeRequested(this);
    QWidget::closeEvent(event);
}

// ------------------------------------------------------------ FunImageWindows

FunImageWindows::FunImageWindows(QObject *parent) : QObject(parent) {}

void FunImageWindows::forget(FunImageWindow *window) {
    m_windows.removeAll(window);
}

bool FunImageWindows::open(const QString &imageDir, const QString &title) {
    // 目录失效回退由调用方处理（先试配置目录再试内置彩蛋池，旧版口径）
    const QStringList paths = readableImagePaths(imageDir);
    if (paths.isEmpty())
        return false;
    // 随机选一张；QRandomGenerator 全局实例
    const int index = QRandomGenerator::global()->bounded(paths.size());
    auto *window = new FunImageWindow(paths.at(index), title);
    if (!window->isValid()) {
        window->deleteLater();
        return false;
    }
    connect(window, &FunImageWindow::closeRequested, this,
            [this](FunImageWindow *self) { forget(self); });
    connect(window, &FunImageWindow::closeAllRequested, this,
            &FunImageWindows::closeAll);
    connect(window, &QObject::destroyed, this,
            [this, window]() { m_windows.removeAll(window); });

    restoreAll();  // 打开新窗前唤回全部旧窗前台（旧版口径）
    const int offset = (m_windows.size() % 7) * 24;
    window->setProperty("cascadeOffset", offset);
    QScreen *screen = QGuiApplication::primaryScreen();
    if (screen != nullptr) {
        const QRect available = screen->availableGeometry();
        window->move(available.center().x() - window->width() / 2 + offset,
                     available.center().y() - window->height() / 2 + offset);
    }
    m_windows.append(window);
    window->show();
    window->raise();
    window->activateWindow();
    return true;
}

void FunImageWindows::restoreAll() {
    for (FunImageWindow *window : m_windows) {
        window->show();
        window->raise();
    }
    if (!m_windows.isEmpty())
        m_windows.last()->activateWindow();
}

void FunImageWindows::closeAll() {
    const QList<FunImageWindow *> windows = m_windows;
    for (FunImageWindow *window : windows)
        window->close();
    m_windows.clear();
}

}  // namespace pet
