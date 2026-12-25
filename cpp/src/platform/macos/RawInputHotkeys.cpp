// macOS 全局快捷键（M4-T68）：CGEventTap 全局监听（listen-only）。
//
// 使用 kCGSessionEventTap 监听键盘按下事件，只监听不吞键；事件回到 Qt 事件循环
// 后由 simulateLegacyKey 按纯映射表匹配并派发。未授予辅助功能权限时显式报错。
#include "platform/RawInputHotkeys.h"

#include "core/HotkeySpec.h"
#include "core/PosixHotkeys.h"

#include <QDebug>
#include <QElapsedTimer>
#include <QMetaObject>

#include <optional>

#ifdef Q_OS_APPLE
#include <ApplicationServices/ApplicationServices.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

namespace pet {

namespace {

constexpr int kBaseHotkeyId = 0xA5D0;
constexpr qint64 kDedupeMs = 250;

#ifdef Q_OS_APPLE
CGEventRef hotkeyEventTap(CGEventTapProxy proxy, CGEventType type, CGEventRef event,
                          void *refcon) {
    Q_UNUSED(proxy);
    auto *owner = static_cast<RawInputHotkeys *>(refcon);
    if (owner == nullptr)
        return event;
    if (type == kCGEventTapDisabledByTimeout || type == kCGEventTapDisabledByUserInput) {
        // 系统因超时/用户输入临时禁用了 tap，重新启用，不丢后续热键。
        if (owner->rawInputActive())
            CGEventTapEnable(owner->eventTapHandle(), true);
        return event;
    }
    if (type != kCGEventKeyDown)
        return event;
    const int keycode = int(CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode));
    const int mods =
        posixhotkeys::carbonModsFromFlags(static_cast<unsigned int>(CGEventGetFlags(event)));
    // listen-only：绝不在原生回调里跑业务，统一排队回 Qt 事件循环。
    QMetaObject::invokeMethod(
        owner, [owner, keycode, mods]() { owner->simulateLegacyKey(keycode, true, mods); },
        Qt::QueuedConnection);
    return event;
}
#endif

}  // namespace

struct RawInputHotkeys::Impl {
#ifdef Q_OS_APPLE
    CFMachPortRef tap = nullptr;
    CFRunLoopSourceRef source = nullptr;
#endif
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
#ifdef Q_OS_APPLE
    return true;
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

#ifdef Q_OS_APPLE
    if (!AXIsProcessTrusted()) {
        for (const Binding &b : parsed)
            failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                             posixhotkeys::accessibilityReason()});
    } else {
        CGEventMask mask = CGEventMaskBit(kCGEventKeyDown);
        m_impl->tap = CGEventTapCreate(kCGSessionEventTap, kCGHeadInsertEventTap,
                                       kCGEventTapOptionListenOnly, mask, &hotkeyEventTap, this);
        if (m_impl->tap == nullptr) {
            for (const Binding &b : parsed)
                failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                 posixhotkeys::accessibilityReason()});
        } else {
            for (const Binding &b : parsed) {
                if (posixhotkeys::carbonKeyCode(b.vk) == 0) {
                    failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                     QStringLiteral("当前平台不支持这个键")});
                    continue;
                }
                m_bindings.append(b);
                m_active.insert(b.action, hotkey::normalize(bindings.value(b.action)));
                m_idToAction.insert(kBaseHotkeyId + actionList.indexOf(b.action), b.action);
            }
            m_impl->source =
                CFMachPortCreateRunLoopSource(kCFAllocatorDefault, m_impl->tap, 0);
            if (m_impl->source != nullptr) {
                CFRunLoopAddSource(CFRunLoopGetMain(), m_impl->source, kCFRunLoopCommonModes);
                CGEventTapEnable(m_impl->tap, true);
                m_rawActive = !m_active.isEmpty();
            } else {
                for (const Binding &b : parsed)
                    failures.append({b.action, hotkey::canonical(b.mods, b.vk),
                                     QStringLiteral("注册失败：无法创建事件循环源")});
                m_bindings.clear();
                m_active.clear();
                m_idToAction.clear();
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
        qInfo().noquote() << "全局快捷键已生效：[CGEventTap]" << parts.join(QStringLiteral("，"));
    }
    return failures;
}

void RawInputHotkeys::clear() {
#ifdef Q_OS_APPLE
    if (m_impl != nullptr) {
        if (m_impl->tap != nullptr) {
            CGEventTapEnable(m_impl->tap, false);
            if (m_impl->source != nullptr) {
                CFRunLoopRemoveSource(CFRunLoopGetMain(), m_impl->source, kCFRunLoopCommonModes);
                CFRelease(m_impl->source);
                m_impl->source = nullptr;
            }
            CFMachPortInvalidate(m_impl->tap);
            CFRelease(m_impl->tap);
            m_impl->tap = nullptr;
        }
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

void *RawInputHotkeys::eventTapHandle() const {
#ifdef Q_OS_APPLE
    return m_impl != nullptr ? reinterpret_cast<void *>(m_impl->tap) : nullptr;
#else
    return nullptr;
#endif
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

}  // namespace pet
