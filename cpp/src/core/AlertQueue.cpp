#include "core/AlertQueue.h"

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
        if (old.sticky && old.priority >= 2)
            m_queue.prepend(old);  // 被抢占的常驻提醒可恢复
    }
    m_queue.append(incoming);
    std::stable_sort(m_queue.begin(), m_queue.end(),
                     [](const AlertItem &a, const AlertItem &b) {
                         return a.priority < b.priority;
                     });
    enforceBound();
    pump();
    return true;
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
    while (m_queue.size() > kAlertQueueLimit)
        m_queue.removeLast();
}

void AlertQueue::pump()
{
    if (!m_current.has_value() && !m_queue.isEmpty()) {
        m_current = m_queue.takeFirst();
    }
}

}  // namespace pet
