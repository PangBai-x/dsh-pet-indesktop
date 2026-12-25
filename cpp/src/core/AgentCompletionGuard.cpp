#include "core/AgentCompletionGuard.h"

#include "core/AgentLinkDshState.h"

#include <algorithm>

namespace pet::agentlink {

namespace {

bool isBusyStr(const QString &state)
{
    return state == QLatin1String("thinking") || state == QLatin1String("working");
}

}  // namespace

bool CompletionGuard::isBusyState(const QString &state)
{
    return isBusyStr(state);
}

QString CompletionGuard::fold(const QString &agentKey) const
{
    QList<QPair<QString, qint64>> entries;
    for (auto it = m_ownerRaw.constBegin(); it != m_ownerRaw.constEnd(); ++it) {
        if (it.key().first == agentKey)
            entries.append({it.value().state, it.value().seq});
    }
    return foldWriterStates(entries);
}

QString CompletionGuard::foldedState(const QString &agentKey) const
{
    return m_lastRaw.value(agentKey);
}

bool CompletionGuard::isBusy(const QString &agentKey) const
{
    return isBusyStr(m_lastRaw.value(agentKey));
}

bool CompletionGuard::hasPending(const QString &agentKey) const
{
    return m_pending.contains(agentKey);
}

void CompletionGuard::cancelForOwner(const QString &agentKey, const QString &owner)
{
    const auto it = m_pending.constFind(agentKey);
    if (it == m_pending.constEnd())
        return;
    if (it->owner.isEmpty() || owner.isEmpty() || it->owner == owner)
        m_pending.remove(agentKey);
}

void CompletionGuard::cancelPending(const QString &agentKey, qint64)
{
    m_pending.remove(agentKey);
}

void CompletionGuard::schedule(const QString &agentKey, const QString &owner,
                               const QString &cause, qint64 nowMs)
{
    Pending pending;
    pending.agentKey = agentKey;
    pending.owner = owner;
    pending.dueMs = nowMs + kDoneConfirmMs;
    pending.cause = cause;
    m_pending.insert(agentKey, pending);
}

void CompletionGuard::markFailure(const QString &agentKey, const QString &owner, qint64 nowMs)
{
    m_errorMarked.insert({agentKey, owner}, true);
    cancelForOwner(agentKey, owner);
    Q_UNUSED(nowMs)
}

bool CompletionGuard::otherWriterBusy(const QString &agentKey, const QString &owner) const
{
    for (auto it = m_ownerRaw.constBegin(); it != m_ownerRaw.constEnd(); ++it) {
        if (it.key().first == agentKey && it.key().second != owner
            && isBusyStr(it.value().state))
            return true;
    }
    return false;
}

bool CompletionGuard::observeState(const QString &agentKey, const QString &owner,
                                   const QString &state, const QString &eventName, qint64 nowMs)
{
    const Key key{agentKey, owner};
    const QString prevOwnerState = m_ownerRaw.value(key).state;
    const QString prev = m_lastRaw.value(agentKey);
    m_ownerRaw.insert(key, OwnerState{state, ++m_seq});
    const QString folded = fold(agentKey);
    if (folded.isEmpty())
        m_lastRaw.remove(agentKey);
    else
        m_lastRaw.insert(agentKey, folded);

    const bool wasBusy = isBusyStr(prev);
    if (isBusyStr(state)) {
        // busy 入口：撤销本写者的待定确认；同周期重试清失败/需注意标记
        cancelForOwner(agentKey, owner);
        if (prevOwnerState != QLatin1String("error"))
            m_errorMarked.remove(key);
        m_alertMarked.remove(key);
        return false;
    }
    if ((state == QLatin1String("attention") || state == QLatin1String("error")) && wasBusy) {
        // busy 后的 attention/error（含 Claude Stop / SubagentStop）：不立即弹，
        // 进入 800ms 稳定确认（期间回忙则取消）。
        m_alertMarked.insert(key, true);
        if (state == QLatin1String("error"))
            m_errorMarked.insert(key, true);
        schedule(agentKey, owner, state, nowMs);
        return true;
    }
    if (state == QLatin1String("error")) {
        // 收尾后爆雷：取消 pending 并按失败口径打标
        markFailure(agentKey, owner, nowMs);
        return false;
    }
    if ((state == QLatin1String("idle") || state == QLatin1String("sleeping")
         || state == QLatin1String("success"))
        && wasBusy) {
        // 用户中止（turn/end reasonKind=aborted → idle）：只回待机，绝不庆祝完成
        if (state == QLatin1String("idle") && eventName == QLatin1String("turn/end")) {
            cancelPending(agentKey, nowMs);
            return false;
        }
        // 硬失败闸：本写者本轮已打 execution/failed，随后的 turn/end 不得报成功
        if (state == QLatin1String("success") && m_errorMarked.value(key, false))
            return false;
        schedule(agentKey, owner, state, nowMs);
        return true;
    }
    return false;
}

bool CompletionGuard::observeTurnEnd(const QString &agentKey, const QString &owner,
                                     const QString &identity, bool errorMarked, qint64 nowMs)
{
    if (errorMarked) {
        markFailure(agentKey, owner, nowMs);
        return false;
    }
    if (!identity.isEmpty()) {
        QList<QString> &seen = m_turnIds[agentKey];
        if (seen.contains(identity))
            return false;
        seen.append(identity);
        if (seen.size() > kTurnIdentityMemory)
            seen.removeFirst();
    }
    const auto it = m_pending.constFind(agentKey);
    if (it != m_pending.constEnd() && it->cause == QLatin1String("success"))
        return false;
    // 硬失败闸：本写者已打失败标记则不再排定完成确认
    if (m_errorMarked.value({agentKey, owner}, false))
        return false;
    // 与旧版 _on_dsh_turn_completed 同款：只把本写者分片推进成 success
    // （A 的收尾不得把还在忙的 B 写成待机），再排定完成确认。
    const Key key{agentKey, owner};
    m_ownerRaw.insert(key, OwnerState{QStringLiteral("success"), ++m_seq});
    const QString folded = fold(agentKey);
    m_lastRaw.insert(agentKey, folded.isEmpty() ? QStringLiteral("success") : folded);
    schedule(agentKey, owner, QStringLiteral("success"), nowMs);
    return true;
}

QList<CompletionDecision> CompletionGuard::fire(qint64 nowMs)
{
    QList<CompletionDecision> out;
    QStringList due;
    for (auto it = m_pending.constBegin(); it != m_pending.constEnd(); ++it) {
        if (nowMs >= it->dueMs)
            due.append(it.key());
    }
    for (const QString &agentKey : due) {
        const Pending pending = m_pending.take(agentKey);
        const Key key{agentKey, pending.owner};
        const QString ownerState = m_ownerRaw.value(key).state;
        // 期间回忙：当事人回忙或全局折叠仍忙（且无其它写者解释）→ 取消
        if (isBusyStr(ownerState))
            continue;
        const QString folded = m_lastRaw.value(agentKey);
        if (isBusyStr(folded) && !otherWriterBusy(agentKey, pending.owner))
            continue;
        if (nowMs - m_lastFireMs.value(agentKey, -kDoneCooldownMs) < kDoneCooldownMs)
            continue;
        const bool attention = m_alertMarked.value(key, false)
                               || ownerState == QLatin1String("error");
        CompletionDecision decision;
        decision.agentKey = agentKey;
        decision.owner = pending.owner;
        decision.key = attention ? QStringLiteral("done.attention")
                                 : QStringLiteral("done.success");
        decision.restoreIdle = !isBusyStr(folded);
        m_lastFireMs.insert(agentKey, nowMs);
        m_alertMarked.remove(key);
        out.append(decision);
    }
    return out;
}

void CompletionGuard::reset()
{
    m_ownerRaw.clear();
    m_lastRaw.clear();
    m_errorMarked.clear();
    m_alertMarked.clear();
    m_pending.clear();
    m_lastFireMs.clear();
    m_turnIds.clear();
    m_seq = 0;
}

}  // namespace pet::agentlink
