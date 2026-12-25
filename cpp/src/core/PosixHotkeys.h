#pragma once

#include <QString>

#include <optional>

namespace pet::posixhotkeys {

/// Linux(X11) / macOS(CGEventTap) 全局快捷键的纯映射层（M4-T68）。
/// 键码口径沿用 `core/HotkeySpec` 的 Win32 vk 与修饰位，平台文件只负责
/// 原生注册/事件读取，映射本身在 Windows 上也能编译并单测。

/// Win32 vk → X11 KeySym（0 = 不支持）；常量自包含，不依赖 X11 头。
unsigned long x11KeySym(int vk);

/// `hotkey::kMod*` → X11 修饰位（ShiftMask/ControlMask/Mod1Mask/Mod4Mask）。
unsigned int x11ModMask(int mods);

/// 抓键时需同时覆盖的锁定修饰（CapsLock LockMask + NumLock Mod2Mask）。
unsigned int x11LockMasks();

/// X11 事件 state → `hotkey::kMod*`（忽略锁定键）。
int x11ModsFromState(unsigned int state);

/// Win32 vk → macOS Carbon/CGEvent virtual keycode（0 = 不支持）。
int carbonKeyCode(int vk);

/// `hotkey::kMod*` → CGEventFlags 修饰位（cmd/ctrl/alt/shift）。
unsigned int carbonModMask(int mods);

/// CGEventFlags → `hotkey::kMod*`。
int carbonModsFromFlags(unsigned int flags);

/// 精确匹配（修饰位完全一致，避免 Ctrl+Alt+P 被 Alt+P 误触发）。
bool matches(int expectedMods, int expectedVk, int actualMods, int actualVk);

/// Wayland / 无 X11 会话下的显式诊断文案（不静默失败）。
QString unavailableReason();

/// macOS 辅助功能权限未授予时的显式诊断文案。
QString accessibilityReason();

}  // namespace pet::posixhotkeys
