#pragma once

#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QString>

class QElapsedTimer;

namespace pet {

struct HotkeyFailure {
    QString action;
    QString text;
    QString reason;
};

/// 全局快捷键服务（M3b，Windows）：Raw Input 主通道 + RegisterHotKey/低级键盘钩子回退。
///
/// 纪律（沿用 4.4.81 / 4.4.84 修法）：
/// - 隐藏窗口类 `lpfnWndProc` 注册后**永不改变**（进程级静态 `wndProc`），按 `hwnd`
///   在全局表里查当前服务对象派发；重装热键只换绑定表，绝不把短命回调绑到窗口类。
/// - Raw Input（`RIDEV_INPUTSINK`，隐藏消息窗接收 `WM_INPUT`）为主通道：走设备栈，
///   不经过钩子链/窗口消息权限判定，管理员权限全屏游戏里也能收到；只监听、不吞键。
/// - Raw Input 不可用/注册失败 → 自动回退旧通道（`RegisterHotKey` + `WH_KEYBOARD_LL`）。
/// - 同一次按键经多路到达时短窗口去重；回调不在原生消息里直接跑，统一排队回事件循环。
/// - Linux（M4-T68）：X11 XGrabKey 全局抓键（动态解析 libX11.so.6，无编译期
///   强依赖）；Wayland / 无 DISPLAY 时显式报告不可用原因，不静默失败。
/// - macOS（M4-T68）：CGEventTap 全局监听（kCGSessionEventTap + listen-only），
///   未授予辅助功能权限时显式报告原因。
class RawInputHotkeys : public QObject {
    Q_OBJECT

public:
    explicit RawInputHotkeys(QObject *parent = nullptr);
    ~RawInputHotkeys() override;

    static bool isSupportedPlatform();

    /// 按 `action -> 规范热键文本` 全量重设；空串 = 不绑。返回失败项。
    /// `forceLegacy` 仅测试用：强制走旧通道验证回退路径。
    QList<HotkeyFailure> apply(const QMap<QString, QString> &bindings,
                               bool forceLegacy = false);
    void clear();

    bool rawInputActive() const { return m_rawActive; }
    bool legacyActive() const { return m_legacyActive; }
    bool hookActive() const { return m_hookActive; }
    QMap<QString, QString> activeBindings() const { return m_active; }

    /// 测试接缝：模拟原始输入键盘事件（与 WM_INPUT 解析走同一 `onRawKey`）。
    void simulateRawKey(int vk, bool down);
    /// 测试接缝：模拟低级键盘钩子事件。
    void simulateLegacyKey(int vk, bool down, int mods);
    /// 测试接缝：模拟 WM_HOTKEY。
    void simulateHotkeyId(int id);

signals:
    void activated(const QString &action);

private:
    struct Binding {
        int mods = 0;
        int vk = 0;
        QString action;
    };

    bool installRawChannel();
    void uninstallRawChannel();
    bool installLegacyChannel(const QList<Binding> &bindings, QList<HotkeyFailure> *failures);
    void uninstallLegacyChannel();
    void onRawKey(int vk, bool down);
    void onLegacyKey(int vk, bool down, int mods);
    void onHotkeyMessage(int id);
    int rawModifiers() const;
    void clearDedupeForVk(int vk);
    void fire(const QString &action);
    void dispatch(const QString &action);
    /// macOS CGEventTap 原生句柄（仅回调重启用 tap 时使用；其它平台返回空）。
    void *eventTapHandle() const;

    struct Impl;
    Impl *m_impl = nullptr;
    QList<Binding> m_bindings;
    QMap<QString, QString> m_active;
    QMap<int, QString> m_idToAction;
    QSet<int> m_rawDown;
    QSet<int> m_hookDown;
    QHash<QString, qint64> m_lastFire;
    QElapsedTimer *m_clock = nullptr;
    void *m_hwnd = nullptr;
    void *m_hook = nullptr;
    bool m_rawActive = false;
    bool m_legacyActive = false;
    bool m_hookActive = false;
    bool m_rawWarned = false;
};

}  // namespace pet
