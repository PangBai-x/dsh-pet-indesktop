#include <QtTest>
#include <QJsonObject>

#include "core/AgentLinkDshState.h"

using namespace pet::agentlink;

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

QTEST_MAIN(TestAgentLink)
#include "test_agent_link.moc"
