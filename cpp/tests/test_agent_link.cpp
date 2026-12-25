#include <QtTest>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTcpServer>
#include "core/AgentCompletionGuard.h"
#include "core/AgentLinkAnim.h"
#include "core/AlertQueue.h"
#include "core/AgentActivity.h"
#include "core/WriterLiveness.h"

#include "core/AgentLink.h"
#include "core/AgentLinkMonitors.h"
#include <QSqlDatabase>
#include <QSqlQuery>
#include "core/AgentLinkDshState.h"
#include "core/PersonaPhrases.h"
#include "core/ModelAccessTracker.h"

using namespace pet::agentlink;
using pet::AlertItem;
using pet::AlertQueue;

namespace {

QJsonObject obj(std::initializer_list<QPair<QString, QJsonValue>> pairs) {
    return QJsonObject(pairs);
}

QJsonObject obj() { return QJsonObject(); }

}  // namespace

class TestAgentLink : public QObject {
    Q_OBJECT

private slots:
    void stateMapping();
    void turnEndReasonSplit();
    void humanMessageWhitelist();
    void candidatePortList();
    void writerStateFolding();
    void trackerTurnIdentity();
    void trackerMirrorDedup();
    void convergerBusyBeatIdle();
    void convergerApprovalLatch();
    void convergerQuestionLatch();
    void convergerAbortAndErrorEnd();
    void convergerOfflineBaseline();
    void agentLinkConfigClean();
    void modelAccessStreakAndAlerts();
    void normalizeEventStateMap();
    void eventMonitorTailsDshAndCustom();
    void personaPhrasesBasics();
    void builtinMonitorsParsingAndHooks();
    void builtinMonitorsCursorAndOpenCode();
    void busyAgentOwnsProcessGuard();
    void completionGuardConfirmAndCooldown();
    void writerLivenessPidAndProbe();
    void linkAnimRotationAndFailPick();
    void alertQueuePriorityAndResolve();
    void activityThrottleAndLabels();
};

void TestAgentLink::stateMapping() {
    // AgentStatus 聚合基线
    QCOMPARE(mapEventToState(obj({{"event", "AgentStatus"}, {"state", "working"}})),
             DshState::Working);
    QCOMPARE(mapEventToState(obj({{"event", "AgentStatus"}, {"state", " idle "}})),
             DshState::Idle);
    QVERIFY(!mapEventToState(obj({{"event", "AgentStatus"}, {"state", "warp"}})).has_value());
    // session/event 转发
    QCOMPARE(mapEventToState(obj({{"event", "tool/call"}})), DshState::Working);
    QCOMPARE(mapEventToState(obj({{"event", "user/message"}})), DshState::Thinking);
    QCOMPARE(mapEventToState(obj({{"event", "llm/retry"}})), DshState::Error);
    QVERIFY(!mapEventToState(obj({{"event", "unknown/thing"}})).has_value());
    QVERIFY(!mapEventToState(obj()).has_value());
    // cordis/request-run 双保险：requiresApproval 非严格 true 不锁存
    QVERIFY(!mapEventToState(obj({{"event", "cordis/request-run"},
                                  {"requiresApproval", false}})).has_value());
    QVERIFY(!mapEventToState(obj({{"event", "cordis/request-run"},
                                  {"payload", QJsonObject{{"requiresApproval", "yes"}}}}))
                 .has_value());
    QCOMPARE(mapEventToState(obj({{"event", "cordis/request-run"}, {"requiresApproval", true}})),
             DshState::WaitingApproval);
}

void TestAgentLink::turnEndReasonSplit() {
    // 缺失 / completed / blocked / max-tokens → SUCCESS（旧桥兼容）
    QCOMPARE(mapEventToState(obj({{"event", "turn/end"}})), DshState::Success);
    QCOMPARE(mapEventToState(obj({{"event", "turn/end"}, {"reasonKind", "completed"}})),
             DshState::Success);
    // aborted 回待机；error 落错误终态
    QCOMPARE(mapEventToState(obj({{"event", "turn/end"}, {"reasonKind", "aborted"}})),
             DshState::Idle);
    QCOMPARE(mapEventToState(obj({{"event", "turn/end"}, {"reasonKind", "error"}})),
             DshState::Error);
}

void TestAgentLink::humanMessageWhitelist() {
    QVERIFY(isHumanUserMessage(obj({{"sourceKind", "user"}})));
    QVERIFY(isHumanUserMessage(obj()));  // 空串兼容旧桥
    QVERIFY(!isHumanUserMessage(obj({{"sourceKind", "plugin"}})));
    QVERIFY(!isHumanUserMessage(obj({{"sourceKind", "skill-catalog"}})));
}

void TestAgentLink::candidatePortList() {
    // 数值排序（旧版 sorted(ports) 口径）：3001 < 3080 < 19387 < 38080
    const QList<int> ports = candidatePorts();
    QCOMPARE(ports, QList<int>({3001, 3080, 19387, 38080}));
    const QList<int> extra = candidatePorts(std::optional<int>(4150));
    QVERIFY(extra.contains(4150));
    QVERIFY(std::is_sorted(extra.cbegin(), extra.cend()));
    // DSH_PORT 环境变量追加
    qputenv("DSH_PORT", "4199");
    QVERIFY(candidatePorts().contains(4199));
    qputenv("DSH_PORT", "not-a-port");
    QCOMPARE(candidatePorts().size(), 4);  // 非法环境值忽略
    qunsetenv("DSH_PORT");
}

void TestAgentLink::writerStateFolding() {
    QCOMPARE(foldWriterStates({}), QString());
    QCOMPARE(foldWriterStates({{QStringLiteral("idle"), 1}}), QStringLiteral("idle"));
    // 忙 > 待机，不论写入先后
    QCOMPARE(foldWriterStates({{QStringLiteral("idle"), 9}, {QStringLiteral("working"), 1}}),
             QStringLiteral("working"));
    // 同优先级取最近写入（seq 大者）
    QCOMPARE(foldWriterStates({{QStringLiteral("thinking"), 1}, {QStringLiteral("working"), 2}}),
             QStringLiteral("working"));
    QCOMPARE(foldWriterStates({{QStringLiteral("error"), 1}, {QStringLiteral("attention"), 3}}),
             QStringLiteral("attention"));
    // 空状态忽略
    QCOMPARE(foldWriterStates({{QString(), 5}, {QStringLiteral("idle"), 1}}),
             QStringLiteral("idle"));
}

void TestAgentLink::trackerTurnIdentity() {
    TurnCompletionTracker tracker;
    // 起点（带回合号）：只记账，不出身份
    QVERIFY(!tracker.observe(obj({{"event", "turn/start"}, {"sessionId", "s1"},
                                  {"step", "step-7"}, {"sourceTurn", "7"}}),
                             QStringLiteral("inst:a"))
                 .has_value());
    // 收尾：身份 = (turn-end, s1, step-7, token)
    const auto identity = tracker.observe(obj({{"event", "turn/end"}, {"sessionId", "s1"},
                                               {"step", "step-7"}, {"sourceTurn", "7"}}),
                                          QStringLiteral("inst:a"));
    QVERIFY(identity.has_value());
    QCOMPARE(identity->kind, QStringLiteral("turn-end"));
    QCOMPARE(identity->sessionId, QStringLiteral("s1"));
    QCOMPARE(identity->step, QStringLiteral("step-7"));
    QCOMPARE(identity->token, qint64(1));
    // 同一回合的另一份镜像 turn/end：绑定表 → 同一身份（消费侧去重有效）
    const auto mirror = tracker.observe(obj({{"event", "turn/end"}, {"sessionId", "s1"},
                                             {"step", "step-7"}, {"sourceTurn", "7"}}),
                                        QStringLiteral("inst:b"));
    QVERIFY(mirror.has_value());
    QCOMPARE(mirror->token, identity->token);
    // 下一回合：新 token（全局单调，不复用）
    QVERIFY(!tracker.observe(obj({{"event", "turn/start"}, {"sessionId", "s1"},
                                  {"step", "step-8"}, {"sourceTurn", "8"}})).has_value());
    const auto second = tracker.observe(obj({{"event", "turn/end"}, {"sessionId", "s1"},
                                             {"step", "step-8"}, {"sourceTurn", "8"}}));
    QVERIFY(second.has_value());
    QCOMPARE(second->token, qint64(2));
    // 失败回合（reasonKind=error）不产出完成身份
    QVERIFY(!tracker.observe(obj({{"event", "turn/end"}, {"sessionId", "s1"},
                                  {"reasonKind", "error"}})).has_value());
    // reset 后清表但 token 不复用
    tracker.reset();
    QVERIFY(!tracker.observe(obj({{"event", "turn/start"}, {"sessionId", "s1"},
                                  {"sourceTurn", "9"}})).has_value());
    const auto third = tracker.observe(obj({{"event", "turn/end"}, {"sessionId", "s1"},
                                            {"sourceTurn", "9"}}));
    QCOMPARE(third->token, qint64(3));
}

void TestAgentLink::trackerMirrorDedup() {
    TurnCompletionTracker tracker;
    // 带回合号：绑定表命中 = 镜像副本（与写者归属无关）
    QVERIFY(!tracker.observe(obj({{"event", "turn/start"}, {"sessionId", "s"},
                                  {"sourceTurn", "3"}, {"step", "x"}})).has_value());
    QVERIFY(tracker.isDuplicateStart(obj({{"event", "turn/start"}, {"sessionId", "s"},
                                          {"sourceTurn", "3"}, {"step", "x"}}),
                                     QStringLiteral("inst:other")));
    // 旧桥镜像判定：两侧 inst: 写者 + step 相等 + 归属不同
    QVERIFY(!tracker.observe(obj({{"event", "turn/start"}, {"sessionId", "t"},
                                  {"step", "y"}}), QStringLiteral("inst:a")).has_value());
    QVERIFY(tracker.isDuplicateStart(obj({{"event", "turn/start"}, {"sessionId", "t"},
                                          {"step", "y"}}), QStringLiteral("inst:b")));
    QVERIFY(!tracker.isDuplicateStart(obj({{"event", "turn/start"}, {"sessionId", "t"},
                                           {"step", "y"}}), QStringLiteral("file:path:1")));
    // 回合号不同 = 另一个回合（即使 (会话, step) 相同、写者不同）
    QVERIFY(!tracker.isDuplicateStart(obj({{"event", "turn/start"}, {"sessionId", "s"},
                                           {"sourceTurn", "4"}, {"step", "x"}}),
                                      QStringLiteral("inst:other")));
    // 非 turn/start 词表 → 不算
    QVERIFY(!tracker.isDuplicateStart(obj({{"event", "tool/call"}})));
}

void TestAgentLink::convergerBusyBeatIdle() {
    DshStateConverger converger;
    // 实例 A 进入 working；实例 B 的 idle 不得顶掉 A 的 busy
    auto out1 = converger.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                                       QStringLiteral("inst:a"));
    QCOMPARE(out1.size(), 1);
    QCOMPARE(out1.first().kind, QStringLiteral("state"));
    QCOMPARE(out1.first().to, QStringLiteral("working"));
    auto out2 = converger.handleRecord(obj({{"event", "AgentStatus"}, {"state", "idle"}}),
                                       QStringLiteral("inst:b"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Working);
    QVERIFY(out2.isEmpty());  // 折叠态没变 → 零产出
    // A 回待机后整体才回 idle
    converger.handleRecord(obj({{"event", "AgentStatus"}, {"state", "idle"}}),
                           QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Idle);
}

void TestAgentLink::convergerApprovalLatch() {
    DshStateConverger converger([] { return 1000.0; });  // 注入时钟
    // 审批锁存（权威事件）
    auto out1 = converger.handleRecord(obj({{"event", "cordis/request-run"},
                                            {"requiresApproval", true}}),
                                       QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::WaitingApproval);
    // 锁存中：自己的 working/thinking 被忽略
    converger.handleRecord(obj({{"event", "tool/call"}}), QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::WaitingApproval);
    // 解锁回 working
    auto out2 = converger.handleRecord(obj({{"event", "approval/decided"}}),
                                       QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Working);
    // B 的 resolved 不解开 A 的锁存（多实例分区）
    DshStateConverger converger2([] { return 1000.0; });
    converger2.handleRecord(obj({{"event", "cordis/request-run"}, {"requiresApproval", true}}),
                            QStringLiteral("inst:a"));
    converger2.handleRecord(obj({{"event", "approval/decided"}}), QStringLiteral("inst:b"));
    QCOMPARE(converger2.currentState().value_or(DshState::Offline), DshState::WaitingApproval);
    // 锁存超时兜底（120s）
    DshStateConverger converger3([t = 0.0]() mutable { return t += 1.0; });
    converger3.handleRecord(obj({{"event", "cordis/request-run"}, {"requiresApproval", true}}),
                            QStringLiteral("inst:a"));
    for (int i = 0; i < 119; ++i)
        converger3.tick();
    QCOMPARE(converger3.currentState().value_or(DshState::Offline), DshState::WaitingApproval);
    converger3.tick();  // 第 120 秒：超时解锁回 working
    QCOMPARE(converger3.currentState().value_or(DshState::Offline), DshState::Working);
}

void TestAgentLink::convergerQuestionLatch() {
    DshStateConverger converger([] { return 0.0; });
    converger.handleRecord(obj({{"event", "question/requested"}}), QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::WaitingQuestion);
    converger.handleRecord(obj({{"event", "question/resolved"}}), QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Working);
    // 审批/问题并存：审批更高（折叠次序：任一等待用户输入 > 忙 > 终态 > 待机；
    // approval 与 question 并存时旧版折叠先判 approval）
    converger.handleRecord(obj({{"event", "question/requested"}}), QStringLiteral("inst:b"));
    converger.handleRecord(obj({{"event", "cordis/request-run"}, {"requiresApproval", true}}),
                           QStringLiteral("inst:c"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::WaitingApproval);
    // 真人消息产出 user_message；注入消息忽略
    auto out = converger.handleRecord(obj({{"event", "user/message"}, {"sourceKind", "user"},
                                           {"sessionId", "s"}, {"text", "你好"}}),
                                      QStringLiteral("inst:a"));
    bool gotUserMessage = false;
    for (const ConvergerOutput &o : out) {
        if (o.kind == QStringLiteral("user_message")) {
            gotUserMessage = true;
            QCOMPARE(o.text, QStringLiteral("你好"));
        }
    }
    QVERIFY(gotUserMessage);
    auto out2 = converger.handleRecord(obj({{"event", "user/message"},
                                            {"sourceKind", "plugin"}, {"text", "注入"}}),
                                       QStringLiteral("inst:a"));
    QVERIFY(out2.isEmpty());
}

void TestAgentLink::convergerAbortAndErrorEnd() {
    DshStateConverger converger([] { return 0.0; });
    // 中止回合：working → idle，带 source
    converger.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                           QStringLiteral("inst:a"));
    auto out = converger.handleRecord(obj({{"event", "turn/end"}, {"reasonKind", "aborted"}}),
                                      QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Idle);
    bool abortEdge = false;
    for (const ConvergerOutput &o : out) {
        if (o.kind == QStringLiteral("state") && o.source == QStringLiteral("turn/end") &&
            o.to == QStringLiteral("idle"))
            abortEdge = true;
    }
    QVERIFY(abortEdge);
    // 失败回合收尾：working → error，带 source（绝不落通用路径）
    converger.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                           QStringLiteral("inst:a"));
    auto out2 = converger.handleRecord(obj({{"event", "turn/end"}, {"reasonKind", "error"}}),
                                       QStringLiteral("inst:a"));
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Error);
    bool errorEdge = false;
    for (const ConvergerOutput &o : out2) {
        if (o.kind == QStringLiteral("state") && o.source == QStringLiteral("turn/end") &&
            o.to == QStringLiteral("error"))
            errorEdge = true;
    }
    QVERIFY(errorEdge);
    // 中止只属于本写者：别的写者还忙时折叠态不是 idle，零产出
    DshStateConverger converger2([] { return 0.0; });
    converger2.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                            QStringLiteral("inst:a"));
    converger2.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                            QStringLiteral("inst:b"));
    auto out3 = converger2.handleRecord(obj({{"event", "turn/end"}, {"reasonKind", "aborted"}}),
                                        QStringLiteral("inst:a"));
    QCOMPARE(converger2.currentState().value_or(DshState::Offline), DshState::Working);
    QVERIFY(out3.isEmpty());
}

void TestAgentLink::convergerOfflineBaseline() {
    DshStateConverger converger;
    // 未探活：折叠态空
    QVERIFY(!converger.currentState().has_value());
    // 离线 → offline（写者全部作废）
    converger.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                           QStringLiteral("inst:a"));
    auto out = converger.setOnline(false);
    QCOMPARE(converger.currentState().value_or(DshState::Idle), DshState::Offline);
    QCOMPARE(out.size(), 1);
    QCOMPARE(out.first().to, QStringLiteral("offline"));
    // 恢复在线 → idle 基线
    auto out2 = converger.setOnline(true);
    QCOMPARE(converger.currentState().value_or(DshState::Offline), DshState::Idle);
    // retire：写者死亡只撤自己（绝不产出 success）
    DshStateConverger converger2([] { return 0.0; });
    converger2.setOnline(true);  // 先探活建立 idle 基线，否则全撤后 fold 返回 nullopt
    converger2.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                            QStringLiteral("inst:a"));
    converger2.handleRecord(obj({{"event", "AgentStatus"}, {"state", "working"}}),
                            QStringLiteral("inst:b"));
    QVERIFY(converger2.ownersNeedingLiveness().size() == 2);
    auto out3 = converger2.retireScope(QStringLiteral("inst:a"));
    QCOMPARE(converger2.currentState().value_or(DshState::Offline), DshState::Working);
    QVERIFY(out3.isEmpty());  // b 仍忙：折叠态没变 → 边沿零产出
    // 最后一个忙写者被确认死亡：折叠回 idle 基线，有边沿且绝不产出 success
    auto out4 = converger2.retireScope(QStringLiteral("inst:b"));
    QCOMPARE(converger2.currentState().value_or(DshState::Offline), DshState::Idle);
    QVERIFY(!out4.isEmpty());
    QVERIFY(out4.first().to != QStringLiteral("success"));
}

void TestAgentLink::agentLinkConfigClean() {
    // 四内置开关缺省 false；保留未知附加键；退役键读入即丢
    const QJsonObject cleaned = cleanAgentLink(QJsonObject{
        {QStringLiteral("dsh"), true},
        {QStringLiteral("claude"), false},
        {QStringLiteral("extra_keep"), QStringLiteral("x")},
        {QStringLiteral("sound_enabled"), true},
        {QStringLiteral("stuck_detect"), true},
        {QStringLiteral("report_gates"), QJsonObject{{QStringLiteral("a"), 1}}},
        {QStringLiteral("custom_agents"), QJsonArray{
            QJsonObject{{QStringLiteral("key"), QStringLiteral("gemini")},
                        {QStringLiteral("name"), QStringLiteral("Gemini CLI")},
                        {QStringLiteral("path"), QStringLiteral("~/.gemini/events.jsonl")}},
            QJsonObject{{QStringLiteral("key"), QStringLiteral("Gemini")},  // 大小写→小写后撞键
                        {QStringLiteral("path"), QStringLiteral("/tmp/dup.jsonl")}},
            QJsonObject{{QStringLiteral("key"), QStringLiteral("dsh")},  // 内置键不可用
                        {QStringLiteral("path"), QStringLiteral("/tmp/dsh.jsonl")}},
            QJsonObject{{QStringLiteral("key"), QStringLiteral("bad key!")},
                        {QStringLiteral("path"), QStringLiteral("/tmp/x.jsonl")}},
            QJsonObject{{QStringLiteral("key"), QStringLiteral("nopath")}},
            QJsonObject{{QStringLiteral("key"), QStringLiteral("noname")},
                        {QStringLiteral("path"), QStringLiteral("/tmp/noname.jsonl")}},
        }},
    });
    QVERIFY(agentLinkFlag(cleaned, QStringLiteral("dsh")));
    QVERIFY(!agentLinkFlag(cleaned, QStringLiteral("claude")));
    QVERIFY(!agentLinkFlag(cleaned, QStringLiteral("cursor")));
    QVERIFY(!agentLinkFlag(cleaned, QStringLiteral("opencode")));
    QCOMPARE(cleaned.value(QStringLiteral("extra_keep")).toString(), QStringLiteral("x"));
    QVERIFY(!cleaned.contains(QStringLiteral("sound_enabled")));
    QVERIFY(!cleaned.contains(QStringLiteral("stuck_detect")));
    QVERIFY(!cleaned.contains(QStringLiteral("report_gates")));
    const QList<CustomAgent> agents = customAgents(cleaned);
    QCOMPARE(agents.size(), 2);
    QCOMPARE(agents.at(0).key, QStringLiteral("gemini"));
    QCOMPARE(agents.at(0).name, QStringLiteral("Gemini CLI"));
    QCOMPARE(agents.at(0).path, QStringLiteral("~/.gemini/events.jsonl"));
    QCOMPARE(agents.at(1).key, QStringLiteral("noname"));
    QCOMPARE(agents.at(1).name, QStringLiteral("noname"));  // 缺省名 = key

    // 非对象输入 → 全默认
    const QJsonObject empty = cleanAgentLink(QJsonValue(42));
    QVERIFY(!agentLinkFlag(empty, QStringLiteral("dsh")));
    QVERIFY(empty.value(QStringLiteral("custom_agents")).toArray().isEmpty());

    // 桥目录：dataDir 的父目录下 dsh-pet-bridge
    const QString bridge = bridgeDirFor(QStringLiteral("C:/Users/x/AppData/Roaming/dsh-pet-cpp"));
    QVERIFY(bridge.endsWith(QStringLiteral("dsh-pet-bridge")));
    QVERIFY(bridge.contains(QStringLiteral("Roaming")));
}

void TestAgentLink::normalizeEventStateMap() {
    QCOMPARE(normalizeEventState(QStringLiteral("PreToolUse")), QStringLiteral("working"));
    QCOMPARE(normalizeEventState(QStringLiteral("PostToolUse")), QStringLiteral("working"));
    QCOMPARE(normalizeEventState(QStringLiteral("PostToolUseFailure")), QStringLiteral("error"));
    QCOMPARE(normalizeEventState(QStringLiteral("UserPromptSubmit")), QStringLiteral("thinking"));
    QCOMPARE(normalizeEventState(QStringLiteral("Stop")), QStringLiteral("attention"));
    QCOMPARE(normalizeEventState(QStringLiteral("StopFailure")), QStringLiteral("error"));
    QCOMPARE(normalizeEventState(QStringLiteral("SubagentStop")), QStringLiteral("attention"));
    QCOMPARE(normalizeEventState(QStringLiteral("SessionStart")), QStringLiteral("idle"));
    // 显式 state 优先（valid 词汇才收）
    QCOMPARE(normalizeEventState(QStringLiteral("Whatever"), QStringLiteral("sleeping")),
             QStringLiteral("sleeping"));
    QCOMPARE(normalizeEventState(QStringLiteral("PreToolUse"), QStringLiteral("bogus")),
             QStringLiteral("working"));
    // 不认识的事件返回空串（绝不默认 working）
    QCOMPARE(normalizeEventState(QStringLiteral("SomeUnknownEvent")), QString());
    QCOMPARE(normalizeEventState(QString()), QString());
}

void TestAgentLink::eventMonitorTailsDshAndCustom() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString dataDir = temp.path() + QStringLiteral("/data");
    QVERIFY(QDir().mkpath(dataDir));
    const QString bridge = bridgeDirFor(dataDir);
    QVERIFY(QDir().mkpath(bridge));
    const QString dshFile = QDir(bridge).filePath(QStringLiteral("dsh-4242.jsonl"));
    const QString customFile = temp.path() + QStringLiteral("/myai.jsonl");

    auto appendLine = [](const QString &path, const QString &line) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::Append));
        file.write(line.toUtf8());
        file.write("\n");
        file.close();
    };
    // 历史内容（监视启动前已存在）：不应回放
    {
        QFile file(dshFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"event\":\"AgentStatus\",\"state\":\"working\"}\n");
    }
    {
        QFile file(customFile);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{\"state\":\"error\"}\n");
    }

    AgentEventMonitor monitor(dataDir);
    monitor.applyConfig(QJsonObject{
        {QStringLiteral("dsh"), true},
        {QStringLiteral("custom_agents"), QJsonArray{QJsonObject{
            {QStringLiteral("key"), QStringLiteral("myai")},
            {QStringLiteral("name"), QStringLiteral("My AI")},
            {QStringLiteral("path"), customFile}}}}});
    QSignalSpy spy(&monitor, &AgentEventMonitor::stateChanged);
    monitor.start();
    QVERIFY(monitor.active());
    monitor.pollNow();
    QCOMPARE(spy.count(), 0);  // 历史不回放

    // DSH：AgentStatus working → 统一状态 working
    appendLine(dshFile, QStringLiteral("{\"event\":\"AgentStatus\",\"state\":\"working\"}"));
    monitor.pollNow();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("dsh"));
    QCOMPARE(spy.at(0).at(1).toString(), QStringLiteral("DSH"));
    QCOMPARE(spy.at(0).at(2).toString(), QStringLiteral("working"));

    // 自定义 Agent：显式 state thinking（带工具名）
    appendLine(customFile,
               QStringLiteral("{\"state\":\"thinking\",\"tool\":\"bash\"}"));
    monitor.pollNow();
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toString(), QStringLiteral("myai"));
    QCOMPARE(spy.at(1).at(1).toString(), QStringLiteral("My AI"));
    QCOMPARE(spy.at(1).at(2).toString(), QStringLiteral("thinking"));
    QCOMPARE(spy.at(1).at(3).toString(), QStringLiteral("bash"));

    // 自定义 Agent：事件名映射 Stop → attention；显式 event 保留在 eventName
    appendLine(customFile, QStringLiteral("{\"event\":\"Stop\"}"));
    monitor.pollNow();
    QCOMPARE(spy.count(), 3);
    QCOMPARE(spy.at(2).at(2).toString(), QStringLiteral("attention"));
    QCOMPARE(spy.at(2).at(4).toString(), QStringLiteral("Stop"));

    // 半行缓冲：不带换行的半行先不触发，补齐换行后才发
    {
        QFile file(customFile);
        QVERIFY(file.open(QIODevice::Append));
        file.write("{\"state\":\"idle\"");
    }
    monitor.pollNow();
    QCOMPARE(spy.count(), 3);
    appendLine(customFile, QStringLiteral("}"));
    monitor.pollNow();
    QCOMPARE(spy.count(), 4);
    QCOMPARE(spy.at(3).at(2).toString(), QStringLiteral("idle"));

    // 不认识的事件名：忽略
    appendLine(customFile, QStringLiteral("{\"event\":\"TotallyUnknown\"}"));
    monitor.pollNow();
    QCOMPARE(spy.count(), 4);

    // DSH 回到 idle（working → idle 边沿）→ 统一状态 idle
    appendLine(dshFile, QStringLiteral("{\"event\":\"AgentStatus\",\"state\":\"idle\"}"));
    monitor.pollNow();
    QCOMPARE(spy.count(), 5);
    QCOMPARE(spy.at(4).at(2).toString(), QStringLiteral("idle"));
    monitor.stop();
    QVERIFY(!monitor.active());
}

void TestAgentLink::personaPhrasesBasics() {
    using namespace pet::persona;
    // 内置两套预设：28 个事件、每事件 3 条变体
    QCOMPARE(builtinModes(), (QStringList{QStringLiteral("legacy"), QStringLiteral("whale_maid")}));
    const QStringList keys = phraseKeys();
    QCOMPARE(keys.size(), 28);
    QVERIFY(keys.contains(QStringLiteral("thinking")));
    QVERIFY(keys.contains(QStringLiteral("done.success")));
    QVERIFY(keys.contains(QStringLiteral("model_access.one")));
    QVERIFY(keys.contains(QStringLiteral("activity.default")));
    const QJsonObject legacy = builtinPreset(QStringLiteral("legacy"));
    QCOMPARE(legacy.value(QStringLiteral("thinking")).toArray().size(), 3);
    QCOMPARE(legacy.value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("{name} 正在思考。"));
    const QJsonObject maid = builtinPreset(QStringLiteral("whale_maid"));
    QVERIFY(maid.value(QStringLiteral("thinking")).toArray().at(0).toString()
                 != legacy.value(QStringLiteral("thinking")).toArray().at(0).toString());
    QVERIFY(builtinPreset(QStringLiteral("unknown")).isEmpty());
    QCOMPARE(publicDialogueEvents().size(), 5);
    QVERIFY(defaultPhrases().value(QStringLiteral("start")).toString().contains(QStringLiteral("{name}")));
    QCOMPARE(cleanMode(QStringLiteral("WHALE_MAID")), QStringLiteral("whale_maid"));
    QCOMPARE(cleanMode(QStringLiteral("bogus")), QStringLiteral("legacy"));

    // 模板渲染：替换 / 未知占位符原样保留 / 转义花括号 / autohide 清理
    QHash<QString, QString> values;
    values.insert(QStringLiteral("name"), QStringLiteral("大肥鱼"));
    QCOMPARE(renderTemplate(QStringLiteral("{name} 正在思考。"), values),
             QStringLiteral("大肥鱼 正在思考。"));
    QCOMPARE(renderTemplate(QStringLiteral("{name} 用 {unknown}"), values),
             QStringLiteral("大肥鱼 用 {unknown}"));
    QCOMPARE(renderTemplate(QStringLiteral("{{literal}} {name}"), values),
             QStringLiteral("{literal} 大肥鱼"));
    QCOMPARE(renderTemplate(QStringLiteral("当前会话 {sessionName} 中，{name} 干活"), values,
                            {QStringLiteral("sessionName")}),
             QStringLiteral("当前会话 中，大肥鱼 干活"));
    QCOMPARE(renderTemplate(QStringLiteral("A（{body}）"), values, {QStringLiteral("body")}),
             QStringLiteral("A"));

    // PhrasePicker：同 key 轮换变体（不连续重复）
    PhrasePicker picker;
    const QString first = picker.get(QStringLiteral("legacy"), QStringLiteral("thinking"),
                                     QStringLiteral("fallback"), values);
    const QString second = picker.get(QStringLiteral("legacy"), QStringLiteral("thinking"),
                                      QStringLiteral("fallback"), values);
    QCOMPARE(first, legacy.value(QStringLiteral("thinking")).toArray().at(0).toString()
                        .replace(QStringLiteral("{name}"), QStringLiteral("大肥鱼")));
    QVERIFY(second != first);
    // 未知 key → 原样返回 fallback
    QCOMPARE(picker.get(QStringLiteral("legacy"), QStringLiteral("nope"),
                        QStringLiteral("兜底")),
             QStringLiteral("兜底"));

    // 自定义：双层（agents 层覆盖 global）/ 旧扁平
    QJsonObject phrases = normalizeDialoguePhrases(QJsonDocument::fromJson(R"({
        "global": {"thinking": ["全局：{name} 想想想"], "start": ["开始啦 {name}"]},
        "agents": {"dsh": {"thinking": ["DSH 专属：{name} 思考中"]}}
    })").object());
    QVERIFY(phrases.contains(QStringLiteral("global")));
    QCOMPARE(phraseForAgent(phrases, QStringLiteral("dsh"), QStringLiteral("thinking"))
                 .toArray().at(0).toString(),
             QStringLiteral("DSH 专属：{name} 思考中"));
    QCOMPARE(phraseForAgent(phrases, QStringLiteral("claude"), QStringLiteral("thinking"))
                 .toArray().at(0).toString(),
             QStringLiteral("全局：{name} 想想想"));
    QCOMPARE(phraseForAgent(phrases, QString(), QStringLiteral("start")).toArray().at(0).toString(),
             QStringLiteral("开始啦 {name}"));
    // phraseForMode：custom 命中自定义；未命中回落 fallback（并渲染占位符）
    PhrasePicker p2;
    QCOMPARE(phraseForMode(p2, QStringLiteral("custom"), phrases, QStringLiteral("thinking"),
                           QStringLiteral("兜底 {name}"), values, {}, QStringLiteral("dsh")),
             QStringLiteral("DSH 专属：大肥鱼 思考中"));
    QCOMPARE(phraseForMode(p2, QStringLiteral("custom"), phrases, QStringLiteral("agent.error"),
                           QStringLiteral("兜底 {name}"), values),
             QStringLiteral("兜底 大肥鱼"));
    // legacy 模式不受自定义台词影响
    QVERIFY(phraseForMode(p2, QStringLiteral("legacy"), phrases, QStringLiteral("thinking"),
                          QStringLiteral("兜底"), values)
                .startsWith(QStringLiteral("大肥鱼")));
    // 旧扁平：整张表就是 global 层
    const QJsonObject flat = normalizeDialoguePhrases(QJsonDocument::fromJson(
        R"({"thinking": ["扁平：{name}"]})").object());
    QVERIFY(!flat.contains(QStringLiteral("global")));
    QCOMPARE(phraseForAgent(flat, QStringLiteral("dsh"), QStringLiteral("thinking"))
                 .toArray().at(0).toString(),
             QStringLiteral("扁平：{name}"));

    // 清洗：单事件 ≤8 条、每条 ≤240 字、空项丢弃
    const QJsonObject cleaned = cleanPhraseEvents(QJsonDocument::fromJson(R"({
        "thinking": ["  a  ", "", "b", "c", "d", "e", "f", "g", "h", "i"],
        "long": "x"
    })").object());
    QCOMPARE(cleaned.value(QStringLiteral("thinking")).toArray().size(), 8);
    QCOMPARE(cleaned.value(QStringLiteral("thinking")).toArray().at(0).toString(),
             QStringLiteral("a"));
    QCOMPARE(cleaned.value(QStringLiteral("long")).toString(), QStringLiteral("x"));

    // 迁移：旧事件键改名 + 旧占位符（幂等）
    QJsonObject legacyPhrases = QJsonDocument::fromJson(R"({
        "global": {"rate_limit.one": ["{name} 限流 {source} {errorText}"],
                   "thinking": ["{name} 想"]}
    })").object();
    migrateDialoguePhrases(legacyPhrases);
    const QJsonObject global = legacyPhrases.value(QStringLiteral("global")).toObject();
    QVERIFY(!global.contains(QStringLiteral("rate_limit.one")));
    QVERIFY(global.contains(QStringLiteral("model_access.one")));
    QCOMPARE(global.value(QStringLiteral("model_access.one")).toArray().at(0).toString(),
             QStringLiteral("{name} 限流 {failureType} {errorMessage}"));
    migrateDialoguePhrases(legacyPhrases);  // 幂等
    QCOMPARE(legacyPhrases.value(QStringLiteral("global")).toObject()
                 .value(QStringLiteral("model_access.one")).toArray().at(0).toString(),
             QStringLiteral("{name} 限流 {failureType} {errorMessage}"));
}


void TestAgentLink::builtinMonitorsParsingAndHooks() {
    // 1) Cursor transcript 行解析（未知行不默认 working）
    QCOMPARE(cursorLineState(QJsonObject{{"role", "user"}}), QStringLiteral("thinking"));
    QCOMPARE(cursorLineState(QJsonObject{
                 {"role", "assistant"},
                 {"message", QJsonObject{{"content", QJsonArray{
                     QJsonObject{{"type", "text"}, {"text", "hi"}},
                     QJsonObject{{"type", "tool_use"}, {"name", "bash"}}}}}}}),
             QStringLiteral("working"));
    QCOMPARE(cursorLineTool(QJsonObject{
                 {"role", "assistant"},
                 {"message", QJsonObject{{"content", QJsonArray{
                     QJsonObject{{"type", "tool_use"}, {"name", "edit"}}}}}}}),
             QStringLiteral("edit"));
    QCOMPARE(cursorLineState(QJsonObject{
                 {"role", "assistant"},
                 {"message", QJsonObject{{"content", QJsonArray{
                     QJsonObject{{"type", "text"}, {"text", "done"}}}}}}}),
             QStringLiteral("idle"));
    QCOMPARE(cursorLineState(QJsonObject{{"role", "system"}}), QString());
    QCOMPARE(cursorLineState(QJsonObject{{"state", "attention"}}), QStringLiteral("attention"));

    // 2) OpenCode SQLite event 表解析
    QCOMPARE(opencodeEventState(QStringLiteral("message.updated"),
                                R"({"info":{"role":"user"}})"),
             QStringLiteral("thinking"));
    QCOMPARE(opencodeEventState(QStringLiteral("message.updated"),
                                R"({"info":{"role":"assistant"}})"),
             QString());
    QCOMPARE(opencodeEventState(QStringLiteral("message.part.updated"),
                                R"({"part":{"type":"step-start"}})"),
             QStringLiteral("working"));
    QCOMPARE(opencodeEventState(QStringLiteral("message.part.updated"),
                                R"({"part":{"type":"reasoning"}})"),
             QStringLiteral("thinking"));
    QCOMPARE(opencodeEventState(QStringLiteral("message.part.updated"),
                                R"({"part":{"type":"step-finish","reason":"tool-calls"}})"),
             QString());
    QCOMPARE(opencodeEventState(QStringLiteral("message.part.updated"),
                                R"({"part":{"type":"step-finish","reason":"stop"}})"),
             QStringLiteral("idle"));
    QCOMPARE(opencodeEventState(QStringLiteral("session.created"), R"({})"),
             QStringLiteral("idle"));
    QCOMPARE(opencodeEventTool(QStringLiteral("message.part.updated"),
                               R"({"part":{"type":"tool","tool":"read"}})"),
             QStringLiteral("read"));
    QCOMPARE(opencodeEventTool(QStringLiteral("session.created"), R"({})"), QString());
    QCOMPARE(opencodeEventState(QStringLiteral("unknown.event"), R"({})"), QString());

    // 3) Claude hooks 注入/卸载（保留用户条目 + 幂等 + 坏 JSON 不覆盖）
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString eventsDir = temp.path() + QStringLiteral("/agent-events");
    const QString settingsPath = temp.path() + QStringLiteral("/settings.json");
    {
        QFile file(settingsPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(R"({"hooks":{"PreToolUse":[{"matcher":"*","hooks":[{"type":"command","command":"my-own-hook"}]}]}})");
    }
    QVERIFY(ClaudeHooks::installHooks(eventsDir, settingsPath));
    QVERIFY(QFileInfo::exists(ClaudeHooks::hookScriptPath(eventsDir)));
    auto readHooks = [&]() -> QJsonObject {
        QFile file(settingsPath);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        return QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("hooks")).toObject();
    };
    QJsonObject hooks = readHooks();
    QCOMPARE(hooks.size(), ClaudeHooks::hookEvents().size());
    const QJsonArray pre = hooks.value(QStringLiteral("PreToolUse")).toArray();
    QCOMPARE(pre.size(), 2);
    QCOMPARE(pre.at(0).toObject().value(QStringLiteral("hooks")).toArray()
                 .at(0).toObject().value(QStringLiteral("command")).toString(),
             QStringLiteral("my-own-hook"));
    QVERIFY(ClaudeHooks::isOurHookEntry(pre.at(1)));
    QVERIFY(!ClaudeHooks::isOurHookEntry(pre.at(0)));
    QVERIFY(pre.at(1).toObject().value(QStringLiteral("hooks")).toArray()
                .at(0).toObject().value(QStringLiteral("command")).toString()
                .contains(QStringLiteral("PreToolUse")));
    // 幂等重复注入
    QVERIFY(ClaudeHooks::installHooks(eventsDir, settingsPath));
    QCOMPARE(readHooks().value(QStringLiteral("PreToolUse")).toArray().size(), 2);
    // 卸载只删自己的条目
    QVERIFY(ClaudeHooks::uninstallHooks(settingsPath));
    hooks = readHooks();
    QCOMPARE(hooks.size(), 1);
    QCOMPARE(hooks.value(QStringLiteral("PreToolUse")).toArray().size(), 1);
    QCOMPARE(hooks.value(QStringLiteral("PreToolUse")).toArray().at(0)
                 .toObject().value(QStringLiteral("hooks")).toArray().at(0)
                 .toObject().value(QStringLiteral("command")).toString(),
             QStringLiteral("my-own-hook"));

    // 坏 JSON 绝不覆盖用户已有配置
    {
        QFile file(settingsPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("{ broken json");
    }
    QVERIFY(!ClaudeHooks::installHooks(eventsDir, settingsPath));
    QFile verify(settingsPath);
    QVERIFY(verify.open(QIODevice::ReadOnly));
    QCOMPARE(verify.readAll(), QByteArray("{ broken json"));
}

void TestAgentLink::builtinMonitorsCursorAndOpenCode() {
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const QString dataDir = temp.path() + QStringLiteral("/data");
    const QString homeDir = temp.path() + QStringLiteral("/home");
    const QString eventsDir = BuiltinAgentMonitors::eventsDirFor(dataDir);
    QVERIFY(QDir().mkpath(eventsDir));
    auto appendLine = [](const QString &path, const QString &line) {
        QFile file(path);
        QVERIFY(file.open(QIODevice::Append));
        file.write(line.toUtf8() + "\n");
        file.close();
    };

    BuiltinAgentMonitors monitors(dataDir, homeDir);
    monitors.setCursorScanIntervalMs(0);
    QSignalSpy spy(&monitors, &BuiltinAgentMonitors::stateChanged);
    monitors.applyConfig(QJsonObject{
        {QStringLiteral("claude"), true},
        {QStringLiteral("cursor"), true},
        {QStringLiteral("opencode"), true}});

    // 历史内容（开启前已存在）不回放
    const QString claudeEvents = QDir(eventsDir).filePath(QStringLiteral("claude.jsonl"));
    appendLine(claudeEvents, QStringLiteral(R"({"event":"UserPromptSubmit"})"));
    monitors.poll();
    QCOMPARE(spy.count(), 0);

    // Claude 统一协议新事件
    appendLine(claudeEvents,
               QStringLiteral(R"({"event":"PreToolUse","tool":"bash"})"));
    monitors.poll();
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("claude"));
    QCOMPARE(spy.at(0).at(1).toString(), QStringLiteral("Claude Code"));
    QCOMPARE(spy.at(0).at(2).toString(), QStringLiteral("working"));
    QCOMPARE(spy.at(0).at(3).toString(), QStringLiteral("bash"));

    // Cursor transcript 直读（24h 内文件）
    const QString transcriptDir = QDir(BuiltinAgentMonitors::cursorBaseFor(homeDir)).filePath(
        QStringLiteral("proj/agent-transcripts"));
    QVERIFY(QDir().mkpath(transcriptDir));
    const QString transcript = QDir(transcriptDir).filePath(QStringLiteral("t1.jsonl"));
    appendLine(transcript, QStringLiteral(R"({"role":"user","message":{"content":[]}})"));
    appendLine(transcript, QStringLiteral(
        R"({"role":"assistant","message":{"content":[{"type":"tool_use","name":"edit"}]}})"));
    monitors.poll();  // 首次发现：初始化游标到末尾，不回放
    QCOMPARE(spy.count(), 1);
    appendLine(transcript, QStringLiteral(R"({"role":"assistant","message":{"content":[]}})"));
    monitors.poll();
    QCOMPARE(spy.count(), 2);
    QCOMPARE(spy.at(1).at(0).toString(), QStringLiteral("cursor"));
    QCOMPARE(spy.at(1).at(2).toString(), QStringLiteral("idle"));

    // OpenCode SQLite：建库 + 历史行 backfill + 主/子会话新事件
    const QString dbPath = BuiltinAgentMonitors::openCodeDbFor(homeDir);
    QVERIFY(QDir().mkpath(QFileInfo(dbPath).absolutePath()));
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("t35_seed"));
        db.setDatabaseName(dbPath);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec(QStringLiteral("CREATE TABLE event (id INTEGER PRIMARY KEY, type TEXT, data TEXT)")));
        QVERIFY(q.exec(QStringLiteral("CREATE TABLE session (id TEXT PRIMARY KEY, parent_id TEXT)")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO event(rowid,type,data) VALUES(1,'message.part.updated',"
            "'{\"sessionID\":\"root\",\"part\":{\"type\":\"step-start\"}}')")));
        QVERIFY(q.exec(QStringLiteral("INSERT INTO session(id,parent_id) VALUES('root',NULL)")));
        QVERIFY(q.exec(QStringLiteral("INSERT INTO session(id,parent_id) VALUES('sub','root')")));
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("t35_seed"));
    monitors.poll();  // backfill 初始化，历史事件不回放
    QCOMPARE(spy.count(), 2);

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("t35_append"));
        db.setDatabaseName(dbPath);
        QVERIFY(db.open());
        QSqlQuery q(db);
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO event(rowid,type,data) VALUES(2,'message.part.updated',"
            "'{\"sessionID\":\"root\",\"part\":{\"type\":\"step-start\"}}')")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO event(rowid,type,data) VALUES(3,'message.part.updated',"
            "'{\"sessionID\":\"root\",\"part\":{\"type\":\"tool\",\"tool\":\"bash\"}}')")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO event(rowid,type,data) VALUES(4,'message.part.updated',"
            "'{\"sessionID\":\"sub\",\"part\":{\"type\":\"step-start\"}}')")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO event(rowid,type,data) VALUES(5,'message.part.updated',"
            "'{\"sessionID\":\"root\",\"part\":{\"type\":\"step-finish\",\"reason\":\"tool-calls\"}}')")));
        QVERIFY(q.exec(QStringLiteral(
            "INSERT INTO event(rowid,type,data) VALUES(6,'message.part.updated',"
            "'{\"sessionID\":\"root\",\"part\":{\"type\":\"step-finish\",\"reason\":\"stop\"}}')")));
        db.close();
    }
    QSqlDatabase::removeDatabase(QStringLiteral("t35_append"));
    monitors.poll();
    // 期望 3 条：working(step-start)、tool 事件 working、idle(step-finish stop)；
    // 子代理 session 与 tool-calls 中间态均忽略。
    QCOMPARE(spy.count(), 5);
    QCOMPARE(spy.at(2).at(0).toString(), QStringLiteral("opencode"));
    QCOMPARE(spy.at(2).at(1).toString(), QStringLiteral("OpenCode"));
    QCOMPARE(spy.at(2).at(2).toString(), QStringLiteral("working"));
    QCOMPARE(spy.at(3).at(3).toString(), QStringLiteral("bash"));
    QCOMPARE(spy.at(4).at(2).toString(), QStringLiteral("idle"));
    QSqlDatabase::database(QStringLiteral("agentlink_opencode_ro")).close();
    QSqlDatabase::removeDatabase(QStringLiteral("agentlink_opencode_ro"));
}

void TestAgentLink::busyAgentOwnsProcessGuard() {
    // M4-T40 G2.5 识屏避让：联动开启且该 Agent 正忙（thinking/working）时命中。
    const QJsonObject config = cleanAgentLink(QJsonObject{
        {QStringLiteral("dsh"), true},
        {QStringLiteral("cursor"), true},
        {QStringLiteral("opencode"), true},
        {QStringLiteral("claude"), true},
    });
    QHash<QString, QString> states;
    states.insert(QStringLiteral("opencode"), QStringLiteral("working"));
    states.insert(QStringLiteral("cursor"), QStringLiteral("thinking"));
    states.insert(QStringLiteral("dsh"), QStringLiteral("working"));
    states.insert(QStringLiteral("claude"), QStringLiteral("working"));
    // 进程名识别：opencode / cursor（大小写不敏感）。
    QVERIFY(busyAgentOwnsProcess(config, states, QStringLiteral("OpenCode.EXE")));
    QVERIFY(busyAgentOwnsProcess(config, states, QStringLiteral("cursor.exe")));
    QVERIFY(busyAgentOwnsProcess(config, states, QStringLiteral("cursor.exe"),
                                 QStringLiteral("anything")));
    QVERIFY(!busyAgentOwnsProcess(config, states, QStringLiteral("chrome.exe")));
    QVERIFY(!busyAgentOwnsProcess(config, states, QStringLiteral("claude.exe")));  // claude 不映射
    // 窗口标题识别：dsh（含 deepseek harness，大小写不敏感）。
    QVERIFY(busyAgentOwnsProcess(config, states, QStringLiteral("chrome.exe"),
                                 QStringLiteral("DeepSeek Harness - Chrome")));
    QVERIFY(!busyAgentOwnsProcess(config, states, QStringLiteral("chrome.exe"),
                                  QStringLiteral("DeepSeek 网页版")));
    // 状态不是忙（attention/idle/缺席）→ 不避让。
    QHash<QString, QString> idleStates = states;
    idleStates.insert(QStringLiteral("opencode"), QStringLiteral("attention"));
    idleStates.insert(QStringLiteral("dsh"), QStringLiteral("idle"));
    QVERIFY(!busyAgentOwnsProcess(config, idleStates, QStringLiteral("opencode.exe")));
    QVERIFY(!busyAgentOwnsProcess(config, idleStates, QStringLiteral("chrome.exe"),
                                  QStringLiteral("DeepSeek Harness")));
    QVERIFY(!busyAgentOwnsProcess(config, QHash<QString, QString>(),
                                  QStringLiteral("cursor.exe")));
    // 联动开关关闭 → 即使正忙也不避让。
    const QJsonObject off = cleanAgentLink(QJsonObject{
        {QStringLiteral("dsh"), false},
        {QStringLiteral("cursor"), false},
        {QStringLiteral("opencode"), false},
    });
    QVERIFY(!busyAgentOwnsProcess(off, states, QStringLiteral("opencode.exe")));
    QVERIFY(!busyAgentOwnsProcess(off, states, QStringLiteral("cursor.exe")));
    QVERIFY(!busyAgentOwnsProcess(off, states, QStringLiteral("chrome.exe"),
                                  QStringLiteral("DeepSeek Harness")));
}

void TestAgentLink::modelAccessStreakAndAlerts() {
    using namespace pet::modelaccess;
    QVERIFY(isModelAccessCode(QStringLiteral("429")));
    QVERIFY(isModelAccessCode(QStringLiteral("RESOURCE_EXHAUSTED")));
    QVERIFY(isModelAccessCode(QStringLiteral("TIMEOUT")));
    QVERIFY(isModelAccessCode(QStringLiteral("ECONNRESET")));
    QVERIFY(!isModelAccessCode(QStringLiteral("500")));
    QVERIFY(isModelAccessMessage(QStringLiteral("upstream response headers timed out before streaming")));
    QVERIFY(isModelAccessMessage(QStringLiteral("Rate limit exceeded")));
    QVERIFY(!isModelAccessMessage(QStringLiteral("invalid tool arguments")));

    Tracker tracker;
    auto retryEvent = [](const QString &sid, const QString &code, const QString &msg = QString()) {
        QJsonObject failure;
        failure.insert(QStringLiteral("code"), code);
        failure.insert(QStringLiteral("message"), msg);
        QJsonObject data;
        data.insert(QStringLiteral("failure"), failure);
        data.insert(QStringLiteral("provider"), QStringLiteral("deepseek"));
        data.insert(QStringLiteral("model"), QStringLiteral("ds-chat"));
        QJsonObject rec;
        rec.insert(QStringLiteral("source"), QStringLiteral("dsh"));
        rec.insert(QStringLiteral("sessionId"), sid);
        rec.insert(QStringLiteral("event"), QStringLiteral("llm/retry"));
        rec.insert(QStringLiteral("data"), data);
        return rec;
    };
    auto textFn = [](int count) {
        return QStringLiteral("模型访问失败 %1 次").arg(count);
    };
    auto first = tracker.consumeAndAlert(QStringLiteral("dsh"), retryEvent(QStringLiteral("s1"), QStringLiteral("429")),
                                         1000, textFn);
    QVERIFY(first.has_value());
    QCOMPARE(first->count, 1);
    QCOMPARE(first->text, QStringLiteral("模型访问失败 1 次"));
    QCOMPARE(tracker.streakCount(QStringLiteral("dsh"), QStringLiteral("s1")), 1);

    auto second = tracker.consumeAndAlert(QStringLiteral("dsh"), retryEvent(QStringLiteral("s1"), QStringLiteral("TIMEOUT")),
                                          2000, textFn);
    QVERIFY(second.has_value());
    QCOMPARE(second->count, 2);  // 冷却内合并，计数推进
    QVERIFY(second->text.contains(QStringLiteral("2 次")));
    // 不同 session 隔离
    auto other = tracker.consumeAndAlert(QStringLiteral("dsh"), retryEvent(QStringLiteral("s2"), QStringLiteral("429")),
                                         2000, textFn);
    QVERIFY(other.has_value());
    QCOMPARE(other->count, 1);
    QCOMPARE(tracker.streakCount(QStringLiteral("dsh"), QStringLiteral("s1")), 2);
    QCOMPARE(tracker.streakCount(QStringLiteral("dsh"), QStringLiteral("s2")), 1);
    // 无 sessionId 不合并
    QVERIFY(!tracker.consume(QStringLiteral("dsh"), retryEvent(QString(), QStringLiteral("429"))).has_value());

    // 非模型访问错误 / 成功生命周期事件重置 streak
    QJsonObject turnStart;
    turnStart.insert(QStringLiteral("sessionId"), QStringLiteral("s1"));
    turnStart.insert(QStringLiteral("event"), QStringLiteral("turn/start"));
    QVERIFY(!tracker.consume(QStringLiteral("dsh"), turnStart).has_value());
    QCOMPARE(tracker.streakCount(QStringLiteral("dsh"), QStringLiteral("s1")), 0);

    // 30s 硬上限后重新开一轮提醒
    (void)tracker.consumeAndAlert(QStringLiteral("dsh"), retryEvent(QStringLiteral("s2"), QStringLiteral("429")),
                                  5000, textFn);
    auto reopened = tracker.consumeAndAlert(QStringLiteral("dsh"), retryEvent(QStringLiteral("s2"), QStringLiteral("429")),
                                            40000, textFn);
    QVERIFY(reopened.has_value());
    QCOMPARE(reopened->count, 3);  // 提醒窗口重开，但沿用桥端实际连续计数
    tracker.clear();
    QVERIFY(tracker.consumeAndAlert(QStringLiteral("dsh"), retryEvent(QStringLiteral("s2"), QStringLiteral("429")),
                                    41000, textFn).has_value());
}

void TestAgentLink::completionGuardConfirmAndCooldown() {
    CompletionGuard guard;
    const QString agent = QStringLiteral("dsh");
    const QString owner = QStringLiteral("dsh-1234.jsonl");

    // busy → success：排定 800ms 确认，800ms 前不出决策，到期出 done.success
    QVERIFY(!guard.observeState(agent, owner, QStringLiteral("working"), QStringLiteral("tool/call"), 1000));
    QVERIFY(guard.isBusy(agent));
    QVERIFY(guard.observeState(agent, owner, QStringLiteral("success"), QStringLiteral("turn/end"), 2000));
    QVERIFY(!guard.isBusy(agent));
    QVERIFY(guard.hasPending(agent));
    QVERIFY(guard.fire(2799).isEmpty());
    const auto done = guard.fire(2800);
    QCOMPARE(done.size(), 1);
    QCOMPARE(done.at(0).key, QStringLiteral("done.success"));
    QVERIFY(done.at(0).restoreIdle);

    // 5s 冷却内再次完成不弹（9000+800 < 2800+5000）
    guard.observeState(agent, owner, QStringLiteral("thinking"), QString(), 4000);
    QVERIFY(guard.observeState(agent, owner, QStringLiteral("success"), QStringLiteral("turn/end"), 4500));
    QVERIFY(guard.fire(5300).isEmpty());

    // aborted（turn/end → idle）：只回待机，绝不排定完成确认
    guard.observeState(agent, owner, QStringLiteral("thinking"), QString(), 9000);
    QVERIFY(!guard.observeState(agent, owner, QStringLiteral("idle"), QStringLiteral("turn/end"), 9500));
    QVERIFY(!guard.hasPending(agent));
    QVERIFY(guard.fire(11000).isEmpty());

    // Claude Stop（busy→attention，eventName=Stop）：800ms 确认后出 done.attention
    guard.observeState(agent, owner, QStringLiteral("working"), QStringLiteral("PreToolUse"), 15000);
    QVERIFY(guard.observeState(agent, owner, QStringLiteral("attention"), QStringLiteral("Stop"), 16000));
    const auto stop = guard.fire(16800);
    QCOMPARE(stop.size(), 1);
    QCOMPARE(stop.at(0).key, QStringLiteral("done.attention"));

    // 期间回忙取消确认（SubagentStop 后主 Agent 继续干活）
    guard.observeState(agent, owner, QStringLiteral("working"), QString(), 20000);
    QVERIFY(guard.observeState(agent, owner, QStringLiteral("attention"), QStringLiteral("SubagentStop"), 21000));
    guard.observeState(agent, owner, QStringLiteral("working"), QString(), 21200);
    QVERIFY(guard.fire(23000).isEmpty());

    // live turn/end 身份去重 + 硬失败闸
    guard.reset();
    guard.observeState(agent, owner, QStringLiteral("thinking"), QString(), 30000);
    QVERIFY(guard.observeTurnEnd(agent, owner, QStringLiteral("sess:1:7"), false, 31000));
    QVERIFY(!guard.observeTurnEnd(agent, owner, QStringLiteral("sess:1:7"), false, 31010));
    QVERIFY(guard.hasPending(agent));  // 去重不重复排定，原确认仍在
    QCOMPARE(guard.fire(31800).size(), 1);
    guard.observeState(agent, owner, QStringLiteral("thinking"), QString(), 40000);
    QVERIFY(!guard.observeTurnEnd(agent, owner, QStringLiteral("sess:1:7"), false, 41000));
    guard.markFailure(agent, owner, 41100);
    QVERIFY(!guard.hasPending(agent));
    QVERIFY(guard.fire(42000).isEmpty());
}

void TestAgentLink::writerLivenessPidAndProbe() {
    QCOMPARE(pidFromWriterFile(QStringLiteral("dsh-12345.jsonl")), std::optional<int>(12345));
    QVERIFY(!pidFromWriterFile(QStringLiteral("dsh.jsonl")).has_value());
    QVERIFY(!pidFromWriterFile(QStringLiteral("dsh-abc.jsonl")).has_value());
    QVERIFY(!pidFromWriterFile(QStringLiteral("other-42.jsonl")).has_value());

    const int selfPid = static_cast<int>(QCoreApplication::applicationPid());
    QCOMPARE(isPidAlive(selfPid), std::optional<bool>(true));
    QCOMPARE(isPidAlive(-1), std::optional<bool>(std::nullopt));

    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost, 0));
    const int port = static_cast<int>(server.serverPort());
    const QList<int> alive = probePorts({port}, 100);
    QVERIFY(alive.contains(port));
    server.close();
    QVERIFY(!probePorts({port}, 60).contains(port));
}

void TestAgentLink::linkAnimRotationAndFailPick() {
    const QStringList acts{QStringLiteral("写代码"), QStringLiteral("吃Token"),
                           QStringLiteral("轻快记录"), QStringLiteral("漂浮踏步")};
    int seq = 0;
    QCOMPARE(nextLinkAnim(acts, &seq), QStringLiteral("写代码"));
    QCOMPARE(nextLinkAnim(acts, &seq), QStringLiteral("吃Token"));
    QCOMPARE(nextLinkAnim(acts, &seq), QStringLiteral("轻快记录"));
    QCOMPARE(nextLinkAnim(acts, &seq), QStringLiteral("吃Token"));
    QCOMPARE(nextLinkAnim(acts, &seq), QStringLiteral("写代码"));
    QCOMPARE(nextLinkAnim(acts, &seq), QStringLiteral("漂浮踏步"));
    const QStringList generic{QStringLiteral("打字中"), QStringLiteral("伸懒腰")};
    seq = 0;
    QCOMPARE(nextLinkAnim(generic, &seq), QStringLiteral("打字中"));
    QCOMPARE(nextLinkAnim(generic, &seq), QStringLiteral("打字中"));
    QCOMPARE(nextLinkAnim(generic, &seq), QStringLiteral("伸懒腰"));
    QVERIFY(nextLinkAnim({}, &seq).isEmpty());
    QCOMPARE(pickFailAnim({QStringLiteral("待机"), QStringLiteral("冒烟倒下")}),
             QStringLiteral("冒烟倒下"));
    QVERIFY(pickFailAnim({QStringLiteral("写代码")}).isEmpty());
}

void TestAgentLink::alertQueuePriorityAndResolve() {
    AlertQueue q;
    AlertItem normal;
    normal.id = QStringLiteral("n1");
    normal.text = QStringLiteral("普通提示");
    normal.priority = 3;
    QVERIFY(q.enqueue(normal));
    QCOMPARE(q.current()->id, QStringLiteral("n1"));

    // 同 id 就地替换，不排队
    AlertItem replace = normal;
    replace.text = QStringLiteral("普通提示更新");
    QVERIFY(q.enqueue(replace));
    QCOMPARE(q.pendingCount(), 0);
    QCOMPARE(q.current()->text, QStringLiteral("普通提示更新"));

    // 常驻审批（priority=0）抢占普通提示，被抢占的非 sticky 普通提示不回队
    AlertItem approval;
    approval.id = QStringLiteral("approval:dsh:s1:req1");
    approval.text = QStringLiteral("审批中");
    approval.priority = 0;
    approval.sticky = true;
    approval.alertType = QStringLiteral("approval");
    QVERIFY(q.enqueue(approval));
    QCOMPARE(q.current()->id, approval.id);
    QCOMPARE(q.pendingCount(), 0);
    QCOMPARE(q.current()->preemptedAlertId, QStringLiteral("n1"));

    // 第二条审批排队，一次只展示一条
    AlertItem approval2 = approval;
    approval2.id = QStringLiteral("approval:dsh:s2:req2");
    QVERIFY(q.enqueue(approval2));
    QCOMPARE(q.current()->id, approval.id);
    QCOMPARE(q.pendingCount(), 1);

    // 精确撤销队首展示项 → 自动弹出下一条
    QVERIFY(q.resolve(approval.id).has_value());
    QCOMPARE(q.current()->id, approval2.id);
    QCOMPARE(q.pendingCount(), 0);

    // 前缀定向清理（DSH 离线）
    QCOMPARE(q.idsByPrefix(QStringLiteral("approval:dsh:")).size(), 1);
    QCOMPARE(q.clearByType(QStringLiteral("approval")), 1);
    QVERIFY(!q.hasActive());
}

void TestAgentLink::activityThrottleAndLabels() {
    QCOMPARE(activityToolLabel(QStringLiteral("read")), QStringLiteral("正在读文件"));
    QCOMPARE(activityToolLabel(QStringLiteral("bash")), QStringLiteral("正在跑命令"));
    QCOMPARE(activityToolLabel(QStringLiteral("unknown_cmd")), QStringLiteral("正在调用工具"));
    QCOMPARE(activityPhraseKey(QStringLiteral("read_page")), QStringLiteral("activity.read"));
    QCOMPARE(activityPhraseKey(QStringLiteral("WebSearch")), QStringLiteral("activity.search"));
    QCOMPARE(activityPhraseKey(QStringLiteral("edit")), QStringLiteral("activity.edit"));
    QCOMPARE(activityPhraseKey(QStringLiteral("bash")), QStringLiteral("activity.run"));
    QCOMPARE(activityPhraseKey(QStringLiteral("task")), QStringLiteral("activity.default"));
    QCOMPARE(truncateActivityText(QStringLiteral("abcdef"), 3), QStringLiteral("abc…"));
    QCOMPARE(truncateActivityText(QStringLiteral("abc"), 3), QStringLiteral("abc"));

    ActivityThrottle throttle;
    QVERIFY(throttle.allow(QStringLiteral("dsh"), QStringLiteral("正在读文件"), 1000));
    QVERIFY(!throttle.allow(QStringLiteral("dsh"), QStringLiteral("正在读文件"), 5000));
    QVERIFY(throttle.allow(QStringLiteral("dsh"), QStringLiteral("正在跑命令"), 12000));
    QVERIFY(!throttle.allow(QStringLiteral("claude"), QStringLiteral("正在跑命令"), 13000));
    QVERIFY(throttle.allow(QStringLiteral("dsh"), QStringLiteral("正在读文件"), 61000));
    QVERIFY(throttle.allow(QStringLiteral("claude"), QStringLiteral("正在读文件"), 70000));
    throttle.clear();
    QVERIFY(throttle.allow(QStringLiteral("dsh"), QStringLiteral("正在读文件"), 70000));
}

QTEST_MAIN(TestAgentLink)
#include "test_agent_link.moc"