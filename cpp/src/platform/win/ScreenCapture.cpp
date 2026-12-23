// Windows 屏幕截图（M4-T7 / M4-T12d）：capturePrimaryScreen 走 Qt
// `QScreen::grabWindow(0)`，与 M3c-2 行为完全一致。captureScreenRect 抓
// 物理像素矩形区域的当前显示内容（旧版 vision.capture_window_rect 口径：
// 抓屏幕区域而非窗口内容，被遮挡部分照实截入）；多屏时选与目标矩形相交
// 最大的屏。后续如需 DXGI Desktop Duplication，只改本文件。
#include "platform/ScreenCapture.h"

#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>

namespace pet {

namespace {

QRect screenPhysicalGeometry(const QScreen *screen) {
    const qreal dpr = screen->devicePixelRatio();
    const QRect logical = screen->geometry();
    return QRect(static_cast<int>(logical.x() * dpr), static_cast<int>(logical.y() * dpr),
                 static_cast<int>(logical.width() * dpr),
                 static_cast<int>(logical.height() * dpr));
}

}  // namespace

QImage ScreenCapture::capturePrimaryScreen(QString *error) {
    QScreen *screen = QGuiApplication::primaryScreen();
    if (screen == nullptr) {
        if (error != nullptr)
            *error = QStringLiteral("没有可用的屏幕");
        return QImage();
    }
    const QPixmap shot = screen->grabWindow(0);
    if (shot.isNull()) {
        if (error != nullptr)
            *error = QStringLiteral("截屏返回空图像");
        return QImage();
    }
    const QImage image = shot.toImage();
    if (image.isNull()) {
        if (error != nullptr)
            *error = QStringLiteral("截图转换图像失败");
        return QImage();
    }
    return image;
}

QImage ScreenCapture::captureScreenRect(const QRect &rect, QString *error) {
    if (rect.isEmpty() || rect.width() > 8192 || rect.height() > 8192) {
        if (error != nullptr)
            *error = QStringLiteral("目标窗口矩形异常（%1×%2）")
                         .arg(rect.width())
                         .arg(rect.height());
        return QImage();
    }
    QScreen *best = nullptr;
    qint64 bestArea = 0;
    QRect bestPhysical;
    for (QScreen *screen : QGuiApplication::screens()) {
        const QRect physical = screenPhysicalGeometry(screen);
        const QRect intersection = physical.intersected(rect);
        if (intersection.isEmpty())
            continue;
        const qint64 area = static_cast<qint64>(intersection.width()) * intersection.height();
        if (area > bestArea) {
            bestArea = area;
            best = screen;
            bestPhysical = physical;
        }
    }
    if (best == nullptr) {
        if (error != nullptr)
            *error = QStringLiteral("目标窗口不在任何屏幕上");
        return QImage();
    }
    const QPixmap shot = best->grabWindow(0);
    if (shot.isNull()) {
        if (error != nullptr)
            *error = QStringLiteral("截屏返回空图像");
        return QImage();
    }
    const QImage full = shot.toImage();
    if (full.isNull()) {
        if (error != nullptr)
            *error = QStringLiteral("截图转换图像失败");
        return QImage();
    }
    QRect local = rect.translated(-bestPhysical.topLeft());
    local = local.intersected(full.rect());
    if (local.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("目标窗口矩形不在截图范围内");
        return QImage();
    }
    return full.copy(local);
}

}  // namespace pet
