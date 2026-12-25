// 非 macOS 平台：WA_MacAlwaysShowToolWindow / NSWindow 层级策略仅 macOS 生效。
#include "platform/WindowBehavior.h"

namespace pet::macwindow {

void prepareToolWindow(QWidget *) {}
void applyNativeWindowHints(WId, bool) {}

}  // namespace pet::macwindow
