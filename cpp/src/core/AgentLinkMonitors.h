#pragma once

/// Agent 联动三个内置监视器（M4-T35，移植自旧版 `pet/agent_link/__init__.py`）：
/// - Claude Code：通过 ~/.claude/settings.json 注入官方 hooks，事件写入
///   `<dataDir>/agent-events/claude.jsonl`；**写入外部配置前必须弹窗征得同意**，
///   关闭联动时只移除本桌宠标记（x-dsh-pet）的条目；
/// - Cursor：只读扫描 `~/.cursor/projects/**/agent-transcripts/*.jsonl`
///   （24h 内、最多 50 个、30s 目录发现降频），同时兼容统一事件协议 JSONL；
/// - OpenCode：只读本地 SQLite `~/.local/share/opencode/opencode.db` 的 event 表
///   （rowid 增量，首次启动跳到末尾不回放历史，过滤子代理会话），同时兼容统一 JSONL。
///
/// 三者解析后的状态统一归一为 idle/thinking/working/attention/sleeping/error，
/// 由 AgentEventMonitor 转发给 AppController::onAgentStateChanged 呈现气泡。
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace pet::agentlink {

/// Cursor agent-transcripts 行 → 统一状态（未知行返回空串，绝不默认 working）。
QString cursorLineState(const QJsonObject &record);
/// Cursor transcript 行 → 工具名（assistant 的 tool_use 块 name）。
QString cursorLineTool(const QJsonObject &record);
/// OpenCode SQLite event 表 (type, data JSON) → 统一状态。
QString opencodeEventState(const QString &eventType, const QString &dataJson);
/// OpenCode event 表 → 工具名（message.part.updated 且 part.type==tool）。
QString opencodeEventTool(const QString &eventType, const QString &dataJson);

/// Claude Code 官方 hooks 的注入/卸载（原子写，只动带本桌宠标记的条目）。
class ClaudeHooks {
public:
    static constexpr const char *kHookFlag = "x-dsh-pet";
    static constexpr const char *kHookMarker = "claude_event_hook";
    static const QStringList &hookEvents();

    static QString defaultSettingsPath();
    static QString hookScriptPath(const QString &eventsDir);
    static bool isOurHookEntry(const QJsonValue &entry);
    /// 落地事件写入脚本（Windows PowerShell / 其它平台 Python），升级时覆盖旧版。
    static bool ensureHookScript(const QString &eventsDir);
    /// 注入 hooks；settingsPath 为空时取 ~/.claude/settings.json。
    static bool installHooks(const QString &eventsDir, const QString &settingsPath = {});
    /// 卸载本桌宠注入的 hooks；settingsPath 为空时取 ~/.claude/settings.json。
    static bool uninstallHooks(const QString &settingsPath = {});
};

/// 内置三监视器的生命周期与轮询（由 AgentEventMonitor 按 1.5s 驱动）。
class BuiltinAgentMonitors : public QObject {
    Q_OBJECT
public:
    explicit BuiltinAgentMonitors(const QString &dataDir, const QString &homeDir = {},
                                  QObject *parent = nullptr);

    /// 按 agent_link 开关启停内置源（不触碰外部 hooks 配置；安装/卸载由上层弹窗后调用）。
    void applyConfig(const QJsonObject &agentLink);
    /// 轮询一次（由 AgentEventMonitor::poll 定时调用）。
    void poll();
    bool hasActive() const { return m_claude || m_cursor || m_opencode; }
    /// 仅测试用：覆盖 Cursor 目录发现降频（默认 30s）。
    void setCursorScanIntervalMs(qint64 ms) { m_cursorScanIntervalMs = ms; }

    static QString eventsDirFor(const QString &dataDir);
    static QString cursorBaseFor(const QString &homeDir);
    static QString openCodeDbFor(const QString &homeDir);

signals:
    void stateChanged(const QString &agentKey, const QString &agentName, const QString &state,
                      const QString &tool, const QString &eventName);
    /// 统一事件通道原始记录（M4-T60：模型可用性追踪消费）。
    void recordObserved(const QString &key, const QJsonObject &record);

private:
    struct FileCursor {
        qint64 offset = 0;
        QByteArray pending;
    };
    struct DbCursor {
        qint64 lastRowid = 0;
        bool ready = false;
    };
    void tailFile(const QString &path, FileCursor &cursor,
                  const std::function<void(const QJsonObject &)> &onRecord);
    void pollUnified(const QString &key, const QString &name, FileCursor &cursor);
    void pollCursorTranscripts();
    void pollOpenCodeDb();
    void emitState(const QString &key, const QString &name, const QString &state,
                   const QString &tool = {}, const QString &eventName = {});

    QString m_dataDir;
    QString m_homeDir;
    QString m_eventsDir;
    bool m_claude = false;
    bool m_cursor = false;
    bool m_opencode = false;
    FileCursor m_claudeUnified;
    FileCursor m_cursorUnified;
    FileCursor m_opencodeUnified;
    QHash<QString, FileCursor> m_cursorTailers;
    qint64 m_lastCursorScanMs = 0;
    qint64 m_cursorScanIntervalMs = 30 * 1000LL;
    DbCursor m_opencodeDb;
};

}  // namespace pet::agentlink
