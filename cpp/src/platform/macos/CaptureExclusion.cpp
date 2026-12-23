// 截屏/录屏排除 macOS 桩（M4-T27）：Windows 捕获排除（SetWindowDisplayAffinity）
// 无跨平台等价；显式返回 false（调用方只不生效，不阻断）。
#include "platform/CaptureExclusion.h"

namespace pet {

bool setWindowCaptureExclusion(quintptr nativeHandle, bool excluded) {
    Q_UNUSED(nativeHandle);
    Q_UNUSED(excluded);
    return false;
}

}  // namespace pet
