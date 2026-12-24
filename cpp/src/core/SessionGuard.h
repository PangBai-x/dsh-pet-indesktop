#pragma once

#include <QAbstractNativeEventFilter>
#include <QByteArray>
#include <QObject>
#include <QString>

namespace pet::session {

/// 进程级会话结束闸门（旧版 `webm_clip.set_session_ending`）：
/// WM_QUERYENDSESSION 到达后先置位，后续任何路径都不再派生新的 ffmpeg 解码进程。
void setSessionEnding(bool ending);
bool isSessionEnding();

/// 把 Windows MSG* 翻译成会话结束原因（非关机/注销消息返回空串）。
/// 先窄读 MSG.message 判断消息号，命中才读 wParam/lParam，绝不误读任意消息。
QString sessionEndReason(const void *message);
/// 锁屏/挂起消息的日志标签（无关消息返回空串）。
QString powerEvent(const void *message);

/// 会话结束与锁屏/挂起探测器（M4-T59，移植自旧版 `pet/session_watcher.py`）。
/// 双继承 QObject + QAbstractNativeEventFilter 是必需的（installNativeEventFilter 只收后者）。
class SessionWatcher : public QObject, public QAbstractNativeEventFilter {
    Q_OBJECT

public:
    explicit SessionWatcher(QObject *parent = nullptr);
    ~SessionWatcher() override;

    /// 安装原生过滤器（仅 Windows）并连接 commitDataRequest / aboutToQuit 兜底。
    bool install();
    void uninstall();
    bool installed() const { return m_installed; }

    /// 幂等置位会话结束闸门并发出 sessionEnding（先关闸门，再跑回调）。
    void arm(const QString &reason = QString());
    bool armed() const { return m_armed; }

    /// 注册 WTS 会话通知以接收 WM_WTSSESSION_CHANGE（需窗口 hwnd；失败降级）。
    bool registerSessionNotifications(quintptr hwnd);
    void unregisterSessionNotifications();

    bool nativeEventFilter(const QByteArray &eventType, void *message,
                           qintptr *result) override;

signals:
    void sessionEnding(const QString &reason);
    void suspendChanged(bool active, const QString &reason);

private:
    bool m_installed = false;
    bool m_armed = false;
    quintptr m_wtsHwnd = 0;
};

}  // namespace pet::session
