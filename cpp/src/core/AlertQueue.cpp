#include "core/AlertQueue.h"

#include <QDebug>

#include <algorithm>

namespace pet {

bool AlertQueue::enqueue(const AlertItem &item)
{
    if (item.id.isEmpty() && item.text.trimmed().isEmpty())
        return false;
    if (!item.id.isEmpty()) {
        if (m_current.has_value() && m_current->id == item.id) {
            m_current = item;  // 同 id 就地替换，不排队
            return true;
        }
        m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(),
                                     [&item](const AlertItem &q) { return q.id == item.id; }),
                      m_queue.end());
    }
    AlertItem incoming = item;
    if (m_current.has_value() && incoming.priority < m_current->priority) {
        const AlertItem old = *m_current;
        m_current.reset();
        incoming.preemptedAlertId = old.id;
        if (old.sticky && old.priority >= 2) {
            m_queue.prepend(old);  // 被抢占的常驻提醒可恢复
            enforceBound();
        }
    }
    // 旧版 window_alerts.show_alert：先按有界裁决入队（满时保高优先级、同优先级
    // 保新弃旧）；被拒收且抢占刚把 current 拿下来时立刻推进队首，屏幕不能空着。
    if (!admitToQueue(incoming)) {
        if (!m_current.has_value())
            pump();
        return false;
    }
    m_queue.append(incoming);
    std::stable_sort(m_queue.begin(), m_queue.end(),
                     [](const AlertItem &a, const AlertItem &b) {
                         return a.priority < b.priority;
                     });
    pump();
    return true;
}

int AlertQueue::worstPriority() const
{
    int worst = 0;
    for (const AlertItem &queued : m_queue)
        worst = std::max(worst, queued.priority);
    return worst;
}

bool AlertQueue::admitToQueue(const AlertItem &item)
{
    if (m_queue.size() < kAlertQueueLimit)
        return true;
    if (item.priority > worstPriority()) {
        // 新条目比队内最低优先级还低 → 拒收新条（不挤掉别人）
        noteOverflow(QStringLiteral("reject"), item, m_queue.size());
        return false;
    }
    // 淘汰最低优先级里最旧的一条腾位（同优先级保新弃旧）
    const int worst = worstPriority();
    for (int i = 0; i < m_queue.size(); ++i) {
        if (m_queue.at(i).priority == worst) {
            const AlertItem dropped = m_queue.at(i);
            noteOverflow(QStringLiteral("evict"), item, m_queue.size(), &dropped);
            m_queue.removeAt(i);
            return true;
        }
    }
    return false;
}

void AlertQueue::noteOverflow(const QString &action, const AlertItem &item, int size,
                              const AlertItem *dropped)
{
    ++m_overflowCount;
    qWarning().noquote() << QStringLiteral(
                                "提醒队列已满(%1)：%2 priority=%3 alertType=%4 alertId=%5 "
                                "droppedId=%6 overflowCount=%7")
                                .arg(kAlertQueueLimit)
                                .arg(action)
                                .arg(item.priority)
                                .arg(item.alertType)
                                .arg(item.id)
                                .arg(dropped != nullptr ? dropped->id : QString())
                                .arg(m_overflowCount);
    Q_UNUSED(size);
}

std::optional<AlertItem> AlertQueue::resolve(const QString &id)
{
    if (id.isEmpty())
        return std::nullopt;
    if (m_current.has_value() && m_current->id == id) {
        const AlertItem removed = *m_current;
        m_current.reset();
        pump();
        return removed;
    }
    for (auto it = m_queue.begin(); it != m_queue.end(); ++it) {
        if (it->id == id) {
            const AlertItem removed = *it;
            m_queue.erase(it);
            return removed;
        }
    }
    return std::nullopt;
}

std::optional<AlertItem> AlertQueue::dismissCurrent()
{
    if (!m_current.has_value())
        return std::nullopt;
    const AlertItem removed = *m_current;
    m_current.reset();
    pump();
    return removed;
}

std::optional<AlertItem> AlertQueue::dropCurrentUnless(
    const std::function<bool(const AlertItem &)> &keep)
{
    if (!m_current.has_value())
        return std::nullopt;
    if (keep && keep(*m_current))
        return std::nullopt;
    const AlertItem removed = *m_current;
    m_current.reset();
    pump();
    return removed;
}

int AlertQueue::clearByType(const QString &alertType)
{
    if (alertType.isEmpty())
        return 0;
    int removed = 0;
    auto matches = [&alertType](const AlertItem &item) { return item.alertType == alertType; };
    if (m_current.has_value() && matches(*m_current)) {
        m_current.reset();
        ++removed;
    }
    m_queue.erase(std::remove_if(m_queue.begin(), m_queue.end(), matches), m_queue.end());
    pump();
    return removed;
}

QStringList AlertQueue::idsByPrefix(const QString &prefix) const
{
    QStringList ids;
    if (prefix.isEmpty())
        return ids;
    if (m_current.has_value() && m_current->id.startsWith(prefix))
        ids.append(m_current->id);
    for (const AlertItem &item : m_queue) {
        if (item.id.startsWith(prefix))
            ids.append(item.id);
    }
    return ids;
}

void AlertQueue::clear()
{
    m_current.reset();
    m_queue.clear();
}

int AlertQueue::deferNonSurviving(const std::function<bool(const AlertItem &)> &survives,
                                  const std::function<void(const QString &)> &defer)
{
    int deferred = 0;
    while (m_current.has_value()) {
        if (!survives || survives(*m_current))
            break;
        const QString text = m_current->text;
        m_current.reset();
        pump();
        if (defer)
            defer(text);
        ++deferred;
    }
    return deferred;
}

void AlertQueue::enforceBound()
{
    // 旧版 _enforce_queue_bound：抢占把旧 current 塞回队首后可能短暂超限，逐条
    // 淘汰最低优先级里最旧的一条（每次留 overflow 痕迹）。
    while (m_queue.size() > kAlertQueueLimit) {
        const int worst = worstPriority();
        bool removed = false;
        for (int i = 0; i < m_queue.size(); ++i) {
            if (m_queue.at(i).priority == worst) {
                const AlertItem dropped = m_queue.at(i);
                noteOverflow(QStringLiteral("evict"), m_queue.first(), m_queue.size(),
                             &dropped);
                m_queue.removeAt(i);
                removed = true;
                break;
            }
        }
        if (!removed)
            return;
    }
}

void AlertQueue::pump()
{
    if (!m_current.has_value() && !m_queue.isEmpty()) {
        m_current = m_queue.takeFirst();
    }
}

}  // namespace pet
