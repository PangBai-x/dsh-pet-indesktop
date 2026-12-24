#include "core/AgentLink.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace pet::agentlink {

namespace {

constexpr int kCustomAgentMax = 8;

const QStringList &builtinKeys()
{
    static const QStringList keys = {QStringLiteral("dsh"), QStringLiteral("claude"),
                                     QStringLiteral("cursor"), QStringLiteral("opencode")};
    return keys;
}

/// 旧版 `_AGENT_LINK_REMOVED_KEYS`：减法/退役键，读入即丢弃。
const QStringList &retiredKeys()
{
    static const QStringList keys = {
        QStringLiteral("report_gates"), QStringLiteral("notify_state"),
        QStringLiteral("notify_activity"), QStringLiteral("notify_approval"),
        QStringLiteral("notify_done"), QStringLiteral("notify_exec_failed"),
        QStringLiteral("report_probability"), QStringLiteral("stuck_detect"),
        QStringLiteral("stuck_worried_threshold"), QStringLiteral("stuck_intervene_threshold"),
        QStringLiteral("stuck_window_seconds"), QStringLiteral("stuck_cooldown_seconds"),
        QStringLiteral("stuck_reminder_text"), QStringLiteral("pattern_detect"),
        QStringLiteral("pattern_w6_control"), QStringLiteral("pattern_w10_warn"),
        QStringLiteral("pattern_w10_control"), QStringLiteral("pattern_macro_w6_explore"),
        QStringLiteral("pattern_macro_w6_action"), QStringLiteral("pattern_macro_w10_explore"),
        QStringLiteral("pattern_macro_w10_action"), QStringLiteral("pattern_min_steps_between"),
        QStringLiteral("pattern_cooldown_seconds"), QStringLiteral("exploration_watchdog_enabled"),
        QStringLiteral("exploration_watchdog_warning_threshold"),
        QStringLiteral("exploration_watchdog_control_threshold"),
        QStringLiteral("exploration_watchdog_cooldown_steps"),
        QStringLiteral("exploration_watchdog_early_grace_minutes"),
        QStringLiteral("exploration_watchdog_long_run_minutes"),
        QStringLiteral("exploration_watchdog_long_think_seconds"),
        QStringLiteral("sound_enabled"), QStringLiteral("sound_start_enabled"),
        QStringLiteral("sound_done_enabled"), QStringLiteral("sound_error_enabled"),
        QStringLiteral("sound_start_path"), QStringLiteral("sound_done_path"),
        QStringLiteral("sound_error_path"), QStringLiteral("sound_volume"),
        QStringLiteral("sound_cooldown_seconds"),
    };
    return keys;
}

QJsonArray cleanCustomAgents(const QJsonValue &raw, bool *changed = nullptr)
{
    QJsonArray result;
    if (!raw.isArray())
        return result;
    static const QRegularExpression keyPattern(
        QStringLiteral("^[a-z0-9][a-z0-9_-]{0,31}$"));
    QStringList seen;
    for (const QJsonValue &itemValue : raw.toArray()) {
        if (result.size() >= kCustomAgentMax)
            break;
        if (!itemValue.isObject())
            continue;
        const QJsonObject item = itemValue.toObject();
        const QString key = item.value(QStringLiteral("key")).toString().trimmed().toLower();
        if (!keyPattern.match(key).hasMatch())
            continue;
        if (builtinKeys().contains(key) || seen.contains(key))
            continue;
        const QString path = item.value(QStringLiteral("path")).toString().trimmed().left(500);
        if (path.isEmpty())
            continue;
        QString name = item.value(QStringLiteral("name")).toString().trimmed().left(50);
        if (name.isEmpty())
            name = key;
        seen.append(key);
        QJsonObject cleaned;
        cleaned.insert(QStringLiteral("key"), key);
        cleaned.insert(QStringLiteral("name"), name);
        cleaned.insert(QStringLiteral("path"), path);
        result.append(cleaned);
    }
    if (changed != nullptr)
        *changed = true;
    return result;
}

QString expandHome(const QString &path)
{
    const QString trimmed = path.trimmed();
    if (trimmed == QLatin1String("~"))
        return QDir::homePath();
    if (trimmed.startsWith(QLatin1String("~/")))
        return QDir::homePath() + trimmed.mid(1);
    if (trimmed.startsWith(QLatin1String("~\\")))
        return QDir::homePath() + QLatin1Char('/') + trimmed.mid(2);
    return trimmed;
}

}  // namespace

QJsonObject cleanAgentLink(const QJsonValue &raw)
{
    QJsonObject out = raw.isObject() ? raw.toObject() : QJsonObject();
    // 四内置开关：缺省 false（旧版 defaults 全 False）。
    for (const QString &key : builtinKeys()) {
        out.insert(key, raw.isObject() && out.contains(key) ? out.value(key).toBool() : false);
    }
    bool changed = false;
    out.insert(QStringLiteral("custom_agents"),
               cleanCustomAgents(out.value(QStringLiteral("custom_agents")), &changed));
    for (const QString &dead : retiredKeys())
        out.remove(dead);
    return out;
}

bool agentLinkFlag(const QJsonObject &agentLink, const QString &key)
{
    return agentLink.value(key).toBool(false);
}

bool busyAgentOwnsProcess(const QJsonObject &agentLink,
                          const QHash<QString, QString> &lastStates,
                          const QString &processName, const QString &title)
{
    const QString process = processName.trimmed().toLower();
    const QString windowTitle = title.trimmed().toLower();
    const auto busy = [&lastStates](const QString &agentKey) {
        const QString state = lastStates.value(agentKey);
        return state == QLatin1String("working") || state == QLatin1String("thinking");
    };
    // opencode / cursor：独立桌面进程，按进程名识别（配置开关 ∧ 该 Agent 正忙）。
    if (!process.isEmpty()) {
        if (process == QLatin1String("opencode.exe")
            && agentLinkFlag(agentLink, QStringLiteral("opencode"))
            && busy(QStringLiteral("opencode")))
            return true;
        if (process == QLatin1String("cursor.exe")
            && agentLinkFlag(agentLink, QStringLiteral("cursor"))
            && busy(QStringLiteral("cursor")))
            return true;
    }
    // dsh 跑在浏览器/应用窗口里，按窗口标题识别；claude 在终端里标题不可控，不映射。
    if (!windowTitle.isEmpty() && windowTitle.contains(QStringLiteral("deepseek harness"))
        && agentLinkFlag(agentLink, QStringLiteral("dsh"))
        && busy(QStringLiteral("dsh")))
        return true;
    return false;
}

QList<CustomAgent> customAgents(const QJsonObject &agentLink)
{
    QList<CustomAgent> agents;
    const QJsonArray array = agentLink.value(QStringLiteral("custom_agents")).toArray();
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const QJsonObject item = value.toObject();
        CustomAgent agent;
        agent.key = item.value(QStringLiteral("key")).toString().trimmed().toLower();
        agent.name = item.value(QStringLiteral("name")).toString().trimmed();
        if (agent.name.isEmpty())
            agent.name = agent.key;
        agent.path = item.value(QStringLiteral("path")).toString().trimmed();
        if (!agent.key.isEmpty() && !agent.path.isEmpty())
            agents.append(agent);
    }
    return agents;
}

QString normalizeEventState(const QString &eventName, const QString &explicitState)
{
    static const QSet<QString> valid = {QStringLiteral("idle"), QStringLiteral("thinking"),
                                        QStringLiteral("working"), QStringLiteral("attention"),
                                        QStringLiteral("sleeping"), QStringLiteral("error")};
    if (!explicitState.isEmpty() && valid.contains(explicitState))
        return explicitState;
    static const QHash<QString, QString> mapping = {
        {QStringLiteral("SessionStart"), QStringLiteral("idle")},
        {QStringLiteral("SessionEnd"), QStringLiteral("idle")},
        {QStringLiteral("UserPromptSubmit"), QStringLiteral("thinking")},
        {QStringLiteral("thinking"), QStringLiteral("thinking")},
        {QStringLiteral("PreToolUse"), QStringLiteral("working")},
        {QStringLiteral("PostToolUse"), QStringLiteral("working")},
        {QStringLiteral("PostToolUseFailure"), QStringLiteral("error")},
        {QStringLiteral("Stop"), QStringLiteral("attention")},
        {QStringLiteral("StopFailure"), QStringLiteral("error")},
        {QStringLiteral("SubagentStop"), QStringLiteral("attention")},
        {QStringLiteral("error"), QStringLiteral("error")},
        {QStringLiteral("idle"), QStringLiteral("idle")},
    };
    return mapping.value(eventName);
}

QString bridgeDirFor(const QString &dataDir)
{
    if (dataDir.trimmed().isEmpty())
        return {};
    const QString parent = QFileInfo(dataDir).absolutePath();
    return QDir(parent).filePath(QStringLiteral("dsh-pet-bridge"));
}

AgentEventMonitor::AgentEventMonitor(const QString &dataDir, QObject *parent)
    : QObject(parent), m_dataDir(dataDir), m_builtins(dataDir)
{
    m_timer.setInterval(kPollIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, &AgentEventMonitor::poll);
    connect(&m_builtins, &BuiltinAgentMonitors::stateChanged,
            this, &AgentEventMonitor::stateChanged);
    connect(&m_builtins, &BuiltinAgentMonitors::recordObserved,
            this, &AgentEventMonitor::recordObserved);
}

void AgentEventMonitor::applyConfig(const QJsonObject &agentLink)
{
    m_watches.clear();
    m_converger.reset();
    m_dshEnabled = agentLinkFlag(agentLink, QStringLiteral("dsh"));
    m_builtins.applyConfig(agentLink);
    if (m_dshEnabled) {
        Watch watch;
        watch.agentKey = QStringLiteral("dsh");
        watch.agentName = QStringLiteral("DSH");
        watch.isDir = true;
        watch.path = bridgeDirFor(m_dataDir);
        // 已存在的写者文件：游标落末尾（不回放历史）
        const QFileInfo dirInfo(watch.path);
        if (dirInfo.exists() && dirInfo.isDir()) {
            const QStringList files = QDir(watch.path).entryList(
                {QStringLiteral("dsh*.jsonl")}, QDir::Files, QDir::Name);
            for (const QString &name : files) {
                FileCursor cursor;
                cursor.offset = QFileInfo(QDir(watch.path).filePath(name)).size();
                cursor.initialized = true;
                watch.cursors.insert(QDir(watch.path).filePath(name), cursor);
            }
        }
        m_watches.append(watch);
        m_converger.setOnline(true);  // 在线基线（Idle）；输出不呈现
    }
    for (const CustomAgent &agent : customAgents(agentLink)) {
        Watch watch;
        watch.agentKey = agent.key;
        watch.agentName = agent.name;
        watch.isDir = false;
        watch.path = expandHome(agent.path);
        const QFileInfo info(watch.path);
        if (info.exists()) {
            FileCursor cursor;
            cursor.offset = info.size();
            cursor.initialized = true;
            watch.cursors.insert(watch.path, cursor);
        }
        m_watches.append(watch);
    }
}

void AgentEventMonitor::start()
{
    if (m_active)
        return;
    m_active = true;
    m_timer.start();
}

void AgentEventMonitor::stop()
{
    m_active = false;
    m_timer.stop();
}

void AgentEventMonitor::pollNow()
{
    poll();
}

void AgentEventMonitor::poll()
{
    m_builtins.poll();
    for (Watch &watch : m_watches)
        scanWatch(watch);
    if (m_dshEnabled) {
        const QList<ConvergerOutput> outputs = m_converger.tick();
        for (const ConvergerOutput &output : outputs) {
            if (output.kind != QLatin1String("state"))
                continue;
            if (output.from.isEmpty() && output.to == QLatin1String("idle"))
                continue;  // 基线边沿不呈现
            QString state;
            QString eventName = output.to;
            if (output.to == QLatin1String("thinking")) {
                state = QStringLiteral("thinking");
            } else if (output.to == QLatin1String("working")) {
                state = QStringLiteral("working");
            } else if (output.to == QLatin1String("waiting_approval")) {
                state = QStringLiteral("attention");
                eventName = QStringLiteral("approval");
            } else if (output.to == QLatin1String("waiting_question")) {
                state = QStringLiteral("attention");
                eventName = QStringLiteral("question");
            } else if (output.to == QLatin1String("success")) {
                state = QStringLiteral("idle");
                eventName = QStringLiteral("success");
            } else if (output.to == QLatin1String("error")) {
                state = QStringLiteral("error");
            } else if (output.to == QLatin1String("idle")) {
                state = QStringLiteral("idle");
            } else {
                continue;  // offline 等不呈现
            }
            emit stateChanged(QStringLiteral("dsh"), QStringLiteral("DSH"), state, QString(),
                              eventName);
        }
    }
}

void AgentEventMonitor::scanWatch(Watch &watch)
{
    if (watch.isDir) {
        const QFileInfo dirInfo(watch.path);
        if (!dirInfo.exists() || !dirInfo.isDir())
            return;
        const QStringList files = QDir(watch.path).entryList(
            {QStringLiteral("dsh*.jsonl")}, QDir::Files, QDir::Name);
        for (const QString &name : files) {
            const QString filePath = QDir(watch.path).filePath(name);
            auto it = watch.cursors.find(filePath);
            if (it == watch.cursors.end()) {
                FileCursor cursor;
                cursor.offset = QFileInfo(filePath).size();  // 新发现文件：跳过历史
                cursor.initialized = true;
                it = watch.cursors.insert(filePath, cursor);
            }
            readFile(watch, filePath, it.value());
        }
        return;
    }
    const QFileInfo info(watch.path);
    if (!info.exists() || !info.isFile())
        return;
    auto it = watch.cursors.find(watch.path);
    if (it == watch.cursors.end()) {
        FileCursor cursor;
        cursor.offset = info.size();  // 后出现的文件：同样跳过已有内容（backfill 防护）
        cursor.initialized = true;
        it = watch.cursors.insert(watch.path, cursor);
    }
    readFile(watch, watch.path, it.value());
}

void AgentEventMonitor::readFile(Watch &watch, const QString &filePath, FileCursor &cursor)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const qint64 size = file.size();
    if (size < cursor.offset) {
        // 文件被截断/轮转替换：从新内容读起
        cursor.offset = 0;
        cursor.pending.clear();
    }
    if (size == cursor.offset)
        return;
    if (!file.seek(cursor.offset))
        return;
    const QByteArray chunk = file.read(kReadLimitBytes);
    if (chunk.isEmpty())
        return;
    cursor.offset += chunk.size();
    cursor.pending += chunk;
    const QString owner = QFileInfo(filePath).fileName();
    int start = 0;
    int newline = -1;
    while ((newline = cursor.pending.indexOf('\n', start)) >= 0) {
        QByteArray line = cursor.pending.mid(start, newline - start);
        start = newline + 1;
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.startsWith("\xEF\xBB\xBF"))
            line.remove(0, 3);  // 写方 UTF-8 BOM（PowerShell 常见）
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        QJsonParseError error{};
        const QJsonDocument document = QJsonDocument::fromJson(line, &error);
        if (error.error != QJsonParseError::NoError || !document.isObject())
            continue;
        handleRecord(watch, owner, document.object());
    }
    if (start > 0)
        cursor.pending.remove(0, start);
    if (cursor.pending.size() > 1024 * 1024)
        cursor.pending.clear();  // 防御：超长无换行垃圾不无限累积
}

void AgentEventMonitor::handleRecord(const Watch &watch, const QString &owner,
                                     const QJsonObject &record)
{
    emit recordObserved(watch.agentKey, record);
    if (watch.agentKey == QLatin1String("dsh")) {
        QString tool = record.value(QStringLiteral("tool")).toString().trimmed();
        if (tool.isEmpty()) {
            tool = record.value(QStringLiteral("data"))
                       .toObject()
                       .value(QStringLiteral("tool"))
                       .toString()
                       .trimmed();
        }
        const QList<ConvergerOutput> outputs = m_converger.handleRecord(record, owner);
        for (const ConvergerOutput &output : outputs) {
            if (output.kind != QLatin1String("state"))
                continue;
            if (output.from.isEmpty() && output.to == QLatin1String("idle"))
                continue;
            QString state;
            QString eventName = output.to;
            if (output.to == QLatin1String("thinking")) {
                state = QStringLiteral("thinking");
            } else if (output.to == QLatin1String("working")) {
                state = QStringLiteral("working");
            } else if (output.to == QLatin1String("waiting_approval")) {
                state = QStringLiteral("attention");
                eventName = QStringLiteral("approval");
            } else if (output.to == QLatin1String("waiting_question")) {
                state = QStringLiteral("attention");
                eventName = QStringLiteral("question");
            } else if (output.to == QLatin1String("success")) {
                state = QStringLiteral("idle");
                eventName = QStringLiteral("success");
            } else if (output.to == QLatin1String("error")) {
                state = QStringLiteral("error");
            } else if (output.to == QLatin1String("idle")) {
                state = QStringLiteral("idle");
            } else {
                continue;
            }
            emit stateChanged(watch.agentKey, watch.agentName, state, tool, eventName);
        }
        return;
    }
    QString eventName = record.value(QStringLiteral("event")).toString().trimmed();
    if (eventName.isEmpty())
        eventName = record.value(QStringLiteral("type")).toString().trimmed();
    const QString explicitState = record.value(QStringLiteral("state")).toString().trimmed();
    const QString state = normalizeEventState(eventName, explicitState);
    if (state.isEmpty())
        return;
    const QString tool = record.value(QStringLiteral("tool")).toString().trimmed();
    emit stateChanged(watch.agentKey, watch.agentName, state, tool, eventName);
}

}  // namespace pet::agentlink
