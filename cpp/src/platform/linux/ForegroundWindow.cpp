// 前台窗口信息 Linux 桩（M4-T12d）：主动识屏 v1 仅限 Windows（旧版口径——
// 非 win32 平台即使手改配置开启也不起观察定时器）。返回 std::nullopt /
// -1 让上层守卫自然短路，不报错（后台功能没有用户在等，不打扰）。
#include "platform/ForegroundWindow.h"

namespace pet::ForegroundWindow {

std::optional<Info> foregroundInfo() {
    return std::nullopt;
}

double systemIdleSeconds() {
    return -1.0;
}

bool foregroundFullscreen() {
    return false;
}

}  // namespace pet::ForegroundWindow
