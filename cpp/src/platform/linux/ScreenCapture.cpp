// Linux 屏幕截图（M4-T7 / M4-T12d）：暂走 Qt `QScreen::grabWindow(0)`
// （X11/Wayland 下由 Qt 后端代答）。Wayland 受限环境下可能返回空图，调用方
// 按显式报错处理。后续如需原生实现（KWayland / xdg-desktop-portal），只改本文件。
#include "platform/ScreenCapture.h"

#include <QGuiApplication>
#include <QPixmap>
#include <QScreen>

namespace pet {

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
    // Linux（X11/Wayland）：与 Windows 同口径——选与目标矩形相交最大的屏，
    // 抓屏后裁剪。多屏物理坐标在 Qt 的 Linux 后端通常不做 DPI 缩放
    // （devicePixelRatio=1），直接用 geometry 匹配。
    if (rect.isEmpty() || rect.width() > 8192 || rect.height() > 8192) {
        if (error != nullptr)
            *error = QStringLiteral("目标窗口矩形异常（%1×%2）")
                         .arg(rect.width())
                         .arg(rect.height());
        return QImage();
    }
    QScreen *best = nullptr;
    qint64 bestArea = 0;
    for (QScreen *screen : QGuiApplication::screens()) {
        const QRect intersection = screen->geometry().intersected(rect);
        if (intersection.isEmpty())
            continue;
        const qint64 area = static_cast<qint64>(intersection.width()) * intersection.height();
        if (area > bestArea) {
            bestArea = area;
            best = screen;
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
    const QRect local = rect.translated(-best->geometry().topLeft()).intersected(full.rect());
    if (local.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("目标窗口矩形不在截图范围内");
        return QImage();
    }
    return full.copy(local);
}

}  // namespace pet
