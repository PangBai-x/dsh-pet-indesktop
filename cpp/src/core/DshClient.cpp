#include "core/DshClient.h"

#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>

namespace pet {

namespace {
constexpr int kDefaultTimeoutMs = 30000;
constexpr int kStreamTimeoutMs = 600000;

QString makeClientMsgId() {
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
    return QStringLiteral("pet-") + id;
}

bool jsonDuplicate(const QByteArray &raw) {
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    return doc.isObject() && doc.object().value(QStringLiteral("duplicate")).toBool();
}
}  // namespace

QString dshNotEnabledMessage() {
    return QStringLiteral("还没连接 DSH：请先到「设置 → DSH 连接」打开「启用 DSH 原生后端」");
}

DshClient::DshClient(QObject *parent) : QObject(parent) {}

DshClient::~DshClient() {
    for (QNetworkReply *reply : {m_streamReply.data(), m_resolveReply.data(),
                                 m_historyReply.data(), m_healthReply.data()}) {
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
        m_sessionTitle.clear();
        m_sessionSlotName.clear();
        m_sessionCardName.clear();
    }
    m_conn = next;
}

QString DshClient::cachedSession(const QString &entry) const {
    return m_sessions.value(dsh::normalizeEntry(entry.isEmpty() ? m_conn.entry : entry));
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
    if (withJsonBody)
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json; charset=utf-8"));
    request.setTransferTimeout(timeoutMs);
    if (withJsonBody)
        request.setHeader(QNetworkRequest::ContentLengthHeader, body.size());
    return request;
}

QString DshClient::networkErrorText(const QString &path, int status,
                                    const QString &detail) const {
    if (status <= 0)
        return QStringLiteral("DSH 连接失败（%1）：%2").arg(m_conn.baseUrl, detail);
    return dsh::errorMessageFromHttp(status, path, detail, QString());
}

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

void DshClient::startResolve(const QString &entry, ResolvePurpose purpose) {
    const QString path = QStringLiteral("/pet/v1/sessions");
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("channel"), entry}})
                                .toJson(QJsonDocument::Compact);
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
    const QString pendingText = m_pendingText;
    const int historyLimit = m_pendingHistoryLimit;
    m_resolvePurpose = ResolvePurpose::None;
    m_pendingText.clear();

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errorString = reply->errorString();
    reply->deleteLater();

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (status != 200 && status != 201) {
        const QString message = status > 0
            ? dsh::errorMessageFromHttp(status, QStringLiteral("/pet/v1/sessions"),
                                        QString::fromUtf8(raw), errorString)
            : networkErrorText(QStringLiteral("/pet/v1/sessions"), 0, errorString);
        emit operationFailed(QStringLiteral("resolve"), message);
        if (purpose == ResolvePurpose::Send)
            emit streamFailed(message);
        return;
    }
    const QJsonObject obj = doc.object();
    const QString sessionId = obj.value(QStringLiteral("sessionId")).toString().trimmed();
    if (sessionId.isEmpty()) {
        const QString message = QStringLiteral("DSH 会话解析失败：响应缺少 sessionId");
        emit operationFailed(QStringLiteral("resolve"), message);
        if (purpose == ResolvePurpose::Send)
            emit streamFailed(message);
        return;
    }
    m_sessions.insert(entry, sessionId);
    const QString title = obj.value(QStringLiteral("title")).toString().trimmed();
    if (!title.isEmpty())
        m_sessionTitle = title;
    const QString slotName = obj.value(QStringLiteral("slot")).toObject().value(QStringLiteral("name")).toString();
    if (!slotName.isEmpty())
        m_sessionSlotName = slotName;
    const QString cardName = obj.value(QStringLiteral("card")).toObject().value(QStringLiteral("name")).toString();
    if (!cardName.isEmpty())
        m_sessionCardName = cardName;

    qInfo().noquote() << QStringLiteral("DSH 会话已解析：entry=%1 session=%2 档=%3 角色=%4 标题=%5")
                             .arg(entry, sessionId, m_sessionSlotName, m_sessionCardName, m_sessionTitle);
    emit sessionResolved(entry, sessionId, m_sessionTitle, m_sessionSlotName, m_sessionCardName);

    if (purpose == ResolvePurpose::Send && !pendingText.isEmpty())
        startStream(entry, sessionId, pendingText);
    else if (purpose == ResolvePurpose::History)
        startHistory(entry, sessionId, historyLimit);
}

bool DshClient::sendMessage(const QString &text, const QString &entryRaw) {
    const QString content = text.trimmed();
    if (content.isEmpty())
        return false;
    if (!m_conn.enabled) {
        emit streamFailed(dshNotEnabledMessage());
        return true;
    }
    if (isBusy())
        return false;
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    const QString sessionId = m_sessions.value(entry);
    if (!sessionId.isEmpty()) {
        startStream(entry, sessionId, content);
        return true;
    }
    m_pendingText = content;
    startResolve(entry, ResolvePurpose::Send);
    return true;
}

void DshClient::startStream(const QString &entry, const QString &sessionId, const QString &text) {
    const QString path = QStringLiteral("/pet/v1/sessions/%1/messages").arg(sessionId);
    const QString clientMsgId = makeClientMsgId();
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("text"), text},
                                                      {QStringLiteral("client_msg_id"), clientMsgId}})
                                .toJson(QJsonDocument::Compact);
    m_parser.reset();
    m_decoder = QStringDecoder(QStringDecoder::Utf8);
    m_cancelRequested = false;
    m_doneSeen = false;
    m_streamJson = false;
    m_streamRaw.clear();
    m_streamPath = path;
    m_streamEntry = entry;
    m_streamSessionId = sessionId;

    QNetworkReply *reply = m_nam.post(makeRequest(path, "text/event-stream", true, body,
                                                  kStreamTimeoutMs), body);
    // 幂等重复发送时插件回 200 JSON（非 SSE）：按 Content-Type 走 JSON 分支。
    m_streamReply = reply;
    connect(reply, &QNetworkReply::readyRead, this, &DshClient::onStreamReadyRead);
    connect(reply, &QNetworkReply::finished, this, &DshClient::onStreamFinished);
    qInfo().noquote() << QStringLiteral("DSH 发送消息：entry=%1 session=%2 len=%3 id=%4")
                             .arg(entry, sessionId).arg(text.size()).arg(clientMsgId);
    emit streamStarted(entry, sessionId);
}

void DshClient::cancelStream() {
    if (m_streamReply.isNull())
        return;
    m_cancelRequested = true;
    m_streamReply->abort();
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
    cleanupStreamReply();
    m_cancelRequested = false;
    emit streamFailed(message);
}

void DshClient::processSseChunk(const QByteArray &bytes) {
    if (bytes.isEmpty() || m_streamReply.isNull())
        return;
    const QString chunk = m_decoder(bytes);
    for (const dsh::SseFrame &frame : m_parser.feed(chunk)) {
        const QJsonDocument doc = QJsonDocument::fromJson(frame.data.toUtf8());
        const QJsonValue data = doc.isObject() ? QJsonValue(doc.object()) : QJsonValue::Null;
        const dsh::MappedEvent mapped = dsh::mapSseEvent(frame.event, data);
        switch (mapped.kind) {
        case dsh::MappedEvent::Kind::Text:
            emit tokenReceived(mapped.value);
            break;
        case dsh::MappedEvent::Kind::Activity:
            emit activityReceived(mapped.value);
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

    // 收尾：处理完 readyRead 之后残留的最后一段（若未 done）。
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

void DshClient::fetchHistory(const QString &entryRaw, int limit) {
    if (!m_conn.enabled) {
        emit operationFailed(QStringLiteral("history"), dshNotEnabledMessage());
        return;
    }
    if (!m_historyReply.isNull() || !m_resolveReply.isNull())
        return;
    const QString entry = dsh::normalizeEntry(entryRaw.isEmpty() ? m_conn.entry : entryRaw);
    const int clamped = qBound(1, limit, 200);
    const QString sessionId = m_sessions.value(entry);
    if (!sessionId.isEmpty()) {
        startHistory(entry, sessionId, clamped);
        return;
    }
    m_pendingHistoryLimit = clamped;
    startResolve(entry, ResolvePurpose::History);
}

void DshClient::startHistory(const QString &entry, const QString &sessionId, int limit) {
    Q_UNUSED(entry);
    const QString path = QStringLiteral("/pet/v1/sessions/%1/messages?limit=%2").arg(sessionId).arg(limit);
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
        emit operationFailed(QStringLiteral("history"),
                             status > 0 ? dsh::errorMessageFromHttp(status, path,
                                                                    QString::fromUtf8(raw), errorString)
                                        : networkErrorText(path, 0, errorString));
        return;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        emit operationFailed(QStringLiteral("history"), QStringLiteral("DSH 历史响应不是合法 JSON"));
        return;
    }
    const QString sessionId = path.section(QLatin1Char('/'), 4, 4);
    const QList<dsh::HistoryRow> rows = dsh::parseHistoryMessages(doc.object());
    qInfo().noquote() << QStringLiteral("DSH 历史已加载：session=%1 行=%2").arg(sessionId).arg(rows.size());
    emit historyLoaded(sessionId, rows);
}

}  // namespace pet
