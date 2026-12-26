// 全显示器虚拟桌面抓图（M4-T97，旧版 `vision.capture_screen_bytes` 的
// `ImageGrab.grab(all_screens=True)` 口径）：所有屏按物理坐标拼一张画布，
// 屏间空隙留黑；单屏时委托平台 `capturePrimaryScreen`（Windows 保留 HDR 通道）。
// 多屏逐屏抓与旧版 PIL GDI 一致，不走 HDR。
#include "platform/ScreenCapture.h"

#include <QGuiApplication>
#include <QPainter>
#include <QPixmap>
#include <QScreen>

namespace pet {

namespace {

QRect physicalGeometry(const QScreen *screen) {
    const qreal dpr = screen->devicePixelRatio() > 0 ? screen->devicePixelRatio() : 1.0;
    const QRect logical = screen->geometry();
    return QRect(qRound(logical.x() * dpr), qRound(logical.y() * dpr),
                 qRound(logical.width() * dpr), qRound(logical.height() * dpr));
}

}  // namespace

QImage composeVirtualDesktop(const QList<QPair<QRect, QImage>> &screens, QString *error) {
    if (error != nullptr)
        error->clear();
    QRect virtualRect;
    for (const auto &pair : screens) {
        if (!pair.first.isEmpty())
            virtualRect = virtualRect.united(pair.first);
    }
    if (virtualRect.isEmpty() || virtualRect.width() > 32768 || virtualRect.height() > 32768) {
        if (error != nullptr)
            *error = QStringLiteral("虚拟桌面尺寸异常（%1×%2）")
                         .arg(virtualRect.width())
                         .arg(virtualRect.height());
        return QImage();
    }

    QImage canvas(virtualRect.size(), QImage::Format_RGB32);
    canvas.fill(Qt::black);
    QPainter painter(&canvas);
    bool any = false;
    for (const auto &pair : screens) {
        QImage image = pair.second;
        if (image.isNull() || pair.first.isEmpty())
            continue;
        const QRect target = pair.first.translated(-virtualRect.topLeft());
        if (image.size() != target.size())
            image = image.scaled(target.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        painter.drawImage(target.topLeft(), image);
        any = true;
    }
    painter.end();
    if (!any) {
        if (error != nullptr)
            *error = QStringLiteral("截屏返回空图像");
        return QImage();
    }
    return canvas;
}

QImage ScreenCapture::captureAllScreens(QString *error) {
    const QList<QScreen *> screens = QGuiApplication::screens();
    if (screens.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("没有可用的屏幕");
        return QImage();
    }
    if (screens.size() == 1)
        return capturePrimaryScreen(error);  // 单屏保留平台通道（Windows HDR）

    QList<QPair<QRect, QImage>> pieces;
    pieces.reserve(screens.size());
    for (QScreen *screen : screens) {
        const QPixmap shot = screen->grabWindow(0);
        if (shot.isNull())
            continue;
        const QImage image = shot.toImage();
        if (image.isNull())
            continue;
        pieces.append({physicalGeometry(screen), image});
    }
    return composeVirtualDesktop(pieces, error);
}

}  // namespace pet
