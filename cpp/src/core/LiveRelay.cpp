// live 桌宠半表达侧（M4-T10-6，移植自旧 Python `pet/live_relay.py` D67/D69）。
// 轮询即在线心跳、聊天窗不动（红线 6）、呈现归桌宠配置归插件；礼物 P0 >
// 主人 P1 > 弹幕 P2 同级 FIFO；p2 弹幕合并窗（D69：3 条 / 2s，插件可覆盖）。

#include "core/LiveRelay.h"

#include <QTimer>

#include "core/DshClient.h"
#include "core/Logging.h"

namespace pet {

namespace {

constexpr double kBackoffMaxMultiplier = 200.0;
constexpr int kMergeMaxItems = 3;
constexpr int kPageLimit = 50;
constexpr int kGapFillMaxPages = 5;  // C++ 版 DshClient 暂无 before 翻页：见报告已知限制

int priorityOfWindow(const QString &window) {
    if (window == QLatin1String("p0"))
        return 0;
    if (window == QLatin1String("p1"))
        return 1;
    return 2;
}

QString sourceLabelOfWindow(const QString &window) {
    if (window == QLatin1String("p0"))
        return QStringLiteral("礼物·谢礼");
    if (window == QLatin1String("p1"))
        return QStringLiteral("主人弹幕");
    return QStringLiteral("弹幕·回复");
}

QString windowOfEntry(const QString &entry) {
    const QStringList parts = entry.split(QLatin1Char(':'));
    if (parts.size() != 3 || parts.first() != QLatin1String("live"))
        return QString();
    const QString window = parts.last();
    return (window == QLatin1String("p0") || window == QLatin1String("p1") ||
            window == QLatin1String("p2"))
               ? window
               : QString();
}

}  // namespace

LiveRelay::LiveRelay(DshClient *dsh, QObject *parent) : QObject(parent), m_dsh(dsh) {
    m_pollTimer.setSingleShot(false);
    m_pollTimer.setInterval(qRound(m_pollSeconds * 1000.0));
    connect(&m_pollTimer, &QTimer::timeout, this, &LiveRelay::pollCycle);

    m_mergeTimer.setSingleShot(true);
    connect(&m_mergeTimer, &QTimer::timeout, this, &LiveRelay::flushMerge);

    if (m_dsh != nullptr) {
        connect(m_dsh, &DshClient::liveStatusLoaded, this, &LiveRelay::onLiveStatus);
        connect(m_dsh, &DshClient::liveOverviewLoaded, this, &LiveRelay::onOverview);
        connect(m_dsh, &DshClient::liveHistoryLoaded, this, &LiveRelay::onHistory);
        connect(m_dsh, &DshClient::liveRequestFailed, this, &LiveRelay::onRequestFailed);
    }
}

void LiveRelay::start() {
    if (m_pollTimer.isActive())
        return;
    m_pollTimer.start();
    pollCycle();
}

void LiveRelay::stop() {
    m_pollTimer.stop();
    flushMerge();  // 缓冲中的合并窗事件停机前冲掉（不静默丢，红线 7）
    m_pendingWindows.clear();
}

int LiveRelay::pending() const {
    return m_queue.size() + m_mergeBuffer.size() + m_pendingWindows.size();
}

void LiveRelay::reschedule() {
    m_pollTimer.setInterval(
        qRound(m_pollSeconds * m_backoffMultiplier * 1000.0));
}

// ── 轮询链 ────────────────────────────────────────────────────────────────

void LiveRelay::pollCycle() {
    drain();  // 上一轮攒下的先呈现（在线心跳口径：轮询请求在呈现后发出）
    if (m_dsh == nullptr || !m_dsh->enabled())
        return;  // DSH 未启用：静默等待（门没开，不是故障）
    m_dsh->fetchLiveStatus();     // presentation 快照（fail-soft）
    m_dsh->fetchLiveOverview();   // 触发 onOverview → 逐窗拉历史
}

void LiveRelay::drain() {
    int count = 0;
    while (!m_queue.isEmpty()) {
        const LiveReplyEvent event = m_queue.takeFirst();  // 队列已按优先级序
        ++count;
        if (mergeEnabled() && windowOfEntry(event.entry) == QLatin1String("p2")) {
            bufferMerge(event);
            continue;
        }
        deliver(event);
    }
}

void LiveRelay::onLiveStatus(bool speak, bool bubbleMerge, int mergeWindowMs,
                             const QMap<QString, QString> &accents) {
    m_speak = speak;
    m_bubbleMerge = bubbleMerge;
    m_mergeWindowMs = mergeWindowMs;
    m_accents = accents;
}

void LiveRelay::onOverview(const QList<QPair<QString, QString>> &rows) {
    m_pendingWindows.clear();
    for (const auto &row : rows) {
        const QString window = windowOfEntry(row.first);
        if (window.isEmpty())
            continue;
        m_entryBySession.insert(row.second, row.first);
        m_priorityByEntry.insert(row.first, priorityOfWindow(window));
        m_pendingWindows.append(row);
    }
    pollNextWindow();
}

void LiveRelay::pollNextWindow() {
    if (m_pendingWindows.isEmpty())
        return;
    const QPair<QString, QString> row = m_pendingWindows.takeFirst();
    m_dsh->fetchHistoryById(row.second, kPageLimit);
}

void LiveRelay::onHistory(const QString &sessionId,
                          const QList<dsh::HistoryRow> &rows) {
    const QString entry = m_entryBySession.value(sessionId);
    const auto priorityIt = m_priorityByEntry.constFind(entry);
    const int priority = priorityIt != m_priorityByEntry.constEnd() ? priorityIt.value() : 2;
    qint64 cursor = m_cursors.value(sessionId, -1);
    qint64 newCursor = cursor;
    for (const dsh::HistoryRow &row : rows) {  // parseHistoryMessages 已按 seq 降序
        if (cursor < 0) {
            // 首轮只定位尾部（历史里最大 seq，含 user 行），绝不回放旧回复。
            newCursor = qMax(newCursor, static_cast<qint64>(row.seq));
            continue;
        }
        if (row.seq <= newCursor)
            continue;
        newCursor = qMax(newCursor, static_cast<qint64>(row.seq));
        if (row.role != QLatin1String("assistant"))
            continue;  // 弹幕 user 行：不出气泡不朗读（游标照推）
        const QString text = row.text.trimmed();
        if (text.isEmpty())
            continue;
        LiveReplyEvent event;
        event.entry = entry;
        event.sessionId = sessionId;
        event.text = text;
        event.seq = row.seq;
        event.priority = priority;
        event.sourceLabel = sourceLabelOfWindow(windowOfEntry(entry));
        event.accent = m_accents.value(windowOfEntry(entry));
        event.speak = m_speak;
        // 按优先级插入（同级保持到达序 FIFO）；队列很小，线性插入足够。
        int insertAt = m_queue.size();
        for (int i = 0; i < m_queue.size(); ++i) {
            if (m_queue.at(i).priority > priority) {
                insertAt = i;
                break;
            }
        }
        m_queue.insert(insertAt, event);
    }
    m_cursors.insert(sessionId, newCursor);
    drain();           // 立即消费本窗攒下的（不用等下轮 3s）
    pollNextWindow();  // 串行拉下一窗
}

void LiveRelay::onRequestFailed(const QString &operation, const QString &message) {
    if (operation.startsWith(QLatin1String("live-history:"))) {
        // 单窗失败不拖垮别的窗：留痕续轮（顶层退避只对「枚举都拿不到」负责）
        const QString sessionId = operation.section(QLatin1Char(':'), 1);
        m_pendingWindows.removeAll({QString(), sessionId});
        qWarning().noquote() << "live 窗拉取失败：" << sessionId << message;
        pollNextWindow();
        return;
    }
    // overview/status 失败：顶层退避（×2 封顶 200×）
    m_backoffMultiplier = qMin(m_backoffMultiplier * 2.0, kBackoffMaxMultiplier);
    reschedule();
    qWarning().noquote() << QStringLiteral("live 轮询失败（约 %.0fs 后重试）：%1")
                                .arg(m_pollSeconds * m_backoffMultiplier, 0, 'f', 0)
                                .arg(message);
}

// ── 呈现 + D69 合并窗 ─────────────────────────────────────────────────────

bool LiveRelay::mergeEnabled() const {
    return m_bubbleMerge && m_mergeWindowMs > 0;
}

void LiveRelay::bufferMerge(const LiveReplyEvent &event) {
    const bool first = m_mergeBuffer.isEmpty();
    m_mergeBuffer.append(event);
    if (first)
        m_mergeTimer.start(m_mergeWindowMs);
    if (m_mergeBuffer.size() >= kMergeMaxItems)
        flushMerge();
}

void LiveRelay::flushMerge() {
    if (m_mergeBuffer.isEmpty())
        return;
    m_mergeTimer.stop();
    const QList<LiveReplyEvent> buffered = m_mergeBuffer;
    m_mergeBuffer.clear();
    const LiveReplyEvent &last = buffered.last();
    QStringList texts;
    for (const LiveReplyEvent &e : buffered)
        texts.append(e.text);
    LiveReplyEvent merged = last;
    merged.text = texts.join(QLatin1Char('\n'));
    deliver(merged);
}

void LiveRelay::deliver(const LiveReplyEvent &event) {
    if (!onReply)
        return;
    onReply(event);  // 单条失败不丢队列（回调内部自行兜底）
}

}  // namespace pet
