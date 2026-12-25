#pragma once

#include <QHash>
#include <QString>

namespace pet::agentlink {

/// 过程汇报工具名 → 用户可读文案（旧版 `TOOL_LABELS`），绝不展示命令/路径明文。
QString activityToolLabel(const QString &tool);
/// 过程汇报台词模板 key（activity.read/search/edit/run/default）。
QString activityPhraseKey(const QString &tool);
/// 一句提示截断（旧版 _ACTIVITY_TEXT_LIMIT=80，超出加「…」）。
QString truncateActivityText(const QString &text, int limit = 80);

/// 过程汇报三重限流（旧版 `_on_agent_activity`：同 Agent 10s / 同文案 60s / 全局 8s）。
class ActivityThrottle {
public:
    bool allow(const QString &agentKey, const QString &label, qint64 nowMs);
    void clear();

private:
    struct LastEntry {
        QString label;
        qint64 atMs = -1;
    };
    QHash<QString, LastEntry> m_lastByAgent;
    qint64 m_globalLastMs = -1;
};

}  // namespace pet::agentlink
