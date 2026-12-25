#pragma once

#include <QHash>
#include <QList>
#include <QString>

#include <optional>

namespace pet::agentlink {

constexpr qint64 kDoneConfirmMs = 800;
constexpr qint64 kDoneCooldownMs = 5000;
constexpr int kTurnIdentityMemory = 512;

struct CompletionDecision {
    QString agentKey;
    QString owner;
    QString key;  ///< "done.success" 或 "done.attention"
    bool restoreIdle = true;
};

/// 完成确认闸门（旧版 `_schedule_done_check` / `_fire_done` / `TurnCompletionTracker` /
/// `_error_marked` / `_alert_marked` 的纯逻辑合集，时钟可注入，离线可测）。
///
/// 核心契约：忙→闲/成功/Claude Stop 不立即弹「完成」；排定 800ms 确认，期间回忙、
/// 硬失败或代次变化即取消；到期过 5s 冷却后，按本写者是否出现过 attention/error
/// 选 `done.attention` 或 `done.success`；同一回合身份只排定一次。
class CompletionGuard {
public:
    /// 原始状态流入口（旧版 `_on_agent_state` 完成检测段）。返回 true = 应排定确认。
    bool observeState(const QString &agentKey, const QString &owner, const QString &state,
                      const QString &eventName, qint64 nowMs);
    /// live 桥接 turn/end 身份入口（旧版 `_on_dsh_turn_completed`）。返回 true = 应排定确认。
    bool observeTurnEnd(const QString &agentKey, const QString &owner, const QString &identity,
                        bool errorMarked, qint64 nowMs);
    /// 硬失败打标（execution/failed / llm_error）：取消待定确认并标记该写者失败。
    void markFailure(const QString &agentKey, const QString &owner, qint64 nowMs);
    /// 用户中止（turn/end reasonKind=aborted）：取消本轮完成确认，只回待机。
    void cancelPending(const QString &agentKey, qint64 nowMs);
    /// 关闭联动 / 监视器换代：清空全部簿记。
    void reset();

    /// 800ms 到期轮询，返回本轮到期的完成决策（可能为空）。
    QList<CompletionDecision> fire(qint64 nowMs);
    /// 该 Agent 当前是否处于忙态（thinking/working）。
    bool isBusy(const QString &agentKey) const;
    /// 是否存在待确认的完成项（供诊断/测试）。
    bool hasPending(const QString &agentKey) const;
    /// 当前折叠态（旧版 `_last_raw`）。
    QString foldedState(const QString &agentKey) const;

private:
    struct OwnerState {
        QString state;
        qint64 seq = 0;
    };
    struct Pending {
        QString agentKey;
        QString owner;
        qint64 dueMs = 0;
        QString cause;
    };
    using Key = QPair<QString, QString>;

    QString fold(const QString &agentKey) const;
    void cancelForOwner(const QString &agentKey, const QString &owner);
    void schedule(const QString &agentKey, const QString &owner, const QString &cause,
                  qint64 nowMs);
    bool otherWriterBusy(const QString &agentKey, const QString &owner) const;
    static bool isBusyState(const QString &state);

    QHash<Key, OwnerState> m_ownerRaw;
    QHash<QString, QString> m_lastRaw;
    QHash<Key, bool> m_errorMarked;
    QHash<Key, bool> m_alertMarked;
    QHash<QString, Pending> m_pending;
    QHash<QString, qint64> m_lastFireMs;
    QHash<QString, QList<QString>> m_turnIds;
    qint64 m_seq = 0;
};

}  // namespace pet::agentlink
