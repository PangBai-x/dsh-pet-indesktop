// Windows 主屏截图（M4-T7）：当前实现走 Qt `QScreen::grabWindow(0)`，与
// M3c-2 行为完全一致。后续若要提升帧率/多屏一致性，可在此文件内换 Win32
// DXGI Desktop Duplication，调用方（core/app）不受影响。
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
