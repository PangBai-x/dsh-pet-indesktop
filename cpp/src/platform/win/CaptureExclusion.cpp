// 截屏/录屏排除 Windows 实现（M4-T27，移植旧 Python pet/window_screen.py 的
// apply_capture_exclusion）：SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)
// 让窗口不出现在截屏/录屏/直播捕获里；Win10 2004 之前不支持该值，退
// WDA_MONITOR（截出来全黑）。关闭时写回 WDA_NONE。
#include "platform/CaptureExclusion.h"

#include <windows.h>

namespace pet {

bool setWindowCaptureExclusion(quintptr nativeHandle, bool excluded) {
    HWND hwnd = reinterpret_cast<HWND>(nativeHandle);
    if (hwnd == nullptr)
        return false;
    if (!excluded)
        return SUCCEEDED(SetWindowDisplayAffinity(hwnd, WDA_NONE));
#ifndef WDA_EXCLUDEFROMCAPTURE
#  define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif
    if (SUCCEEDED(SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE)))
        return true;
    return SUCCEEDED(SetWindowDisplayAffinity(hwnd, WDA_MONITOR));
}

}  // namespace pet
