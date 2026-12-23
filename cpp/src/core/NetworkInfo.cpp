#include "core/NetworkInfo.h"

#include <QDateTime>
#include <QEventLoop>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <algorithm>

namespace pet::networkinfo {

namespace {

constexpr const char *kPconlineUrl = "http://whois.pconline.com.cn/ipJson.jsp?json=true";
constexpr const char *kIpApiUrl =
    "http://ip-api.com/json/?lang=zh-CN"
    "&fields=status,message,country,countryCode,regionName,city,isp,query";
constexpr int kMaxBodyBytes = 64 * 1024;

const QStringList &cnRegions()
{
    static const QStringList regions = {
        QStringLiteral("北京"), QStringLiteral("天津"), QStringLiteral("上海"), QStringLiteral("重庆"),
        QStringLiteral("河北"), QStringLiteral("山西"), QStringLiteral("辽宁"), QStringLiteral("吉林"),
        QStringLiteral("黑龙江"), QStringLiteral("江苏"), QStringLiteral("浙江"), QStringLiteral("安徽"),
        QStringLiteral("福建"), QStringLiteral("江西"), QStringLiteral("山东"), QStringLiteral("河南"),
        QStringLiteral("湖北"), QStringLiteral("湖南"), QStringLiteral("广东"), QStringLiteral("海南"),
        QStringLiteral("四川"), QStringLiteral("贵州"), QStringLiteral("云南"), QStringLiteral("陕西"),
        QStringLiteral("甘肃"), QStringLiteral("青海"), QStringLiteral("内蒙古"), QStringLiteral("广西"),
        QStringLiteral("西藏"), QStringLiteral("宁夏"), QStringLiteral("新疆"),
    };
    return regions;
}

const QStringList &nonMainlandRegions()
{
    static const QStringList regions = {QStringLiteral("香港"), QStringLiteral("澳门"),
                                        QStringLiteral("台湾")};
    return regions;
}

QString normalizeRegion(const QString &region)
{
    const QString text = region.trimmed();
    if (text.isEmpty())
        return {};
    for (const QString &name : cnRegions() + nonMainlandRegions()) {
        if (text.startsWith(name))
            return name;
    }
    return {};
}

struct HttpReply {
    int status = 0;
    QByteArray body;
    QString error;
};

HttpReply request(QNetworkAccessManager &nam, const QUrl &url, bool headOnly, int timeoutMs)
{
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("dsh-pet-standalone-network-info"));
    req.setRawHeader("Accept", "application/json");
    QNetworkReply *reply = headOnly ? nam.head(req) : nam.get(req);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    loop.exec();
    HttpReply result;
    if (!reply->isFinished()) {
        reply->abort();
        result.error = QStringLiteral("超时");
    } else {
        result.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->error() != QNetworkReply::NoError) {
            const int status = result.status;
            result.error = status > 0 ? QStringLiteral("HTTP %1").arg(status)
                                      : QStringLiteral("连接失败");
        } else if (!headOnly) {
            result.body = reply->read(kMaxBodyBytes + 1);
            if (result.body.size() > kMaxBodyBytes) {
                result.error = QStringLiteral("响应过大");
                result.body.clear();
            }
        }
    }
    reply->deleteLater();
    return result;
}

}  // namespace

QString GeoInfo::place() const
{
    QStringList parts;
    if (!region.isEmpty())
        parts.append(region);
    if (!city.isEmpty())
        parts.append(city);
    return parts.isEmpty() ? country : parts.join(QLatin1Char(' '));
}

int GeoInfo::isChina() const
{
    return isChinaGeo(country, countryCode, region);
}

int isChinaGeo(const QString &country, const QString &countryCode, const QString &region)
{
    const QString code = countryCode.trimmed().toUpper();
    if (!code.isEmpty())
        return code == QLatin1String("CN") ? 1 : 0;
    const QString name = country.trimmed();
    if (!name.isEmpty()) {
        const QString lowered = name.toLower();
        if (name.contains(QStringLiteral("中国")) || lowered == QLatin1String("china")
            || lowered == QLatin1String("cn") || lowered.contains(QStringLiteral("china")))
            return 1;
        return 0;
    }
    const QString normalized = normalizeRegion(region);
    if (normalized.isEmpty())
        return -1;
    if (nonMainlandRegions().contains(normalized))
        return 0;
    return cnRegions().contains(normalized) ? 1 : 0;
}

QJsonObject decodeJsonBody(const QByteArray &raw)
{
    QString text = QString::fromUtf8(raw);
    const bool utf8Ok = !text.contains(QChar(0xFFFD));
    if (!utf8Ok) {
        // 境内源（pconline）声明 GBK；Qt 6.12 无 Core5Compat 的 GB18030 解码器，
        // 用系统本地码页（中文 Windows = CP936）解码，属本机已知限制。
        text = QString::fromLocal8Bit(raw);
        if (text.contains(QChar(0xFFFD)))
            return {};
    }
    QString candidate = text.trimmed();
    QJsonParseError error{};
    QJsonDocument doc = QJsonDocument::fromJson(candidate.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        const int start = candidate.indexOf(QLatin1Char('{'));
        const int end = candidate.lastIndexOf(QLatin1Char('}'));
        if (start < 0 || end <= start)
            return {};
        doc = QJsonDocument::fromJson(candidate.mid(start, end - start + 1).toUtf8());
    }
    return doc.isObject() ? doc.object() : QJsonObject();
}

GeoInfo parsePconline(const QJsonObject &payload)
{
    GeoInfo geo;
    geo.ip = payload.value(QStringLiteral("ip")).toString().trimmed();
    if (geo.ip.isEmpty())
        return {};
    geo.region = payload.value(QStringLiteral("pro")).toString().trimmed();
    geo.city = payload.value(QStringLiteral("city")).toString().trimmed();
    const QString addr = payload.value(QStringLiteral("addr")).toString().trimmed();
    const QStringList parts = addr.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (parts.size() > 1) {
        const QString tail = parts.last();
        if (tail != geo.region && tail != geo.city)
            geo.isp = tail;
    }
    geo.source = QStringLiteral("太平洋 IP 库");
    return geo;
}

GeoInfo parseIpApi(const QJsonObject &payload)
{
    GeoInfo geo;
    if (payload.value(QStringLiteral("status")).toString().trimmed().toLower()
        != QLatin1String("success"))
        return {};
    geo.ip = payload.value(QStringLiteral("query")).toString().trimmed();
    if (geo.ip.isEmpty())
        return {};
    geo.country = payload.value(QStringLiteral("country")).toString().trimmed();
    geo.countryCode = payload.value(QStringLiteral("countryCode")).toString().trimmed();
    geo.region = payload.value(QStringLiteral("regionName")).toString().trimmed();
    geo.city = payload.value(QStringLiteral("city")).toString().trimmed();
    geo.isp = payload.value(QStringLiteral("isp")).toString().trimmed();
    geo.source = QStringLiteral("ip-api.com");
    return geo;
}

QString describeError(const QString &raw)
{
    const QString trimmed = raw.trimmed();
    if (trimmed.isEmpty())
        return QStringLiteral("响应无法解析");
    return trimmed.left(60);
}

NetworkSnapshot fetchOnce(int timeoutMs)
{
    NetworkSnapshot snap;
    const qint64 started = QDateTime::currentMSecsSinceEpoch();
    QNetworkAccessManager nam;
    QJsonObject payload;
    HttpReply reply = request(nam, QUrl(QLatin1String(kPconlineUrl)), false, timeoutMs);
    if (reply.error.isEmpty()) {
        payload = decodeJsonBody(reply.body);
        snap.geo = parsePconline(payload);
        if (snap.geo.ip.isEmpty())
            snap.sourceErrors.append(QStringLiteral("太平洋 IP 库：响应里没有 IP"));
    } else {
        snap.sourceErrors.append(QStringLiteral("太平洋 IP 库：") + describeError(reply.error));
    }
    if (snap.geo.ip.isEmpty()) {
        reply = request(nam, QUrl(QLatin1String(kIpApiUrl)), false, timeoutMs);
        if (reply.error.isEmpty()) {
            snap.geo = parseIpApi(decodeJsonBody(reply.body));
            if (snap.geo.ip.isEmpty())
                snap.sourceErrors.append(QStringLiteral("ip-api.com：查询失败"));
        } else {
            snap.sourceErrors.append(QStringLiteral("ip-api.com：") + describeError(reply.error));
        }
    }
    snap.geoOk = !snap.geo.ip.isEmpty();
    const QList<QPair<QString, QString>> targets = {
        {QStringLiteral("Google"), QStringLiteral("https://www.google.com/generate_204")},
        {QStringLiteral("GitHub"), QStringLiteral("https://github.com/")},
    };
    for (const auto &target : targets) {
        const HttpReply head = request(nam, QUrl(target.second), true, timeoutMs);
        ReachabilityResult item;
        item.label = target.first;
        item.ok = head.error.isEmpty();
        item.detail = item.ok ? QStringLiteral("可达") : describeError(head.error);
        snap.reachability.append(item);
    }
    snap.elapsedSeconds = (QDateTime::currentMSecsSinceEpoch() - started) / 1000.0;
    snap.fetchedAtText = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    return snap;
}

}  // namespace pet::networkinfo
