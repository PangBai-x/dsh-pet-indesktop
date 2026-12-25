#pragma once

#include <QList>
#include <QPointer>
#include <QWidget>

namespace pet {

/// 藏窗口与抓屏之间的等帧（旧版 settle_before_grab）：给合成器时间收走刚藏掉的窗口。
constexpr int kCaptureSettleMs = 60;

/// 当前可见的顶层窗口（Qt 返回的列表顺序即还原顺序）。
QList<QWidget *> visibleTopLevelWindows();

/// 一次屏幕采集的隐藏账本（M4-T83，旧版 `pet/screen_capture/host.py` 的 `WindowHider`）：
/// 采集前让自家窗口（桌宠、对话窗、设置页……）从屏幕上消失——否则冻结帧里会拍到
/// 自家的脸；采集后逐位还原。
///
/// 两条纪律：
/// 1. **只动原本可见的窗口**，且 `restoreAll()` 只还原自己藏过的那些——用户手动藏起来
///    的桌宠不许因为一次截图被意外唤出，还原必须逐位对称；
/// 2. 隐藏前是前台窗口的，还原后重新拿回前台（隐藏会把焦点从自家窗口上拿走）。
///    z-order 不硬调 `raise()`：叠放由产品自己的置顶策略管，在这里抢一下只会打架。
///
/// 任何一步都不抛：窗口在本轮之间被销毁只跳过，绝不阻断其余窗口——否则一个坏窗口
/// 就等于采集闭环塌掉，还会把已藏好的窗口留在隐藏态。
class WindowHider {
public:
    explicit WindowHider(QList<QWidget *> candidates);

    /// 藏掉当前可见的候选窗口，返回实际藏起来的数量（已藏过的不重复记账）。
    int hideAll();
    /// 还原本轮藏过的窗口，返回实际还原的数量；二次调用为空操作。
    int restoreAll();

    int hiddenCount() const { return m_hidden.size(); }

private:
    struct Entry {
        QPointer<QWidget> window;
        bool wasActive = false;
    };

    QList<QPointer<QWidget>> m_candidates;
    QList<Entry> m_hidden;
};

}  // namespace pet
