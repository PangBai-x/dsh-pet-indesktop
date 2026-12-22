// Linux 主屏截图（M4-T7）：暂走 Qt `QScreen::grabWindow(0)`（X11/Wayland 下
// 由 Qt 后端代答）。Wayland 受限环境下可能返回空图，调用方按显式报错处理。
// 后续如需原生实现（KWayland / xdg-desktop-portal），只改本文件。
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

}  // namespace pet
