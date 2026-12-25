#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include <functional>
#include <optional>

namespace pet {
namespace agentlink {

/// 桌宠可见的 DSH 统一状态（旧版 dsh_state.py 逐项对齐）。
enum class DshState {
    Offline,
    Idle,
    Thinking,
    Working,
    WaitingApproval,
    WaitingQuestion,
    Success,
    Error,
};

QString dshStateToString(DshState state);       ///< "idle" / "thinking" / …
std::optional<DshState> dshStateFromString(const QString &text);  ///< AgentStatus 词表

/// AgentStatus 记录的 state 字段 / 桥接「简单事件」→ 统一状态；无法识别返回
/// std::nullopt（忽略）。支持两种记录形态：
/// - `{"event":"AgentStatus","state":"working"}`（agent/status 聚合基线）；
/// - `{"event":"tool/call",…}` 等原始事件（session/event 转发）。
/// `turn/end` 按 reasonKind 分流：aborted → Idle、error → Error，其余 SUCCESS；
/// 成功口径只有这一条判定（完成身份与完成提醒都以「映射 is Success」为准）。
/// `cordis/request-run` 双保险：requiresApproval 非严格 true → nullopt（不锁存）。
std::optional<DshState> mapEventToState(const QJsonObject &record);

/// 这条 user/message 是不是真人敲进来的：sourceKind 白名单 {"user", ""}（空串
/// 兼容旧桥）；注入源（plugin/agent-instructions/skill-catalog…）整体排除——
/// 白名单而非黑名单，注入源 kind 会随 DSH 版本增加。
bool isHumanUserMessage(const QJsonObject &record);

/// 待探测的 DSH 端口候选（offline 判定的唯一来源）。桌面端优先（D58）：
/// 19387（desktop 固定）→ 3001（web 本项目默认）→ 3080（上游 dsh web 默认）→
/// 38080（旧版避让端口）；`port` 与环境变量 DSH_PORT 追加。全部探测，任一在线
/// 即视为 DSH 在线。
QList<int> candidatePorts(const std::optional<int> &port = {});

/// 把多个写者的原始状态（呈现词汇 idle/thinking/working/attention/sleeping/error）
/// 折叠成一个呈现态（空输入返回 ""）。entries = (state, seq)：seq 是稳定递增
/// 写入序号，同优先级打平时取最近写入——不用时钟裁决。优先级 thinking/working=3
/// > attention/error=2 > idle/sleeping=1：任一写者仍在忙时，另一个回待机不得把
/// 整体判成待机。
QString foldWriterStates(const QList<QPair<QString, qint64>> &entries);

/// 审批/问题锁存超时兜底（DSH 漏发 decided/resolved 的防线）。
constexpr double kApprovalLatchTimeoutSeconds = 120.0;
/// 写者 scope 注册表容量（多实例上界）；超限先回收安静写者，仍满则拒接。
constexpr int kScopeRegistryMax = 32;
/// 回合 token 会话表 / 绑定表容量（身份 token 的有界声明）。
constexpr int kTurnTokenMemory = 512;
constexpr int kTurnBindingMemory = 512;

/// 回合收尾身份（消费侧按它去重：身份相同 = 同一回合重复投递 = 丢弃）。
struct TurnIdentity {
    QString kind;      ///< "turn-end"（带 session/step/token）或 "turn-end-cursor"
    QString sessionId;
    QString step;
    qint64 token = 0;
    // cursor 退路字段（kind == "turn-end-cursor" 时有效）
    QString cursorPath;
    QString cursorFileId;
    qint64 cursorOffset = 0;
};

/// live 回合收尾的身份追踪（纯逻辑：无 Qt 信号、无时钟；旧版 TurnCompletionTracker
/// 逐项对齐）。
///
/// - 身份 = ("turn-end", session, step, token)；token 是**全局单调** generation
///   （实例生命周期内不复用——每会话计数在会话被挤出表后会从 1 重来，身份撞上
///   消费者已见过的那个，新回合被静默吞掉）；
/// - **回合号绑定**（F2）：带 sourceTurn 的记录一律按 (会话, 回合号) → token 的
///   绑定表定身份——同一回合被几个写者各写一份 / 迟到旧回合重投，都落回同一个
///   token；迟到的旧回合首次投递不推进当前回合状态；
/// - **真实 user/message 不是回合入口**（X1）：不带 step/回合号、每回合多条
///   （真人 1 条 + agent.inject 注入若干）；只在「本会话还没有回合号记忆」（旧桥）
///   时才是新回合入口；有记忆时至多刷新 LRU；
/// - 两张账本有界（kTurnTokenMemory / kTurnBindingMemory），淘汰最久未活动项；
///   `reset()` 清表但**不回收全局计数**（消费侧身份记忆不随监视器生命周期清空）。
class TurnCompletionTracker {
public:
    /// 喂一条 live 桥接记录：回合**成功**收尾事件返回其身份，否则 std::nullopt。
    /// 起点只更新账本（恒 nullopt）；``owner`` = 写者归属（摄入侧给的
    /// `inst:<uuid>` 或 `file:<路径>:<文件身份>`）；cursor 是摄入游标退路
    /// (路径, 文件身份, 行首偏移)。
    std::optional<TurnIdentity> observe(const QJsonObject &record, const QString &owner = {},
                                        const QString &cursorPath = {},
                                        const QString &cursorFileId = {},
                                        qint64 cursorOffset = -1);

    /// 这条 live 回合起点是不是已在跟的同一回合的镜像副本（两级判据：回合号
    /// 绑定优先；其次两侧都是 inst: 写者且归属不同 + step 相等——空 step 不参与）。
    bool isDuplicateStart(const QJsonObject &record, const QString &owner = {});

    /// 读方重启时清两张表（全局计数不回收）。
    void reset();

private:
    struct TurnEntry {
        qint64 token = 0;
        QString step;
        QString owner;
        QString sourceTurn;
    };
    qint64 nextToken();
    void rememberTurn(const QString &session, const TurnEntry &entry);
    void touchTurn(const QString &session);
    std::optional<qint64> boundToken(const QString &session, const QString &sourceTurn);
    qint64 bindTurn(const QString &session, const QString &sourceTurn);
    static bool isOlderTurn(const QString &sourceTurn, const QString &knownTurn);
    void observeStart(const QJsonObject &record, const QString &event,
                      const QString &session, const QString &sourceTurn,
                      const QString &owner);

    qint64 m_generation = 0;
    QList<QString> m_sessionOrder;                    // LRU 序（前 = 最久未活动）
    QHash<QString, TurnEntry> m_tokens;
    QList<QPair<QString, QString>> m_bindingOrder;    // (session, sourceTurn) LRU 序
    QHash<QPair<QString, QString>, qint64> m_turnTokens;
};

/// 收敛器的一条输出（state 边沿 / user_message 两类）。
struct ConvergerOutput {
    QString kind;       ///< "state" | "user_message"
    QString from;       ///< state 边沿：旧态（"" = 尚无）
    QString to;         ///< state 边沿：新态
    QString source;     ///< state 边沿：来源事件（"" = 折叠变化）
    QString owner;      ///< 写者归属（如 dsh-1234.jsonl；空 = 未知/单写者）
    QString sessionId;  ///< user_message
    QString text;       ///< user_message
};

/// 单个桥写者（一个 DSH 实例）的状态机：独立状态 + 独立锁存（多实例串扰的
/// 三个来源都在这里收口——状态 / 审批锁存 / 问题锁存）。
struct WriterScope {
    std::optional<DshState> state;
    qint64 seq = 0;
    bool pendingApproval = false;
    double approvalSince = -1.0;
    bool pendingQuestion = false;
    double questionSince = -1.0;
};

/// 桥接记录 → 统一状态的纯收敛器（无线程/Qt 信号，时钟可注入；旧版
/// DshStateConverger 逐项对齐）。
///
/// 多写者（多 DSH 实例）按 owner 分片、折叠成单出口：一个实例的 idle 不得顶掉
/// 另一个实例的 busy，A 的 resolved 不得解开 B 的锁存。折叠次序：任一等待用户
/// 输入（审批/问题）> 任一忙 > 终态 > 待机 > 在线基线；同档取最近更新（seq）。
/// 注册表满且挤不出安静写者时拒接新写者分片（绝不并桶——并桶就是串扰本身）。
class DshStateConverger {
public:
    using ClockFn = std::function<double()>;  ///< monotonic 秒

    explicit DshStateConverger(ClockFn clock = {});

    /// 在线探测结果落状态机：离线 → offline（写者全部作废）；在线 → idle 基线。
    QList<ConvergerOutput> setOnline(bool online);

    /// 轮询节拍：阻塞型锁存超时兜底（只解真的超时的写者）。
    QList<ConvergerOutput> tick();

    /// 处理一条桥接记录：按写者独立推进状态与阻塞锁存，产出唯一折叠出口的边沿。
    QList<ConvergerOutput> handleRecord(const QJsonObject &record,
                                        const QString &owner = {});

    /// 写者被确认死亡：只撤它自己的状态与锁存并重新折叠（绝不产出 success）。
    QList<ConvergerOutput> retireScope(const QString &owner);

    /// 当前聚合状态（折叠后的唯一出口；尚未探活过 = std::nullopt）。
    std::optional<DshState> currentState() const;

    /// 当前「值得探活」的写者（忙或等待用户输入的分片，登记次序）。
    QList<QString> ownersNeedingLiveness() const;

    void reset();

private:
    std::optional<DshState> fold() const;
    void emitEdge(QList<ConvergerOutput> *out, const std::optional<DshState> &before,
                  const QString &source = {}, const QString &owner = {});
    WriterScope *scopeFor(const QString &key);
    bool reclaimQuietScope();
    qint64 nextSeq();

    ClockFn m_clock;
    std::optional<DshState> m_baseline;   // 在线基线（None = 还没探活过）
    bool m_offline = false;
    QList<QString> m_scopeOrder;
    QHash<QString, WriterScope> m_scopes;
    int m_scopeOverflowCount = 0;
    qint64 m_seq = 0;
};

}  // namespace agentlink
}  // namespace pet
