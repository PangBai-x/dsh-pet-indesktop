#include "core/ModelAccessTracker.h"

#include <QJsonValue>
#include <QRegularExpression>
#include <QSet>

namespace pet::modelaccess {

namespace {
constexpr qint64 kCooldownMs = 15 * 1000;
constexpr qint64 kMaxAliveMs = 30 * 1000;
const QChar kKeySep(0x1F);

const QSet<QString> &rateLimitCodes() {
    static const QSet<QString> codes{
        QStringLiteral("429"), QStringLiteral("RATE_LIMIT"),
        QStringLiteral("TOO_MANY_REQUESTS"), QStringLiteral("RESOURCE_EXHAUSTED")};
    return codes;
}

const QSet<QString> &connCodes() {
    static const QSet<QString> codes{
        QStringLiteral("TIMEOUT"), QStringLiteral("REQUEST_TIMEOUT"),
        QStringLiteral("UPSTREAM_TIMEOUT"), QStringLiteral("ETIMEDOUT"),
        QStringLiteral("ESOCKETTIMEDOUT"), QStringLiteral("ECONNABORTED"),
        QStringLiteral("ECONNRESET"), QStringLiteral("ECONNREFUSED"),
        QStringLiteral("EPIPE"), QStringLiteral("EAI_AGAIN"),
        QStringLiteral("ENETUNREACH"), QStringLiteral("EHOSTUNREACH"),
        QStringLiteral("NETWORK_ERROR")};
    return codes;
}

const QRegularExpression &messagePattern() {
    static const QRegularExpression re(
        QStringLiteral("\\b429\\b|rate[ -]?limit|too many requests|"
                       "\\btimed?\\s?out\\b|timed out before|"
                       "connection (reset|refused|aborted|closed|reset by peer)|"
                       "network (error|unreachable|is unreachable)|socket hang up|"
                       "eai_again|read ?ec 0|econnreset|etimedout"),
        QRegularExpression::CaseInsensitiveOption);
    return re;
}

QString field(const QJsonObject &obj, const QString &name) {
    const QJsonValue v = obj.value(name);
    return v.isString() ? v.toString().trimmed() : QString();
}

QString keyFor(const QString &source, const QString &sessionId) {
    return source + kKeySep + sessionId;
}

bool recordIsModelAccess(const QJsonObject &record) {
    const QJsonObject data = record.value(QStringLiteral("data")).toObject();
    const QJsonObject failure = data.value(QStringLiteral("failure")).toObject();
    const QJsonObject &source = failure.isEmpty() ? data : failure;
    const QString code = field(source, QStringLiteral("code"))
                             .isEmpty() ? field(data, QStringLiteral("errorCode"))
                                        : field(source, QStringLiteral("code"));
    const QString errCode = code.isEmpty() ? field(record, QStringLiteral("errorCode")) : code;
    const QString message = field(source, QStringLiteral("message"))
                                .isEmpty() ? field(data, QStringLiteral("errorMessage"))
                                           : field(source, QStringLiteral("message"));
    const QString errMsg = message.isEmpty() ? field(record, QStringLiteral("errorMessage"))
                                             : message;
    return isModelAccessCode(errCode) || isModelAccessMessage(errMsg);
}

}  // namespace

bool isModelAccessCode(const QString &code) {
    const QString upper = code.trimmed().toUpper();
    return rateLimitCodes().contains(upper) || connCodes().contains(upper);
}

bool isModelAccessMessage(const QString &message) {
    return messagePattern().match(message).hasMatch();
}

QString Tracker::eventName(const QJsonObject &record) {
    QString name = field(record, QStringLiteral("event"));
    if (name.isEmpty())
        name = field(record, QStringLiteral("type"));
    return name;
}

QString Tracker::sessionId(const QJsonObject &record) {
    return field(record, QStringLiteral("sessionId"));
}

bool Tracker::resets(const QString &event, const QJsonObject &record) {
    const QString name = event.toLower();
    if (name == QLatin1String("turn/start") || name == QLatin1String("turn/end")
        || name == QLatin1String("tool/call") || name == QLatin1String("assistant/message")
        || name == QLatin1String("assistant/chunk") || name == QLatin1String("agent/status"))
        return true;
    if (name == QLatin1String("tool/result")) {
        const QJsonValue ok = record.value(QStringLiteral("data")).toObject()
                                  .value(QStringLiteral("ok"));
        if (ok.isBool())
            return ok.toBool();
        if (ok.isDouble())
            return ok.toDouble() != 0;
        if (ok.isString()) {
            const QString text = ok.toString().trimmed().toLower();
            return text != QLatin1String("false") && text != QLatin1String("error");
        }
        return true;
    }
    if (name == QLatin1String("error") || name == QLatin1String("agent/request-error")
        || name == QLatin1String("llm_error"))
        return !recordIsModelAccess(record);
    return false;
}

std::optional<Streak> Tracker::consume(const QString &source, const QJsonObject &record) {
    const QString event = eventName(record);
    const QString sid = sessionId(record);
    if (sid.isEmpty())
        return std::nullopt;
    const QString key = keyFor(source, sid);
    if (event.toLower() == QLatin1String("llm/retry") && recordIsModelAccess(record)) {
        Streak &streak = m_streaks[key];
        ++streak.count;
        const QJsonObject data = record.value(QStringLiteral("data")).toObject();
        const QString provider = field(data, QStringLiteral("provider"));
        const QString model = field(data, QStringLiteral("model"));
        if (!provider.isEmpty())
            streak.provider = provider;
        if (!model.isEmpty())
            streak.model = model;
        return streak;
    }
    if (resets(event, record)) {
        m_streaks.remove(key);
        m_alerts.remove(key);
    }
    return std::nullopt;
}

std::optional<Alert> Tracker::alertFor(
    const QString &source, const QString &sessionId, int count, qint64 nowMs,
    const std::function<QString(int)> &refreshText) {
    const QString key = keyFor(source, sessionId.isEmpty() ? source : sessionId);
    AlertEntry &entry = m_alerts[key];
    if (entry.firstMs == 0) {
        entry.firstMs = nowMs;
        entry.lastMs = nowMs;
        entry.count = qMax(1, count);
        return Alert{key, entry.count, refreshText(entry.count)};
    }
    if (nowMs - entry.firstMs > kMaxAliveMs) {
        // 硬上限到期：重新开一轮提醒
        entry.firstMs = nowMs;
        entry.lastMs = nowMs;
        entry.count = qMax(1, count);
        return Alert{key, entry.count, refreshText(entry.count)};
    }
    if (nowMs - entry.lastMs < kCooldownMs) {
        // 冷却内合并：优先桥端实际连续计数，否则本地递增
        entry.count = count > 0 ? qMax(entry.count, count) : entry.count + 1;
        entry.lastMs = nowMs;
        return Alert{key, entry.count, refreshText(entry.count)};
    }
    entry.lastMs = nowMs;
    entry.count = qMax(1, count);
    return Alert{key, entry.count, refreshText(entry.count)};
}

std::optional<Alert> Tracker::consumeAndAlert(
    const QString &source, const QJsonObject &record, qint64 nowMs,
    const std::function<QString(int)> &refreshText) {
    const std::optional<Streak> streak = consume(source, record);
    const QString sid = sessionId(record);
    if (streak.has_value())
        return alertFor(source, sid, streak->count, nowMs, refreshText);
    // 无 sessionId 的模型访问事件（legacy payload）也按匿名会话提醒一次。
    if (sid.isEmpty() && recordIsModelAccess(record)) {
        const QString event = eventName(record).toLower();
        if (event == QLatin1String("model_access") || event == QLatin1String("llm/retry"))
            return alertFor(source, source, 1, nowMs, refreshText);
    }
    return std::nullopt;
}

void Tracker::clear() {
    m_streaks.clear();
    m_alerts.clear();
}

void Tracker::dismissAlert(const QString &alertKey) {
    if (!alertKey.isEmpty())
        m_alerts.remove(alertKey);
}

int Tracker::streakCount(const QString &source, const QString &sessionId) const {
    const auto it = m_streaks.constFind(keyFor(source, sessionId));
    return it == m_streaks.constEnd() ? 0 : it.value().count;
}

}  // namespace pet::modelaccess
