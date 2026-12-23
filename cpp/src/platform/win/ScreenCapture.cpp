// Windows 屏幕截图（M4-T7 / M4-T12d / M4-T15）：capturePrimaryScreen 先试 HDR
// 通道（platform/win/HdrCapture——HDR 显示器上 GDI BitBLT 会拿到按 SDR 折叠过的
// 8-bit 图，高光削掉、发白雾；DXGI Desktop Duplication 直读 FP16 scRGB 按本机
// SDR 白点归一，旧版 pixels.grab_screen_image 口径），HDR 通道不适用/失败一律
// 回退 Qt `QScreen::grabWindow(0)`。captureScreenRect（主动识屏的窗口矩形）在
// 旧版走 PIL ImageGrab（GDI），从不走 HDR，这里保持 grabWindow。多屏时选与
// 目标矩形相交最大的屏。
#include "platform/ScreenCapture.h"

#include "platform/HdrCapture.h"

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
    // HDR 显示器优先走 DXGI Desktop Duplication（旧版 pixels 层口径）；
    // HDR 没开/逃生门/任何失败都返回空图 → 落回 grabWindow（GDI）。
    const QImage hdr = HdrCapture::grabScreenSdr(QGuiApplication::primaryScreen());
    if (!hdr.isNull())
        return hdr;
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
