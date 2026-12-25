// Linux 全局快捷键（M4-T68）：X11 XGrabKey 全局抓键。
//
// 动态解析 libX11.so.6（QLibrary），不引入 X11 编译期头文件/开发包依赖；
// 通过 QSocketNotifier 监听 X11 连接 fd，事件回到 Qt 事件循环后派发，
// 不在 X 事件回调里执行业务。Wayland / 无 DISPLAY 时显式报告不可用原因。
#include "platform/RawInputHotkeys.h"

#include "core/HotkeySpec.h"
#include "core/PosixHotkeys.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QLibrary>
#include <QMetaObject>
#include <QSocketNotifier>

#include <optional>

namespace pet {

namespace {

constexpr int kBaseHotkeyId = 0xA5D0;
constexpr qint64 kDedupeMs = 250;

// X11 X.h 关键常量（自包含）。
constexpr unsigned int kXLockMask = 1u << 1;
constexpr unsigned int kXMod2Mask = 1u << 5;
constexpr int kKeyPress = 2;
constexpr int kGrabModeAsync = 1;

// Xlib XKeyEvent 的 LP64 布局（仅取 type/state/keycode）。
struct KeyEventLike {
    int type;
    unsigned long serial;
    int send_event;
    void *display;
    unsigned long window;
    unsigned long root;
    unsigned long subwindow;
    unsigned long time;
    int x, y;
    int x_root, y_root;
    unsigned int state;
    unsigned int keycode;
    int same_screen;
};

struct X11Api {
    using OpenDisplayFn = void *(*)(const char *);
    using CloseDisplayFn = int (*)(void *);
    using DefaultRootWindowFn = unsigned long (*)(void *);
    using ConnectionNumberFn = int (*)(void *);
    using KeysymToKeycodeFn = unsigned char (*)(void *, unsigned long);
    using GrabKeyFn = int (*)(void *, int, unsigned int, unsigned long, int, int, int);
    using UngrabKeyFn = int (*)(void *, int, unsigned int, unsigned long);
    using SyncFn = int (*)(void *, int);
    using PendingFn = int (*)(void *);
    using NextEventFn = int (*)(void *, void *);

    QLibrary lib{QStringLiteral("libX11.so.6")};
    OpenDisplayFn openDisplay = nullptr;
    CloseDisplayFn closeDisplay = nullptr;
    DefaultRootWindowFn defaultRootWindow = nullptr;
    ConnectionNumberFn connectionNumber = nullptr;
    KeysymToKeycodeFn keysymToKeycode = nullptr;
    GrabKeyFn grabKey = nullptr;
    UngrabKeyFn ungrabKey = nullptr;
    SyncFn sync = nullptr;
    PendingFn pending = nullptr;
    NextEventFn nextEvent = nullptr;

    bool load() {
        if (openDisplay != nullptr)
            return true;
        if (!lib.load())
            return false;
        openDisplay = reinterpret_cast<OpenDisplayFn>(lib.resolve("XOpenDisplay"));
        closeDisplay = reinterpret_cast<CloseDisplayFn>(lib.resolve("XCloseDisplay"));
        defaultRootWindow =
            reinterpret_cast<DefaultRootWindowFn>(lib.resolve("XDefaultRootWindow"));
        connectionNumber = reinterpret_cast<ConnectionNumberFn>(lib.resolve("XConnectionNumber"));
        keysymToKeycode = reinterpret_cast<KeysymToKeycodeFn>(lib.resolve("XKeysymToKeycode"));
        grabKey = reinterpret_cast<GrabKeyFn>(lib.resolve("XGrabKey"));
        ungrabKey = reinterpret_cast<UngrabKeyFn>(lib.resolve("XUngrabKey"));
        sync = reinterpret_cast<SyncFn>(lib.resolve("XSync"));
        pending = reinterpret_cast<PendingFn>(lib.resolve("XPending"));
        nextEvent = reinterpret_cast<NextEventFn>(lib.resolve("XNextEvent"));
        return openDisplay != nullptr && closeDisplay != nullptr &&
               defaultRootWindow != nullptr && connectionNumber != nullptr &&
               keysymToKeycode != nullptr && grabKey != nullptr && ungrabKey != nullptr &&
               sync != nullptr && pending != nullptr && nextEvent != nullptr;
    }
};

X11Api &x11() {
    static X11Api api;
    return api;
}

struct GrabbedKey {
    int keycode = 0;
    unsigned int mask = 0;
    unsigned long root = 0;
};

}  // namespace

struct RawInputHotkeys::Impl {
    void *display = nullptr;
    QSocketNotifier *notifier = nullptr;
    QHash<int, int> keycodeToVk;
    QList<GrabbedKey> grabbed;
};

RawInputHotkeys::RawInputHotkeys(QObject *parent)
    : QObject(parent), m_impl(new Impl), m_clock(new QElapsedTimer) {
    m_clock->start();
}

RawInputHotkeys::~RawInputHotkeys() {
    clear();
    delete m_impl;
    m_impl = nullptr;
    delete m_clock;
    m_clock = nullptr;
}

bool RawInputHotkeys::isSupportedPlatform() {
#ifdef Q_OS_LINUX
    return x11().load();
#else
    return false;
#endif
}

QList<HotkeyFailure> RawInputHotkeys::apply(const QMap<QString, QString> &bindings,
                                            bool forceLegacy) {
    Q_UNUSED(forceLegacy);
    clear();
    QList<HotkeyFailure> failures;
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

#ifdef Q_OS_LINUX
    X11Api &api = x11();
    if (!api.load()) {
        for (const Binding &b : parsed)
            failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                             posixhotkeys::unavailableReason()});
    } else {
        m_impl->display = api.openDisplay(nullptr);
        if (m_impl->display == nullptr) {
            for (const Binding &b : parsed)
                failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                 posixhotkeys::unavailableReason()});
        } else {
            const unsigned long root = api.defaultRootWindow(m_impl->display);
            const unsigned int locks[] = {0u, kXLockMask, kXMod2Mask, kXLockMask | kXMod2Mask};
            for (const Binding &b : parsed) {
                const unsigned long sym = posixhotkeys::x11KeySym(b.vk);
                if (sym == 0) {
                    failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                     QStringLiteral("当前平台不支持这个键")});
                    continue;
                }
                const unsigned char keycode = api.keysymToKeycode(m_impl->display, sym);
                if (keycode == 0) {
                    failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                     QStringLiteral("X11 未找到该键的键码")});
                    continue;
                }
                const unsigned int mask = posixhotkeys::x11ModMask(b.mods);
                int grabbedCount = 0;
                for (unsigned int lock : locks) {
                    const unsigned int fullMask = mask | lock;
                    if (api.grabKey(m_impl->display, keycode, fullMask, root, 1,
                                    kGrabModeAsync, kGrabModeAsync) == 1) {
                        m_impl->grabbed.append({int(keycode), fullMask, root});
                        ++grabbedCount;
                    }
                }
                if (grabbedCount == 0) {
                    failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                     QStringLiteral("注册失败：这个组合键可能已被其他程序占用")});
                    continue;
                }
                m_impl->keycodeToVk.insert(int(keycode), b.vk);
                m_bindings.append(b);
                m_active.insert(b.action, hotkey::normalize(bindings.value(b.action)));
                m_idToAction.insert(kBaseHotkeyId + actionList.indexOf(b.action), b.action);
            }
            api.sync(m_impl->display, 0);
            if (!m_active.isEmpty()) {
                m_impl->notifier = new QSocketNotifier(api.connectionNumber(m_impl->display),
                                                       QSocketNotifier::Read, this);
                connect(m_impl->notifier, &QSocketNotifier::activated, this, [this]() {
                    X11Api &x = x11();
                    if (m_impl == nullptr || m_impl->display == nullptr || m_active.isEmpty())
                        return;
                    while (x.pending(m_impl->display) > 0) {
                        union {
                            KeyEventLike key;
                            long pad[24];
                        } ev{};
                        x.nextEvent(m_impl->display, &ev.key);
                        if (ev.key.type != kKeyPress)
                            continue;
                        const int vk = m_impl->keycodeToVk.value(int(ev.key.keycode), 0);
                        if (vk == 0)
                            continue;
                        const int mods = posixhotkeys::x11ModsFromState(ev.key.state);
                        simulateLegacyKey(vk, true, mods);
                    }
                });
                m_rawActive = true;
            }
        }
    }
#else
    for (const Binding &b : parsed)
        failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                         posixhotkeys::unavailableReason()});
#endif

    for (const HotkeyFailure &f : failures) {
        qWarning().noquote() << QStringLiteral("全局快捷键：%1（%2）%3")
                                    .arg(hotkey::actionLabel(f.action), f.text, f.reason);
    }
    if (!m_active.isEmpty()) {
        QStringList parts;
        for (auto it = m_active.constBegin(); it != m_active.constEnd(); ++it)
            parts.append(QStringLiteral("%1=%2").arg(hotkey::actionLabel(it.key()), it.value()));
        qInfo().noquote() << "全局快捷键已生效：[X11 XGrabKey]" << parts.join(QStringLiteral("，"));
    }
    return failures;
}

void RawInputHotkeys::clear() {
#ifdef Q_OS_LINUX
    if (m_impl != nullptr && m_impl->display != nullptr) {
        X11Api &api = x11();
        if (api.ungrabKey != nullptr && api.sync != nullptr) {
            for (const GrabbedKey &g : m_impl->grabbed)
                api.ungrabKey(m_impl->display, g.keycode, g.mask, g.root);
            api.sync(m_impl->display, 0);
        }
        if (m_impl->notifier != nullptr) {
            delete m_impl->notifier;
            m_impl->notifier = nullptr;
        }
        if (api.closeDisplay != nullptr)
            api.closeDisplay(m_impl->display);
        m_impl->display = nullptr;
    }
    if (m_impl != nullptr) {
        m_impl->grabbed.clear();
        m_impl->keycodeToVk.clear();
    }
#endif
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

void RawInputHotkeys::simulateRawKey(int vk, bool down) {
    simulateLegacyKey(vk, down, 0);
}

void RawInputHotkeys::simulateLegacyKey(int vk, bool down, int mods) {
    if (!down || vk == 0)
        return;
    for (const Binding &b : m_bindings) {
        if (posixhotkeys::matches(b.mods, b.vk, mods, vk)) {
            fire(b.action);
            return;
        }
    }
}

void RawInputHotkeys::simulateHotkeyId(int id) {
    auto it = m_idToAction.constFind(id);
    if (it != m_idToAction.constEnd())
        fire(it.value());
}

void RawInputHotkeys::fire(const QString &action) {
    const qint64 now = m_clock->elapsed();
    if (now - m_lastFire.value(action, -100000) < kDedupeMs)
        return;
    m_lastFire.insert(action, now);
    QMetaObject::invokeMethod(
        this, [this, action]() { emit activated(action); }, Qt::QueuedConnection);
}

void *RawInputHotkeys::eventTapHandle() const { return nullptr; }

}  // namespace pet
