#pragma once

#include <QHash>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringDecoder>

#include "core/DshProtocol.h"

class QNetworkReply;
class QNetworkRequest;

namespace pet {

/// DSH 连接参数（与旧 Python `config.json` 的 `chat.dsh` 同形）。
struct DshConnection {
    bool enabled = false;
    QString baseUrl = QStringLiteral("http://127.0.0.1:3001");
    QString token;
    QString entry = QStringLiteral("pet-ai");
};

/// DSH 未启用时所有 AI 入口的统一显式提示（红线 7：绝不静默）。
QString dshNotEnabledMessage();

/// 桌宠 ↔ DSH 插件 `/pet/v1` 的 HTTP+SSE 客户端（M2b）。
///
/// 单一真相在 DSH：本客户端不带任何本地 LLM 逻辑，不保留本地 provider 回退。
/// 每个入口（entry，如 pet-ai / pet-files）的会话 id 由 `POST /pet/v1/sessions`
/// 解析并缓存；发消息只带最新一条用户文本（历史留在 DSH）。
///
/// 流式事件：token → tokenReceived；tool → activityReceived；done → streamFinished
/// （reason=completed/aborted/…）；error 帧 / HTTP 错误 / 连接失败 / 无 done 断流 →
/// streamFailed（显式中文报错）；主动 cancelStream → streamFinished("cancelled")，
/// 不算故障。重复发送（插件幂等回 JSON `{duplicate:true}`）→ streamFinished("duplicate")。
class DshClient : public QObject {
    Q_OBJECT

public:
    explicit DshClient(QObject *parent = nullptr);
    ~DshClient() override;

    void setConnection(const DshConnection &conn);
    DshConnection connection() const { return m_conn; }
    bool enabled() const { return m_conn.enabled; }
    bool isStreaming() const { return !m_streamReply.isNull(); }
    bool isBusy() const { return isStreaming() || !m_resolveReply.isNull(); }

    /// 已解析的入口会话 id；未解析为空串（只读缓存，不联网）。
    QString cachedSession(const QString &entry = QString()) const;
    /// 最近一次解析到的会话元数据（供对话窗标题栏显示「档 / 角色卡 / 会话标题」）。
    QString sessionTitle() const { return m_sessionTitle; }
    QString sessionSlotName() const { return m_sessionSlotName; }
    QString sessionCardName() const { return m_sessionCardName; }

    /// 健康检查（GET /pet/v1/health）；未启用直接 healthChecked(false, 提示)。
    void checkHealth();
    /// 发送一条用户文本（自动解析入口会话后 POST messages 并消费 SSE）。
    /// 空文本 / 正在解析或流式中返回 false（不产生信号）；未启用发 streamFailed。
    bool sendMessage(const QString &text, const QString &entry = QString());
    /// 停止当前流（不进 streamFailed）。
    void cancelStream();
    /// 拉取入口会话历史（GET messages；未解析会先解析）。
    void fetchHistory(const QString &entry = QString(), int limit = 50);

signals:
    void healthChecked(bool ok, const QString &detail);
    void sessionResolved(const QString &entry, const QString &sessionId, const QString &title,
                         const QString &slotName, const QString &cardName);
    void streamStarted(const QString &entry, const QString &sessionId);
    void tokenReceived(const QString &text);
    void activityReceived(const QString &label);
    void streamFinished(const QString &reason);
    void streamFailed(const QString &message);
    void historyLoaded(const QString &sessionId, const QList<pet::dsh::HistoryRow> &rows);
    void operationFailed(const QString &operation, const QString &message);

private slots:
    void onStreamReadyRead();
    void onStreamFinished();
    void onResolveFinished();
    void onHistoryFinished();
    void onHealthFinished();

private:
    enum class ResolvePurpose { None, Send, History, ResolveOnly };

    QNetworkRequest makeRequest(const QString &path, const QByteArray &accept,
                                bool withJsonBody, const QByteArray &body,
                                int timeoutMs) const;
    void startResolve(const QString &entry, ResolvePurpose purpose);
    void startStream(const QString &entry, const QString &sessionId, const QString &text);
    void startHistory(const QString &entry, const QString &sessionId, int limit);
    void processSseChunk(const QByteArray &bytes);
    void finishStream(const QString &reason);
    void failStream(const QString &message);
    void cleanupStreamReply();
    QString networkErrorText(const QString &path, int status, const QString &detail) const;

    QNetworkAccessManager m_nam;
    DshConnection m_conn;

    QHash<QString, QString> m_sessions;
    QString m_sessionTitle;
    QString m_sessionSlotName;
    QString m_sessionCardName;

    QPointer<QNetworkReply> m_resolveReply;
    ResolvePurpose m_resolvePurpose = ResolvePurpose::None;
    QString m_resolveEntry;
    QString m_pendingText;
    int m_pendingHistoryLimit = 50;

    QPointer<QNetworkReply> m_streamReply;
    pet::dsh::SseFrameParser m_parser;
    QStringDecoder m_decoder{QStringDecoder::Utf8};
    QString m_streamPath;
    QString m_streamEntry;
    QString m_streamSessionId;
    bool m_cancelRequested = false;
    bool m_doneSeen = false;
    bool m_streamJson = false;
    QByteArray m_streamRaw;

    QPointer<QNetworkReply> m_historyReply;
    QPointer<QNetworkReply> m_healthReply;
};

}  // namespace pet
