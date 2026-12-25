#include "core/AgentLinkDshState.h"

#include <QDateTime>
#include <QHash>

#include <QtGlobal>

#include <algorithm>

namespace pet {
namespace agentlink {

namespace {

const char *kBridgeInstanceField = "inst";
const char *kSourceTurnField = "sourceTurn";

const QStringList kTurnStartEvents = {QStringLiteral("turn/start"),
                                      QStringLiteral("user/message")};

QString strOr(const QJsonObject &obj, const QString &key, const QString &fallback = {}) {
    const QJsonValue v = obj.value(key);
    if (v.isString())
        return v.toString();
    if (v.isDouble())
        return QString::number(v.toDouble());
    return fallback;
}

QString firstStr(const QJsonObject &obj, std::initializer_list<const char *> names,
                 const QString &fallback = {}) {
    for (const char *name : names) {
        const QJsonValue v = obj.value(QLatin1String(name));
        if (!v.isUndefined() && !v.isNull())
            return v.toString();
    }
    return fallback;
}

qint64 monotonicClock() {
    return QDateTime::currentMSecsSinceEpoch();
}

double monotonicSeconds() {
    return static_cast<double>(monotonicClock()) / 1000.0;
}

struct EventToStateRow {
    const char *event;
    DshState state;
};

// 桥接「简单事件」（DSH 原始 session/event 类型）→ 统一状态（旧版 _EVENT_TO_STATE）。
const EventToStateRow kEventToState[] = {
    {"user/message", DshState::Thinking},
    {"turn/start", DshState::Thinking},
    {"assistant/message", DshState::Working},
    {"tool/call", DshState::Working},
    {"tool/result", DshState::Working},
    {"step/start", DshState::Working},
    {"step/end", DshState::Working},
    {"command/run", DshState::Working},
    {"command/done", DshState::Working},
    {"tool-workflow/run-start", DshState::Working},
    {"tool-workflow/run-end", DshState::Working},
    {"cordis/request-run", DshState::WaitingApproval},
    {"cordis/request-run-resolved", DshState::Working},
    {"approval/request", DshState::WaitingApproval},
    {"approval/decided", DshState::Working},
    {"question/requested", DshState::WaitingQuestion},
    {"question/resolved", DshState::Working},
    {"turn/end", DshState::Success},
    {"llm/retry", DshState::Error},
    {"llm_error", DshState::Error},
};

struct AgentStatusRow {
    const char *state;
    DshState value;
};

// AgentStatus 记录的 state 字段 → 统一状态。
const AgentStatusRow kAgentStatusState[] = {
    {"idle", DshState::Idle},
    {"working", DshState::Working},
    {"thinking", DshState::Thinking},
    {"waiting_approval", DshState::WaitingApproval},
    {"waiting_question", DshState::WaitingQuestion},
    {"success", DshState::Success},
    {"error", DshState::Error},
};

// turn/end reasonKind 的非成功终态。
const QStringList kTurnEndSilentReasons = {QStringLiteral("aborted")};
const QStringList kTurnEndErrorReasons = {QStringLiteral("error")};

// 真人输入的 sourceKind 白名单（空串兼容旧桥）。
const QStringList kHumanMessageKinds = {QStringLiteral("user"), QString()};

// 写者呈现状态折叠优先级（值越大越优先）。
int writerPriority(const QString &state) {
    if (state == QLatin1String("thinking") || state == QLatin1String("working"))
        return 3;
    if (state == QLatin1String("attention") || state == QLatin1String("error"))
        return 2;
    if (state == QLatin1String("idle") || state == QLatin1String("sleeping"))
        return 1;
    return 0;
}

// 收敛器折叠优先级：忙碌 > 终态 > 待机。
int scopePriority(DshState state) {
    switch (state) {
    case DshState::Thinking:
    case DshState::Working:
        return 3;
    case DshState::Success:
    case DshState::Error:
        return 2;
    case DshState::Idle:
        return 1;
    default:
        return 0;
    }
}

}  // namespace

QString dshStateToString(DshState state) {
    switch (state) {
    case DshState::Offline:
        return QStringLiteral("offline");
    case DshState::Idle:
        return QStringLiteral("idle");
    case DshState::Thinking:
        return QStringLiteral("thinking");
    case DshState::Working:
        return QStringLiteral("working");
    case DshState::WaitingApproval:
        return QStringLiteral("waiting_approval");
    case DshState::WaitingQuestion:
        return QStringLiteral("waiting_question");
    case DshState::Success:
        return QStringLiteral("success");
    case DshState::Error:
        return QStringLiteral("error");
    }
    return QStringLiteral("offline");
}

std::optional<DshState> dshStateFromString(const QString &text) {
    const QString key = text.trimmed();
    for (const AgentStatusRow &row : kAgentStatusState) {
        if (key == QLatin1String(row.state))
            return row.value;
    }
    return std::nullopt;
}

std::optional<DshState> mapEventToState(const QJsonObject &record) {
    const QString event = strOr(record, QStringLiteral("event"));
    if (event == QLatin1String("AgentStatus"))
        return dshStateFromString(strOr(record, QStringLiteral("state")));
    if (event == QLatin1String("cordis/request-run")) {
        // 双保险：桥只在 requiresApproval 严格布尔 True 时写这条记录；对旧桥/
        // 手写桩/自定义通道的平铺形状再核一次，非审批请求不锁存。
        const QJsonValue nestedValue = record.value(QStringLiteral("payload"));
        if (nestedValue.isObject()) {
            if (!nestedValue.toObject().value(QStringLiteral("requiresApproval")).toBool(false))
                return std::nullopt;
        } else if (!record.value(QStringLiteral("requiresApproval")).toBool(false)) {
            return std::nullopt;
        }
    }
    if (event == QLatin1String("turn/end")) {
        const QString reason = strOr(record, QStringLiteral("reasonKind")).trimmed();
        if (kTurnEndSilentReasons.contains(reason))
            return DshState::Idle;
        if (kTurnEndErrorReasons.contains(reason))
            return DshState::Error;
    }
    for (const EventToStateRow &row : kEventToState) {
        if (event == QLatin1String(row.event))
            return row.state;
    }
    return std::nullopt;
}

bool isHumanUserMessage(const QJsonObject &record) {
    return kHumanMessageKinds.contains(strOr(record, QStringLiteral("sourceKind")).trimmed());
}

QList<int> candidatePorts(const std::optional<int> &port) {
    QSet<int> ports{19387, 3001, 3080, 38080};
    if (port.has_value())
        ports.insert(*port);
    const QString envPort = qEnvironmentVariable("DSH_PORT").trimmed();
    if (!envPort.isEmpty()) {
        bool ok = false;
        const int value = envPort.toInt(&ok);
        if (ok && value > 0)
            ports.insert(value);
    }
    QList<int> list = ports.values();
    std::sort(list.begin(), list.end());
    return list;
}

QString foldWriterStates(const QList<QPair<QString, qint64>> &entries) {
    QString bestState;
    bool haveBest = false;
    QPair<int, qint64> bestKey{0, 0};
    for (const auto &entry : entries) {
        if (entry.first.isEmpty())
            continue;
        const QPair<int, qint64> key{writerPriority(entry.first), entry.second};
        if (!haveBest || key > bestKey) {
            bestKey = key;
            bestState = entry.first;
            haveBest = true;
        }
    }
    return bestState;
}

// ── TurnCompletionTracker ─────────────────────────────────────────────────

qint64 TurnCompletionTracker::nextToken() {
    return ++m_generation;
}

void TurnCompletionTracker::rememberTurn(const QString &session, const TurnEntry &entry) {
    m_sessionOrder.removeAll(session);
    m_sessionOrder.append(session);
    m_tokens.insert(session, entry);
    while (m_sessionOrder.size() > kTurnTokenMemory) {
        const QString evicted = m_sessionOrder.takeFirst();
        m_tokens.remove(evicted);
    }
}

void TurnCompletionTracker::touchTurn(const QString &session) {
    if (!m_tokens.contains(session))
        return;
    m_sessionOrder.removeAll(session);
    m_sessionOrder.append(session);
}

std::optional<qint64> TurnCompletionTracker::boundToken(const QString &session,
                                                        const QString &sourceTurn) {
    const QPair<QString, QString> key{session, sourceTurn};
    const auto it = m_turnTokens.constFind(key);
    if (it == m_turnTokens.constEnd())
        return std::nullopt;
    m_bindingOrder.removeAll(key);
    m_bindingOrder.append(key);
    return it.value();
}

qint64 TurnCompletionTracker::bindTurn(const QString &session, const QString &sourceTurn) {
    const qint64 token = nextToken();
    const QPair<QString, QString> key{session, sourceTurn};
    m_bindingOrder.removeAll(key);
    m_bindingOrder.append(key);
    m_turnTokens.insert(key, token);
    while (m_bindingOrder.size() > kTurnBindingMemory) {
        const auto evicted = m_bindingOrder.takeFirst();
        m_turnTokens.remove(evicted);
    }
    return token;
}

bool TurnCompletionTracker::isOlderTurn(const QString &sourceTurn, const QString &knownTurn) {
    if (knownTurn.isEmpty())
        return false;
    bool aOk = false, bOk = false;
    const int a = sourceTurn.toInt(&aOk);
    const int b = knownTurn.toInt(&bOk);
    return aOk && bOk && a < b;
}

void TurnCompletionTracker::reset() {
    m_sessionOrder.clear();
    m_tokens.clear();
    m_bindingOrder.clear();
    m_turnTokens.clear();
    // 全局计数不回收（消费侧身份记忆不随监视器生命周期清空）
}

void TurnCompletionTracker::observeStart(const QJsonObject &record, const QString &event,
                                         const QString &session, const QString &sourceTurn,
                                         const QString &owner) {
    const QString step = strOr(record, QStringLiteral("step"));
    if (!session.isEmpty() && !sourceTurn.isEmpty()) {
        if (boundToken(session, sourceTurn).has_value()) {
            // 已绑定的回合 = 同一回合的另一份副本：不发新号、不推进当前回合状态
            touchTurn(session);
            return;
        }
        const qint64 token = bindTurn(session, sourceTurn);
        const auto known = m_tokens.constFind(session);
        if (known != m_tokens.constEnd() && isOlderTurn(sourceTurn, known->sourceTurn))
            return;  // 旧回合首次投递：有稳定身份但不推进当前回合
        rememberTurn(session, TurnEntry{token, step, owner, sourceTurn});
        return;
    }
    if (event == QLatin1String("user/message")) {
        if (!isHumanUserMessage(record))
            return;  // 注入上下文不是回合入口，也不占会话表
        const auto known = m_tokens.constFind(session);
        if (known == m_tokens.constEnd()) {
            rememberTurn(session, TurnEntry{nextToken(), QString(), owner, QString()});
            return;
        }
        if (!known->sourceTurn.isEmpty()) {
            // 本会话已有带回合号的回合：这条消息属于那个回合
            touchTurn(session);
            return;
        }
        // 旧桥：真人消息仍是新回合入口；不覆盖已记录的 step/owner/sourceTurn
        rememberTurn(session, TurnEntry{nextToken(), known->step, known->owner, known->sourceTurn});
        return;
    }
    // 旧式 turn/start（无回合号 / 无会话）
    if (isDuplicateStart(record, owner))
        return;
    rememberTurn(session, TurnEntry{nextToken(), step, owner, QString()});
}

bool TurnCompletionTracker::isDuplicateStart(const QJsonObject &record, const QString &owner) {
    const QString event = strOr(record, QStringLiteral("event"));
    if (!kTurnStartEvents.contains(event))
        return false;
    const QString session = firstStr(record, {"sessionId", "session_id"});
    const QString sourceTurn = strOr(record, QLatin1String(kSourceTurnField));
    if (!session.isEmpty() && !sourceTurn.isEmpty() &&
        boundToken(session, sourceTurn).has_value())
        return true;
    const auto known = m_tokens.constFind(session);
    if (known == m_tokens.constEnd())
        return false;
    if (!sourceTurn.isEmpty() && !known->sourceTurn.isEmpty())
        return false;  // 两侧都带回合号却没绑定过 = 另一个回合
    const QString step = strOr(record, QStringLiteral("step"));
    bool stepMatches = known->step == step;
    if (event == QLatin1String("user/message") && step.isEmpty())
        stepMatches = true;
    if (!stepMatches)
        return false;
    const QString prevWriter = known->owner;
    if (!owner.startsWith(QLatin1String("inst:")) ||
        !prevWriter.startsWith(QLatin1String("inst:")))
        return false;
    return prevWriter != owner;
}

std::optional<TurnIdentity> TurnCompletionTracker::observe(const QJsonObject &record,
                                                           const QString &owner,
                                                           const QString &cursorPath,
                                                           const QString &cursorFileId,
                                                           qint64 cursorOffset) {
    const QString event = strOr(record, QStringLiteral("event"));
    const QString session = firstStr(record, {"sessionId", "session_id"});
    const QString sourceTurn = strOr(record, QLatin1String(kSourceTurnField));
    if (kTurnStartEvents.contains(event)) {
        observeStart(record, event, session, sourceTurn, owner);
        return std::nullopt;
    }
    const std::optional<DshState> state = mapEventToState(record);
    if (!state.has_value() || *state != DshState::Success)
        return std::nullopt;
    const QString step = strOr(record, QStringLiteral("step"));
    if (!session.isEmpty() && !sourceTurn.isEmpty()) {
        std::optional<qint64> token = boundToken(session, sourceTurn);
        if (!token.has_value()) {
            // 起点没读到（中途挂载/回填跳过）：就地立绑定，让重投递落同一身份
            token = bindTurn(session, sourceTurn);
        }
        TurnIdentity identity;
        identity.kind = QStringLiteral("turn-end");
        identity.sessionId = session;
        identity.step = step;
        identity.token = *token;
        return identity;
    }
    if (!session.isEmpty() || !step.isEmpty()) {
        const auto known = m_tokens.constFind(session);
        TurnIdentity identity;
        identity.kind = QStringLiteral("turn-end");
        identity.sessionId = session;
        identity.step = step;
        identity.token = known != m_tokens.constEnd() ? known->token : 0;
        return identity;
    }
    if (cursorPath.isEmpty() && cursorFileId.isEmpty() && cursorOffset < 0)
        return std::nullopt;
    TurnIdentity identity;
    identity.kind = QStringLiteral("turn-end-cursor");
    identity.cursorPath = cursorPath;
    identity.cursorFileId = cursorFileId;
    identity.cursorOffset = cursorOffset;
    return identity;
}

// ── DshStateConverger ─────────────────────────────────────────────────────

DshStateConverger::DshStateConverger(ClockFn clock)
    : m_clock(clock ? std::move(clock) : monotonicSeconds) {}

qint64 DshStateConverger::nextSeq() {
    return ++m_seq;
}

WriterScope *DshStateConverger::scopeFor(const QString &key) {
    auto it = m_scopes.find(key);
    if (it != m_scopes.end())
        return &it.value();
    m_scopes.insert(key, WriterScope{});
    return &m_scopes.find(key).value();
}

std::optional<DshState> DshStateConverger::fold() const {
    if (m_offline)
        return DshState::Offline;
    std::optional<DshState> best;
    QPair<int, qint64> bestKey{0, 0};
    bool pendingApproval = false;
    bool pendingQuestion = false;
    for (auto it = m_scopes.constBegin(); it != m_scopes.constEnd(); ++it) {
        const WriterScope &scope = it.value();
        pendingApproval = pendingApproval || scope.pendingApproval;
        pendingQuestion = pendingQuestion || scope.pendingQuestion;
        if (!scope.state.has_value())
            continue;
        const QPair<int, qint64> key{scopePriority(*scope.state), scope.seq};
        if (!best.has_value() || key > bestKey) {
            bestKey = key;
            best = *scope.state;
        }
    }
    if (pendingApproval)
        return DshState::WaitingApproval;
    if (pendingQuestion)
        return DshState::WaitingQuestion;
    if (!best.has_value())
        return m_baseline;
    return best;
}

std::optional<DshState> DshStateConverger::currentState() const {
    return fold();
}

void DshStateConverger::emitEdge(QList<ConvergerOutput> *out,
                                 const std::optional<DshState> &before,
                                 const QString &source, const QString &owner) {
    const std::optional<DshState> after = fold();
    if (!after.has_value() || (before.has_value() && *after == *before))
        return;
    ConvergerOutput output;
    output.kind = QStringLiteral("state");
    output.from = before.has_value() ? dshStateToString(*before) : QString();
    output.to = dshStateToString(*after);
    output.source = source;
    output.owner = owner;
    out->append(output);
}

bool DshStateConverger::reclaimQuietScope() {
    QString victim;
    qint64 victimSeq = 0;
    bool haveVictim = false;
    for (auto it = m_scopes.constBegin(); it != m_scopes.constEnd(); ++it) {
        const WriterScope &scope = it.value();
        if (scope.pendingApproval || scope.pendingQuestion)
            continue;
        if (scope.state.has_value() &&
            (*scope.state == DshState::Thinking || *scope.state == DshState::Working))
            continue;
        if (!haveVictim || scope.seq < victimSeq) {
            victim = it.key();
            victimSeq = scope.seq;
            haveVictim = true;
        }
    }
    if (!haveVictim) {
        // 只登记过归属、还没建分片的条目同样是安静的
        for (const QString &key : m_scopeOrder) {
            if (!m_scopes.contains(key)) {
                victim = key;
                haveVictim = true;
                break;
            }
        }
    }
    if (!haveVictim)
        return false;
    m_scopeOrder.removeAll(victim);
    m_scopes.remove(victim);
    return true;
}

QList<ConvergerOutput> DshStateConverger::setOnline(bool online) {
    QList<ConvergerOutput> out;
    if (!online) {
        // DSH 未运行：所有实例一起消失——写者状态/锁存一并作废，切 offline
        const std::optional<DshState> before = fold();
        m_scopeOrder.clear();
        m_scopes.clear();
        m_offline = true;
        emitEdge(&out, before);
    } else {
        const std::optional<DshState> before = fold();
        m_offline = false;
        m_baseline = DshState::Idle;
        if (!before.has_value() || *before == DshState::Offline)
            emitEdge(&out, before);
    }
    return out;
}

QList<ConvergerOutput> DshStateConverger::tick() {
    QList<ConvergerOutput> out;
    const std::optional<DshState> before = fold();
    const double now = m_clock();
    for (WriterScope &scope : m_scopes) {
        if (scope.pendingApproval && scope.approvalSince >= 0 &&
            now - scope.approvalSince >= kApprovalLatchTimeoutSeconds) {
            scope.pendingApproval = false;
            scope.approvalSince = -1.0;
            scope.state = DshState::Working;
            scope.seq = nextSeq();
        }
        if (scope.pendingQuestion && scope.questionSince >= 0 &&
            now - scope.questionSince >= kApprovalLatchTimeoutSeconds) {
            scope.pendingQuestion = false;
            scope.questionSince = -1.0;
            scope.state = DshState::Working;
            scope.seq = nextSeq();
        }
    }
    emitEdge(&out, before);
    return out;
}

QList<ConvergerOutput> DshStateConverger::handleRecord(const QJsonObject &record,
                                                       const QString &owner) {
    QList<ConvergerOutput> out;
    const std::optional<DshState> before = fold();
    const QString event = strOr(record, QStringLiteral("event"));
    const std::optional<DshState> state = mapEventToState(record);
    if (!state.has_value())
        return out;

    // 真人用户消息：产出 user_message（对话开始的稳定触发点）；注入上下文整体忽略
    if (event == QLatin1String("user/message")) {
        if (!isHumanUserMessage(record))
            return out;
        ConvergerOutput output;
        output.kind = QStringLiteral("user_message");
        output.sessionId = firstStr(record, {"sessionId", "session_id"});
        output.text = firstStr(record, {"text", "content", "summary"});
        out.append(output);
    }

    // 写者归属归一 + 准入（注册表满且挤不出安静写者 → 拒接状态分片）
    const QString key = owner;
    bool admitted = true;
    const int orderIndex = m_scopeOrder.indexOf(key);
    if (orderIndex >= 0) {
        m_scopeOrder.removeAt(orderIndex);
        m_scopeOrder.append(key);
    } else if (!key.isEmpty() && m_scopeOrder.size() >= kScopeRegistryMax &&
               !reclaimQuietScope()) {
        admitted = false;
    } else {
        m_scopeOrder.append(key);
    }
    if (!admitted) {
        m_scopeOverflowCount += 1;
        return out;  // 状态机不推进（绝不与已有写者共用桶互相撤）
    }
    WriterScope *scope = scopeFor(key);

    // approval/decided / cordis/request-run-resolved：解除本写者审批锁存回 working
    if (event == QLatin1String("approval/decided") ||
        event == QLatin1String("cordis/request-run-resolved")) {
        const bool wasLatched = scope->pendingApproval;
        scope->pendingApproval = false;
        scope->approvalSince = -1.0;
        if (wasLatched) {
            scope->state = DshState::Working;
            scope->seq = nextSeq();
        }
        emitEdge(&out, before, {}, key);
        return out;
    }

    // question/resolved：解除本写者问题锁存回 working
    if (event == QLatin1String("question/resolved")) {
        const bool wasLatched = scope->pendingQuestion;
        scope->pendingQuestion = false;
        scope->questionSince = -1.0;
        if (wasLatched) {
            scope->state = DshState::Working;
            scope->seq = nextSeq();
        }
        emitEdge(&out, before, {}, key);
        return out;
    }

    if (event == QLatin1String("turn/end") && *state == DshState::Idle) {
        // 用户中止的回合：终结整轮、只解本写者锁存、带 source 产出
        scope->pendingApproval = false;
        scope->approvalSince = -1.0;
        scope->pendingQuestion = false;
        scope->questionSince = -1.0;
        scope->state = DshState::Idle;
        scope->seq = nextSeq();
        const std::optional<DshState> after = fold();
        if (after.has_value() && before.has_value() && *after == *before) {
            // 同态去重会吞掉中止：仍产出 idle→idle 标记让消费侧撤掉排下的确认；
            // 折叠态不是待机（别的写者还忙/还等）时零产出
            if (*after == DshState::Idle) {
                ConvergerOutput output;
                output.kind = QStringLiteral("state");
                output.from = dshStateToString(DshState::Idle);
                output.to = dshStateToString(DshState::Idle);
                output.source = event;
                out.append(output);
            }
            return out;
        }
        emitEdge(&out, before, event, key);
        return out;
    }

    if (event == QLatin1String("turn/end") && *state == DshState::Error) {
        // 失败回合收尾：与中止同款——终结整轮、只解本写者锁存、带 source 产出
        scope->pendingApproval = false;
        scope->approvalSince = -1.0;
        scope->pendingQuestion = false;
        scope->questionSince = -1.0;
        scope->state = DshState::Error;
        scope->seq = nextSeq();
        const std::optional<DshState> after = fold();
        if (after.has_value() && before.has_value() && *after == *before)
            return out;
        emitEdge(&out, before, event, key);
        return out;
    }

    // 审批类权威事件：进入本写者的审批锁存
    if (*state == DshState::WaitingApproval) {
        scope->pendingApproval = true;
        scope->approvalSince = m_clock();
        scope->state = *state;
        scope->seq = nextSeq();
        emitEdge(&out, before, event, key);
        return out;
    }

    // question/requested：进入本写者的问题锁存
    if (*state == DshState::WaitingQuestion) {
        scope->pendingQuestion = true;
        scope->questionSince = m_clock();
        scope->state = *state;
        scope->seq = nextSeq();
        emitEdge(&out, before, event, key);
        return out;
    }

    // 本写者锁存中：忽略它自己的非阻塞事件（只挡本写者，不连坐别的写者）
    if (scope->pendingApproval || scope->pendingQuestion)
        return out;

    scope->state = *state;
    scope->seq = nextSeq();
    emitEdge(&out, before, {}, key);
    return out;
}

QList<QString> DshStateConverger::ownersNeedingLiveness() const {
    QList<QString> busy;
    for (const QString &key : m_scopeOrder) {
        const auto it = m_scopes.constFind(key);
        if (it == m_scopes.constEnd())
            continue;
        const WriterScope &scope = it.value();
        if (scope.pendingApproval || scope.pendingQuestion ||
            (scope.state.has_value() &&
             (*scope.state == DshState::Thinking || *scope.state == DshState::Working)))
            busy.append(key);
    }
    return busy;
}

QList<ConvergerOutput> DshStateConverger::retireScope(const QString &owner) {
    QList<ConvergerOutput> out;
    const QString key = owner;
    m_scopeOrder.removeAll(key);  // 写者没了：注册表也不该再占名额
    if (!m_scopes.contains(key))
        return out;
    const std::optional<DshState> before = fold();
    m_scopes.remove(key);
    emitEdge(&out, before);  // 绝不产出 success（写者消失不是回合完成）
    return out;
}

void DshStateConverger::reset() {
    m_baseline.reset();
    m_offline = false;
    m_scopeOrder.clear();
    m_scopes.clear();
    m_scopeOverflowCount = 0;
}

}  // namespace agentlink
}  // namespace pet
