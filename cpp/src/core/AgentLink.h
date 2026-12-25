#pragma once

/// Agent 联动配置与本地事件监视（M4-T22，移植自旧版 `agent_link` 的配置清洗 +
/// 事件总线读方）。
///
/// 本轮范围（诚实边界）：
/// - 配置 `agent_link`：四内置开关 + `custom_agents` 列表清洗（旧版
///   `_clean_agent_link_data` / `_clean_custom_agents` 逐条对齐，退役键读入即丢）；
/// - 事件监视 `AgentEventMonitor`：只读本地 JSONL 事件文件的增量 tail
///   （对齐旧版统一事件协议 §2 与 `ByteOffsetTailer` 关键语义）：
///     * DSH：桥目录 `<dataDir 父目录>/dsh-pet-bridge/dsh*.jsonl`（旧版桥接插件
///       写的目录；多实例分区用文件名作写者归属喂 `DshStateConverger`）；
///     * 自定义 Agent：`agent_link.custom_agents[].path` 指向的统一协议 JSONL；
///     * 不回放历史（首次发现文件从末尾起读）、半行缓冲、单次读取有界 64KB。
/// - 未移植（后续轮）：Claude Code hooks 注入 / Cursor transcript 直读 /
///   OpenCode SQLite 直读、DSH 插件安装卸载与端口探活、交互回写。
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include <optional>

#include "core/AgentLinkDshState.h"
#include "core/AgentLinkMonitors.h"

namespace pet::agentlink {

struct CustomAgent {
    QString key;
    QString name;
    QString path;
};

/// 清洗 `agent_link` 配置块（保留未知的合法附加键；退役键读入即丢）。
QJsonObject cleanAgentLink(const QJsonValue &raw);
/// 读某内置开关（dsh / claude / cursor / opencode）。
bool agentLinkFlag(const QJsonObject &agentLink, const QString &key);
/// 解析 `custom_agents` 列表（清洗后）。
QList<CustomAgent> customAgents(const QJsonObject &agentLink);

/// G2.5 识屏避让（M4-T40，旧版 `AgentLinkManager.busy_agent_owns_process`）：
/// 前台窗口属于「联动开启且正忙（thinking/working）」的 Agent 时返回 true——
/// opencode / cursor 按独立桌面进程名（`opencode.exe` / `cursor.exe`）识别，
/// dsh 按窗口标题（含 `deepseek harness`）识别；claude 在终端里标题不可控，不映射。
/// `lastStates` = 各 Agent 最近一次状态（thinking/working/attention/…）。
bool busyAgentOwnsProcess(const QJsonObject &agentLink,
                          const QHash<QString, QString> &lastStates,
                          const QString &processName, const QString &title = {});

/// 标准统一状态词汇：idle / thinking / working / attention / sleeping / error。
/// 事件名或显式 state → 统一状态；不认识返回空串（忽略，绝不默认 working）。
QString normalizeEventState(const QString &eventName, const QString &explicitState = {});

/// 旧版桥目录：`<dataDir 的父目录>/dsh-pet-bridge`（与旧 Python 版共享路径）。
QString bridgeDirFor(const QString &dataDir);

/// 本地事件文件监视器：定时增量读取 DSH 桥事件与自定义 Agent 事件，
/// 归一为统一状态后发 `stateChanged`。
class AgentEventMonitor : public QObject {
    Q_OBJECT
public:
    explicit AgentEventMonitor(const QString &dataDir, QObject *parent = nullptr);

    /// 按配置（重新）装配监视对象：dsh 开关 + 自定义 Agent 列表。装配时对已存在
    /// 文件从末尾起读（不回放历史）。
    void applyConfig(const QJsonObject &agentLink);
    /// 设置 DSH 在线态（后台端口探测结果）：离线时拒绝消费桥记录、清空写者状态。
    void setDshOnline(bool online);
    bool dshOnline() const { return m_dshOnline; }
    void start();
    void stop();
    bool active() const { return m_active; }
    /// 立刻轮询一次（测试/调试；正常由内部 1.5s 定时器触发）。
    void pollNow();

    static constexpr int kPollIntervalMs = 1500;
    static constexpr int kReadLimitBytes = 64 * 1024;

signals:
    /// state = 统一状态词汇（idle/thinking/working/attention/sleeping/error）；
    /// eventName = 原始事件名或 DSH 态名（approval/question/success/…，可为空）；
    /// tool = 事件里的工具名（可为空）。
    void stateChanged(const QString &agentKey, const QString &agentName, const QString &state,
                      const QString &tool, const QString &eventName, const QString &owner);
    /// 统一事件通道原始记录（M4-T60：模型可用性追踪消费；owner=写者文件名）。
    void recordObserved(const QString &source, const QJsonObject &record,
                        const QString &owner);
    /// 真人消息 = 对话开始（旧版 _on_dsh_converged_user_message 的稳定触发点）。
    void userMessageObserved(const QString &agentKey, const QString &sessionId,
                             const QString &text);
    /// DSH 在线态变化（离线时控制器应清理待定完成确认与常驻提醒）。
    void dshOnlineChanged(bool online);

private:
    struct FileCursor {
        qint64 offset = 0;
        bool initialized = false;
        QByteArray pending;
    };
    struct Watch {
        QString agentKey;
        QString agentName;
        bool isDir = false;
        QString path;  // 文件或目录
        QHash<QString, FileCursor> cursors;  // 文件路径 → 游标
    };

    void poll();
    void scanWatch(Watch &watch);
    void readFile(Watch &watch, const QString &filePath, FileCursor &cursor);
    void handleRecord(const Watch &watch, const QString &owner, const QJsonObject &record);
    void emitDshOutputs(const QList<ConvergerOutput> &outputs);
    void maybeProbeDeadWriters();

    QString m_dataDir;
    QList<Watch> m_watches;
    QTimer m_timer;
    bool m_active = false;
    bool m_dshEnabled = false;
    bool m_dshOnline = true;
    int m_deadProbeTick = 0;
    int m_deadProbeCursor = 0;
    std::optional<int> m_probePort;
    DshStateConverger m_converger;
    BuiltinAgentMonitors m_builtins;
};

}  // namespace pet::agentlink
