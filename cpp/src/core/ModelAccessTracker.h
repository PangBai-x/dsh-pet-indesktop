#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QtGlobal>

#include <functional>

#include <optional>

namespace pet::modelaccess {

/// 连续重试计数（按 (source, sessionId) 隔离；无 sessionId 不合并）。
struct Streak {
    int count = 0;
    QString provider;
    QString model;
};

/// 提醒呈现结果（带会话冷却合并）。
struct Alert {
    QString sessionKey;
    int count = 0;
    QString text;
};

/// 上游限流/过载与连接/超时类错误码（与旧版 `pet/model_access_tracker.py` 对齐）。
bool isModelAccessCode(const QString &code);
bool isModelAccessMessage(const QString &message);

/// 模型访问失败连续计数 + 提醒冷却（M4-T60，移植自旧版
/// `pet/model_access_tracker.py` 与 `AgentLinkManager._on_model_access`）。
class Tracker {
public:
    /// 消费一条统一事件记录；返回是否新增/推进了连续重试计数。
    std::optional<Streak> consume(const QString &source, const QJsonObject &record);

    /// 消费记录并按 15s 冷却 / 30s 硬上限决定是否呈现提醒。
    /// ``nowMs`` 由调用方注入（便于测试）；``refreshText`` 用于生成提醒文案。
    std::optional<Alert> consumeAndAlert(
        const QString &source, const QJsonObject &record, qint64 nowMs,
        const std::function<QString(int)> &refreshText);

    /// 禁用联动 / 全局重置用。
    void clear();

    /// 用户点「知道了」/ 提醒被确认后摘掉该会话的告警轮次（旧版弹 `_model_access_cache`
    /// 口径）：同一连续失败的下一次事件重新开 15s/30s 轮次，不沿用旧 `firstMs`。
    /// 连续重试计数（`m_streaks`）保留，与旧版 `_dismiss_model_access_alert` 一致。
    void dismissAlert(const QString &alertKey);

    int streakCount(const QString &source, const QString &sessionId) const;
    int activeAlerts() const { return m_alerts.size(); }

private:
    struct AlertEntry {
        int count = 1;
        qint64 firstMs = 0;
        qint64 lastMs = 0;
    };
    static QString eventName(const QJsonObject &record);
    static QString sessionId(const QJsonObject &record);
    static bool resets(const QString &event, const QJsonObject &record);
    std::optional<Alert> alertFor(const QString &source, const QString &sessionId,
                                  int count, qint64 nowMs,
                                  const std::function<QString(int)> &refreshText);

    QHash<QString, Streak> m_streaks;
    QHash<QString, AlertEntry> m_alerts;
};

}  // namespace pet::modelaccess
