#pragma once

/// macOS「显示 Dock 图标」（M4-T53，移植自旧 Python `pet/platform_mac.py::
/// _mac_set_dock_icon_visible`）：切换 NSApplicationActivationPolicy
/// （Regular=0 有 Dock 图标 / Accessory=1 无 Dock 图标、不进 Cmd-Tab），
/// 无需重启桌宠，也不改变桌宠工具窗自身的可见性/焦点标志。
///
/// 配置键 `show_dock_icon`（默认 true）；仅 macOS 生效，Win/Linux 为桩。
namespace pet::DockIcon {

/// 设置当前应用是否显示 Dock 图标（幂等；非 macOS 无操作）。
void setVisible(bool visible);

}  // namespace pet::DockIcon
