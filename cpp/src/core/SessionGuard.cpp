#include "core/SessionGuard.h"

#include <QCoreApplication>
#include <QDebug>
#include <QGuiApplication>
#include <QLibrary>
#include <QSessionManager>

#include <atomic>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace pet::session {

namespace {

#ifdef Q_OS_WIN
constexpr UINT kQueryEndSession = 0x0011;
constexpr UINT kEndSession = 0x0016;
constexpr UINT kWtsSessionChange = 0x02B1;
constexpr WPARAM kWtsSessionLock = 0x7;
constexpr WPARAM kWtsSessionUnlock = 0x8;
constexpr UINT kPowerBroadcast = 0x0218;
constexpr DWORD kNotifyForThisSession = 0;  // kNotifyForThisSession
constexpr WPARAM kPbtApmSuspend = 0x0004;
constexpr WPARAM kPbtApmResumeSuspend = 0x0007;
constexpr WPARAM kPbtApmResumeAutomatic = 0x0012;

/// 先窄读 MSG.message（4 字节）判断消息号，命中才读 wParam。
quint32 msgId(const void *message) {
    if (message == nullptr)
        return 0;
    return *reinterpret_cast<const quint32 *>(
        static_cast<const char *>(message) + offsetof(MSG, message));
}

WPARAM msgWParam(const void *message) {
    if (message == nullptr)
        return 0;
    return *reinterpret_cast<const WPARAM *>(
        static_cast<const char *>(message) + offsetof(MSG, wParam));
}
#endif

std::atomic<bool> g_sessionEnding{false};

using WtsRegisterFn = BOOL(WINAPI *)(HWND, DWORD);
using WtsUnregisterFn = BOOL(WINAPI *)(HWND);

WtsRegisterFn wtsRegister() {
    static QLibrary lib(QStringLiteral("wtsapi32.dll"));
    return reinterpret_cast<WtsRegisterFn>(lib.resolve("WTSRegisterSessionNotification"));
}

WtsUnregisterFn wtsUnregister() {
    static QLibrary lib(QStringLiteral("wtsapi32.dll"));
    return reinterpret_cast<WtsUnregisterFn>(lib.resolve("WTSUnRegisterSessionNotification"));
}

}  // namespace

void setSessionEnding(bool ending) {
    g_sessionEnding.store(ending, std::memory_order_release);
}

bool isSessionEnding() {
    return g_sessionEnding.load(std::memory_order_acquire);
}

QString sessionEndReason(const void *message) {
#ifdef Q_OS_WIN
    switch (msgId(message)) {
    case kQueryEndSession: return QStringLiteral("native_query_end_session");
    case kEndSession: return QStringLiteral("native_end_session");
    default: return {};
    }
#else
    Q_UNUSED(message);
    return {};
#endif
}

QString powerEvent(const void *message) {
#ifdef Q_OS_WIN
    const quint32 id = msgId(message);
    if (id == kWtsSessionChange) {
        switch (msgWParam(message)) {
        case kWtsSessionLock: return QStringLiteral("session_lock");
        case kWtsSessionUnlock: return QStringLiteral("session_unlock");
        default: return {};
        }
    }
    if (id == kPowerBroadcast) {
        switch (msgWParam(message)) {
        case kPbtApmSuspend: return QStringLiteral("power_suspend");
        case kPbtApmResumeSuspend:
        case kPbtApmResumeAutomatic: return QStringLiteral("power_resume");
        default: return {};
        }
    }
#else
    Q_UNUSED(message);
#endif
    return {};
}

SessionWatcher::SessionWatcher(QObject *parent) : QObject(parent) {}

SessionWatcher::~SessionWatcher() {
    uninstall();
}

bool SessionWatcher::install() {
    if (m_installed)
        return true;
    QCoreApplication *app = QCoreApplication::instance();
    if (app == nullptr)
        return false;
    connect(app, &QCoreApplication::aboutToQuit, this,
            [this]() { arm(QStringLiteral("about_to_quit")); });
    if (QGuiApplication *guiApp = qobject_cast<QGuiApplication *>(app)) {
        connect(guiApp, &QGuiApplication::commitDataRequest, this,
                [this](QSessionManager &) { arm(QStringLiteral("qt_commit_data_request")); });
    }
#ifdef Q_OS_WIN
    app->installNativeEventFilter(this);
#endif
    m_installed = true;
    return true;
}

void SessionWatcher::uninstall() {
    if (!m_installed)
        return;
    m_installed = false;
    unregisterSessionNotifications();
    if (QCoreApplication *app = QCoreApplication::instance())
        app->removeNativeEventFilter(this);
}

void SessionWatcher::arm(const QString &reason) {
    if (m_armed)
        return;
    m_armed = true;
    const QString label = reason.isEmpty() ? QStringLiteral("unknown") : reason;
    setSessionEnding(true);
    qInfo().noquote() << "收到会话结束通知（" << label << "）：停止派生解码进程并静默退出";
    emit sessionEnding(label);
}

bool SessionWatcher::registerSessionNotifications(quintptr hwnd) {
#ifdef Q_OS_WIN
    if (hwnd == 0)
        return false;
    if (m_wtsHwnd == hwnd)
        return true;
    if (m_wtsHwnd != 0)
        unregisterSessionNotifications();
    const WtsRegisterFn fn = wtsRegister();
    if (fn == nullptr || fn(reinterpret_cast<HWND>(hwnd), kNotifyForThisSession) == FALSE) {
        qInfo().noquote() << "会话通知注册失败：锁屏探测降级为不支持（关机/挂起探测不受影响）";
        return false;
    }
    m_wtsHwnd = hwnd;
    return true;
#else
    Q_UNUSED(hwnd);
    return false;
#endif
}

void SessionWatcher::unregisterSessionNotifications() {
#ifdef Q_OS_WIN
    const quintptr hwnd = m_wtsHwnd;
    m_wtsHwnd = 0;
    if (hwnd == 0)
        return;
    if (const WtsUnregisterFn fn = wtsUnregister())
        fn(reinterpret_cast<HWND>(hwnd));
#endif
}

bool SessionWatcher::nativeEventFilter(const QByteArray &eventType, void *message,
                                       qintptr *result) {
    Q_UNUSED(eventType);
    Q_UNUSED(result);
    if (!m_armed) {
        const QString reason = sessionEndReason(message);
        if (!reason.isEmpty()) {
            arm(reason);
            return false;
        }
    }
    const QString event = powerEvent(message);
    if (!event.isEmpty()) {
        const bool active = event == QLatin1String("session_lock")
                            || event == QLatin1String("power_suspend");
        emit suspendChanged(active, event);
    }
    return false;  // 只观测，绝不 veto 关机
}

}  // namespace pet::session
