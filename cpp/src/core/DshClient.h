#pragma once

#include <QHash>
#include <QJsonArray>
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

/// 主动唤醒待取件（M3c-1，R26）：插件为桌宠对话生成的主动消息（`POST /pet/v1/proactive/claim`）。
struct ProactiveItem {
    QString id;
    QString text;
    QString entry;
    QString slotId;
    qint64 createdAt = 0;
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
///
/// M2b-2：图片附件（先 POST .../attachments 上传 → 引用随 messages.attachments 发出）；
/// 会话缺失自愈（404/「会话不在 pet 映射中」→ 两段式 `forget-session` 重置入口映射 →
/// 重新解析并重试一次）。
///
/// 4.4.95：`fetchPetOverview()` = GET /pet/v1/sessions 投影 pet-* 入口行
/// （对齐旧版 D103：对话窗侧栏 = DSH 里真实存在的会话投影，不是写死入口清单）。
struct PetSessionRow {
    QString entry;
    QString sessionId;
    QString slotName;
    QString title;
};
class DshClient : public QObject {
    Q_OBJECT

public:
    explicit DshClient(QObject *parent = nullptr);
    ~DshClient() override;

    void setConnection(const DshConnection &conn);
    DshConnection connection() const { return m_conn; }
    bool enabled() const { return m_conn.enabled; }
    bool isStreaming() const { return !m_streamReply.isNull(); }
    bool isBusy() const;

    /// 已解析的入口会话 id；未解析为空串（只读缓存，不联网）。
    QString cachedSession(const QString &entry = QString()) const;
    /// 强制重新解析入口当前绑定档的会话 id（旧版 `_check_slot_change` 口径：
    /// 窗口重新激活 / 发送前对一次当前档）。空入口 = 配置入口；未启用 / 正忙返回 false。
    /// 成功 → sessionResolved（id 可能已变，调用方据此切会话）；失败 → sessionRefreshFailed。
    bool refreshSession(const QString &entry = QString());
    /// 把入口钉到指定会话（M4-T39 / D103：侧栏点开哪条会话，历史与发送就进哪条；
    /// 空 sessionId 忽略；不联网、不发信号；清掉该入口旧会话的角色卡缓存）。
    void pinSession(const QString &entry, const QString &sessionId,
                    const QString &title = QString(), const QString &slotName = QString());
    /// 最近一次解析到的会话元数据（供对话窗标题栏显示「档 / 角色卡 / 会话标题」）。
    QString sessionTitle() const { return m_sessionTitle; }
    QString sessionSlotName() const { return m_sessionSlotName; }
    QString sessionCardName() const { return m_sessionCardName; }

    /// 健康检查（GET /pet/v1/health）；未启用直接 healthChecked(false, 提示)。
    void checkHealth();
    /// 发送一条用户文本（可附最多 5 张图片：先上传附件再随消息发出）。
    /// 空文本且无图片 / 正忙返回 false（不产生信号）；未启用发 streamFailed。
    bool sendMessage(const QString &text, const QString &entry = QString(),
                     const QList<dsh::ImageAttachment> &images = {});
    /// 停止当前流或上传/解析（进 streamFinished("cancelled")，不算故障）。
    void cancelStream();
    /// 取消在飞的历史请求（含其 resolve/reset 分支）：切换会话时先取消旧请求，
    /// 避免旧响应晚到后倒灌进新会话视图（M4-T77）。
    void cancelPendingHistory();
    /// 拉取入口会话历史（GET messages；未解析会先解析；会话缺失自愈一次）。
    /// 结果 = 最新一页（页内升序）+ `historyMetaLoaded` 分页元数据。
    void fetchHistory(const QString &entry = QString(), int limit = 50);
    /// 拉更早一页历史（M4-T16 翻页，GET messages?before=游标）：`before` 来自
    /// 上一次 `historyMetaLoaded`/`olderHistoryLoaded` 的 nextBefore。
    /// 结果经 `olderHistoryLoaded` 回传（视图做顶部插入，不替换）。
    void fetchOlderHistory(const QString &entry, qint64 before, int limit = 50);

    /// 语音转写（M3b）：POST /pet/v1/stt `{audio: base64 WAV, entry, session_id?}`。
    /// 未启用 / 正忙 / 空音频返回 false；结果经 transcribed / transcriptionFailed 回传。
    bool transcribe(const QByteArray &wav, const QString &entry = QString());
    /// 主动唤醒取件（M3c-1）：POST /pet/v1/proactive/claim；未启用 / 正忙返回 false（不产生信号）。
    bool claimProactive();

    /// live 轮询三件套（M4-T10-6，live 桌宠半表达侧）：独立 reply 槽，与对话链互不占用。
    /// `GET /pet/v1/live/status`（speak/presentation 快照；读不到不发信号 = fail-soft 保持上次值）。
    void fetchLiveStatus();
    /// `GET /pet/v1/sessions` 总览 → `liveOverviewLoaded`（仅 live: 前缀入口行）。
    void fetchLiveOverview();
    /// pet 入口会话总览（4.4.95，GET /pet/v1/sessions 投影 pet-* 行）→
    /// `petOverviewLoaded`（空列表 = DSH 里还没有任何桌宠会话）；
    /// HTTP 失败 → `petOverviewFailed`（侧栏保持原样由调用方决定）。
    bool fetchPetOverview();
    /// 按会话 id 拉历史（live 窗增量；无会话自愈，404 走 liveRequestFailed）。
    void fetchHistoryById(const QString &sessionId, int limit);

signals:
    void healthChecked(bool ok, const QString &detail);
    void sessionResolved(const QString &entry, const QString &sessionId, const QString &title,
                         const QString &slotName, const QString &cardName);
    /// refreshSession() 的强制解析失败（调用方按旧版口径可回退缓存会话继续发送）。
    void sessionRefreshFailed(const QString &entry, const QString &message);
    void streamStarted(const QString &entry, const QString &sessionId);
    void tokenReceived(const QString &text);
    void activityReceived(const QString &label);
    void streamFinished(const QString &reason);
    void streamFailed(const QString &message);
    void historyLoaded(const QString &sessionId, const QList<pet::dsh::HistoryRow> &rows);
    /// 最新一页的分页元数据（M4-T16，紧随 historyLoaded）：hasMore / nextBefore。
    void historyMetaLoaded(const QString &sessionId, bool hasMore, qint64 nextBefore);
    /// 更早一页历史（M4-T16 翻页；页内升序，调用方做顶部插入）。
    void olderHistoryLoaded(const QString &sessionId, const QList<pet::dsh::HistoryRow> &rows,
                            bool hasMore, qint64 nextBefore);
    void operationFailed(const QString &operation, const QString &message);
    void transcribed(const QString &text);
    void transcriptionFailed(const QString &message);
    /// 主动唤醒取件结果：`ok=false` 时 `error` 为显式原因；`enabled` = 插件侧是否有桌宠对话开着主动唤醒。
    void proactiveClaimed(bool ok, bool enabled, const QList<pet::ProactiveItem> &items,
                          const QString &error);
    /// live 轮询（M4-T10-6）：状态快照（speak / presentation.bubbleMerge /
    /// bubbleMergeWindowMs / accents；插件侧 fail-soft 保持上次值，读不到不发本信号）。
    void liveStatusLoaded(bool speak, bool bubbleMerge, int mergeWindowMs,
                          const QMap<QString, QString> &accents);
    /// live 总览：live: 前缀入口行列表（entry, sessionId）。
    void liveOverviewLoaded(const QList<QPair<QString, QString>> &rows);
    /// live 窗历史（按会话 id；LiveRelay 做游标增量）。
    void liveHistoryLoaded(const QString &sessionId, const QList<pet::dsh::HistoryRow> &rows);
    /// pet 入口会话总览投影（4.4.95：对话窗侧栏数据源）。
    void petOverviewLoaded(const QList<pet::PetSessionRow> &rows);
    void petOverviewFailed(const QString &message);
    /// live 轮询单请求失败（operation = live-status / live-overview / live-history；
    /// 单窗失败不拖垮别的窗，顶层退避由 LiveRelay 负责）。
    void liveRequestFailed(const QString &operation, const QString &message);

private slots:
    void onStreamReadyRead();
    void onStreamFinished();
    void onResolveFinished();
    void onHistoryFinished();
    void onHealthFinished();
    void onUploadFinished();
    void onResetFinished();
    void onOverviewFinished();
    void onSttFinished();
    void onClaimFinished();
    void onLiveStatusFinished();
    void onLiveOverviewFinished();
    void onLiveHistoryFinished();
    void onPetOverviewFinished();

private:
    enum class ResolvePurpose { None, Send, History, ResolveOnly };
    enum class ResetPurpose { None, Send, History };

    QNetworkRequest makeRequest(const QString &path, const QByteArray &accept,
                                bool withJsonBody, const QByteArray &body,
                                int timeoutMs) const;
    void startResolve(const QString &entry, ResolvePurpose purpose);
    void startSendFlow(const QString &entry, const QString &sessionId);
    void startStream(const QString &entry, const QString &sessionId, const QString &text,
                     const QJsonArray &attachments);
    void uploadNextImage();
    void startHistory(const QString &entry, const QString &sessionId, int limit);
    void startOverviewLookup(const QString &entry);
    void startReset(const QString &entry, ResetPurpose purpose);
    void finishResetSuccess();
    void finishResetFailure(const QString &message);
    void processSseChunk(const QByteArray &bytes);
    void finishStream(const QString &reason);
    void failStream(const QString &message);
    void cleanupStreamReply();
    QString networkErrorText(const QString &path, int status, const QString &detail) const;
    bool tryHealMissingSession(const QString &message);

    QNetworkAccessManager m_nam;
    DshConnection m_conn;

    QHash<QString, QString> m_sessions;
    QHash<QString, QString> m_titles;
    QHash<QString, QString> m_slots;
    QHash<QString, QString> m_cards;
    QString m_sessionTitle;
    QString m_sessionSlotName;
    QString m_sessionCardName;

    QPointer<QNetworkReply> m_resolveReply;
    ResolvePurpose m_resolvePurpose = ResolvePurpose::None;
    QString m_resolveEntry;

    // 待发送内容（解析完成 / 附件上传 / 会话自愈重试共用）
    QString m_pendingEntry;
    QString m_pendingText;
    QList<dsh::ImageAttachment> m_pendingImages;
    QJsonArray m_pendingAttachments;
    bool m_healAttempted = false;

    // 图片上传队列
    QPointer<QNetworkReply> m_uploadReply;
    int m_uploadNextIndex = 0;
    QJsonArray m_uploadedRefs;

    QPointer<QNetworkReply> m_streamReply;
    pet::dsh::SseFrameParser m_parser;
    QStringDecoder m_decoder{QStringDecoder::Utf8};
    QString m_streamPath;
    QString m_streamEntry;
    QString m_streamSessionId;

    // live 轮询（M4-T10-6）：独立 reply 槽，与对话链互不占用
    QPointer<QNetworkReply> m_liveStatusReply;
    QPointer<QNetworkReply> m_liveOverviewReply;
    QPointer<QNetworkReply> m_liveHistoryReply;
    // pet 入口会话总览（4.4.95：侧栏投影）
    QPointer<QNetworkReply> m_petOverviewReply;
    QString m_liveHistorySession;
    int m_liveHistoryLimit = 50;
    bool m_cancelRequested = false;
    bool m_doneSeen = false;
    bool m_streamJson = false;
    bool m_pendingBlockBreak = false;  ///< 工具活动打断正文后，下段正文前补换行（旧版 service.py）
    bool m_streamHasText = false;
    QByteArray m_streamRaw;

    QPointer<QNetworkReply> m_historyReply;
    QString m_historyEntry;
    int m_historyLimit = 50;
    bool m_historyHealAttempted = false;
    bool m_historyOlder = false;      ///< 本轮是「更早一页」请求（M4-T16 翻页）
    qint64 m_historyBefore = 0;       ///< 更早一页的 before 游标

    QPointer<QNetworkReply> m_healthReply;

    // 会话缺失自愈（两段式 confirmCode）
    QPointer<QNetworkReply> m_resetReply;
    ResetPurpose m_resetPurpose = ResetPurpose::None;
    QString m_resetEntry;
    bool m_resetSecondPhase = false;

    // 档名补查（真实插件 POST /sessions 的 slot 是 id 字符串，档名需从总览取）
    QPointer<QNetworkReply> m_overviewReply;
    QString m_overviewEntry;

    // 语音转写（M3b）：POST /pet/v1/stt
    QPointer<QNetworkReply> m_sttReply;
    // 主动唤醒取件（M3c-1）：POST /pet/v1/proactive/claim
    QPointer<QNetworkReply> m_claimReply;
};

}  // namespace pet
