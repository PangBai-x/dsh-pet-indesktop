#include "core/DshTts.h"

#include "core/ClientVersion.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <QUuid>

namespace pet {

namespace {

constexpr int kRequestTimeoutMs = 35000;
constexpr int kMinAudioBytes = 256;

const QRegularExpression &keyPattern() {
    static const QRegularExpression re(QStringLiteral("^[0-9a-f]{8,64}$"));
    return re;
}

/// 插件错误体 `{ok:false,error:{code,message}}`（或 `{error:{code,message}}`）→ 原因码与消息。
void parsePluginError(const QByteArray &raw, QString *code, QString *message) {
    code->clear();
    message->clear();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject())
        return;
    const QJsonValue error = doc.object().value(QStringLiteral("error"));
    if (!error.isObject())
        return;
    *code = error.toObject().value(QStringLiteral("code")).toString().trimmed();
    *message = error.toObject().value(QStringLiteral("message")).toString().trimmed();
}

}  // namespace

DshTts::DshTts(QObject *parent) : QObject(parent), m_nam(new QNetworkAccessManager(this)) {}

DshTts::~DshTts() {
    cancel();
}

void DshTts::setConnection(const DshConnection &conn) {
    const bool changed = conn.baseUrl != m_conn.baseUrl || conn.token != m_conn.token ||
                         conn.enabled != m_conn.enabled;
    if (changed)
        cancel();
    m_conn = conn;
    m_conn.baseUrl = dsh::normalizeBaseUrl(conn.baseUrl);
    m_conn.entry = dsh::normalizeEntry(conn.entry);
}

bool DshTts::synthesize(const QString &text, const TtsScope &scope, const QString &cacheDir) {
    if (m_phase != Phase::Idle || !enabled())
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;

    m_text = trimmed;
    m_entry = scope.entry.trimmed().isEmpty() ? m_conn.entry : dsh::normalizeEntry(scope.entry);
    m_sessionId = scope.sessionId.trimmed();
    m_cacheDir = cacheDir;
    m_baseUrl = dsh::normalizeBaseUrl(m_conn.baseUrl);
    m_key.clear();
    m_ring.clear();
    m_ringName.clear();
    m_audioUrl.clear();
    m_cached = false;
    m_ms = 0;

    QJsonObject payload{{QStringLiteral("text"), m_text}};
    if (!m_sessionId.isEmpty())
        payload.insert(QStringLiteral("session_id"), m_sessionId);
    if (!m_entry.isEmpty())
        payload.insert(QStringLiteral("entry"), m_entry);

    QNetworkRequest req(QUrl(m_baseUrl + QStringLiteral("/pet/v1/tts")));
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    // 声明桌宠已在客户端剥过括号舞台指示：整句都是动作时插件回 422 而不是把动作念出来。
    req.setRawHeader("x-pet-strips-actions", "1");
    req.setRawHeader("x-pet-client-id", "pet");
    req.setRawHeader("x-pet-client-version", PET_CPP_VERSION);
    if (!m_conn.token.isEmpty())
        req.setRawHeader("authorization", "Bearer " + m_conn.token.toUtf8());
    req.setTransferTimeout(kRequestTimeoutMs);

    m_phase = Phase::Posting;
    QNetworkReply *reply = m_nam->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    m_reply = reply;
    connect(reply, &QNetworkReply::finished, this, &DshTts::onPostFinished);
    return true;
}

void DshTts::cancel() {
    if (!m_reply.isNull()) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->disconnect(this);
        reply->abort();
        reply->deleteLater();
    }
    m_phase = Phase::Idle;
}

void DshTts::finishOutcome(const TtsOutcome &outcome) {
    m_phase = Phase::Idle;
    emit finished(outcome);
}

void DshTts::failOutcome(const QString &message, const QByteArray &rawBody, int status) {
    TtsOutcome out;
    out.kind = TtsOutcome::Kind::Failed;
    out.message = message;
    QString code;
    QString pluginMessage;
    if (!rawBody.isEmpty())
        parsePluginError(rawBody, &code, &pluginMessage);
    // 分类优先看插件错误码（如 502 tts-failed → 「插件合成失败（重试后仍失败）」，
    // 对齐旧版 fallback_category），完整原因仍按下面的插件 message 口径进日志。
    out.category = fallbackCategory(code.isEmpty() ? message
                                                   : code + QStringLiteral(" ") + message);
    if (out.category == QStringLiteral("连不上 DSH") && !rawBody.isEmpty() && status > 0) {
        // 插件错误体里有明确 message 的，给用户看插件那句（不含地址 / 口令）。
        if (!pluginMessage.isEmpty())
            out.message = status > 0 ? QStringLiteral("DSH /pet/v1/tts HTTP %1：%2").arg(status).arg(pluginMessage)
                                     : pluginMessage;
    }
    qWarning().noquote() << "DSH 语音合成失败：" << out.message;
    finishOutcome(out);
}

void DshTts::onPostFinished() {
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr || m_reply.isNull() || reply != m_reply) {
        if (reply != nullptr)
            reply->deleteLater();
        return;
    }
    m_reply = nullptr;
    m_phase = Phase::Idle;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errStr = reply->errorString();
    const QNetworkReply::NetworkError netErr = reply->error();
    reply->deleteLater();

    if (status != 200 || netErr != QNetworkReply::NoError) {
        QString code;
        QString pluginMessage;
        parsePluginError(raw, &code, &pluginMessage);
        if (code == QLatin1String("tts-disabled")) {
            // 插件明确结论（这个档按设置不出声）：停链、只出文字，不退兜底。
            TtsOutcome out;
            out.kind = TtsOutcome::Kind::Refused;
            out.message = pluginMessage.isEmpty()
                              ? QStringLiteral("插件里这个档的语音生成已关闭")
                              : pluginMessage;
            qInfo().noquote() << "DSH 语音合成被档设置拒绝：" << out.message;
            finishOutcome(out);
            return;
        }
        if (code == QLatin1String("tts-nothing-to-speak")) {
            TtsOutcome out;
            out.kind = TtsOutcome::Kind::NothingToSpeak;
            out.message = pluginMessage.isEmpty() ? QStringLiteral("整句都是括号动作，没有可念的话")
                                                  : pluginMessage;
            finishOutcome(out);
            return;
        }
        const QString message =
            status > 0 ? dsh::errorMessageFromHttp(status, QStringLiteral("/pet/v1/tts"),
                                                   QString::fromUtf8(raw), errStr)
                       : QStringLiteral("DSH 语音合成请求失败：%1").arg(errStr);
        failOutcome(message, raw, status);
        return;
    }

    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isObject()) {
        failOutcome(QStringLiteral("DSH 语音合成返回不是 JSON"));
        return;
    }
    const QJsonObject body = doc.object();
    const QString url = body.value(QStringLiteral("url")).toString().trimmed();
    m_key = body.value(QStringLiteral("key")).toString().trimmed();
    m_ring = body.value(QStringLiteral("ring")).toString().trimmed();
    m_ringName = body.value(QStringLiteral("ringName")).toString().trimmed();
    if (m_ringName.isEmpty())
        m_ringName = m_ring;
    m_cached = body.value(QStringLiteral("cached")).toBool();
    m_ms = body.value(QStringLiteral("ms")).toInt();
    if (url.isEmpty()) {
        failOutcome(QStringLiteral("DSH 语音合成未返回音频地址：%1")
                        .arg(QString::fromUtf8(raw.left(200))));
        return;
    }
    m_audioUrl = url.startsWith(QStringLiteral("http://")) || url.startsWith(QStringLiteral("https://"))
                     ? url
                     : m_baseUrl + (url.startsWith(QLatin1Char('/')) ? url : QStringLiteral("/") + url);

    // 本地缓存：同一个 key = 插件那头同一段音频（键由生效环 + 音色 + 文本决定）。
    if (!m_cacheDir.isEmpty() && keyPattern().match(m_key).hasMatch()) {
        const QString cachedPath = QDir(m_cacheDir).filePath(QStringLiteral("dsh-%1.mp3").arg(m_key));
        const QFileInfo info(cachedPath);
        if (info.isFile() && info.size() > 0) {
            qInfo().noquote() << QStringLiteral("语音来源：DSH 插件语音合成 · 环「%1」(%2) · 本地缓存命中 · 归属 %3")
                                     .arg(m_ringName, m_ring.isEmpty() ? QStringLiteral("?") : m_ring,
                                          m_sessionId.isEmpty() ? QStringLiteral("入口 ") + m_entry
                                                                : QStringLiteral("会话 ") + m_sessionId);
            TtsOutcome out;
            out.kind = TtsOutcome::Kind::Audio;
            out.audioPath = cachedPath;
            out.key = m_key;
            out.ring = m_ring;
            out.ringName = m_ringName;
            out.cached = m_cached;
            out.ms = m_ms;
            finishOutcome(out);
            return;
        }
    }

    QNetworkRequest audioReq((QUrl(m_audioUrl)));
    if (!m_conn.token.isEmpty())
        audioReq.setRawHeader("authorization", "Bearer " + m_conn.token.toUtf8());
    audioReq.setRawHeader("x-pet-client-id", "pet");
    audioReq.setRawHeader("x-pet-client-version", PET_CPP_VERSION);
    audioReq.setTransferTimeout(kRequestTimeoutMs);
    m_phase = Phase::Fetching;
    QNetworkReply *audioReply = m_nam->get(audioReq);
    m_reply = audioReply;
    connect(audioReply, &QNetworkReply::finished, this, &DshTts::onAudioFinished);
}

void DshTts::onAudioFinished() {
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr || m_reply.isNull() || reply != m_reply) {
        if (reply != nullptr)
            reply->deleteLater();
        return;
    }
    m_reply = nullptr;
    m_phase = Phase::Idle;

    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray raw = reply->readAll();
    const QString errStr = reply->errorString();
    const QNetworkReply::NetworkError netErr = reply->error();
    reply->deleteLater();

    if (status != 200 || netErr != QNetworkReply::NoError) {
        QString code;
        QString pluginMessage;
        parsePluginError(raw, &code, &pluginMessage);
        if (code == QLatin1String("tts-disabled")) {
            TtsOutcome out;
            out.kind = TtsOutcome::Kind::Refused;
            out.message = pluginMessage.isEmpty()
                              ? QStringLiteral("插件里这个档的语音生成已关闭")
                              : pluginMessage;
            finishOutcome(out);
            return;
        }
        const QString message =
            status > 0 ? dsh::errorMessageFromHttp(status, QStringLiteral("/pet/v1/tts"),
                                                   QString::fromUtf8(raw), errStr)
                       : QStringLiteral("DSH 语音合成音频下载失败：%1").arg(errStr);
        failOutcome(message, raw, status);
        return;
    }

    if (!looksPlayableAudio(raw)) {
        TtsOutcome out;
        out.kind = TtsOutcome::Kind::Failed;
        out.message = QStringLiteral("DSH 语音合成返回的不是可播放音频（%1 字节）").arg(raw.size());
        out.category = QStringLiteral("插件没给出音频");
        qWarning().noquote() << out.message;
        finishOutcome(out);
        return;
    }

    QString target;
    if (!m_cacheDir.isEmpty()) {
        if (!QDir().mkpath(m_cacheDir)) {
            failOutcome(QStringLiteral("无法创建语音缓存目录：%1").arg(m_cacheDir));
            return;
        }
        if (keyPattern().match(m_key).hasMatch())
            target = QDir(m_cacheDir).filePath(QStringLiteral("dsh-%1.mp3").arg(m_key));
        else
            target = QDir(m_cacheDir).filePath(
                QStringLiteral("tts-%1.mp3").arg(QUuid::createUuid().toString(QUuid::Id128).left(16)));
    } else {
        failOutcome(QStringLiteral("未配置语音缓存目录"));
        return;
    }
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(raw) != raw.size() || !file.commit()) {
        failOutcome(QStringLiteral("语音缓存写入失败：%1").arg(target));
        return;
    }

    qInfo().noquote() << QStringLiteral("语音来源：DSH 插件语音合成 · 环「%1」(%2) · %3 · 归属 %4")
                             .arg(m_ringName, m_ring.isEmpty() ? QStringLiteral("?") : m_ring,
                                  m_cached ? QStringLiteral("插件缓存命中")
                                           : QStringLiteral("新合成 %1ms").arg(m_ms),
                                  m_sessionId.isEmpty() ? QStringLiteral("入口 ") + m_entry
                                                        : QStringLiteral("会话 ") + m_sessionId);
    TtsOutcome out;
    out.kind = TtsOutcome::Kind::Audio;
    out.audioPath = target;
    out.key = m_key;
    out.ring = m_ring;
    out.ringName = m_ringName;
    out.cached = m_cached;
    out.ms = m_ms;
    finishOutcome(out);
}

QString DshTts::fallbackCategory(const QString &message) {
    const QString raw = message.trimmed();
    const QString low = raw.toLower();
    if (raw.contains(QStringLiteral("冷却中")))
        return QStringLiteral("插件里这家供应商刚失败过，冷却中");
    if (low.contains(QStringLiteral("tts-failed")))
        return QStringLiteral("插件合成失败（重试后仍失败）");
    static const QRegularExpression httpStatus(QStringLiteral("HTTP (\\d{3})"));
    const QRegularExpressionMatch m = httpStatus.match(raw);
    if (m.hasMatch())
        return QStringLiteral("插件返回 HTTP %1").arg(m.captured(1));
    if (low.contains(QStringLiteral("timed out")) || low.contains(QStringLiteral("timeout")) ||
        raw.contains(QStringLiteral("超时")))
        return QStringLiteral("请求超时");
    if (raw.contains(QStringLiteral("空音频")) || raw.contains(QStringLiteral("未返回音频")) ||
        raw.contains(QStringLiteral("不是可播放音频")) || low.contains(QStringLiteral("不是 json")))
        return QStringLiteral("插件没给出音频");
    return QStringLiteral("连不上 DSH");
}

bool DshTts::looksPlayableAudio(const QByteArray &bytes) {
    const int size = bytes.size();
    if (size < kMinAudioBytes)
        return false;
    const uchar *head = reinterpret_cast<const uchar *>(bytes.constData());
    const bool isId3 = head[0] == 0x49 && head[1] == 0x44 && head[2] == 0x33;
    const bool isFrameSync = head[0] == 0xff && (head[1] & 0xe0) == 0xe0;
    const bool isWav = size >= 12 && bytes.mid(0, 4) == QByteArrayLiteral("RIFF") &&
                       bytes.mid(8, 4) == QByteArrayLiteral("WAVE");
    return isId3 || isFrameSync || isWav;
}

}  // namespace pet
