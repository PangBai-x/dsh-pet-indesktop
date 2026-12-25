#include "platform/RawInputHotkeys.h"

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QMetaObject>

#include "core/HotkeySpec.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace pet {

struct RawInputHotkeys::Impl {};

namespace {
constexpr int kBaseHotkeyId = 0xA5D0;
constexpr qint64 kDedupeMs = 250;

#ifdef Q_OS_WIN
constexpr wchar_t kWindowClassName[] = L"WhalePetCppHotkeyWindow";
QHash<HWND, RawInputHotkeys *> &windowMap() {
    static QHash<HWND, RawInputHotkeys *> map;
    return map;
}
RawInputHotkeys *g_hookOwner = nullptr;

LRESULT CALLBACK hotkeyWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    RawInputHotkeys *owner = windowMap().value(hwnd, nullptr);
    if (owner != nullptr) {
        // 消息由服务对象处理；具体分支在 RawInputHotkeys 的友元/内部函数里。
        if (msg == WM_INPUT) {
            UINT size = 0;
            GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, nullptr, &size,
                            sizeof(RAWINPUTHEADER));
            if (size > 0 && size <= 1024) {
                BYTE buffer[1024];
                if (GetRawInputData(reinterpret_cast<HRAWINPUT>(lParam), RID_INPUT, buffer, &size,
                                    sizeof(RAWINPUTHEADER)) == size) {
                    const auto *raw = reinterpret_cast<const RAWINPUT *>(buffer);
                    if (raw->header.dwType == RIM_TYPEKEYBOARD) {
                        const int vk = raw->data.keyboard.VKey;
                        const bool down = (raw->data.keyboard.Flags & RI_KEY_BREAK) == 0;
                        QMetaObject::invokeMethod(
                            owner, [owner, vk, down]() { owner->simulateRawKey(vk, down); },
                            Qt::QueuedConnection);
                    }
                }
            }
            return 0;  // 不吞消息（DefWindowProc 也不需要处理 WM_INPUT）
        }
        if (msg == WM_HOTKEY) {
            const int id = int(wParam);
            QMetaObject::invokeMethod(
                owner, [owner, id]() { owner->simulateHotkeyId(id); }, Qt::QueuedConnection);
            return 0;
        }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK lowLevelKeyboardProc(int code, WPARAM wParam, LPARAM lParam) {
    if (code == HC_ACTION && g_hookOwner != nullptr) {
        const auto *kb = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
        const int vk = int(kb->vkCode);
        const bool down = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
        int mods = 0;
        if (GetAsyncKeyState(VK_CONTROL) & 0x8000)
            mods |= hotkey::kModControl;
        if (GetAsyncKeyState(VK_MENU) & 0x8000)
            mods |= hotkey::kModAlt;
        if (GetAsyncKeyState(VK_SHIFT) & 0x8000)
            mods |= hotkey::kModShift;
        if ((GetAsyncKeyState(VK_LWIN) & 0x8000) || (GetAsyncKeyState(VK_RWIN) & 0x8000))
            mods |= hotkey::kModWin;
        RawInputHotkeys *owner = g_hookOwner;
        // 只记录事件，回到事件循环再派发（钩子回调里不做重活）。
        QMetaObject::invokeMethod(
            owner, [owner, vk, down, mods]() { owner->simulateLegacyKey(vk, down, mods); },
            Qt::QueuedConnection);
    }
    return CallNextHookEx(nullptr, code, wParam, lParam);
}
#endif
}  // namespace

RawInputHotkeys::RawInputHotkeys(QObject *parent)
    : QObject(parent), m_clock(new QElapsedTimer) {
    m_clock->start();
}

RawInputHotkeys::~RawInputHotkeys() {
    clear();
#ifdef Q_OS_WIN
    if (m_hwnd != nullptr) {
        HWND hwnd = reinterpret_cast<HWND>(m_hwnd);
        windowMap().remove(hwnd);
        DestroyWindow(hwnd);
        m_hwnd = nullptr;
    }
#endif
    delete m_clock;
    m_clock = nullptr;
}

bool RawInputHotkeys::isSupportedPlatform() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

QList<HotkeyFailure> RawInputHotkeys::apply(const QMap<QString, QString> &bindings,
                                            bool forceLegacy) {
    clear();
    QList<HotkeyFailure> failures;
    if (!isSupportedPlatform())
        return failures;

    QList<Binding> parsed;
    const QStringList actionList = hotkey::actions();
    for (int i = 0; i < actionList.size(); ++i) {
        const QString action = actionList.at(i);
        const QString text = bindings.value(action).trimmed();
        if (text.isEmpty())
            continue;
        const std::optional<hotkey::Binding> binding = hotkey::parse(text);
        if (!binding) {
            failures.append({action, text, QStringLiteral("无法识别这个组合键")});
            continue;
        }
        parsed.append({binding->mods & ~hotkey::kModNoRepeat, binding->vk, action});
    }
    if (parsed.isEmpty())
        return failures;

#ifdef Q_OS_WIN
    bool rawOk = false;
    if (!forceLegacy)
        rawOk = installRawChannel();
    if (rawOk) {
        m_rawActive = true;
        for (const Binding &b : parsed) {
            m_bindings.append(b);
            m_active.insert(b.action, hotkey::normalize(bindings.value(b.action)));
        }
    } else {
        if (!m_rawWarned) {
            m_rawWarned = true;
            qWarning().noquote()
                << "全局快捷键：键盘原始输入不可用，退回 RegisterHotKey（管理员权限游戏里热键可能不生效）";
        }
        installLegacyChannel(parsed, &failures);
    }
#endif

    for (const HotkeyFailure &f : failures) {
        qWarning().noquote() << QStringLiteral("全局快捷键：%1（%2）%3")
                                    .arg(hotkey::actionLabel(f.action), f.text, f.reason);
    }
    if (!m_active.isEmpty()) {
        QStringList parts;
        for (auto it = m_active.constBegin(); it != m_active.constEnd(); ++it)
            parts.append(QStringLiteral("%1=%2").arg(hotkey::actionLabel(it.key()), it.value()));
        qInfo().noquote() << "全局快捷键已生效："
                          << (m_rawActive ? QStringLiteral("[Raw Input]") : QStringLiteral("[旧通道]"))
                          << parts.join(QStringLiteral("，"));
    }
    return failures;
}

void RawInputHotkeys::clear() {
    uninstallLegacyChannel();
    uninstallRawChannel();
    m_bindings.clear();
    m_active.clear();
    m_idToAction.clear();
    m_rawDown.clear();
    m_hookDown.clear();
    m_lastFire.clear();
    m_rawActive = false;
    m_legacyActive = false;
    m_hookActive = false;
}

bool RawInputHotkeys::installRawChannel() {
#ifdef Q_OS_WIN
    if (m_hwnd == nullptr) {
        static bool classRegistered = false;
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        if (!classRegistered) {
            WNDCLASSW wc{};
            wc.lpfnWndProc = &hotkeyWndProc;
            wc.hInstance = instance;
            wc.lpszClassName = kWindowClassName;
            if (RegisterClassW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
                qWarning() << "全局快捷键：注册隐藏窗口类失败";
                return false;
            }
            classRegistered = true;
        }
        HWND hwnd = CreateWindowExW(0, kWindowClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                    nullptr, instance, nullptr);
        if (hwnd == nullptr) {
            qWarning() << "全局快捷键：创建隐藏窗口失败";
            return false;
        }
        m_hwnd = hwnd;
        windowMap().insert(hwnd, this);
    }
    RAWINPUTDEVICE rid{};
    rid.usUsagePage = 0x01;
    rid.usUsage = 0x06;  // keyboard
    rid.dwFlags = RIDEV_INPUTSINK;
    rid.hwndTarget = reinterpret_cast<HWND>(m_hwnd);
    if (!RegisterRawInputDevices(&rid, 1, sizeof(rid))) {
        qWarning() << "全局快捷键：注册键盘原始输入失败，err=" << int(GetLastError());
        return false;
    }
    m_rawDown.clear();
    return true;
#else
    return false;
#endif
}

void RawInputHotkeys::uninstallRawChannel() {
#ifdef Q_OS_WIN
    if (!m_rawActive && m_hwnd == nullptr)
        return;
    if (m_hwnd != nullptr) {
        RAWINPUTDEVICE rid{};
        rid.usUsagePage = 0x01;
        rid.usUsage = 0x06;
        rid.dwFlags = RIDEV_REMOVE;
        rid.hwndTarget = nullptr;
        RegisterRawInputDevices(&rid, 1, sizeof(rid));
    }
#endif
    m_rawActive = false;
}

bool RawInputHotkeys::installLegacyChannel(const QList<Binding> &bindings,
                                           QList<HotkeyFailure> *failures) {
#ifdef Q_OS_WIN
    if (m_hwnd == nullptr) {
        // 旧通道也需要隐藏窗口承载 WM_HOTKEY：复用同一个稳定窗口。
        if (!installRawChannel()) {
            // installRawChannel 失败时窗口可能没建成；再单独建一次窗口（不注册 raw）。
            if (m_hwnd == nullptr) {
                static bool classRegistered = false;
                const HINSTANCE instance = GetModuleHandleW(nullptr);
                if (!classRegistered) {
                    WNDCLASSW wc{};
                    wc.lpfnWndProc = &hotkeyWndProc;
                    wc.hInstance = instance;
                    wc.lpszClassName = kWindowClassName;
                    RegisterClassW(&wc);
                    classRegistered = true;
                }
                HWND hwnd = CreateWindowExW(0, kWindowClassName, L"", 0, 0, 0, 0, 0,
                                            HWND_MESSAGE, nullptr, instance, nullptr);
                if (hwnd != nullptr) {
                    m_hwnd = hwnd;
                    windowMap().insert(hwnd, this);
                }
            }
        }
        // 旧通道不需要 raw input 注册，摘掉（若上面误注册了）。
        uninstallRawChannel();
    }
    if (m_hwnd == nullptr) {
        for (const Binding &b : bindings)
            failures->append({b.action, hotkey::canonical(b.mods, b.vk),
                              QStringLiteral("注册失败：没有可用的隐藏窗口")});
        return false;
    }
    const QStringList actionList = hotkey::actions();
    for (const Binding &b : bindings) {
        const int index = actionList.indexOf(b.action);
        const int id = kBaseHotkeyId + (index >= 0 ? index : 0);
        const BOOL ok = RegisterHotKey(reinterpret_cast<HWND>(m_hwnd), id,
                                       UINT(b.mods | hotkey::kModNoRepeat), UINT(b.vk));
        if (!ok) {
            failures->append({b.action, hotkey::canonical(b.mods, b.vk),
                              QStringLiteral("注册失败：这个组合键可能已被其他程序占用")});
            continue;
        }
        m_idToAction.insert(id, b.action);
        m_bindings.append(b);
        m_active.insert(b.action, hotkey::canonical(b.mods, b.vk));
    }
    m_legacyActive = true;
    if (g_hookOwner == nullptr && m_hook == nullptr) {
        g_hookOwner = this;
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, &lowLevelKeyboardProc,
                                       GetModuleHandleW(nullptr), 0);
        if (hook == nullptr) {
            g_hookOwner = nullptr;
            qWarning() << "全局快捷键：低级键盘钩子未装上——仅 RegisterHotKey 生效，"
                          "前台为管理员权限程序时热键可能收不到";
        } else {
            m_hook = hook;
            m_hookActive = true;
        }
    }
    return !m_idToAction.isEmpty();
#else
    Q_UNUSED(bindings);
    Q_UNUSED(failures);
    return false;
#endif
}

void RawInputHotkeys::uninstallLegacyChannel() {
#ifdef Q_OS_WIN
    for (auto it = m_idToAction.constBegin(); it != m_idToAction.constEnd(); ++it) {
        if (m_hwnd != nullptr)
            UnregisterHotKey(reinterpret_cast<HWND>(m_hwnd), it.key());
    }
    if (m_hook != nullptr) {
        UnhookWindowsHookEx(reinterpret_cast<HHOOK>(m_hook));
        m_hook = nullptr;
        m_hookActive = false;
        if (g_hookOwner == this)
            g_hookOwner = nullptr;
    }
#endif
    m_legacyActive = false;
    m_hookActive = false;
}

int RawInputHotkeys::rawModifiers() const {
    int mods = 0;
    auto hasAny = [this](std::initializer_list<int> vks) {
        for (int vk : vks) {
            if (m_rawDown.contains(vk))
                return true;
        }
        return false;
    };
    if (hasAny({0x11, 0xA2, 0xA3}))
        mods |= hotkey::kModControl;
    if (hasAny({0x12, 0xA4, 0xA5}))
        mods |= hotkey::kModAlt;
    if (hasAny({0x10, 0xA0, 0xA1}))
        mods |= hotkey::kModShift;
    if (hasAny({0x5B, 0x5C}))
        mods |= hotkey::kModWin;
    return mods;
}

void RawInputHotkeys::onRawKey(int vk, bool down) {
    vk = int(vk);
    if (down) {
        if (m_rawDown.contains(vk))
            return;  // 自动重复只触发一次
        m_rawDown.insert(vk);
        const int mods = rawModifiers();
        for (const Binding &b : m_bindings) {
            if (b.vk == vk && b.mods == mods) {
                fire(b.action);
                break;
            }
        }
    } else {
        m_rawDown.remove(vk);
        clearDedupeForVk(vk);
    }
}

void RawInputHotkeys::simulateRawKey(int vk, bool down) {
    if (m_rawActive)
        onRawKey(vk, down);
}

void RawInputHotkeys::simulateLegacyKey(int vk, bool down, int mods) {
    if (m_hookActive)
        onLegacyKey(vk, down, mods);
}

void RawInputHotkeys::onLegacyKey(int vk, bool down, int mods) {
    vk = int(vk);
    if (!down) {
        m_hookDown.remove(vk);
        clearDedupeForVk(vk);
        return;
    }
    if (m_hookDown.contains(vk))
        return;
    m_hookDown.insert(vk);
    const int cleanMods = int(mods) & ~hotkey::kModNoRepeat;
    for (const Binding &b : m_bindings) {
        if (b.vk == vk && b.mods == cleanMods) {
            fire(b.action);
            break;
        }
    }
}

void RawInputHotkeys::simulateHotkeyId(int id) {
    if (m_legacyActive)
        onHotkeyMessage(id);
}

void RawInputHotkeys::onHotkeyMessage(int id) {
    const QString action = m_idToAction.value(id);
    if (action.isEmpty())
        return;
    fire(action);
}

void RawInputHotkeys::clearDedupeForVk(int vk) {
    for (const Binding &b : m_bindings) {
        if (b.vk == vk)
            m_lastFire.remove(b.action);
    }
}

void RawInputHotkeys::fire(const QString &action) {
    const qint64 now = m_clock != nullptr ? m_clock->elapsed() : 0;
    if (m_lastFire.contains(action) && now - m_lastFire.value(action) < kDedupeMs)
        return;
    m_lastFire.insert(action, now);
    dispatch(action);
}

void RawInputHotkeys::dispatch(const QString &action) {
    QMetaObject::invokeMethod(
        this, [this, action]() { emit activated(action); }, Qt::QueuedConnection);
}

void *RawInputHotkeys::eventTapHandle() const { return nullptr; }

}  // namespace pet
