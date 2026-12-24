#include "core/AgentLinkMonitors.h"

#include "core/AgentLink.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QVariant>

#include <algorithm>

namespace pet::agentlink {

namespace {

constexpr int kReadLimitBytes = 64 * 1024;
constexpr int kMaxCursorFiles = 50;
constexpr qint64 kCursorFreshMs = 24 * 60 * 60 * 1000LL;
constexpr qint64 kCursorScanIntervalMs = 30 * 1000LL;
constexpr int kOpenCodeBatchLimit = 200;

QString joinPath(const QString &dir, const QString &relative)
{
    return QDir(dir).filePath(relative);
}

QJsonObject objectOrEmpty(const QJsonValue &value)
{
    return value.isObject() ? value.toObject() : QJsonObject();
}

}  // namespace

QString cursorLineState(const QJsonObject &record)
{
    const QString explicitState = record.value(QStringLiteral("state")).toString().trimmed();
    if (!explicitState.isEmpty())
        return normalizeEventState(QString(), explicitState);
    const QString role = record.value(QStringLiteral("role")).toString().trimmed().toLower();
    if (role == QLatin1String("user"))
        return QStringLiteral("thinking");
    if (role == QLatin1String("assistant")) {
        const QJsonValue message = record.value(QStringLiteral("message"));
        const QJsonArray content = message.isObject()
                                       ? message.toObject().value(QStringLiteral("content")).toArray()
                                       : record.value(QStringLiteral("content")).toArray();
        for (const QJsonValue &block : content) {
            if (objectOrEmpty(block).value(QStringLiteral("type")).toString()
                == QLatin1String("tool_use"))
                return QStringLiteral("working");
        }
        return QStringLiteral("idle");
    }
    QString event = record.value(QStringLiteral("type")).toString().trimmed();
    if (event.isEmpty())
        event = record.value(QStringLiteral("event")).toString().trimmed();
    return normalizeEventState(event);
}

QString cursorLineTool(const QJsonObject &record)
{
    if (record.value(QStringLiteral("role")).toString().trimmed().toLower()
        != QLatin1String("assistant"))
        return {};
    const QJsonValue message = record.value(QStringLiteral("message"));
    const QJsonArray content = message.isObject()
                                   ? message.toObject().value(QStringLiteral("content")).toArray()
                                   : record.value(QStringLiteral("content")).toArray();
    for (const QJsonValue &block : content) {
        const QJsonObject obj = objectOrEmpty(block);
        if (obj.value(QStringLiteral("type")).toString() == QLatin1String("tool_use"))
            return obj.value(QStringLiteral("name")).toString().trimmed();
    }
    return {};
}

QString opencodeEventState(const QString &eventType, const QString &dataJson)
{
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(dataJson.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    const QJsonObject data = doc.object();
    if (eventType.startsWith(QLatin1String("message.updated"))) {
        const QString role = objectOrEmpty(data.value(QStringLiteral("info")))
                                 .value(QStringLiteral("role")).toString().trimmed();
        return role == QLatin1String("user") ? QStringLiteral("thinking") : QString();
    }
    if (eventType.startsWith(QLatin1String("message.part.updated"))) {
        const QJsonObject part = objectOrEmpty(data.value(QStringLiteral("part")));
        const QString partType = part.value(QStringLiteral("type")).toString().trimmed();
        if (partType == QLatin1String("step-finish")
            && part.value(QStringLiteral("reason")).toString().trimmed()
                   == QLatin1String("tool-calls"))
            return {};
        if (partType == QLatin1String("step-start"))
            return QStringLiteral("working");
        if (partType == QLatin1String("reasoning"))
            return QStringLiteral("thinking");
        if (partType == QLatin1String("step-finish"))
            return QStringLiteral("idle");
        return {};
    }
    if (eventType.startsWith(QLatin1String("session.created")))
        return QStringLiteral("idle");
    return {};
}

QString opencodeEventTool(const QString &eventType, const QString &dataJson)
{
    if (!eventType.startsWith(QLatin1String("message.part.updated")))
        return {};
    const QJsonObject data = objectOrEmpty(QJsonDocument::fromJson(dataJson.toUtf8()).object());
    const QJsonObject part = objectOrEmpty(data.value(QStringLiteral("part")));
    if (part.value(QStringLiteral("type")).toString().trimmed() != QLatin1String("tool"))
        return {};
    return part.value(QStringLiteral("tool")).toString().trimmed();
}

const QStringList &ClaudeHooks::hookEvents()
{
    static const QStringList events = {
        QStringLiteral("PreToolUse"), QStringLiteral("PostToolUse"),
        QStringLiteral("PostToolUseFailure"), QStringLiteral("Stop"),
        QStringLiteral("SessionStart"), QStringLiteral("UserPromptSubmit"),
    };
    return events;
}

QString ClaudeHooks::defaultSettingsPath()
{
    return joinPath(QDir::homePath(), QStringLiteral(".claude/settings.json"));
}

QString ClaudeHooks::hookScriptPath(const QString &eventsDir)
{
#ifdef Q_OS_WIN
    return joinPath(eventsDir, QStringLiteral("claude_event_hook.ps1"));
#else
    return joinPath(eventsDir, QStringLiteral("claude_event_hook.py"));
#endif
}

bool ClaudeHooks::isOurHookEntry(const QJsonValue &entry)
{
    if (!entry.isObject())
        return false;
    const QJsonObject obj = entry.toObject();
    if (obj.value(QLatin1String(kHookFlag)).toBool(false))
        return true;
    const QJsonArray hooks = obj.value(QStringLiteral("hooks")).toArray();
    for (const QJsonValue &hook : hooks) {
        const QString command = objectOrEmpty(hook).value(QStringLiteral("command")).toString();
        if (command.contains(QLatin1String("claude_event_hook.ps1"))
            || command.contains(QLatin1String("claude_event_hook.py")))
            return true;
    }
    return false;
}

bool ClaudeHooks::ensureHookScript(const QString &eventsDir)
{
    QDir().mkpath(eventsDir);
    const QString scriptPath = hookScriptPath(eventsDir);
#ifdef Q_OS_WIN
    // PowerShell 脚本：不依赖 Python 环境，打包版同样可用；stdin 未重定向时跳过绝不阻塞。
    const QString script = QStringLiteral(
        "param([string]$EventName = 'unknown')\n"
        "$tool = ''\n"
        "if ([Console]::IsInputRedirected) {\n"
        "  try {\n"
        "    $raw = [Console]::In.ReadToEnd()\n"
        "    if ($raw) { $j = $raw | ConvertFrom-Json -ErrorAction Stop; if ($j.tool_name) { $tool = [string]$j.tool_name } }\n"
        "  } catch {}\n"
        "}\n"
        "$file = Join-Path $PSScriptRoot 'claude.jsonl'\n"
        "$rec = [ordered]@{ ts = [DateTimeOffset]::Now.ToUnixTimeMilliseconds() / 1000.0; agent = 'claude'; event = $EventName }\n"
        "if ($tool) { $rec['tool'] = $tool }\n"
        "Add-Content -Path $file -Value ($rec | ConvertTo-Json -Compress) -Encoding UTF8\n");
#else
    const QString script = QStringLiteral(
        "import json, sys, time\n"
        "from pathlib import Path\n"
        "event = sys.argv[1] if len(sys.argv) > 1 else 'unknown'\n"
        "tool = ''\n"
        "try:\n"
        "    if not sys.stdin.isatty():\n"
        "        raw = sys.stdin.read()\n"
        "        if raw.strip():\n"
        "            tool = str(json.loads(raw).get('tool_name') or '')\n"
        "except Exception:\n"
        "    pass\n"
        "out = Path(__file__).with_name('claude.jsonl')\n"
        "rec = {'ts': time.time(), 'agent': 'claude', 'event': event}\n"
        "if tool:\n"
        "    rec['tool'] = tool\n"
        "with out.open('a', encoding='utf-8') as f:\n"
        "    f.write(json.dumps(rec, ensure_ascii=False) + '\\n')\n");
#endif
    QSaveFile file(scriptPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(script.toUtf8());
    return file.commit();
}

bool ClaudeHooks::installHooks(const QString &eventsDir, const QString &settingsPathArg)
{
    const QString settingsPath = settingsPathArg.isEmpty() ? defaultSettingsPath() : settingsPathArg;
    if (!ensureHookScript(eventsDir))
        return false;
    QDir().mkpath(QFileInfo(settingsPath).absolutePath());
    QJsonObject data;
    if (QFileInfo::exists(settingsPath)) {
        QFile file(settingsPath);
        if (!file.open(QIODevice::ReadOnly))
            return false;
        QJsonParseError error{};
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
        if (error.error != QJsonParseError::NoError || !doc.isObject())
            return false;  // 解析失败：绝不覆盖用户已有配置
        data = doc.object();
    }
    QJsonObject hooks = objectOrEmpty(data.value(QStringLiteral("hooks")));
    const QString script = hookScriptPath(eventsDir);
#ifdef Q_OS_WIN
    const QString cmdTmpl = QStringLiteral(
        "powershell -NoProfile -ExecutionPolicy Bypass -File \"{script}\" {event}");
#else
    const QString cmdTmpl = QStringLiteral("\"python3\" \"{script}\" {event}");
#endif
    for (const QString &hookName : hookEvents()) {
        QJsonArray kept;
        const QJsonArray existing = hooks.value(hookName).toArray();
        for (const QJsonValue &item : existing) {
            if (!isOurHookEntry(item))
                kept.append(item);
        }
        QString command = cmdTmpl;
        command.replace(QStringLiteral("{script}"), script)
               .replace(QStringLiteral("{event}"), hookName);
        QJsonObject entry;
        entry.insert(QStringLiteral("matcher"), QString());
        QJsonObject hook;
        hook.insert(QStringLiteral("type"), QStringLiteral("command"));
        hook.insert(QStringLiteral("command"), command);
        entry.insert(QStringLiteral("hooks"), QJsonArray{hook});
        entry.insert(QLatin1String(kHookFlag), true);
        kept.append(entry);
        hooks.insert(hookName, kept);
    }
    data.insert(QStringLiteral("hooks"), hooks);
    QSaveFile out(settingsPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    out.write(QJsonDocument(data).toJson(QJsonDocument::Indented));
    return out.commit();
}

bool ClaudeHooks::uninstallHooks(const QString &settingsPathArg)
{
    const QString settingsPath = settingsPathArg.isEmpty() ? defaultSettingsPath() : settingsPathArg;
    if (!QFileInfo::exists(settingsPath))
        return true;
    QFile file(settingsPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    file.close();
    if (error.error != QJsonParseError::NoError || !doc.isObject())
        return true;
    QJsonObject data = doc.object();
    QJsonObject hooks = objectOrEmpty(data.value(QStringLiteral("hooks")));
    for (const QString &hookName : hooks.keys()) {
        QJsonArray kept;
        for (const QJsonValue &item : hooks.value(hookName).toArray()) {
            if (!isOurHookEntry(item))
                kept.append(item);
        }
        if (!kept.isEmpty())
            hooks.insert(hookName, kept);
        else
            hooks.remove(hookName);
    }
    data.insert(QStringLiteral("hooks"), hooks);
    QSaveFile out(settingsPath);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    out.write(QJsonDocument(data).toJson(QJsonDocument::Indented));
    return out.commit();
}

QString BuiltinAgentMonitors::eventsDirFor(const QString &dataDir)
{
    return dataDir.trimmed().isEmpty() ? QString() : joinPath(dataDir, QStringLiteral("agent-events"));
}

QString BuiltinAgentMonitors::cursorBaseFor(const QString &homeDir)
{
    return joinPath(homeDir, QStringLiteral(".cursor/projects"));
}

QString BuiltinAgentMonitors::openCodeDbFor(const QString &homeDir)
{
    return joinPath(homeDir, QStringLiteral(".local/share/opencode/opencode.db"));
}

BuiltinAgentMonitors::BuiltinAgentMonitors(const QString &dataDir, const QString &homeDir,
                                           QObject *parent)
    : QObject(parent), m_dataDir(dataDir),
      m_homeDir(homeDir.isEmpty() ? QDir::homePath() : homeDir),
      m_eventsDir(eventsDirFor(dataDir))
{
}

void BuiltinAgentMonitors::applyConfig(const QJsonObject &agentLink)
{
    m_claude = agentLinkFlag(agentLink, QStringLiteral("claude"));
    m_cursor = agentLinkFlag(agentLink, QStringLiteral("cursor"));
    m_opencode = agentLinkFlag(agentLink, QStringLiteral("opencode"));
    m_claudeUnified = FileCursor{};
    m_cursorUnified = FileCursor{};
    m_opencodeUnified = FileCursor{};
    m_cursorTailers.clear();
    m_lastCursorScanMs = 0;
    m_opencodeDb = DbCursor{};
}

void BuiltinAgentMonitors::emitState(const QString &key, const QString &name, const QString &state,
                                     const QString &tool, const QString &eventName)
{
    if (state.isEmpty())
        return;
    emit stateChanged(key, name, state, tool, eventName);
}

void BuiltinAgentMonitors::tailFile(const QString &path, FileCursor &cursor,
                                    const std::function<void(const QJsonObject &)> &onRecord)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    const qint64 size = file.size();
    if (!cursor.offset) {
        // 首次发现的文件从末尾起读，不回放历史；cursor.offset==0 亦用作未初始化哨兵。
        cursor.offset = size;
        cursor.pending.clear();
        return;
    }
    if (size < cursor.offset) {
        cursor.offset = 0;
        cursor.pending.clear();
        return;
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
    int start = 0;
    int newline = -1;
    while ((newline = cursor.pending.indexOf('\n', start)) >= 0) {
        QByteArray line = cursor.pending.mid(start, newline - start);
        start = newline + 1;
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.startsWith("\xEF\xBB\xBF"))
            line.remove(0, 3);
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        QJsonParseError error{};
        const QJsonDocument doc = QJsonDocument::fromJson(line, &error);
        if (error.error == QJsonParseError::NoError && doc.isObject())
            onRecord(doc.object());
    }
    if (start > 0)
        cursor.pending.remove(0, start);
    if (cursor.pending.size() > 1024 * 1024)
        cursor.pending.clear();
}

void BuiltinAgentMonitors::pollUnified(const QString &key, const QString &name,
                                       FileCursor &cursor)
{
    if (m_eventsDir.isEmpty())
        return;
    tailFile(joinPath(m_eventsDir, key + QStringLiteral(".jsonl")), cursor,
             [this, &key, &name](const QJsonObject &record) {
                 emit recordObserved(key, record);
                 QString event = record.value(QStringLiteral("event")).toString().trimmed();
                 if (event.isEmpty())
                     event = record.value(QStringLiteral("type")).toString().trimmed();
                 const QString state = normalizeEventState(
                     event, record.value(QStringLiteral("state")).toString().trimmed());
                 emitState(key, name, state,
                           record.value(QStringLiteral("tool")).toString().trimmed(), event);
             });
}

void BuiltinAgentMonitors::pollCursorTranscripts()
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - m_lastCursorScanMs >= m_cursorScanIntervalMs) {
        m_lastCursorScanMs = nowMs;
        const QString base = cursorBaseFor(m_homeDir);
        QStringList candidates;
        if (QFileInfo(base).isDir()) {
            struct Candidate {
                QString path;
                qint64 mtime;
            };
            QList<Candidate> found;
            QDirIterator it(base, {QStringLiteral("*.jsonl")},
                            QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while (it.hasNext()) {
                const QString path = it.next();
                if (!QDir::fromNativeSeparators(path).contains(
                        QStringLiteral("/agent-transcripts/")))
                    continue;
                const QFileInfo info(path);
                if (!info.exists() || info.lastModified().toMSecsSinceEpoch() < nowMs - kCursorFreshMs)
                    continue;
                found.append({path, info.lastModified().toMSecsSinceEpoch()});
            }
            std::sort(found.begin(), found.end(),
                      [](const Candidate &a, const Candidate &b) { return a.mtime > b.mtime; });
            for (int i = 0; i < found.size() && candidates.size() < kMaxCursorFiles; ++i)
                candidates.append(found.at(i).path);
        }
        for (const QString &stale : m_cursorTailers.keys()) {
            if (!candidates.contains(stale))
                m_cursorTailers.remove(stale);
        }
        for (const QString &path : candidates) {
            if (!m_cursorTailers.contains(path))
                m_cursorTailers.insert(path, FileCursor{});
        }
    }
    for (auto it = m_cursorTailers.begin(); it != m_cursorTailers.end(); ++it) {
        tailFile(it.key(), it.value(), [this](const QJsonObject &record) {
            const QString state = cursorLineState(record);
            emitState(QStringLiteral("cursor"), QStringLiteral("Cursor"), state,
                      cursorLineTool(record),
                      record.value(QStringLiteral("event")).toString().trimmed());
        });
    }
}

void BuiltinAgentMonitors::pollOpenCodeDb()
{
    const QString dbPath = openCodeDbFor(m_homeDir);
    if (!QFileInfo::exists(dbPath))
        return;
    static const QString connName = QStringLiteral("agentlink_opencode_ro");
    QSqlDatabase db = QSqlDatabase::contains(connName)
                          ? QSqlDatabase::database(connName)
                          : QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connName);
    if (!db.isOpen()) {
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        db.setDatabaseName(dbPath);
        if (!db.open())
            return;
    }
    QSqlQuery query(db);
    // rowid 回退即视为库被替换/重建 → 重新 backfill 到末尾；
    // 正常追加 rowid 单调递增，不触发（避免把常规写入误判为换库）。
    if (!query.exec(QStringLiteral("SELECT COALESCE(MAX(rowid), 0) FROM event")))
        return;
    const qint64 maxRowid = query.next() ? query.value(0).toLongLong() : 0;
    if (!m_opencodeDb.ready || maxRowid < m_opencodeDb.lastRowid) {
        m_opencodeDb.lastRowid = maxRowid;
        m_opencodeDb.ready = true;
        return;
    }
    query.prepare(QStringLiteral(
        "SELECT rowid, type, data FROM event WHERE rowid > ? ORDER BY rowid LIMIT %1")
                      .arg(kOpenCodeBatchLimit));
    query.addBindValue(m_opencodeDb.lastRowid);
    if (!query.exec())
        return;

    struct Row {
        qint64 rowid;
        QString type;
        QString data;
    };
    QList<Row> rows;
    QSet<QString> sessionIds;
    while (query.next()) {
        const QString data = query.value(2).toString();
        QJsonParseError error{};
        const QJsonObject obj = QJsonDocument::fromJson(data.toUtf8(), &error).object();
        if (error.error != QJsonParseError::NoError || !obj.contains(QStringLiteral("sessionID")))
            continue;
        const QString sid = obj.value(QStringLiteral("sessionID")).toString().trimmed();
        if (!sid.isEmpty())
            sessionIds.insert(sid);
        rows.append({query.value(0).toLongLong(), query.value(1).toString(), data});
    }
    QHash<QString, bool> rootSessions;
    if (!sessionIds.isEmpty()) {
        QStringList marks;
        QVariantList values;
        for (const QString &sid : sessionIds) {
            marks.append(QStringLiteral("?"));
            values.append(sid);
        }
        QSqlQuery sessionQuery(db);
        sessionQuery.prepare(QStringLiteral("SELECT id, parent_id FROM session WHERE id IN (%1)")
                                 .arg(marks.join(QLatin1Char(','))));
        for (const QVariant &value : values)
            sessionQuery.addBindValue(value);
        if (sessionQuery.exec()) {
            while (sessionQuery.next()) {
                const QString sid = sessionQuery.value(0).toString();
                rootSessions.insert(sid, sessionQuery.value(1).isNull());
            }
        }
    }
    for (const Row &row : rows) {
        m_opencodeDb.lastRowid = qMax(m_opencodeDb.lastRowid, row.rowid);
        QJsonParseError error{};
        const QJsonObject dataObj = QJsonDocument::fromJson(row.data.toUtf8(), &error).object();
        if (error.error != QJsonParseError::NoError)
            continue;
        const QString sid = dataObj.value(QStringLiteral("sessionID")).toString().trimmed();
        if (!sid.isEmpty() && rootSessions.contains(sid) && !rootSessions.value(sid))
            continue;  // 子代理会话：避免与主会话状态互相覆盖
        const QString state = opencodeEventState(row.type, row.data);
        const QString tool = opencodeEventTool(row.type, row.data);
        if (!state.isEmpty())
            emitState(QStringLiteral("opencode"), QStringLiteral("OpenCode"), state, tool);
        else if (!tool.isEmpty())
            emitState(QStringLiteral("opencode"), QStringLiteral("OpenCode"),
                      QStringLiteral("working"), tool);
    }
}

void BuiltinAgentMonitors::poll()
{
    if (m_claude)
        pollUnified(QStringLiteral("claude"), QStringLiteral("Claude Code"), m_claudeUnified);
    if (m_cursor) {
        pollUnified(QStringLiteral("cursor"), QStringLiteral("Cursor"), m_cursorUnified);
        pollCursorTranscripts();
    }
    if (m_opencode) {
        pollUnified(QStringLiteral("opencode"), QStringLiteral("OpenCode"), m_opencodeUnified);
        pollOpenCodeDb();
    }
}

}  // namespace pet::agentlink
