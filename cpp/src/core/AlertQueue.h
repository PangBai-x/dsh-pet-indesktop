#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace pet {

constexpr int kAlertQueueLimit = 64;  // 旧版 ALERT_QUEUE_LIMIT（4.4.196 对齐）

/// 统一提醒项（旧版 `pet/window_alerts.py::show_alert` 的队列条目）。
struct AlertItem {
    QString id;          ///< 同 id 就地合并 / 精确撤销（审批/问题交互 id）
    QString text;
    QString subtitle;
    int priority = 3;    ///< 数字越小越优先（0=常驻审批/提问，2=失败，3=普通）
    bool sticky = false; ///< 常驻不自动消失
    int durationMs = 0;  ///< 非 sticky 显示时长
    QString alertType;   ///< "approval" / "question" / "model_access" / "llm_error" / "failure"
    QStringList buttons; ///< 气泡按钮文案（如「知道了」）
    QString preemptedAlertId;
};

/// 按优先级排序的单一展示提醒队列（旧版 `_alert_queue` / `resolve_alert` /
/// `pump_alerts` 纯逻辑，时钟/UI 无关，离线可测）。
class AlertQueue {
public:
    /// 入队并泵出当前展示项；同 id 就地替换；高优先级抢占（被抢占的 sticky
    /// 且 priority>=2 回队首以便恢复）；队列有界。
    bool enqueue(const AlertItem &item);
    std::optional<AlertItem> current() const { return m_current; }
    /// 精确关闭某条提醒（正在展示或队列中），并自动泵出下一条。
    std::optional<AlertItem> resolve(const QString &id);
    /// 当前展示项因超时/手动关闭消失，泵出下一条。
    std::optional<AlertItem> dismissCurrent();
    /// 当前展示项不满足 ``keep`` 时结束它并泵出下一条（满足则原样保留，返回空）。
    /// 4.4.196 设置页抑制解除恢复（旧版 restore_after_suppression）：不存活的普通
    /// 限时提醒结束推进，存活类保留重挂。
    std::optional<AlertItem> dropCurrentUnless(
        const std::function<bool(const AlertItem &)> &keep);
    /// 按类型清空全部（DSH 离线/重启时作废交互提醒，返回关闭条数）。
    int clearByType(const QString &alertType);
    void clear();
    /// 免打扰门（4.4.195，旧版 window_alerts.pump_alerts 口径）：把当前展示/队首
    /// 不穿透免打扰的普通提醒依次取出，交给 ``defer`` 转存暂存队列（文本）；遇到
    /// 穿透类（``survives`` 返回 true）或队列空即停。返回转存条数。
    int deferNonSurviving(const std::function<bool(const AlertItem &)> &survives,
                          const std::function<void(const QString &)> &defer);

    bool hasActive() const { return m_current.has_value(); }
    int pendingCount() const { return m_queue.size(); }
    /// 队列满处置次数（旧版 `_alert_overflow_count`，诊断用）。
    int overflowCount() const { return m_overflowCount; }
    /// 返回当前展示与队列中所有 id 以 prefix 开头的提醒 id（定向撤销用）。
    QStringList idsByPrefix(const QString &prefix) const;

private:
    void pump();
    void enforceBound();
    /// 满队列入队裁决（旧版 `_admit_to_queue`）：新条比队内最低优先级还低 →
    /// 拒收；否则淘汰最低优先级里最旧的一条腾位（同优先级保新弃旧）。
    bool admitToQueue(const AlertItem &item);
    int worstPriority() const;
    void noteOverflow(const QString &action, const AlertItem &item, int size,
                      const AlertItem *dropped = nullptr);

    std::optional<AlertItem> m_current;
    QList<AlertItem> m_queue;
    int m_overflowCount = 0;
};

}  // namespace pet
