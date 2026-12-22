#pragma once

#include <QString>
#include <QStringList>
#include <Qt>

#include <optional>

namespace pet::hotkey {

// Win32 修饰位（与旧 Python `pet/hotkey_spec.py` 同口径；注册时另加 MOD_NOREPEAT）
constexpr int kModAlt = 0x0001;
constexpr int kModControl = 0x0002;
constexpr int kModShift = 0x0004;
constexpr int kModWin = 0x0008;
constexpr int kModNoRepeat = 0x4000;

struct Binding {
    int mods = 0;
    int vk = 0;

    bool operator==(const Binding &other) const { return mods == other.mods && vk == other.vk; }
};

/// 全局快捷键的**纯文本口径**（零 Win32 依赖，可跨平台单测）。
///
/// 设置页与配置里存的是人可读的一行字符串（`Ctrl+Alt+P`）：
/// - `parse`：字符串 → `(mods, vk)`；不认识/不完整 → `nullopt`；
/// - `canonical`：`(mods, vk)` → 规范字符串（修饰键顺序固定 Ctrl/Alt/Shift/Win）；
/// - `normalize`：任意输入 → 规范字符串；不合法 → `""`（= 未绑定）；
/// - `display`：界面显示（未绑定 → 「未设置」）。
///
/// 纪律（与旧 Python 版一致）：必须有至少一个修饰键；唯一例外 = 裸 F1..F24
/// （F 区不参与打字，允许绑语音三件套）。裸字母/数字/其它键一律拒绝。
std::optional<Binding> parse(const QString &text);
QString canonical(int mods, int vk);
QString normalize(const QString &text);
QString display(const QString &text);

/// 从 Qt 按键事件转换（设置页录制用）；不是合法组合返回空串。
QString fromKeyEvent(int qtKey, Qt::KeyboardModifiers modifiers);

/// 五个热键动作的固定标识与中文名（与旧 Python `pet/hotkeys.py` 同口径）。
QStringList actions();
QString actionLabel(const QString &action);
QString configKey(const QString &action);

}  // namespace pet::hotkey
