// 手动免打扰（M4-T18，移植自旧 Python pet/quiet_mode.py 与 window_alerts.py 的
// quiet_blocked / alert_survives_suppression / report_quiet_summary）。
// 运行态不落盘；唯一持久键是 quiet_minutes_default（默认档位分钟数，Config 里）。
#include "core/QuietMode.h"

#include <QTimer>

#include <algorithm>
#include <cmath>
#include <utility>

namespace pet {

QVector<int> quietMinuteChoices() { return {15, 30, 60, 120}; }

int normalizeQuietMinutes(double value) {
    if (!std::isfinite(value) || value <= 0.0)
        return kQuietDefaultMinutes;
    // 平局取较小档（旧版 key=(abs(choice-minutes), choice) 的 min 同口径）。
    int best = quietMinuteChoices().first();
    double bestDistance = std::abs(double(best) - value);
    for (int choice : quietMinuteChoices()) {
        const double distance = std::abs(double(choice) - value);
        if (distance < bestDistance || (distance == bestDistance && choice < best)) {
            best = choice;
            bestDistance = distance;
        }
    }
    return best;
}

QString formatRemaining(double seconds) {
    const qint64 total = qint64(std::max(0.0, seconds));
    const qint64 hours = total / 3600;
    const qint64 rest = total % 3600;
    const qint64 minutes = rest / 60;
    const qint64 secs = rest % 60;
    if (hours > 0)
        return QStringLiteral("%1:%2:%3")
            .arg(hours)
            .arg(minutes, 2, 10, QLatin1Char('0'))
            .arg(secs, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2")
        .arg(minutes, 2, 10, QLatin1Char('0'))
        .arg(secs, 2, 10, QLatin1Char('0'));
}

QString quietDurationLabel(int minutes) {
    const int value = qMax(0, minutes);
    if (value % 60 == 0)
        return QStringLiteral("%1 小时").arg(value / 60);
    return QStringLiteral("%1 分钟").arg(value);
}

QString quietSummaryText(const QStringList &items) {
    QStringList cleaned;
    for (const QString &item : items) {
        const QString trimmed = item.trimmed();
        if (!trimmed.isEmpty())
            cleaned.append(trimmed);
    }
    if (cleaned.isEmpty())
        return QString();
    QString latest = cleaned.last();
    if (latest.size() > kQuietTextLimit)
        latest = latest.left(kQuietTextLimit) + QStringLiteral("…");
    if (cleaned.size() == 1)
        return QStringLiteral("免打扰期间有 1 条提醒：%1").arg(latest);
    return QStringLiteral("免打扰期间有 %1 条提醒，最近一条：%2")
        .arg(cleaned.size())
        .arg(latest);
}

AlertItem quietSummaryAlertItem(const QString &text) {
    AlertItem item;
    item.text = text;
    item.priority = 3;
    item.sticky = false;
    item.durationMs = kQuietSummaryMs;
    item.alertType = QStringLiteral("lifecycle");
    return item;
}

bool alertSurvivesSuppression(const QString &alertType, bool sticky, bool hasButtons,
                              int priority) {
    const QString kind = alertType.trimmed().toLower();
    static const QStringList survive = {
        QStringLiteral("approval"),       QStringLiteral("question"),
        QStringLiteral("interaction"),    QStringLiteral("approval/resolved"),
        QStringLiteral("question/resolved"), QStringLiteral("interaction/resolved"),
        QStringLiteral("lifecycle"),      QStringLiteral("turn/end"),
        QStringLiteral("task_complete"),  QStringLiteral("execution/failed"),
        QStringLiteral("agent/request-error"), QStringLiteral("session/end"),
    };
    if (survive.contains(kind))
        return true;
    return (sticky || hasButtons) && priority <= 1;
}

QuietState::QuietState(ClockFn clock) : m_clock(std::move(clock)) {
    if (!m_clock) {
        // 默认单调时钟（秒，double）：steady_clock 不受系统改时间影响。
        m_clock = []() {
            using namespace std::chrono;
            return duration<double>(steady_clock::now().time_since_epoch()).count();
        };
    }
}

double QuietState::start(int minutes) {
    const int normalized = normalizeQuietMinutes(double(minutes));
    const double span = normalized * 60.0;
    m_minutes = int(span / 60.0);
    m_until = m_clock() + span;
    // 入场即锁定边沿：首拍之前就结束，那一轮暂存也汇报得出去。
    m_entered = true;
    return span;
}

bool QuietState::manualActive() const {
    if (!m_until.has_value())
        return false;
    if (m_clock() >= *m_until) {
        m_until.reset();
        return false;
    }
    return true;
}

int QuietState::startedMinutes() const { return m_until.has_value() ? m_minutes : 0; }

double QuietState::remainingSeconds() const {
    if (!m_until.has_value())
        return 0.0;
    return std::max(0.0, *m_until - m_clock());
}

QString QuietState::remainingLabel() const { return formatRemaining(remainingSeconds()); }

void QuietState::setFullscreen(bool on) {
    if (on == m_fullscreen)
        return;
    m_fullscreen = on;
    if (on)
        m_entered = true;
}

bool QuietState::suppressionActive(bool alsoOnFullscreen) const {
    if (manualActive())
        return true;
    return alsoOnFullscreen && m_fullscreen;
}

std::optional<QStringList> QuietState::takeReport(bool alsoOnFullscreen) {
    if (suppressionActive(alsoOnFullscreen)) {
        m_entered = true;
        return std::nullopt;
    }
    if (!m_entered)
        return std::nullopt;
    m_awaitingAck = true;
    QStringList snapshot;
    for (const QString &item : m_queue)
        snapshot.append(item);
    return snapshot;
}

void QuietState::ackReport() {
    m_entered = false;
    m_awaitingAck = false;
    m_queue.clear();
}

bool QuietState::endNow() {
    const bool was = manualActive();
    m_until.reset();
    if (was)
        m_entered = true;
    return was;
}

void QuietState::remember(const QString &text) {
    QString value = text.trimmed().left(kQuietTextLimit);
    if (value.isEmpty())
        return;
    m_queue.push_back(value);
    while (int(m_queue.size()) > kQuietQueueLimit)
        m_queue.erase(m_queue.begin());
}

void QuietState::reset() {
    m_until.reset();
    m_minutes = 0;
    m_fullscreen = false;
    m_entered = false;
    m_awaitingAck = false;
    m_queue.clear();
}

QuietService::QuietService(std::function<bool()> alsoOnFullscreen,
                           QuietState::ClockFn clock, QObject *parent)
    : QObject(parent),
      m_state(std::move(clock)),
      m_alsoOnFullscreen(std::move(alsoOnFullscreen)) {
    m_timer = new QTimer(this);
    m_timer->setInterval(1000);  // 旧版 TICK_INTERVAL_MS = 1000
    connect(m_timer, &QTimer::timeout, this, &QuietService::poll);
}

void QuietService::m_stateChangedTouch() { emit stateChanged(); }

void QuietService::syncTimer() {
    const bool active = m_state.suppressionActive(m_alsoOnFullscreen ? m_alsoOnFullscreen() : true);
    const bool needTimer = active || m_state.reportPending() || m_state.pendingCount() > 0;
    if (needTimer && !m_timer->isActive())
        m_timer->start();
    else if (!needTimer && m_timer->isActive())
        m_timer->stop();
}

void QuietService::startMinutes(int minutes) {
    m_state.start(minutes);
    emit stateChanged();
    syncTimer();
}

bool QuietService::endNow() {
    const bool was = m_state.endNow();
    onStateEdge();
    return was;
}

bool QuietService::blocked() const {
    return m_state.suppressionActive(m_alsoOnFullscreen ? m_alsoOnFullscreen() : true);
}

void QuietService::setFullscreen(bool on) {
    m_state.setFullscreen(on);
    onStateEdge();
}

void QuietService::setDeliverer(std::function<bool(const QString &)> deliverer) {
    m_deliverer = std::move(deliverer);
}

void QuietService::onStateEdge() {
    // 旧版 _on_state_changed：进入免打扰起表；刚退出立即结算一次（不等下一拍）。
    emit stateChanged();
    poll();
}

void QuietService::poll() {
    const bool also = m_alsoOnFullscreen ? m_alsoOnFullscreen() : true;
    const std::optional<QStringList> items = m_state.takeReport(also);
    if (!items.has_value()) {
        syncTimer();
        return;
    }
    if (items->isEmpty()) {
        m_state.ackReport();  // 本轮无事可报：结束这一轮并排空（旧版 end_quiet_mode 同口径）
        emit stateChanged();
        syncTimer();
        return;
    }
    const QString summary = quietSummaryText(*items);
    bool delivered = false;
    if (m_deliverer)
        delivered = m_deliverer(summary);
    if (delivered) {
        m_state.ackReport();  // 交付确认才排空；失败保持暂存与轮询重试
        emit stateChanged();
    }
    // 汇报本身也算状态类（旧版 alert_type="lifecycle" 属穿透类）：即使仍处于全屏
    // 免打扰也不该反复弹——takeReport 在 suppressionActive 时返回 nullopt 已保证。
    syncTimer();
}

}  // namespace pet
