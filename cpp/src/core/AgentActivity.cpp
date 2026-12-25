#include "core/AgentActivity.h"

#include <QSet>

namespace pet::agentlink {

namespace {

constexpr qint64 kAgentMinIntervalMs = 10000;
constexpr qint64 kSameLabelIntervalMs = 60000;
constexpr qint64 kGlobalMinIntervalMs = 8000;

}  // namespace

QString activityToolLabel(const QString &tool)
{
    static const QHash<QString, QString> labels{
        {QStringLiteral("read"), QStringLiteral("正在读文件")},
        {QStringLiteral("write"), QStringLiteral("正在写文件")},
        {QStringLiteral("edit"), QStringLiteral("正在改代码")},
        {QStringLiteral("notebookedit"), QStringLiteral("正在改代码")},
        {QStringLiteral("bash"), QStringLiteral("正在跑命令")},
        {QStringLiteral("shell"), QStringLiteral("正在跑命令")},
        {QStringLiteral("pwsh"), QStringLiteral("正在跑命令")},
        {QStringLiteral("powershell"), QStringLiteral("正在跑命令")},
        {QStringLiteral("grep"), QStringLiteral("正在搜索")},
        {QStringLiteral("glob"), QStringLiteral("正在搜索")},
        {QStringLiteral("search"), QStringLiteral("正在搜索")},
        {QStringLiteral("memory_search"), QStringLiteral("正在翻记忆")},
        {QStringLiteral("webfetch"), QStringLiteral("正在查网页")},
        {QStringLiteral("websearch"), QStringLiteral("正在查网页")},
        {QStringLiteral("fetch"), QStringLiteral("正在查网页")},
        {QStringLiteral("browser"), QStringLiteral("正在查网页")},
        {QStringLiteral("web_fetch"), QStringLiteral("正在查网页")},
        {QStringLiteral("web_search"), QStringLiteral("正在查网页")},
        {QStringLiteral("read_page"), QStringLiteral("正在读网页")},
        {QStringLiteral("task"), QStringLiteral("正在派活给子代理")},
        {QStringLiteral("todowrite"), QStringLiteral("正在列计划")},
    };
    return labels.value(tool.trimmed().toLower(), QStringLiteral("正在调用工具"));
}

QString activityPhraseKey(const QString &tool)
{
    const QString key = tool.trimmed().toLower();
    if (key == QLatin1String("read") || key == QLatin1String("read_page"))
        return QStringLiteral("activity.read");
    static const QSet<QString> searchKeys{
        QStringLiteral("grep"), QStringLiteral("glob"), QStringLiteral("search"),
        QStringLiteral("websearch"), QStringLiteral("web_search"),
        QStringLiteral("webfetch"), QStringLiteral("fetch"),
        QStringLiteral("browser"), QStringLiteral("web_fetch")};
    if (searchKeys.contains(key))
        return QStringLiteral("activity.search");
    static const QSet<QString> editKeys{
        QStringLiteral("edit"), QStringLiteral("write"), QStringLiteral("notebookedit")};
    if (editKeys.contains(key))
        return QStringLiteral("activity.edit");
    static const QSet<QString> runKeys{
        QStringLiteral("bash"), QStringLiteral("shell"),
        QStringLiteral("pwsh"), QStringLiteral("powershell")};
    if (runKeys.contains(key))
        return QStringLiteral("activity.run");
    return QStringLiteral("activity.default");
}

QString truncateActivityText(const QString &text, int limit)
{
    if (limit <= 0 || text.size() <= limit)
        return text;
    return text.left(limit) + QStringLiteral("…");
}

bool ActivityThrottle::allow(const QString &agentKey, const QString &label, qint64 nowMs)
{
    const auto it = m_lastByAgent.constFind(agentKey);
    if (it != m_lastByAgent.constEnd()) {
        if (it->label == label && nowMs - it->atMs < kSameLabelIntervalMs)
            return false;
        if (nowMs - it->atMs < kAgentMinIntervalMs)
            return false;
    }
    if (m_globalLastMs >= 0 && nowMs - m_globalLastMs < kGlobalMinIntervalMs)
        return false;
    m_lastByAgent.insert(agentKey, LastEntry{label, nowMs});
    m_globalLastMs = nowMs;
    return true;
}

void ActivityThrottle::clear()
{
    m_lastByAgent.clear();
    m_globalLastMs = -1;
}

}  // namespace pet::agentlink
