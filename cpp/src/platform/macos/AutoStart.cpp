// macOS 开机自启桩（M4-T10-1）：LaunchAgents plist（~/Library/LaunchAgents/）
// 属 macOS；待补真实实现（TODO T9-3 前置）。行为口径：显式失败 + 人话报错，绝不静默。

#include "platform/AutoStart.h"

namespace pet::AutoStart {

bool isEnabled() { return false; }
bool enable() { return false; }
bool disable() { return false; }
int cleanupStaleEntries() { return 0; }

}  // namespace pet::AutoStart
