#include "core/PosixHotkeys.h"

#include "core/HotkeySpec.h"

namespace pet::posixhotkeys {
namespace {

// X11 X.h / keysymdef.h 常量（自包含，避免 Linux 编译时强依赖 X11 开发包）。
constexpr unsigned int kXShiftMask = 1u << 0;
constexpr unsigned int kXLockMask = 1u << 1;
constexpr unsigned int kXControlMask = 1u << 4;
constexpr unsigned int kXMod1Mask = 1u << 3;   // Alt
constexpr unsigned int kXMod2Mask = 1u << 5;   // NumLock
constexpr unsigned int kXMod4Mask = 1u << 6;   // Super / Win

// CGEventFlags 常量（CoreGraphics/CGEventTypes.h）。
constexpr unsigned int kCGCommandKey = 1u << 8;
constexpr unsigned int kCGShiftKey = 1u << 9;
constexpr unsigned int kCGAlternateKey = 1u << 10;
constexpr unsigned int kCGControlKey = 1u << 12;

ulong ulong(int value) { return static_cast<unsigned long>(value); }

unsigned long namedKeySym(int vk) {
    switch (vk) {
    case 0x20: return 0x0020;  // XK_space
    case 0x09: return 0xff09;  // XK_Tab
    case 0x0D: return 0xff0d;  // XK_Return
    case 0x1B: return 0xff1b;  // XK_Escape
    case 0x08: return 0xff08;  // XK_BackSpace
    case 0x2D: return 0xff63;  // XK_Insert
    case 0x2E: return 0xffff;  // XK_Delete
    case 0x24: return 0xff50;  // XK_Home
    case 0x23: return 0xff57;  // XK_End
    case 0x21: return 0xff55;  // XK_Prior (PageUp)
    case 0x22: return 0xff56;  // XK_Next (PageDown)
    case 0x25: return 0xff51;  // XK_Left
    case 0x26: return 0xff52;  // XK_Up
    case 0x27: return 0xff53;  // XK_Right
    case 0x28: return 0xff54;  // XK_Down
    case 0x2C: return 0xff61;  // XK_Print
    case 0x13: return 0xff13;  // XK_Pause
    case 0x14: return 0xffe5;  // XK_Caps_Lock
    case 0x90: return 0xff7f;  // XK_Num_Lock
    case 0x91: return 0xff14;  // XK_Scroll_Lock
    case 0x6A: return 0xffaa;  // XK_KP_Multiply
    case 0x6B: return 0xffab;  // XK_KP_Add
    case 0x6D: return 0xffad;  // XK_KP_Subtract
    case 0x6E: return 0xffae;  // XK_KP_Decimal
    case 0x6F: return 0xffaf;  // XK_KP_Divide
    default: break;
    }
    if (vk >= 0x60 && vk <= 0x69)
        return 0xffb0UL + ulong(vk - 0x60);  // XK_KP_0..9
    if (vk >= 0x70 && vk <= 0x87) {
        const int n = vk - 0x70 + 1;  // F1..F24
        return n <= 12 ? 0xffbeUL + ulong(n - 1) : 0xffd0UL + ulong(n - 13);
    }
    return 0;
}

int namedCarbonKey(int vk) {
    switch (vk) {
    case 0x20: return 0x31;  // Space
    case 0x09: return 0x30;  // Tab
    case 0x0D: return 0x24;  // Return
    case 0x1B: return 0x35;  // Escape
    case 0x08: return 0x33;  // Delete (Backspace)
    case 0x2D: return 0x72;  // Help / Insert
    case 0x2E: return 0x75;  // Forward Delete
    case 0x24: return 0x73;  // Home
    case 0x23: return 0x77;  // End
    case 0x21: return 0x74;  // Page Up
    case 0x22: return 0x79;  // Page Down
    case 0x25: return 0x7B;  // Left
    case 0x26: return 0x7E;  // Up
    case 0x27: return 0x7C;  // Right
    case 0x28: return 0x7D;  // Down
    case 0x14: return 0x39;  // Caps Lock
    case 0x2C: return 0x6E;  // F18 / PrintScreen 位置
    case 0x13: return 0x71;  // F15 / Pause 位置
    case 0x90: return 0x52;  // keypad 0 / NumLock 位置
    case 0x91: return 0x6E;  // F18 / ScrollLock 位置
    case 0x6B: return 0x45;  // keypad +
    case 0x6D: return 0x4E;  // keypad -
    case 0x6A: return 0x43;  // keypad *
    case 0x6F: return 0x4B;  // keypad /
    case 0x6E: return 0x41;  // keypad .
    default: break;
    }
    if (vk >= 0x60 && vk <= 0x69)
        return 0x52 + (vk - 0x60);  // keypad 0..9 (0x52..0x5B)
    if (vk >= 0x70 && vk <= 0x87) {
        static const int fkeys[24] = {
            0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64,
            0x65, 0x6D, 0x67, 0x6F, 0x69, 0x6B, 0x71, 0x6A,
            0x6C, 0x6E, 0x68, 0x7F, 0x00, 0x00, 0x00, 0x00,
        };
        return fkeys[vk - 0x70];
    }
    return 0;
}

// 美国 QWERTY 布局的字母/数字虚拟键码（Carbon 依据物理键位，与字符布局无关）。
int alnumCarbonKey(int vk) {
    static const int letters[26] = {
        0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22, 0x26, 0x28, 0x25, 0x2E,
        0x2D, 0x1F, 0x23, 0x0C, 0x0F, 0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06,
    };
    static const int digits[10] = {
        0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19,
    };
    if (vk >= 'A' && vk <= 'Z')
        return letters[vk - 'A'];
    if (vk >= '0' && vk <= '9')
        return digits[vk - '0'];
    return 0;
}

}  // namespace

unsigned long x11KeySym(int vk) {
    if (vk >= 'A' && vk <= 'Z')
        return ulong(vk - 'A' + 'a');
    if (vk >= '0' && vk <= '9')
        return ulong(vk);
    return namedKeySym(vk);
}

unsigned int x11ModMask(int mods) {
    unsigned int mask = 0;
    if (mods & hotkey::kModShift)
        mask |= kXShiftMask;
    if (mods & hotkey::kModControl)
        mask |= kXControlMask;
    if (mods & hotkey::kModAlt)
        mask |= kXMod1Mask;
    if (mods & hotkey::kModWin)
        mask |= kXMod4Mask;
    return mask;
}

unsigned int x11LockMasks() { return kXLockMask | kXMod2Mask; }

int x11ModsFromState(unsigned int state) {
    int mods = 0;
    if (state & kXShiftMask)
        mods |= hotkey::kModShift;
    if (state & kXControlMask)
        mods |= hotkey::kModControl;
    if (state & kXMod1Mask)
        mods |= hotkey::kModAlt;
    if (state & kXMod4Mask)
        mods |= hotkey::kModWin;
    return mods;
}

int carbonKeyCode(int vk) {
    if (const int code = alnumCarbonKey(vk))
        return code;
    return namedCarbonKey(vk);
}

unsigned int carbonModMask(int mods) {
    unsigned int mask = 0;
    if (mods & hotkey::kModWin)
        mask |= kCGCommandKey;
    if (mods & hotkey::kModShift)
        mask |= kCGShiftKey;
    if (mods & hotkey::kModAlt)
        mask |= kCGAlternateKey;
    if (mods & hotkey::kModControl)
        mask |= kCGControlKey;
    return mask;
}

int carbonModsFromFlags(unsigned int flags) {
    int mods = 0;
    if (flags & kCGCommandKey)
        mods |= hotkey::kModWin;
    if (flags & kCGShiftKey)
        mods |= hotkey::kModShift;
    if (flags & kCGAlternateKey)
        mods |= hotkey::kModAlt;
    if (flags & kCGControlKey)
        mods |= hotkey::kModControl;
    return mods;
}

bool matches(int expectedMods, int expectedVk, int actualMods, int actualVk) {
    return expectedVk != 0 && expectedVk == actualVk &&
           (expectedMods & ~hotkey::kModNoRepeat) == (actualMods & ~hotkey::kModNoRepeat);
}

QString unavailableReason() {
    return QStringLiteral("当前会话不是 X11（Wayland 或没有 DISPLAY），全局快捷键需要 X11 支持");
}

QString accessibilityReason() {
    return QStringLiteral("未授予辅助功能权限（系统设置 → 隐私与安全性 → 辅助功能），全局快捷键不可用");
}

}  // namespace pet::posixhotkeys
