// HDR 抓帧非 Windows 桩（M4-T15）：HDR 通道仅 Windows（旧版 _platform_ok 口径）。
#include "platform/HdrCapture.h"

namespace pet::HdrCapture {

QImage grabScreenSdr(const QScreen *screen, QString *error) {
    Q_UNUSED(screen);
    Q_UNUSED(error);
    return QImage();
}

}  // namespace pet::HdrCapture
