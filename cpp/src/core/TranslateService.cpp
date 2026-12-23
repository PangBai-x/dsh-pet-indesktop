// 截图翻译引擎（M4-T20，移植自旧 Python `pet/screen_capture/translate_api.py`）：
// 百度通用文本翻译 / 百度大模型文本翻译 / 阿里云机器翻译通用版（官方 API，纯文本）。
// 签名、分块与错误文案与旧版逐点一致；密钥按条目 id 从系统钥匙串读（SecretStore）。
#include "core/TranslateService.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QMessageAuthenticationCode>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QUrl>
#include <QUuid>

#include "core/Logging.h"
#include "platform/SecretStore.h"

namespace pet {
namespace translate {
namespace {

const QString kBaiduEndpoint = QStringLiteral("https://fanyi-api.baidu.com/api/trans/vip/translate");
const QString kBaiduLlmEndpoint = QStringLiteral("https://fanyi-api.baidu.com/ait/api/aiTextTranslate");
const QString kAliyunEndpoint = QStringLiteral("https://mt.cn-hangzhou.aliyuncs.com/");

constexpr int kBaiduChunkChars = 900;
constexpr int kBaiduLlmChunkChars = 1800;
constexpr int kAliyunChunkChars = 4500;
constexpr int kChunkIntervalMs = 1050;
constexpr int kHttpTimeoutMs = 20000;

/// RFC3986 百分号编码（空格 %20、~ 不编码）——阿里云 RPC 签名要求。
QString percentEncode(const QString &value) {
    return QString::fromLatin1(QUrl::toPercentEncoding(value));
}

/// application/x-www-form-urlencoded 值编码（空格转 +，对齐旧版 urlencode）。
QString formEncode(const QString &value) {
    QString encoded = percentEncode(value);
    return encoded.replace(QLatin1String("%20"), QLatin1String("+"));
}

QString uuidHex() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
}

}  // namespace

QString unavailableReason() {
    return QStringLiteral(
        "截图翻译要先添加翻译服务：到「设置 → 功能 → 截图翻译」添加百度或阿里云");
}

bool isCjkMajority(const QString &text) {
    int total = 0;
    int cjk = 0;
    for (const QChar ch : text) {
        if (ch.isSpace())
            continue;
        ++total;
        if (ch.unicode() >= 0x4e00 && ch.unicode() <= 0x9fff)
            ++cjk;
    }
    if (total == 0)
        return false;
    return cjk * 2 >= total;
}

QString resolveTargetLabel(const QString &source, const QString &target, QString *error) {
    const QString value = target.trimmed();
    if (value.isEmpty() || value == QLatin1String("auto"))
        return isCjkMajority(source) ? QStringLiteral("English") : QStringLiteral("中文");
    if (value == QStringLiteral("中文") || value == QStringLiteral("English")
        || value == QStringLiteral("日本語"))
        return value;
    const QString lowered = value.toLower();
    if (lowered == QLatin1String("zh") || lowered == QLatin1String("zh-cn")
        || lowered == QLatin1String("zh-hans") || lowered == QLatin1String("chinese")
        || value == QStringLiteral("中文（简体）") || value == QStringLiteral("简体中文"))
        return QStringLiteral("中文");
    if (lowered == QLatin1String("en") || lowered == QLatin1String("en-us")
        || lowered == QLatin1String("en-gb") || lowered == QLatin1String("english")
        || value == QStringLiteral("英文"))
        return QStringLiteral("English");
    if (lowered == QLatin1String("ja") || lowered == QLatin1String("jp")
        || lowered == QLatin1String("japanese") || value == QStringLiteral("日语")
        || value == QStringLiteral("日文"))
        return QStringLiteral("日本語");
    if (error != nullptr)
        *error = QStringLiteral("不支持的目标语言：%1").arg(value);
    return QString();
}

QStringList splitText(const QString &text, int limit) {
    if (text.isEmpty())
        return {};
    if (text.size() <= limit)
        return {text};
    QStringList chunks;
    QStringList buf;
    int size = 0;
    const auto flush = [&chunks, &buf, &size]() {
        if (buf.isEmpty())
            return;
        chunks.append(buf.join(QLatin1Char('\n')));
        buf.clear();
        size = 0;
    };
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.size() > limit) {
            flush();
            for (int start = 0; start < line.size(); start += limit)
                chunks.append(line.mid(start, limit));
            continue;
        }
        const int extra = (buf.isEmpty() ? 0 : 1) + line.size();
        if (!buf.isEmpty() && size + extra > limit)
            flush();
        buf.append(line);
        size += (buf.size() > 1 ? 1 : 0) + line.size();
    }
    flush();
    return chunks;
}

QString baiduSign(const QString &appid, const QString &text, const QString &salt,
                  const QString &secret) {
    const QString raw = appid + text + salt + secret;
    return QString::fromLatin1(QCryptographicHash::hash(raw.toUtf8(), QCryptographicHash::Md5)
                                   .toHex());
}

QString aliyunSignature(const QMap<QString, QString> &params, const QString &secret,
                        const QString &method) {
    QStringList pairs;
    for (auto it = params.cbegin(); it != params.cend(); ++it)
        pairs.append(percentEncode(it.key()) + QLatin1Char('=') + percentEncode(it.value()));
    const QString canonical = pairs.join(QLatin1Char('&'));
    const QString stringToSign =
        method + QStringLiteral("&%2F&") + percentEncode(canonical);
    const QByteArray digest = QMessageAuthenticationCode::hash(
        stringToSign.toUtf8(), (secret + QLatin1Char('&')).toUtf8(), QCryptographicHash::Sha1);
    return QString::fromLatin1(digest.toBase64());
}

QString targetCode(const QString &provider, const QString &label) {
    if (label == QStringLiteral("中文"))
        return QStringLiteral("zh");
    if (label == QStringLiteral("English"))
        return QStringLiteral("en");
    if (label == QStringLiteral("日本語"))
        return provider == QLatin1String("aliyun") ? QStringLiteral("ja") : QStringLiteral("jp");
    return QString();
}

}  // namespace translate

namespace {

QString providerDisplay(const QString &type) {
    if (type == QLatin1String("baidu"))
        return QStringLiteral("百度");
    if (type == QLatin1String("baidu_llm"))
        return QStringLiteral("百度大模型");
    return QStringLiteral("阿里云");
}

QString providerErrorName(const QString &type) {
    if (type == QLatin1String("baidu"))
        return QStringLiteral("百度翻译");
    if (type == QLatin1String("baidu_llm"))
        return QStringLiteral("百度大模型翻译");
    return QStringLiteral("阿里云翻译");
}

QString shortDetail(const QString &value) {
    return value.simplified().left(300);
}

QString baiduErrorMessage(const QString &code) {
    static const QHash<QString, QString> kErrors = {
        {QStringLiteral("52001"), QStringLiteral("百度翻译请求超时")},
        {QStringLiteral("52003"), QStringLiteral("百度翻译未授权（检查 AppID 是否正确、服务是否已开通）")},
        {QStringLiteral("54001"), QStringLiteral("百度翻译签名错误（检查 AppID / 密钥）")},
        {QStringLiteral("54003"), QStringLiteral("百度翻译访问频率受限（标准版 QPS=1，可认证后切换高级版）")},
        {QStringLiteral("54004"), QStringLiteral("百度翻译账户余额不足")},
        {QStringLiteral("54005"), QStringLiteral("百度翻译长文本请求过于频繁")},
        {QStringLiteral("58001"), QStringLiteral("百度翻译不支持该语言方向")},
        {QStringLiteral("58002"), QStringLiteral("百度翻译服务当前已关闭")},
        {QStringLiteral("58003"), QStringLiteral("百度翻译此 IP 已被封禁（同一 IP 当日使用多个 APPID）")},
        {QStringLiteral("53001"), QStringLiteral("百度大模型翻译请求参数格式错误（salt 必须是数字，不是随机字符串）")},
        {QStringLiteral("58004"), QStringLiteral("百度翻译模型参数错误（大模型接口只认 llm / nmt）")},
        {QStringLiteral("59002"), QStringLiteral("百度翻译指令过长（翻译指令上限 500 字符）")},
        {QStringLiteral("59003"), QStringLiteral("百度翻译请求文本过长（单次上限 6000 字符）")},
        {QStringLiteral("59004"), QStringLiteral("百度翻译 QPS 超限（调用太频繁，稍后再试）")},
        {QStringLiteral("59005"), QStringLiteral("百度翻译标签保持参数非法")},
        {QStringLiteral("59006"), QStringLiteral("百度翻译标签解析失败（标签未闭合或为空）")},
        {QStringLiteral("59007"), QStringLiteral("百度翻译免翻标签超过 20 个")},
        {QStringLiteral("90107"), QStringLiteral("百度翻译认证未通过或未生效")},
        {QStringLiteral("20003"), QStringLiteral("百度翻译请求内容存在安全风险")},
    };
    return kErrors.value(code, QStringLiteral("百度翻译错误 %1").arg(code));
}

QString aliyunErrorMessage(const QString &code) {
    static const QHash<QString, QString> kErrors = {
        {QStringLiteral("10004"), QStringLiteral("阿里云翻译缺少参数")},
        {QStringLiteral("10005"), QStringLiteral("阿里云翻译不支持该语言方向")},
        {QStringLiteral("10007"), QStringLiteral("阿里云翻译内部错误")},
        {QStringLiteral("10008"), QStringLiteral("阿里云翻译文本过长")},
        {QStringLiteral("10013"), QStringLiteral("阿里云翻译服务未开通或账户欠费")},
    };
    return kErrors.value(code, QStringLiteral("阿里云翻译错误 %1").arg(code.isEmpty() ? QStringLiteral("未知") : code));
}

/// 百度系 error_code → 人话（大模型接口带 error_msg 时一并附上，code 不丢）。
QString baiduCodeMessage(const QJsonObject &payload, const QString &errorName) {
    const QString code = payload.value(QStringLiteral("error_code")).toVariant().toString();
    const bool isBaidu = errorName == QLatin1String("百度翻译");
    QString message = isBaidu ? baiduErrorMessage(code)
                              : (baiduErrorMessage(code).startsWith(QStringLiteral("百度翻译错误"))
                                     ? QStringLiteral("%1错误").arg(errorName)
                                     : baiduErrorMessage(code));
    if (isBaidu)
        return message;
    const QString detail =
        shortDetail(payload.value(QStringLiteral("error_msg")).toString());
    if (!detail.isEmpty())
        return code.isEmpty() ? QStringLiteral("%1（%2）").arg(message, detail)
                              : QStringLiteral("%1（%2：%3）").arg(message, code, detail);
    return code.isEmpty() ? message : QStringLiteral("%1（%2）").arg(message, code);
}

QString formEncoded(const QString &value) {
    return QString::fromLatin1(QUrl::toPercentEncoding(value))
        .replace(QLatin1String("%20"), QLatin1String("+"));
}

QString urlEncodePairs(const QList<QPair<QString, QString>> &pairs) {
    QStringList parts;
    for (const auto &pair : pairs)
        parts.append(formEncoded(pair.first) + QLatin1Char('=') + formEncoded(pair.second));
    return parts.join(QLatin1Char('&'));
}

QString urlEncodeMap(const QMap<QString, QString> &params) {
    QStringList parts;
    for (auto it = params.cbegin(); it != params.cend(); ++it)
        parts.append(formEncoded(it.key()) + QLatin1Char('=') + formEncoded(it.value()));
    return parts.join(QLatin1Char('&'));
}

}  // namespace

TranslateService::TranslateService(QObject *parent) : QObject(parent) {
    m_delayTimer.setSingleShot(true);
    connect(&m_delayTimer, &QTimer::timeout, this, &TranslateService::sendChunk);
}

bool TranslateService::translate(const QString &text, const QList<TranslationProvider> &providers,
                                 const QString &target) {
    if (m_busy)
        return false;
    const QString source = text.trimmed();
    if (source.isEmpty()) {
        emit finished(false, QString(), QStringLiteral("没有可翻译的文字"));
        return true;
    }
    QString labelError;
    const QString label = translate::resolveTargetLabel(source, target, &labelError);
    if (label.isEmpty()) {
        emit finished(false, QString(), labelError);
        return true;
    }
    m_entries.clear();
    for (const TranslationProvider &provider : providers) {
        if (provider.type != QLatin1String("baidu")
            && provider.type != QLatin1String("baidu_llm")
            && provider.type != QLatin1String("aliyun"))
            continue;
        if (provider.cred.trimmed().isEmpty())
            continue;
        const QString secret =
            secret::readSecret(secret::secretRefFor(provider.id)).trimmed();
        if (secret.isEmpty())
            continue;
        m_entries.append(Entry{provider, secret});
    }
    if (m_entries.isEmpty()) {
        emit finished(false, QString(), translate::unavailableReason());
        return true;
    }
    m_busy = true;
    m_source = source;
    m_targetLabel = label;
    m_entryIndex = -1;
    m_failures.clear();
    startProvider();
    return true;
}

void TranslateService::cancel() {
    m_delayTimer.stop();
    if (m_reply != nullptr) {
        QNetworkReply *reply = m_reply;
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
    m_busy = false;
    m_entries.clear();
}

QString TranslateService::displayName(const QString &type) const {
    return providerDisplay(type);
}

void TranslateService::startProvider() {
    ++m_entryIndex;
    if (m_entryIndex >= m_entries.size()) {
        finishFailure(m_failures.isEmpty() ? QStringLiteral("翻译失败")
                                           : m_failures.join(QStringLiteral("；")));
        return;
    }
    const Entry &entry = m_entries.at(m_entryIndex);
    int limit = translate::kBaiduChunkChars;
    if (entry.provider.type == QLatin1String("baidu_llm"))
        limit = translate::kBaiduLlmChunkChars;
    else if (entry.provider.type == QLatin1String("aliyun"))
        limit = translate::kAliyunChunkChars;
    m_chunks = translate::splitText(m_source, limit);
    m_chunkIndex = 0;
    m_translatedParts.clear();
    m_retryBearer = false;
    if (m_chunks.isEmpty()) {
        failProvider(QStringLiteral("没有可翻译的文字"));
        return;
    }
    sendChunk();
}

void TranslateService::sendChunk() {
    if (!m_busy || m_entryIndex < 0 || m_entryIndex >= m_entries.size())
        return;
    if (m_chunkIndex >= m_chunks.size()) {
        QStringList parts;
        for (const QString &part : m_translatedParts) {
            if (!part.isEmpty())
                parts.append(part);
        }
        const QString result = parts.join(QLatin1Char('\n'));
        if (result.trimmed().isEmpty()) {
            failProvider(providerErrorName(m_entries.at(m_entryIndex).provider.type)
                         + QStringLiteral("没有返回译文"));
            return;
        }
        finishSuccess(result);
        return;
    }

    const Entry &entry = m_entries.at(m_entryIndex);
    const QString type = entry.provider.type;
    const QString chunk = m_chunks.at(m_chunkIndex);
    const QString toCode = translate::targetCode(type, m_targetLabel);
    QNetworkRequest request;
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("Mozilla/5.0 (Windows NT 10.0; Win64; x64)"));
    request.setTransferTimeout(translate::kHttpTimeoutMs);

    if (type == QLatin1String("baidu")) {
        const QString salt = QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-'));
        const QString sign = translate::baiduSign(entry.provider.cred, chunk, salt, entry.secret);
        const QString body = urlEncodePairs({
            {QStringLiteral("q"), chunk},
            {QStringLiteral("from"), QStringLiteral("auto")},
            {QStringLiteral("to"), toCode},
            {QStringLiteral("appid"), entry.provider.cred},
            {QStringLiteral("salt"), salt},
            {QStringLiteral("sign"), sign},
        });
        request.setUrl(QUrl(translate::kBaiduEndpoint));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/x-www-form-urlencoded"));
        m_reply = m_nam.post(request, body.toUtf8());
    } else if (type == QLatin1String("baidu_llm")) {
        // 实测纠偏（旧版 R20）：salt 在 JSON 里必须是数字（uint64），sign 用同一串十进制文本。
        const quint64 saltNum = QRandomGenerator::global()->generate64() % 10000000000ULL;
        const QString salt = QString::number(saltNum);
        const QString sign = translate::baiduSign(entry.provider.cred, chunk, salt, entry.secret);
        QJsonObject payload;
        payload.insert(QStringLiteral("appid"), entry.provider.cred);
        payload.insert(QStringLiteral("q"), chunk);
        payload.insert(QStringLiteral("from"), QStringLiteral("auto"));
        payload.insert(QStringLiteral("to"), toCode);
        payload.insert(QStringLiteral("salt"), qint64(saltNum));
        payload.insert(QStringLiteral("sign"), sign);
        payload.insert(QStringLiteral("model_type"), QStringLiteral("llm"));
        request.setUrl(QUrl(translate::kBaiduLlmEndpoint));
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        if (m_retryBearer)
            request.setRawHeader("Authorization", (QStringLiteral("Bearer ") + entry.secret).toUtf8());
        m_reply = m_nam.post(request, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    } else {
        QMap<QString, QString> params;
        params.insert(QStringLiteral("Action"), QStringLiteral("TranslateGeneral"));
        params.insert(QStringLiteral("Version"), QStringLiteral("2018-10-12"));
        params.insert(QStringLiteral("Format"), QStringLiteral("JSON"));
        params.insert(QStringLiteral("AccessKeyId"), entry.provider.cred);
        params.insert(QStringLiteral("SignatureMethod"), QStringLiteral("HMAC-SHA1"));
        params.insert(QStringLiteral("SignatureVersion"), QStringLiteral("1.0"));
        params.insert(QStringLiteral("SignatureNonce"),
                      QUuid::createUuid().toString(QUuid::WithoutBraces).remove(QLatin1Char('-')));
        params.insert(QStringLiteral("Timestamp"),
                      QDateTime::currentDateTimeUtc().toString(
                          QStringLiteral("yyyy-MM-dd'T'HH:mm:ss'Z'")));
        params.insert(QStringLiteral("FormatType"), QStringLiteral("text"));
        params.insert(QStringLiteral("Scene"), QStringLiteral("general"));
        params.insert(QStringLiteral("SourceLanguage"), QStringLiteral("auto"));
        params.insert(QStringLiteral("TargetLanguage"), toCode);
        params.insert(QStringLiteral("SourceText"), chunk);
        params.insert(QStringLiteral("Signature"),
                      translate::aliyunSignature(params, entry.secret, QStringLiteral("POST")));
        request.setUrl(QUrl(translate::kAliyunEndpoint));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/x-www-form-urlencoded"));
        m_reply = m_nam.post(request, urlEncodeMap(params).toUtf8());
    }
    QNetworkReply *reply = m_reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() { onReplyFinished(reply); });
}

void TranslateService::onReplyFinished(QNetworkReply *reply) {
    if (!m_busy || reply != m_reply) {
        reply->deleteLater();
        return;
    }
    reply->deleteLater();
    m_reply = nullptr;

    const Entry &entry = m_entries.at(m_entryIndex);
    const QString type = entry.provider.type;
    const QString errorName = providerErrorName(type);

    const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    const int httpStatus = statusAttr.isValid() ? statusAttr.toInt() : 0;
    const QByteArray rawBody = reply->readAll();

    if (reply->error() != QNetworkReply::NoError && httpStatus < 400) {
        if (reply->error() == QNetworkReply::OperationCanceledError)
            return;  // cancel() 中止
        if (reply->error() == QNetworkReply::TimeoutError) {
            failProvider(errorName + QStringLiteral("请求超时：服务没在规定时间回答"));
            return;
        }
        failProvider(errorName + QStringLiteral("网络连接失败：") + reply->errorString());
        return;
    }
    if (httpStatus >= 400) {
        const QString detail = shortDetail(QString::fromUtf8(rawBody.left(2048)));
        failProvider(errorName + QStringLiteral(" HTTP %1：%2")
                                    .arg(httpStatus)
                                    .arg(detail.isEmpty() ? reply->errorString() : detail));
        return;
    }

    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(rawBody, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        failProvider(errorName + QStringLiteral("返回了无法解析的响应"));
        return;
    }
    const QJsonObject payload = doc.object();

    if (type == QLatin1String("baidu") || type == QLatin1String("baidu_llm")) {
        const QJsonValue errorCode = payload.value(QStringLiteral("error_code"));
        const bool hasError = !(errorCode.isUndefined() || errorCode.isNull()
                                || (errorCode.isString() && errorCode.toString().isEmpty()));
        if (hasError) {
            const QString code = errorCode.toVariant().toString();
            if (type == QLatin1String("baidu_llm") && code == QLatin1String("54001")
                && !m_retryBearer) {
                // 用户可能填的是控制台 API Key 而非「密钥」（sign 用）：同一份值换
                // Bearer 再试一次（旧版 R20 口径）。
                m_retryBearer = true;
                sendChunk();
                return;
            }
            failProvider(baiduCodeMessage(payload, errorName));
            return;
        }
        const QJsonValue resultsValue = payload.value(QStringLiteral("trans_result"));
        if (!resultsValue.isArray() || resultsValue.toArray().isEmpty()) {
            failProvider(errorName + QStringLiteral("没有返回译文"));
            return;
        }
        QStringList dsts;
        for (const QJsonValue &item : resultsValue.toArray()) {
            if (item.isObject())
                dsts.append(item.toObject().value(QStringLiteral("dst")).toString());
        }
        m_translatedParts.append(dsts.join(QLatin1Char('\n')));
    } else {
        const QString code = payload.value(QStringLiteral("Code")).toVariant().toString();
        if (code != QLatin1String("200")) {
            const QString detail =
                shortDetail(payload.value(QStringLiteral("Message")).toString());
            failProvider(aliyunErrorMessage(code)
                         + (detail.isEmpty() ? QString() : QStringLiteral("（%1）").arg(detail)));
            return;
        }
        const QJsonValue dataValue = payload.value(QStringLiteral("Data"));
        const QString translated = dataValue.isObject()
                                       ? dataValue.toObject()
                                             .value(QStringLiteral("Translated"))
                                             .toString()
                                       : QString();
        if (translated.trimmed().isEmpty()) {
            failProvider(errorName + QStringLiteral("没有返回译文"));
            return;
        }
        m_translatedParts.append(translated);
    }

    ++m_chunkIndex;
    if (m_chunkIndex >= m_chunks.size()) {
        // 该供应商全部块完成（下一块没有/收口在 sendChunk 开头统一 join）。
        sendChunk();
        return;
    }
    if (type == QLatin1String("baidu") || type == QLatin1String("baidu_llm")) {
        // 百度标准版 QPS=1：分块之间主动让一拍。
        m_delayTimer.start(translate::kChunkIntervalMs);
        return;
    }
    sendChunk();
}

void TranslateService::failProvider(const QString &message) {
    if (m_entryIndex >= 0 && m_entryIndex < m_entries.size()) {
        const QString type = m_entries.at(m_entryIndex).provider.type;
        const QString id = m_entries.at(m_entryIndex).provider.id;
        qWarning().noquote() << QStringLiteral("翻译供应商失败（%1 / %2）：%3")
                                    .arg(id, type, message);
        m_failures.append(providerDisplay(type) + QStringLiteral("：") + message);
    } else {
        m_failures.append(message);
    }
    m_retryBearer = false;
    startProvider();
}

void TranslateService::finishSuccess(const QString &translated) {
    m_busy = false;
    m_entries.clear();
    emit finished(true, translated, QString());
}

void TranslateService::finishFailure(const QString &error) {
    m_busy = false;
    m_entries.clear();
    emit finished(false, QString(), error);
}

}  // namespace pet
