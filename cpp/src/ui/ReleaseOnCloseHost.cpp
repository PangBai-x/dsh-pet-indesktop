#include "ui/ReleaseOnCloseHost.h"

#include <QDialog>
#include <QTimer>

namespace pet {

ReleaseOnCloseHost::ReleaseOnCloseHost(Factory factory, IsBusy isBusy, QObject *parent)
    : QObject(parent), m_factory(std::move(factory)), m_isBusy(std::move(isBusy)) {}

ReleaseOnCloseHost::~ReleaseOnCloseHost() {
    // 宿主先走：窗还活着就一起带走，不留孤儿。
    delete m_window.data();
}

QDialog *ReleaseOnCloseHost::ensure() {
    if (m_window != nullptr) {
        // 又要用这扇窗（= 重新打开）：撤回挂起的销毁；已排的那一轮到场后见没关过，自然作废。
        m_closed = false;
        return m_window;
    }
    m_closed = false;
    m_posted = false;
    m_window = m_factory ? m_factory() : nullptr;
    if (m_window != nullptr) {
        // 接线必须在建窗之后：对空指针 connect 只告警并返回无效连接。
        connect(m_window, &QDialog::finished, this, [this](int) {
            m_closed = true;
            scheduleRelease();
        });
    }
    return m_window;
}

void ReleaseOnCloseHost::releaseIfIdle() {
    if (m_closed && !m_isBusy())
        scheduleRelease();
}

void ReleaseOnCloseHost::scheduleRelease() {
    if (m_posted || m_window == nullptr)
        return;
    m_posted = true;
    QTimer::singleShot(0, this, [this]() { destroyIfIdle(); });
}

void ReleaseOnCloseHost::destroyIfIdle() {
    m_posted = false;
    if (m_window == nullptr || !m_closed)
        return;
    if (m_isBusy())
        return;  // 等回合结束：releaseIfIdle 会再排一轮
    QDialog *doomed = m_window;
    m_window = nullptr;
    m_closed = false;
    delete doomed;
}

}  // namespace pet
