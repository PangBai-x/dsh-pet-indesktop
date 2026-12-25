#pragma once

#include <QObject>
#include <QPointer>

#include <functional>

class QDialog;

namespace pet {

/// 「关窗即销毁」的窗口宿主（M4-T89；旧版 `pet/chat/lifecycle.release_window_when_idle`
/// + `app.open_chat` 的按需重建）。窗口不再常驻：收起（X / Esc / reject 都走
/// `QDialog::finished`）后，没有在飞的回合就下一轮事件循环销毁；有则等回合结束再销毁；
/// 期间又被要用就撤回。
///
/// 为什么不挂在 `WA_DeleteOnClose`：那一条在 `close()` 里无条件销毁，赶得掉在飞的回合
/// （旧版同款理由）。为什么不当场销毁：`QDialog::done()` 发完 `finished` 还要用 `this`
/// 收尾。为什么是「延一轮同步 delete」而不是 `deleteLater` + 立刻置空指针：后者会留下
/// 一段「指针已空、对象还活、连接还在」的缝，期间任何信号进带窗口上下文的 lambda 都会踩空。
class ReleaseOnCloseHost : public QObject {
public:
    using Factory = std::function<QDialog *()>;  ///< 造一扇新窗
    using IsBusy = std::function<bool()>;        ///< 窗上有没有在飞的回合

    ReleaseOnCloseHost(Factory factory, IsBusy isBusy, QObject *parent = nullptr);
    ~ReleaseOnCloseHost() override;

    /// 当前窗口；nullptr = 没有（从未建 / 已销毁）。被别处提前删掉也会自动变空。
    QDialog *window() const { return m_window; }
    /// 要用窗口：没有就建（建完立刻接上 `finished`），有就原样返回并撤回挂起的销毁。
    QDialog *ensure();
    /// 在飞的回合结束：关过窗且现在空闲 → 排一轮销毁。
    void releaseIfIdle();
    /// 关过窗、还没销毁（在等在飞的回合结束，或销毁已排在下一轮）。
    bool releasePending() const { return m_closed; }

private:
    void scheduleRelease();
    void destroyIfIdle();

    QPointer<QDialog> m_window;
    Factory m_factory;
    IsBusy m_isBusy;
    bool m_closed = false;  // 收起了、还没销毁
    bool m_posted = false;  // 销毁已排在下一轮事件循环
};

}  // namespace pet
