#include "core/DshClient.h"

#include "core/ClientVersion.h"
#include "core/FileInterpret.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QUrl>
#include <QUuid>

namespace pet {

namespace {
constexpr int kDefaultTimeoutMs = 30000;
constexpr int kUploadTimeoutMs = 120000;
constexpr int kStreamTimeoutMs = 600000;

QString makeClientMsgId() {
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
    return QStringLiteral("pet-") + id;
}

bool jsonDuplicate(const QByteArray &raw) {
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    return doc.isObject() && doc.object().value(QStringLiteral("duplicate")).toBool();
}

bool isMissingSessionMessage(const QString &message) {
    static const QRegularExpression re(
        QStringLiteral("session[^\\n]{0,120}?not\\s*found|session-not-found|会话不在\\s*pet\\s*映射中"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(message).hasMatch();
}

QString adminErrorDetail(const QJsonObject &obj, const QByteArray &raw, int status,
                         const QString &errorString) {
    const QJsonValue err = obj.value(QStringLiteral("error"));
    if (err.isString() && !err.toString().trimmed().isEmpty())
        return err.toString().trimmed();
    if (err.isObject()) {
        const QString msg = err.toObject().value(QStringLiteral("message")).toString().trimmed();
        if (!msg.isEmpty())
            return msg;
    }
    const QString text = err.toVariant().toString().trimmed();
    if (!text.isEmpty() && !err.isObject())
        return text;
    return dsh::errorMessageFromHttp(status, QStringLiteral("/pet/v1/admin/bindings"),
                                     QString::fromUtf8(raw), errorString);
}

QByteArray compactJson(const QJsonObject &obj) {
    return QJsonDocument(obj).toJson(QJsonDocument::Compact);
}
}  // namespace

QString dshNotEnabledMessage() {
    return QStringLiteral("还没连接 DSH：请先到「设置 → DSH 连接」打开「启用 DSH 原生后端」");
}

DshClient::DshClient(QObject *parent) : QObject(parent) {}

DshClient::~DshClient() {
    const QList<QNetworkReply *> replies{m_streamReply.data(), m_resolveReply.data(),
                                         m_historyReply.data(), m_healthReply.data(),
                                         m_uploadReply.data(), m_resetReply.data(),
                                         m_overviewReply.data(), m_sttReply.data(),
                                         m_claimReply.data()};
    for (QNetworkReply *reply : replies) {
        if (reply != nullptr) {
            reply->disconnect(this);
            reply->abort();
        }
    }
}

void DshClient::setConnection(const DshConnection &conn) {
    DshConnection next = conn;
    next.baseUrl = dsh::normalizeBaseUrl(conn.baseUrl);
    next.entry = dsh::normalizeEntry(conn.entry);
    if (next.baseUrl != m_conn.baseUrl || next.token != m_conn.token) {
        // 地址或口令变了：旧会话缓存不再可信，下次按新连接重新解析。
        m_sessions.clear();
        m_titles.clear();
        m_slots.clear();
        m_cards.clear();
        m_sessionTitle.clear();
        m_sessionSlotName.clear();
        m_sessionCardName.clear();
    }
    m_conn = next;
}

bool DshClient::isBusy() const {
    return !m_streamReply.isNull() || !m_resolveReply.isNull() || !m_uploadReply.isNull() ||
           !m_resetReply.isNull();
}

QString DshClient::cachedSession(const QString &entry) const {
    return m_sessions.value(dsh::normalizeEntry(entry.isEmpty() ? m_conn.entry : entry));
}

bool DshClient::refreshSession(const QString &entryRaw) {
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    if (!m_conn.enabled) {
        emit sessionRefreshFailed(entry, dshNotEnabledMessage());
        return false;
    }
    if (isBusy())
        return false;
    m_resolveEntry = entry;
    startResolve(entry, ResolvePurpose::ResolveOnly);
    return true;
}

void DshClient::pinSession(const QString &entryRaw, const QString &sessionId,
                           const QString &title, const QString &slotName) {
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    const QString sid = sessionId.trimmed();
    if (sid.isEmpty())
        return;
    m_sessions.insert(entry, sid);
    if (!title.isEmpty())
        m_titles.insert(entry, title);
    if (!slotName.isEmpty())
        m_slots.insert(entry, slotName);
    m_cards.remove(entry);  // 总览行只带 cardId，角色卡名未知：不沿用旧会话缓存
}

QNetworkRequest DshClient::makeRequest(const QString &path, const QByteArray &accept,
                                       bool withJsonBody, const QByteArray &body,
                                       int timeoutMs) const {
    QNetworkRequest request(QUrl(m_conn.baseUrl + path));
    request.setRawHeader("accept", accept);
    request.setRawHeader("x-pet-client-id", "pet");
    request.setRawHeader("x-pet-client-version", QByteArray(PET_CPP_VERSION));
    if (!m_conn.token.isEmpty())
        request.setRawHeader("authorization", QByteArray("Bearer ") + m_conn.token.toUtf8());
    if (withJsonBody) {
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json; charset=utf-8"));
        request.setHeader(QNetworkRequest::ContentLengthHeader, body.size());
    }
    request.setTransferTimeout(timeoutMs);
    return request;
}

QString DshClient::networkErrorText(const QString &path, int status,
                                    const QString &detail) const {
    if (status <= 0)
        return QStringLiteral("DSH 连接失败（%1）：%2").arg(m_conn.baseUrl, detail);
    return dsh::errorMessageFromHttp(status, path, detail, QString());
}

// ── 健康检查 ─────────────────────────────────────────────────────────────

void DshClient::checkHealth() {
    if (!m_conn.enabled) {
        emit healthChecked(false, dshNotEnabledMessage());
        return;
    }
    if (!m_healthReply.isNull())
        return;
    const QString path = QStringLiteral("/pet/v1/health");
    QNetworkReply *reply = m_nam.get(makeRequest(path, "application/json", false, QByteArray(),
                                                 kDefaultTimeoutMs));
    m_healthReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onHealthFinished);
}

void DshClient::onHealthFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_healthReply) {
        reply->deleteLater();
        return;
    }
    m_healthReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    reply->deleteLater();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (status == 200 && doc.isObject() && doc.object().value(QStringLiteral("ok")).toBool()) {
        const QString version = doc.object().value(QStringLiteral("version")).toString();
        emit healthChecked(true, version.isEmpty() ? QStringLiteral("DSH 在线") :
                                                     QStringLiteral("DSH 在线（%1）").arg(version));
        return;
    }
    if (status == 200) {
        emit healthChecked(false, QStringLiteral("DSH 健康检查响应异常：%1")
                                      .arg(QString::fromUtf8(raw).trimmed().left(200)));
        return;
    }
    emit healthChecked(false, networkErrorText(QStringLiteral("/pet/v1/health"), status,
                                               status > 0 ? QString::fromUtf8(raw) : errorString));
}

// ── 会话解析 + 档名补查 ──────────────────────────────────────────────────

void DshClient::startResolve(const QString &entry, ResolvePurpose purpose) {
    const QString path = QStringLiteral("/pet/v1/sessions");
    const QByteArray body = compactJson(QJsonObject{{QStringLiteral("channel"), entry}});
    QNetworkReply *reply = m_nam.post(makeRequest(path, "*/*", true, body, kDefaultTimeoutMs), body);
    m_resolveReply = reply;
    m_resolvePurpose = purpose;
    m_resolveEntry = entry;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onResolveFinished);
}

void DshClient::onResolveFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_resolveReply) {
        reply->deleteLater();
        return;
    }
    m_resolveReply = nullptr;
    const ResolvePurpose purpose = m_resolvePurpose;
    const QString entry = m_resolveEntry;
    m_resolvePurpose = ResolvePurpose::None;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    reply->deleteLater();

    if (m_cancelRequested && purpose == ResolvePurpose::Send) {
        m_cancelRequested = false;
        emit streamFinished(QStringLiteral("cancelled"));
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (status != 200 && status != 201) {
        const QString message = status > 0
            ? dsh::errorMessageFromHttp(status, QStringLiteral("/pet/v1/sessions"),
                                        QString::fromUtf8(raw), errorString)
            : networkErrorText(QStringLiteral("/pet/v1/sessions"), 0, errorString);
        if (purpose == ResolvePurpose::ResolveOnly) {
            emit sessionRefreshFailed(entry, message);
            return;
        }
        emit operationFailed(QStringLiteral("resolve"), message);
        if (purpose == ResolvePurpose::Send)
            emit streamFailed(message);
        return;
    }
    const QJsonObject obj = doc.object();
    const QString sessionId = obj.value(QStringLiteral("sessionId")).toString().trimmed();
    if (sessionId.isEmpty()) {
        const QString message = QStringLiteral("DSH 会话解析失败：响应缺少 sessionId");
        if (purpose == ResolvePurpose::ResolveOnly) {
            emit sessionRefreshFailed(entry, message);
            return;
        }
        emit operationFailed(QStringLiteral("resolve"), message);
        if (purpose == ResolvePurpose::Send)
            emit streamFailed(message);
        return;
    }
    m_sessions.insert(entry, sessionId);
    const QString title = obj.value(QStringLiteral("title")).toString().trimmed();
    if (!title.isEmpty())
        m_titles.insert(entry, title);
    const QJsonValue slotValue = obj.value(QStringLiteral("slot"));
    QString slotName;
    if (slotValue.isObject())
        slotName = slotValue.toObject().value(QStringLiteral("name")).toString();
    if (!slotName.isEmpty())
        m_slots.insert(entry, slotName);
    const QString cardName =
        obj.value(QStringLiteral("card")).toObject().value(QStringLiteral("name")).toString();
    if (!cardName.isEmpty())
        m_cards.insert(entry, cardName);
    m_sessionTitle = m_titles.value(entry);
    m_sessionSlotName = m_slots.value(entry);
    m_sessionCardName = m_cards.value(entry);

    qInfo().noquote() << QStringLiteral("DSH 会话已解析：entry=%1 session=%2 档=%3 角色=%4 标题=%5")
                             .arg(entry, sessionId, m_sessionSlotName, m_sessionCardName, m_sessionTitle);
    emit sessionResolved(entry, sessionId, m_sessionTitle, m_sessionSlotName, m_sessionCardName);

    // 真实插件的 POST /sessions 响应里 slot 是 id 字符串（不是对象）：档名从总览补查
    // （只读、失败不打扰主流程）。
    if (slotName.isEmpty())
        startOverviewLookup(entry);

    if (purpose == ResolvePurpose::Send)
        startSendFlow(entry, sessionId);
    else if (purpose == ResolvePurpose::History)
        startHistory(entry, sessionId, m_historyLimit);
}

void DshClient::startOverviewLookup(const QString &entry) {
    if (!m_overviewReply.isNull())
        return;
    m_overviewEntry = entry;
    QNetworkReply *reply = m_nam.get(makeRequest(QStringLiteral("/pet/v1/sessions"),
                                                 "application/json", false, QByteArray(),
                                                 kDefaultTimeoutMs));
    m_overviewReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onOverviewFinished);
}

void DshClient::onOverviewFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_overviewReply) {
        reply->deleteLater();
        return;
    }
    m_overviewReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString entry = m_overviewEntry;
    m_overviewEntry.clear();
    reply->deleteLater();
    if (status != 200)
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
        return;
    const QJsonArray rows = doc.object().value(QStringLiteral("sessions")).toArray();
    for (const QJsonValue &value : rows) {
        if (!value.isObject())
            continue;
        const QJsonObject row = value.toObject();
        if (row.value(QStringLiteral("entry")).toString() != entry)
            continue;
        const QString slotName = row.value(QStringLiteral("slotName")).toString().trimmed();
        if (!slotName.isEmpty())
            m_slots.insert(entry, slotName);
        const QString title = row.value(QStringLiteral("title")).toString().trimmed();
        if (!title.isEmpty())
            m_titles.insert(entry, title);
        m_sessionTitle = m_titles.value(entry);
        m_sessionSlotName = m_slots.value(entry);
        m_sessionCardName = m_cards.value(entry);
        const QString sessionId = m_sessions.value(entry);
        if (!sessionId.isEmpty())
            emit sessionResolved(entry, sessionId, m_sessionTitle, m_sessionSlotName, m_sessionCardName);
        return;
    }
}

// ── 发送：解析 → 附件上传 → 消息 SSE ────────────────────────────────────

bool DshClient::sendMessage(const QString &text, const QString &entryRaw,
                            const QList<dsh::ImageAttachment> &images) {
    QString content = text.trimmed();
    if (!m_conn.enabled) {
        emit streamFailed(dshNotEnabledMessage());
        return true;
    }
    if (isBusy())
        return false;
    if (content.isEmpty() && images.isEmpty())
        return false;
    if (images.size() > kMaxChatAttachments) {
        emit streamFailed(QStringLiteral("单条消息最多附带 %1 个附件").arg(kMaxChatAttachments));
        return true;
    }
    for (const dsh::ImageAttachment &image : images) {
        if (image.data.isEmpty()) {
            emit streamFailed(QStringLiteral("图片内容为空：%1").arg(image.name));
            return true;
        }
        if (image.data.size() > fileinterpret::kMaxImageBytes) {
            emit streamFailed(QStringLiteral("图片超过 10 MB 上限：%1").arg(image.name));
            return true;
        }
    }
    if (content.isEmpty())
        content = QStringLiteral("请看看这张图片。");

    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    m_pendingEntry = entry;
    m_pendingText = content;
    m_pendingImages = images;
    m_pendingAttachments = QJsonArray();
    m_healAttempted = false;
    m_uploadedRefs = QJsonArray();
    m_uploadNextIndex = 0;

    const QString sessionId = m_sessions.value(entry);
    if (!sessionId.isEmpty()) {
        m_sessionTitle = m_titles.value(entry);
        m_sessionSlotName = m_slots.value(entry);
        m_sessionCardName = m_cards.value(entry);
        emit sessionResolved(entry, sessionId, m_sessionTitle, m_sessionSlotName, m_sessionCardName);
        startSendFlow(entry, sessionId);
        return true;
    }
    m_resolveEntry = entry;
    startResolve(entry, ResolvePurpose::Send);
    return true;
}

void DshClient::startSendFlow(const QString &entry, const QString &sessionId) {
    if (m_pendingImages.isEmpty()) {
        startStream(entry, sessionId, m_pendingText, QJsonArray());
        return;
    }
    m_uploadNextIndex = 0;
    m_uploadedRefs = QJsonArray();
    m_pendingAttachments = QJsonArray();
    uploadNextImage();
}

void DshClient::uploadNextImage() {
    if (m_uploadNextIndex >= m_pendingImages.size()) {
        m_pendingAttachments = m_uploadedRefs;
        startStream(m_pendingEntry, m_sessions.value(m_pendingEntry), m_pendingText,
                    m_pendingAttachments);
        return;
    }
    const dsh::ImageAttachment &image = m_pendingImages.at(m_uploadNextIndex);
    QString name = image.name.trimmed();
    if (name.isEmpty())
        name = QStringLiteral("image.png");
    name = name.left(200);
    const QJsonObject payload{
        {QStringLiteral("kind"), QStringLiteral("image")},
        {QStringLiteral("data"), QString::fromLatin1(image.data.toBase64())},
        {QStringLiteral("name"), name}};
    const QString sessionId = m_sessions.value(m_pendingEntry);
    const QString path = QStringLiteral("/pet/v1/sessions/%1/attachments").arg(sessionId);
    const QByteArray body = compactJson(payload);
    QNetworkReply *reply = m_nam.post(makeRequest(path, "*/*", true, body, kUploadTimeoutMs), body);
    m_uploadReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onUploadFinished);
}

void DshClient::onUploadFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_uploadReply) {
        reply->deleteLater();
        return;
    }
    m_uploadReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString path = reply->url().path();
    reply->deleteLater();

    if (m_cancelRequested) {
        m_cancelRequested = false;
        emit streamFinished(QStringLiteral("cancelled"));
        return;
    }
    if (status != 200 && status != 201) {
        failStream(status > 0 ? dsh::errorMessageFromHttp(status, path, QString::fromUtf8(raw), errorString)
                              : networkErrorText(path, 0, errorString));
        return;
    }
    if (networkError != QNetworkReply::NoError) {
        failStream(networkErrorText(path, 0, errorString));
        return;
    }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    const QJsonObject ref = obj.value(QStringLiteral("attachment")).toObject();
    if (!ref.contains(QStringLiteral("attachmentId"))) {
        failStream(QStringLiteral("DSH 附件上传失败：响应缺少 attachmentId"));
        return;
    }
    m_uploadedRefs.append(QJsonObject{{QStringLiteral("kind"), QStringLiteral("image")},
                                      {QStringLiteral("attachment"), ref}});
    ++m_uploadNextIndex;
    uploadNextImage();
}

void DshClient::startStream(const QString &entry, const QString &sessionId, const QString &text,
                            const QJsonArray &attachments) {
    const QString path = QStringLiteral("/pet/v1/sessions/%1/messages").arg(sessionId);
    const QString clientMsgId = makeClientMsgId();
    QJsonObject payload{{QStringLiteral("text"), text}, {QStringLiteral("client_msg_id"), clientMsgId}};
    if (!attachments.isEmpty())
        payload.insert(QStringLiteral("attachments"), attachments);
    const QByteArray body = compactJson(payload);

    m_parser.reset();
    m_decoder = QStringDecoder(QStringDecoder::Utf8);
    m_cancelRequested = false;
    m_doneSeen = false;
    m_streamJson = false;
    m_pendingBlockBreak = false;
    m_streamHasText = false;
    m_streamRaw.clear();
    m_streamPath = path;
    m_streamEntry = entry;
    m_streamSessionId = sessionId;

    m_streamReply = m_nam.post(makeRequest(path, "text/event-stream", true, body,
                                           kStreamTimeoutMs), body);
    connect(m_streamReply, &QNetworkReply::readyRead, this, &DshClient::onStreamReadyRead);
    connect(m_streamReply, &QNetworkReply::finished, this, &DshClient::onStreamFinished);
    qInfo().noquote() << QStringLiteral("DSH 发送消息：entry=%1 session=%2 len=%3 图片=%4 id=%5")
                             .arg(entry, sessionId).arg(text.size()).arg(attachments.size()).arg(clientMsgId);
    emit streamStarted(entry, sessionId);
}

void DshClient::cancelStream() {
    m_cancelRequested = true;
    if (!m_streamReply.isNull()) {
        m_streamReply->abort();
        return;
    }
    if (!m_uploadReply.isNull()) {
        m_uploadReply->abort();
        return;
    }
    if (!m_resetReply.isNull()) {
        m_resetReply->abort();
        return;
    }
    if (!m_resolveReply.isNull() && m_resolvePurpose == ResolvePurpose::Send) {
        m_resolveReply->abort();
        return;
    }
    m_cancelRequested = false;
}

void DshClient::cleanupStreamReply() {
    if (QNetworkReply *reply = m_streamReply.data()) {
        m_streamReply = nullptr;
        reply->disconnect(this);
        reply->deleteLater();
    }
}

void DshClient::finishStream(const QString &reason) {
    cleanupStreamReply();
    m_cancelRequested = false;
    emit streamFinished(reason);
}

void DshClient::failStream(const QString &message) {
    if (tryHealMissingSession(message))
        return;
    cleanupStreamReply();
    m_cancelRequested = false;
    emit streamFailed(message);
}

// ── 会话缺失自愈：两段式 confirmCode 重置入口映射 → 重新解析 → 重试一次 ──

bool DshClient::tryHealMissingSession(const QString &message) {
    if (m_healAttempted || m_pendingEntry.isEmpty() || m_pendingText.isEmpty())
        return false;
    if (!isMissingSessionMessage(message))
        return false;
    m_healAttempted = true;
    qWarning().noquote() << "DSH 会话缺失，重置入口会话映射后重试：" << m_pendingEntry << message;
    cleanupStreamReply();
    if (QNetworkReply *upload = m_uploadReply.data()) {
        m_uploadReply = nullptr;
        upload->disconnect(this);
        upload->abort();
        upload->deleteLater();
    }
    startReset(m_pendingEntry, ResetPurpose::Send);
    return true;
}

void DshClient::startReset(const QString &entry, ResetPurpose purpose) {
    m_resetPurpose = purpose;
    m_resetEntry = entry;
    m_resetSecondPhase = false;
    const QByteArray body = compactJson(QJsonObject{{QStringLiteral("op"), QStringLiteral("forget-session")},
                                                    {QStringLiteral("entry"), entry}});
    QNetworkReply *reply = m_nam.post(
        makeRequest(QStringLiteral("/pet/v1/admin/bindings"), "*/*", true, body, kDefaultTimeoutMs),
        body);
    m_resetReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onResetFinished);
}

void DshClient::onResetFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_resetReply) {
        reply->deleteLater();
        return;
    }
    m_resetReply = nullptr;
    const bool secondPhase = m_resetSecondPhase;
    const ResetPurpose purpose = m_resetPurpose;
    const QString entry = m_resetEntry;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    const QNetworkReply::NetworkError networkError = reply->error();
    reply->deleteLater();

    if (m_cancelRequested) {
        m_cancelRequested = false;
        m_resetPurpose = ResetPurpose::None;
        m_resetSecondPhase = false;
        m_resetEntry.clear();
        if (purpose == ResetPurpose::Send)
            emit streamFinished(QStringLiteral("cancelled"));
        return;
    }
    if (status <= 0 && networkError != QNetworkReply::NoError) {
        finishResetFailure(networkErrorText(QStringLiteral("/pet/v1/admin/bindings"), 0, errorString));
        return;
    }
    const QJsonObject obj = QJsonDocument::fromJson(raw).object();
    if (status == 200 && obj.value(QStringLiteral("ok")).toBool()) {
        finishResetSuccess();
        return;
    }
    if (!secondPhase) {
        const QString code = obj.value(QStringLiteral("confirmCode")).toString().trimmed();
        if (!code.isEmpty()) {
            const QByteArray body =
                compactJson(QJsonObject{{QStringLiteral("op"), QStringLiteral("forget-session")},
                                        {QStringLiteral("entry"), entry},
                                        {QStringLiteral("confirmCode"), code}});
            QNetworkReply *second = m_nam.post(
                makeRequest(QStringLiteral("/pet/v1/admin/bindings"), "*/*", true, body,
                            kDefaultTimeoutMs),
                body);
            m_resetSecondPhase = true;
            m_resetReply = second;
            connect(second, &QNetworkReply::finished, this, &DshClient::onResetFinished);
            return;
        }
    }
    finishResetFailure(QStringLiteral("DSH 重置入口会话失败：%1")
                           .arg(adminErrorDetail(obj, raw, status, errorString)));
}

void DshClient::finishResetSuccess() {
    const QString entry = m_resetEntry;
    const ResetPurpose purpose = m_resetPurpose;
    m_resetPurpose = ResetPurpose::None;
    m_resetSecondPhase = false;
    m_resetEntry.clear();
    m_sessions.remove(entry);
    m_titles.remove(entry);
    m_slots.remove(entry);
    m_cards.remove(entry);
    m_sessionTitle.clear();
    m_sessionSlotName.clear();
    m_sessionCardName.clear();
    qWarning().noquote() << "DSH 入口会话已重置（forget-session），重新解析：" << entry;
    if (purpose == ResetPurpose::Send) {
        m_resolveEntry = entry;
        startResolve(entry, ResolvePurpose::Send);
    } else if (purpose == ResetPurpose::History) {
        m_resolveEntry = entry;
        startResolve(entry, ResolvePurpose::History);
    }
}

void DshClient::finishResetFailure(const QString &message) {
    const ResetPurpose purpose = m_resetPurpose;
    m_resetPurpose = ResetPurpose::None;
    m_resetSecondPhase = false;
    m_resetEntry.clear();
    qWarning().noquote() << message;
    if (purpose == ResetPurpose::Send)
        emit streamFailed(message);
    else if (purpose == ResetPurpose::History)
        emit operationFailed(QStringLiteral("history"), message);
}

// ── SSE 消费 ─────────────────────────────────────────────────────────────

void DshClient::processSseChunk(const QByteArray &bytes) {
    if (bytes.isEmpty() || m_streamReply.isNull())
        return;
    const QString chunk = m_decoder(bytes);
    for (const dsh::SseFrame &frame : m_parser.feed(chunk)) {
        const QJsonDocument doc = QJsonDocument::fromJson(frame.data.toUtf8());
        const QJsonValue data = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue::Null;
        const dsh::MappedEvent mapped = dsh::mapSseEvent(frame.event, data);
        switch (mapped.kind) {
        case dsh::MappedEvent::Kind::Text: {
            QString text = mapped.value;
            if (m_pendingBlockBreak && m_streamHasText) {
                m_pendingBlockBreak = false;
                text.prepend(QLatin1Char('\n'));
            }
            if (!text.isEmpty())
                m_streamHasText = true;
            emit tokenReceived(text);
            break;
        }
        case dsh::MappedEvent::Kind::Activity:
            if (!mapped.value.isEmpty()) {
                emit activityReceived(mapped.value);
                if (m_streamHasText)
                    m_pendingBlockBreak = true;
            }
            break;
        case dsh::MappedEvent::Kind::End:
            m_doneSeen = true;
            finishStream(mapped.value);
            return;
        case dsh::MappedEvent::Kind::Fail:
            failStream(mapped.value);
            return;
        case dsh::MappedEvent::Kind::Skip:
            break;
        }
    }
}

void DshClient::onStreamReadyRead() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr || reply != m_streamReply)
        return;
    const QByteArray bytes = reply->readAll();
    if (bytes.isEmpty())
        return;
    if (!m_streamJson) {
        const QString contentType =
            reply->header(QNetworkRequest::ContentTypeHeader).toString().toLower();
        if (contentType.contains(QStringLiteral("json")))
            m_streamJson = true;
        else if (contentType.isEmpty() && bytes.trimmed().startsWith('{'))
            m_streamJson = true;
    }
    if (m_streamJson) {
        m_streamRaw += bytes;
        return;
    }
    processSseChunk(bytes);
}

void DshClient::onStreamFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr || reply != m_streamReply) {
        if (reply != nullptr)
            reply->deleteLater();
        return;
    }
    if (m_cancelRequested) {
        cleanupStreamReply();
        m_cancelRequested = false;
        emit streamFinished(QStringLiteral("cancelled"));
        return;
    }
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString errorString = reply->errorString();
    const QByteArray tail = reply->readAll();
    const QString path = m_streamPath;

    if (!m_doneSeen && !m_streamJson && status == 200 && reply->error() == QNetworkReply::NoError &&
        !tail.isEmpty()) {
        processSseChunk(tail);
        if (m_streamReply.isNull())
            return;  // 已在 processSseChunk 内 finish/fail
    }

    if (m_streamJson) {
        const QByteArray raw = m_streamRaw + tail;
        if (status == 200 && reply->error() == QNetworkReply::NoError && jsonDuplicate(raw)) {
            finishStream(QStringLiteral("duplicate"));
            return;
        }
        if (status >= 400 || reply->error() != QNetworkReply::NoError) {
            failStream(status > 0 ? dsh::errorMessageFromHttp(status, path,
                                                              QString::fromUtf8(raw), errorString)
                                  : networkErrorText(path, 0, errorString));
            return;
        }
        failStream(QStringLiteral("DSH 响应异常：不是 SSE 流（%1）")
                       .arg(QString::fromUtf8(raw).trimmed().left(300)));
        return;
    }

    if (status >= 400 || reply->error() != QNetworkReply::NoError) {
        failStream(status > 0 ? dsh::errorMessageFromHttp(status, path,
                                                          QString::fromUtf8(tail), errorString)
                              : networkErrorText(path, 0, errorString));
        return;
    }
    if (!m_doneSeen) {
        failStream(QStringLiteral("SSE 流中断（未收到 done 帧）；DSH 侧回合可能仍在继续，可从历史读取"));
        return;
    }
    cleanupStreamReply();
}

// ── 历史 ─────────────────────────────────────────────────────────────────

void DshClient::cancelPendingHistory() {
    // 三个分支的 on*Finished 都以 reply != m_*Reply 丢弃过期响应，
    // 因此先清空 QPointer 再 abort 可确保旧响应不会发信号或误报离线兜底。
    if (!m_historyReply.isNull()) {
        QPointer<QNetworkReply> stale = m_historyReply;
        m_historyReply.clear();
        stale->abort();
    }
    if (!m_resolveReply.isNull() && m_resolvePurpose == ResolvePurpose::History) {
        QPointer<QNetworkReply> stale = m_resolveReply;
        m_resolveReply.clear();
        stale->abort();
    }
    if (!m_resetReply.isNull() && m_resetPurpose == ResetPurpose::History) {
        QPointer<QNetworkReply> stale = m_resetReply;
        m_resetReply.clear();
        stale->abort();
    }
    m_cancelRequested = false;
}

void DshClient::fetchHistory(const QString &entryRaw, int limit) {
    if (!m_conn.enabled) {
        emit operationFailed(QStringLiteral("history"), dshNotEnabledMessage());
        return;
    }
    cancelPendingHistory();
    if (isBusy())
        return;
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    const int clamped = qBound(1, limit, 200);
    m_historyEntry = entry;
    m_historyLimit = clamped;
    m_historyHealAttempted = false;
    m_historyOlder = false;
    m_historyBefore = 0;
    const QString sessionId = m_sessions.value(entry);
    if (!sessionId.isEmpty()) {
        m_sessionTitle = m_titles.value(entry);
        m_sessionSlotName = m_slots.value(entry);
        m_sessionCardName = m_cards.value(entry);
        emit sessionResolved(entry, sessionId, m_sessionTitle, m_sessionSlotName, m_sessionCardName);
        startHistory(entry, sessionId, clamped);
        return;
    }
    m_resolveEntry = entry;
    startResolve(entry, ResolvePurpose::History);
}

void DshClient::fetchOlderHistory(const QString &entryRaw, qint64 before, int limit) {
    if (!m_conn.enabled) {
        emit operationFailed(QStringLiteral("history"), dshNotEnabledMessage());
        return;
    }
    cancelPendingHistory();
    if (isBusy())
        return;
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    const int clamped = qBound(1, limit, 200);
    m_historyEntry = entry;
    m_historyLimit = clamped;
    m_historyHealAttempted = false;
    m_historyOlder = true;
    m_historyBefore = before;
    const QString sessionId = m_sessions.value(entry);
    if (!sessionId.isEmpty()) {
        startHistory(entry, sessionId, clamped);
        return;
    }
    // 会话映射还没建（窗口直开翻页的边缘场景）：走 resolve，回来后按 older 续拉。
    m_resolveEntry = entry;
    startResolve(entry, ResolvePurpose::History);
}

void DshClient::startHistory(const QString &entry, const QString &sessionId, int limit) {
    Q_UNUSED(entry);
    QString path = QStringLiteral("/pet/v1/sessions/%1/messages?limit=%2")
                       .arg(sessionId)
                       .arg(limit);
    if (m_historyOlder)
        path += QStringLiteral("&before=%1").arg(m_historyBefore);
    QNetworkReply *reply = m_nam.get(makeRequest(path, "application/json", false, QByteArray(),
                                                 kDefaultTimeoutMs));
    m_historyReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onHistoryFinished);
}

void DshClient::onHistoryFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_historyReply) {
        reply->deleteLater();
        return;
    }
    m_historyReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString path = reply->url().path();
    reply->deleteLater();
    if (status != 200 || networkError != QNetworkReply::NoError) {
        const QString message = status > 0
            ? dsh::errorMessageFromHttp(status, path, QString::fromUtf8(raw), errorString)
            : networkErrorText(path, 0, errorString);
        if (!m_historyHealAttempted && isMissingSessionMessage(message) && !m_historyEntry.isEmpty()) {
            m_historyHealAttempted = true;
            qWarning().noquote() << "DSH 历史会话缺失，重置入口会话映射后重试：" << m_historyEntry << message;
            startReset(m_historyEntry, ResetPurpose::History);
            return;
        }
        emit operationFailed(QStringLiteral("history"), message);
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        emit operationFailed(QStringLiteral("history"), QStringLiteral("DSH 历史响应不是合法 JSON"));
        return;
    }
    const QString sessionId = path.section(QLatin1Char('/'), 4, 4);
    const dsh::HistoryPage page = dsh::parseHistoryPage(doc.object());
    qInfo().noquote() << QStringLiteral("DSH 历史已加载：session=%1 行=%2 hasMore=%3")
                             .arg(sessionId)
                             .arg(page.rows.size())
                             .arg(page.hasMore ? QStringLiteral("true") : QStringLiteral("false"));
    if (m_historyOlder) {
        emit olderHistoryLoaded(sessionId, page.rows, page.hasMore, page.nextBefore);
    } else {
        emit historyLoaded(sessionId, page.rows);
        emit historyMetaLoaded(sessionId, page.hasMore, page.nextBefore);
    }
}

// ── 语音转写（M3b）：POST /pet/v1/stt ────────────────────────────────────

bool DshClient::transcribe(const QByteArray &wav, const QString &entryRaw) {
    if (!m_conn.enabled) {
        emit transcriptionFailed(dshNotEnabledMessage());
        return false;
    }
    if (wav.isEmpty()) {
        emit transcriptionFailed(QStringLiteral("没有可识别的录音内容"));
        return false;
    }
    if (!m_sttReply.isNull())
        return false;
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    QJsonObject payload{{QStringLiteral("audio"), QString::fromLatin1(wav.toBase64())}};
    if (!entry.isEmpty())
        payload.insert(QStringLiteral("entry"), entry);
    const QString sessionId = cachedSession(entry);
    if (!sessionId.isEmpty())
        payload.insert(QStringLiteral("session_id"), sessionId);
    const QByteArray body = compactJson(payload);
    const QString path = QStringLiteral("/pet/v1/stt");
    QNetworkReply *reply =
        m_nam.post(makeRequest(path, "application/json", true, body, kUploadTimeoutMs), body);
    m_sttReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onSttFinished);
    return true;
}

void DshClient::onSttFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_sttReply) {
        reply->deleteLater();
        return;
    }
    m_sttReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    const QNetworkReply::NetworkError netErr = reply->error();
    reply->deleteLater();

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    const QJsonObject obj = doc.isObject() ? doc.object() : QJsonObject{};
    if (status == 200 && netErr == QNetworkReply::NoError && obj.value(QStringLiteral("ok")).toBool()) {
        const QString text = obj.value(QStringLiteral("text")).toString().trimmed();
        if (text.isEmpty()) {
            emit transcriptionFailed(QStringLiteral("未识别到语音内容，请再试一次"));
            return;
        }
        emit transcribed(text);
        return;
    }
    if (status > 0) {
        const QString message = dsh::errorMessageFromHttp(
            status, QStringLiteral("/pet/v1/stt"), QString::fromUtf8(raw), errorString);
        emit transcriptionFailed(message);
        return;
    }
    emit transcriptionFailed(QStringLiteral("DSH 语音识别请求失败：%1").arg(errorString));
}

bool DshClient::claimProactive() {
    if (!m_conn.enabled)
        return false;
    if (!m_claimReply.isNull())
        return false;
    const QByteArray body = "{}";
    const QString path = QStringLiteral("/pet/v1/proactive/claim");
    QNetworkReply *reply =
        m_nam.post(makeRequest(path, "application/json", true, body, kDefaultTimeoutMs), body);
    m_claimReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onClaimFinished);
    return true;
}

void DshClient::onClaimFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_claimReply) {
        reply->deleteLater();
        return;
    }
    m_claimReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    const QNetworkReply::NetworkError netErr = reply->error();
    reply->deleteLater();

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    const QJsonObject obj = doc.isObject() ? doc.object() : QJsonObject{};
    if (status == 200 && netErr == QNetworkReply::NoError &&
        obj.value(QStringLiteral("ok")).toBool()) {
        const bool enabled = obj.value(QStringLiteral("enabled")).toBool();
        QList<ProactiveItem> items;
        const QJsonValue itemsValue = obj.value(QStringLiteral("items"));
        if (itemsValue.isArray()) {
            for (const QJsonValue &value : itemsValue.toArray()) {
                if (!value.isObject())
                    continue;
                const QJsonObject item = value.toObject();
                ProactiveItem entry;
                entry.id = item.value(QStringLiteral("id")).toString();
                entry.text = item.value(QStringLiteral("text")).toString().trimmed();
                entry.entry = item.value(QStringLiteral("entry")).toString();
                entry.slotId = item.value(QStringLiteral("slotId")).toString();
                entry.createdAt = static_cast<qint64>(item.value(QStringLiteral("createdAt")).toDouble());
                if (!entry.text.isEmpty())
                    items.append(entry);
            }
        }
        emit proactiveClaimed(true, enabled, items, QString());
        return;
    }
    QString message;
    if (status > 0) {
        message = dsh::errorMessageFromHttp(status, QStringLiteral("/pet/v1/proactive/claim"),
                                            QString::fromUtf8(raw), errorString);
    } else {
        message = QStringLiteral("DSH 主动唤醒取件失败：%1").arg(errorString);
    }
    emit proactiveClaimed(false, false, {}, message);
}

// ── live 轮询三件套（M4-T10-6，live 桌宠半表达侧）─────────────────────────
// 独立 reply 槽与对话链互不占用；状态读不到不发信号（fail-soft 保持上次值）。

void DshClient::fetchLiveStatus() {
    if (!m_liveStatusReply.isNull())
        return;
    QNetworkReply *reply = m_nam.get(makeRequest(QStringLiteral("/pet/v1/live/status"),
                                                 "application/json", false, QByteArray(),
                                                 kDefaultTimeoutMs));
    m_liveStatusReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onLiveStatusFinished);
}

void DshClient::onLiveStatusFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_liveStatusReply) {
        reply->deleteLater();
        return;
    }
    m_liveStatusReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    reply->deleteLater();
    if (status != 200)
        return;  // 读不到 = fail-soft 保持上次值（偏好不是数据）
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
        return;
    const QJsonObject obj = doc.object();
    const bool speak = obj.value(QStringLiteral("speak")).toBool(true);
    const QJsonObject presentation =
        obj.value(QStringLiteral("presentation")).toObject();
    const bool merge = presentation.value(QStringLiteral("bubbleMerge")).toBool(false);
    int windowMs = 2000;
    const QJsonValue windowValue =
        presentation.value(QStringLiteral("bubbleMergeWindowMs"));
    if (windowValue.isDouble() && windowValue.toDouble() >= 0.0)
        windowMs = qMin(static_cast<int>(windowValue.toDouble()), 10000);
    static const QMap<QString, QString> kFactoryAccents = {
        {QStringLiteral("p0"), QStringLiteral("#e8a33d")},
        {QStringLiteral("p1"), QStringLiteral("#6fb7ff")},
        {QStringLiteral("p2"), QStringLiteral("#8fd07a")},
    };
    QMap<QString, QString> accents = kFactoryAccents;
    const QJsonObject accentObj = presentation.value(QStringLiteral("accents")).toObject();
    const QRegularExpression hexColor(QStringLiteral("#(?:[0-9a-fA-F]{3}|[0-9a-fA-F]{6})\\Z"));
    for (auto it = accentObj.constBegin(); it != accentObj.constEnd(); ++it) {
        if (!kFactoryAccents.contains(it.key()))
            continue;
        const QString value = it.value().toString();
        if (!value.isEmpty() && hexColor.match(value).hasMatch())
            accents.insert(it.key(), value);  // 逐键校验，非法回退出厂色
    }
    emit liveStatusLoaded(speak, merge, windowMs, accents);
}

void DshClient::fetchLiveOverview() {
    if (!m_liveOverviewReply.isNull())
        return;
    QNetworkReply *reply = m_nam.get(makeRequest(QStringLiteral("/pet/v1/sessions"),
                                                 "application/json", false, QByteArray(),
                                                 kDefaultTimeoutMs));
    m_liveOverviewReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onLiveOverviewFinished);
}

void DshClient::onLiveOverviewFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_liveOverviewReply) {
        reply->deleteLater();
        return;
    }
    m_liveOverviewReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    reply->deleteLater();
    if (status != 200) {
        emit liveRequestFailed(QStringLiteral("live-overview"),
                               QStringLiteral("DSH live 总览失败（HTTP %1）").arg(status));
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        emit liveRequestFailed(QStringLiteral("live-overview"),
                               QStringLiteral("DSH live 总览不是合法 JSON"));
        return;
    }
    QList<QPair<QString, QString>> rows;
    const QJsonArray sessions = doc.object().value(QStringLiteral("sessions")).toArray();
    for (const QJsonValue &value : sessions) {
        if (!value.isObject())
            continue;
        const QJsonObject row = value.toObject();
        const QString entry = row.value(QStringLiteral("entry")).toString();
        if (!entry.startsWith(QStringLiteral("live:")))
            continue;
        const QString sessionId = row.value(QStringLiteral("sessionId")).toString();
        if (!sessionId.isEmpty())
            rows.append({entry, sessionId});
    }
    emit liveOverviewLoaded(rows);
}

// ── pet 入口会话总览（4.4.95：对话窗侧栏投影）────────────────────────────

bool DshClient::fetchPetOverview() {
    if (!m_petOverviewReply.isNull())
        return false;  // 上一次总览还在拉：不并发
    QNetworkReply *reply = m_nam.get(makeRequest(QStringLiteral("/pet/v1/sessions"),
                                                 "application/json", false, QByteArray(),
                                                 kDefaultTimeoutMs));
    m_petOverviewReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onPetOverviewFinished);
    return true;
}

void DshClient::onPetOverviewFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_petOverviewReply) {
        reply->deleteLater();
        return;
    }
    m_petOverviewReply = nullptr;
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    reply->deleteLater();
    if (status != 200) {
        emit petOverviewFailed(QStringLiteral("DSH 会话列表拉取失败（HTTP %1）").arg(status));
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        emit petOverviewFailed(QStringLiteral("DSH 会话列表不是合法 JSON"));
        return;
    }
    QList<PetSessionRow> rows;
    const QJsonArray sessions = doc.object().value(QStringLiteral("sessions")).toArray();
    for (const QJsonValue &value : sessions) {
        if (!value.isObject())
            continue;
        const QJsonObject row = value.toObject();
        const QString entry = row.value(QStringLiteral("entry")).toString();
        if (!entry.startsWith(QStringLiteral("pet-")))
            continue;  // live: / QQ / 直播等通道不进对话窗侧栏（D103：只投影桌宠入口）
        const QString sessionId = row.value(QStringLiteral("sessionId")).toString();
        if (sessionId.isEmpty())
            continue;
        PetSessionRow out;
        out.entry = entry;
        out.sessionId = sessionId;
        out.slotName = row.value(QStringLiteral("slotName")).toString().trimmed();
        out.title = row.value(QStringLiteral("title")).toString().trimmed();
        rows.append(out);
    }
    emit petOverviewLoaded(rows);
}

void DshClient::fetchHistoryById(const QString &sessionId, int limit) {
    if (!m_liveHistoryReply.isNull())
        return;  // 上一个窗还在拉：串行由 LiveRelay 保证，这里防御
    m_liveHistorySession = sessionId;
    m_liveHistoryLimit = limit;
    const QString path =
        QStringLiteral("/pet/v1/sessions/%1/messages?limit=%2").arg(sessionId).arg(limit);
    QNetworkReply *reply = m_nam.get(makeRequest(path, "application/json", false,
                                                 QByteArray(), kDefaultTimeoutMs));
    m_liveHistoryReply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshClient::onLiveHistoryFinished);
}

void DshClient::onLiveHistoryFinished() {
    auto *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;
    if (reply != m_liveHistoryReply) {
        reply->deleteLater();
        return;
    }
    m_liveHistoryReply = nullptr;
    const QString sessionId = m_liveHistorySession;
    m_liveHistorySession.clear();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString path = reply->url().path();
    reply->deleteLater();
    if (status != 200 || networkError != QNetworkReply::NoError) {
        const QString message =
            status > 0
                ? dsh::errorMessageFromHttp(status, path, QString::fromUtf8(raw), errorString)
                : networkErrorText(path, 0, errorString);
        emit liveRequestFailed(QStringLiteral("live-history:%1").arg(sessionId), message);
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        emit liveRequestFailed(QStringLiteral("live-history:%1").arg(sessionId),
                               QStringLiteral("DSH live 历史不是合法 JSON"));
        return;
    }
    emit liveHistoryLoaded(sessionId, dsh::parseHistoryMessages(doc.object()));
}

}  // namespace pet
