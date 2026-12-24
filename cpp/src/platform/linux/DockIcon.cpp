// 非 macOS「显示 Dock 图标」桩（M4-T53）：Dock 图标策略仅 macOS 生效，
// Win/Linux 无操作（与旧版 show_dock_icon 仅 darwin 生效口径一致）。

#include "platform/DockIcon.h"

namespace pet::DockIcon {

void setVisible(bool) {}

}  // namespace pet::DockIcon
