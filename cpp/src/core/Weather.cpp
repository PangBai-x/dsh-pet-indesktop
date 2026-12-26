#include "core/Weather.h"

#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <cmath>

namespace pet::weather {

namespace {

inline const char *kUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/126.0.0.0 Safari/537.36";

// 行政区/地名后缀（只用于查询回退；**绝不回写存储**——终审 M1）。从长到短。
const QStringList kCitySuffixes = {
    QStringLiteral("维吾尔自治区"), QStringLiteral("壮族自治区"),
    QStringLiteral("回族自治区"),   QStringLiteral("内蒙古自治区"),
    QStringLiteral("特别行政区"),   QStringLiteral("自治区"),
    QStringLiteral("自治州"),       QStringLiteral("自治县"),
    QStringLiteral("开发区"),       QStringLiteral("高新区"),
    QStringLiteral("新区"),         QStringLiteral("地区"),
    QStringLiteral("街道"),         QStringLiteral("省"),
    QStringLiteral("市"),           QStringLiteral("区"),
    QStringLiteral("县"),           QStringLiteral("镇"),
    QStringLiteral("乡"),           QStringLiteral("旗"),
    QStringLiteral("盟"),
};

// WMO 天气码 → 中文（open-meteo 的 weather_code，WMO 4677 子集）。
const QMap<int, QString> kWmoText = {
    {0, QStringLiteral("晴")},      {1, QStringLiteral("多云")},
    {2, QStringLiteral("局部多云")}, {3, QStringLiteral("阴")},
    {45, QStringLiteral("雾")},     {48, QStringLiteral("雾凇")},
    {51, QStringLiteral("小毛毛雨")}, {53, QStringLiteral("毛毛雨")},
    {55, QStringLiteral("大毛毛雨")}, {56, QStringLiteral("冻毛毛雨")},
    {57, QStringLiteral("冻毛毛雨")}, {61, QStringLiteral("小雨")},
    {63, QStringLiteral("中雨")},   {65, QStringLiteral("大雨")},
    {66, QStringLiteral("冻雨")},   {67, QStringLiteral("冻雨")},
    {71, QStringLiteral("小雪")},   {73, QStringLiteral("中雪")},
    {75, QStringLiteral("大雪")},   {77, QStringLiteral("米雪")},
    {80, QStringLiteral("小阵雨")}, {81, QStringLiteral("中阵雨")},
    {82, QStringLiteral("大阵雨")}, {85, QStringLiteral("小阵雪")},
    {86, QStringLiteral("大阵雪")}, {95, QStringLiteral("雷阵雨")},
    {96, QStringLiteral("雷阵雨伴小冰雹")}, {99, QStringLiteral("雷阵雨伴大冰雹")},
};

// Beaufort 风级上界（km/h）：索引 = 级数。0→0级 … 12→12级。
constexpr double kBeaufortKmh[] = {1, 6, 12, 20, 29, 39, 50, 62, 75, 89, 103, 118};

QString cnSearchUrl(const QString &query) {
    return QStringLiteral("http://toy1.weather.com.cn/search?cityname=%1")
        .arg(QString::fromUtf8(QUrl(query).toEncoded()));
}
QString cnCurrentUrl(const QString &code) {
    return QStringLiteral("http://d1.weather.com.cn/sk_2d/%1.html").arg(code);
}
QString omGeocodeUrl(const QString &query) {
    return QStringLiteral(
               "https://geocoding-api.open-meteo.com/v1/search"
               "?name=%1&count=1&language=zh&format=json")
        .arg(QString::fromUtf8(QUrl(query).toEncoded()));
}
QString omForecastUrl(double lat, double lon) {
    return QStringLiteral(
               "https://api.open-meteo.com/v1/forecast?latitude=%1&longitude=%2"
               "&current=temperature_2m,weather_code,wind_speed_10m,"
               "wind_direction_10m,relative_humidity_2m&timezone=auto")
        .arg(QString::number(lat, 'f', 6), QString::number(lon, 'f', 6));
}

QString describeErrorText(const QString &error) {
    // defaultHttpGet 已经产出中文原因；这里只做兜底归类。
    return error.isEmpty() ? QStringLiteral("网络连接失败") : error;
}

}  // namespace

// ---------------------------------------------------------------- 城市名与列表

QString normalizeCityName(const QString &raw) {
    // NFKC 归一化 + 去空白 + 截断（旧版 unicodedata.normalize("NFKC") 口径）。
    const QString s = raw.normalized(QString::NormalizationForm_KC).trimmed();
    return s.left(kMaxCityName);
}

QString stripCitySuffix(const QString &raw) {
    const QString name = normalizeCityName(raw);
    for (const QString &suffix : kCitySuffixes) {
        if (name.length() > suffix.length() && name.endsWith(suffix))
            return name.left(name.length() - suffix.length());
    }
    return name;
}

QStringList cityNameVariants(const QString &raw) {
    const QString name = normalizeCityName(raw);
    if (name.isEmpty())
        return {};
    const QString stripped = stripCitySuffix(name);
    if (stripped == name)
        return {name};
    return {name, stripped};
}

QString baseCityName(const QString &label) {
    const QString name = normalizeCityName(label);
    for (const QString &separator :
         {QStringLiteral(" · "), QStringLiteral("·"), QStringLiteral("（"),
          QStringLiteral("(")}) {
        const int pos = name.indexOf(separator);
        if (pos > 0)
            return name.left(pos).trimmed();
    }
    return name;
}

QString cityLabel(const QString &name, const QString &region, bool ambiguous) {
    const QString base = normalizeCityName(name);
    const QString area = normalizeCityName(region);
    if (!ambiguous || base.isEmpty() || area.isEmpty())
        return base;
    if (area == base || base.contains(area) || area.contains(base))
        return base;
    return normalizeCityName(base + kCitySeparator + area);
}

QMap<QString, QString> normalizeCityCodes(const QMap<QString, QString> &raw) {
    QMap<QString, QString> codes;
    const QMap<QString, QString> &map = raw;
    for (auto it = map.constBegin(); it != map.constEnd(); ++it) {
        const QString label = normalizeCityName(it.key());
        const QString code = it.value().trimmed();
        if (!label.isEmpty() && !code.isEmpty())
            codes.insert(label, code);
    }
    return codes;
}

QString cityCodeFor(const QMap<QString, QString> &codes, const QString &city) {
    const QString name = normalizeCityName(city);
    return codes.value(name, codes.value(baseCityName(name), QString()));
}

bool sameCity(const QString &left, const QString &right) {
    const QStringList a = cityNameVariants(left);
    const QStringList b = cityNameVariants(right);
    for (const QString &x : a) {
        if (b.contains(x))
            return true;
    }
    return false;
}

QMap<QString, QString> retainCodesForCities(const QMap<QString, QString> &codes,
                                            const QStringList &cities) {
    const QMap<QString, QString> normalized = normalizeCityCodes(codes);
    const QStringList listed = normalizeCityList(cities);
    QMap<QString, QString> kept;
    for (auto it = normalized.constBegin(); it != normalized.constEnd(); ++it) {
        for (const QString &city : listed) {
            if (sameCity(it.key(), city)) {
                kept.insert(it.key(), it.value());
                break;
            }
        }
    }
    return kept;
}

QStringList normalizeCityList(const QVariant &raw) {
    QStringList cities;
    const QStringList items = raw.toStringList();
    for (const QString &item : items) {
        const QString name = normalizeCityName(item);
        if (name.isEmpty())
            continue;
        bool dup = false;
        for (const QString &city : cities) {
            if (sameCity(name, city)) {
                dup = true;
                break;
            }
        }
        if (!dup)
            cities.append(name);
        if (cities.size() >= kMaxCities)
            break;
    }
    return cities;
}

std::pair<QStringList, QString> addCity(const QStringList &cities, const QString &name) {
    QStringList current = normalizeCityList(cities);
    const QString candidate = normalizeCityName(name);
    if (candidate.isEmpty())
        return {current, kCityEmptyText};
    for (const QString &city : current) {
        if (sameCity(candidate, city))
            return {current, kCityExistsText};
    }
    if (current.size() >= kMaxCities)
        return {current, kCityLimitText};
    current.append(candidate);
    return {current, {}};
}

std::pair<QStringList, QString> removeCity(const QStringList &cities,
                                           const QString &name, const QString &current) {
    const QStringList listed = normalizeCityList(cities);
    bool found = false;
    for (const QString &city : listed) {
        if (sameCity(city, name)) {
            found = true;
            break;
        }
    }
    if (!found)
        return {listed, current};
    QStringList remaining;
    for (const QString &city : listed) {
        if (!sameCity(city, name))
            remaining.append(city);
    }
    if (!sameCity(current, name))
        return {remaining, current};
    return {remaining, remaining.isEmpty() ? QString() : remaining.first()};
}

// ---------------------------------------------------------------- 文案表

QString wmoText(int code) {
    return kWmoText.value(code, QStringLiteral("未知"));
}

QString windDirectionText(double degrees) {
    if (!std::isfinite(degrees))
        return {};
    const double value = std::fmod(degrees, 360.0);
    static const char *names[] = {"北", "东北", "东", "东南", "南", "西南", "西", "西北"};
    const int index = static_cast<int>((value + 22.5) / 45.0) % 8;
    return QString::fromUtf8(names[index]);
}

QString beaufortText(double kmh) {
    if (!std::isfinite(kmh) || kmh < 0)
        return {};
    int force = 12;
    for (int index = 0; index < 12; ++index) {
        if (kmh < kBeaufortKmh[index]) {
            force = index;
            break;
        }
    }
    return QStringLiteral("%1级").arg(force);
}

// ---------------------------------------------------------------- 响应解析

QString WeatherReading::bubbleText() const {
    QStringList head;
    for (const QString &part : {city, condition, temperature}) {
        if (!part.isEmpty())
            head.append(part);
    }
    QStringList extras;
    if (!wind.isEmpty())
        extras.append(wind);
    if (!humidity.isEmpty())
        extras.append(QStringLiteral("湿度 %1").arg(humidity));
    QString text = head.join(QLatin1Char(' '));
    if (!extras.isEmpty())
        text += QStringLiteral("，") + extras.join(QStringLiteral("，"));
    if (!source.isEmpty())
        text += QStringLiteral("（%1）").arg(source);
    return text;
}

QList<CityCandidate> parseSearchPayload(const QString &text) {
    const QString raw = text.trimmed();
    const int start = raw.indexOf(QLatin1Char('['));
    const int end = raw.lastIndexOf(QLatin1Char(']'));
    if (start < 0 || end <= start)
        return {};
    QJsonParseError parseError;
    const QJsonDocument doc =
        QJsonDocument::fromJson(raw.mid(start, end - start + 1).toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray())
        return {};
    QList<CityCandidate> candidates;
    const QJsonArray items = doc.array();
    for (const QJsonValue &item : items) {
        const QString ref = item.toObject().value(QStringLiteral("ref")).toString();
        const QStringList parts = ref.split(QLatin1Char('~'));
        if (parts.size() < 3)
            continue;
        const QString code = parts.first().trimmed();
        const QString name = parts.at(2).trimmed();
        if (code.isEmpty() || name.isEmpty() || code.endsWith(QLatin1Char('A')))
            continue;
        candidates.append({code, name, parts.last().trimmed()});
    }
    return candidates;
}

namespace {
// 候选与查询的匹配档：0 精确 > 1 前缀 > 2 包含 > 3 不匹配。
int matchRank(const CityCandidate &candidate, const QString &query, bool exactOnly) {
    const QStringList targets = cityNameVariants(query);
    QStringList primary = {normalizeCityName(candidate.name)};
    const QStringList spaceParts = candidate.name.split(QLatin1Char(' '),
                                                        Qt::SkipEmptyParts);
    primary.append(spaceParts);
    if (exactOnly) {
        for (const QString &name : primary) {
            for (const QString &target : targets) {
                if (name == target)
                    return 0;
            }
        }
        return 3;
    }
    QStringList names = primary;
    for (const QString &part : spaceParts)
        names.append(cityNameVariants(part));
    int rank = 3;
    for (const QString &name : names) {
        for (const QString &target : targets) {
            if (name == target)
                return 0;
            if (name.startsWith(target))
                rank = std::min(rank, 1);
            else if (name.contains(target))
                rank = std::min(rank, 2);
        }
    }
    return rank;
}
}  // namespace

CityCandidate pickCandidate(const QList<CityCandidate> &candidates,
                            const QString &query, bool exactOnly) {
    const QString target = normalizeCityName(query);
    if (target.isEmpty())
        return {};
    int bestRank = 3;
    int bestIndex = -1;
    for (int index = 0; index < candidates.size(); ++index) {
        const int rank = matchRank(candidates.at(index), target, exactOnly);
        if (rank >= 3)
            continue;
        if (rank < bestRank) {
            bestRank = rank;
            bestIndex = index;
        }
    }
    return bestIndex >= 0 ? candidates.at(bestIndex) : CityCandidate{};
}

std::pair<WeatherReading, QString> parseCnReading(const QString &text,
                                                  const QString &fallbackCity) {
    const QString raw = text;
    const int start = raw.indexOf(QLatin1Char('{'));
    const int end = raw.lastIndexOf(QLatin1Char('}'));
    if (start < 0 || end <= start)
        return {{}, QStringLiteral("返回数据无效")};
    QJsonParseError parseError;
    const QJsonDocument doc =
        QJsonDocument::fromJson(raw.mid(start, end - start + 1).toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject())
        return {{}, QStringLiteral("返回数据无效")};
    const QJsonObject data = doc.object();
    QString temperature = data.value(QStringLiteral("temp")).toString().trimmed();
    if (temperature.isEmpty())
        return {{}, QStringLiteral("返回数据里没有温度")};
    bool ok = false;
    const double tempValue = temperature.toDouble(&ok);
    if (!ok)
        return {{}, QStringLiteral("返回数据里没有温度")};
    temperature = QStringLiteral("%1℃").arg(tempValue, 0, 'f', 1);
    WeatherReading reading;
    reading.city = data.value(QStringLiteral("cityname")).toString().trimmed();
    if (reading.city.isEmpty())
        reading.city = fallbackCity.trimmed();
    reading.condition = data.value(QStringLiteral("weather")).toString().trimmed();
    reading.temperature = temperature;
    const QString wd = data.value(QStringLiteral("WD")).toString().trimmed();
    const QString ws = data.value(QStringLiteral("WS")).toString().trimmed();
    QStringList windParts;
    if (!wd.isEmpty())
        windParts.append(wd);
    if (!ws.isEmpty())
        windParts.append(ws);
    reading.wind = windParts.join(QLatin1Char(' '));
    reading.humidity = data.value(QStringLiteral("SD")).toString().trimmed();
    reading.source = kSourceCn;
    reading.observedAt = data.value(QStringLiteral("time")).toString().trimmed();
    reading.detail = data.value(QStringLiteral("date")).toString().trimmed();
    return {reading, {}};
}

std::pair<WeatherReading, QString> parseOpenMeteoReading(const QVariant &payload,
                                                         const QString &city) {
    const QVariantMap current = payload.toMap().value(QStringLiteral("current")).toMap();
    if (current.isEmpty())
        return {{}, QStringLiteral("返回数据里没有实况")};
    const QVariant temperatureVar = current.value(QStringLiteral("temperature_2m"));
    if (!temperatureVar.isValid() || temperatureVar.isNull())
        return {{}, QStringLiteral("返回数据里没有温度")};
    bool ok = false;
    const double tempValue = temperatureVar.toDouble(&ok);
    if (!ok)
        return {{}, QStringLiteral("返回数据里没有温度")};
    const QString direction =
        windDirectionText(current.value(QStringLiteral("wind_direction_10m")).toDouble());
    const QString force =
        beaufortText(current.value(QStringLiteral("wind_speed_10m")).toDouble());
    QString wind = force;
    if (!direction.isEmpty())
        wind = QStringLiteral("%1风 %2").arg(direction, force);
    const QVariant humidityVar = current.value(QStringLiteral("relative_humidity_2m"));
    WeatherReading reading;
    reading.city = city.trimmed();
    reading.condition = wmoText(current.value(QStringLiteral("weather_code")).toInt());
    reading.temperature = QStringLiteral("%1℃").arg(tempValue, 0, 'f', 1);
    reading.wind = wind;
    if (humidityVar.isValid() && !humidityVar.isNull())
        reading.humidity =
            QStringLiteral("%1%").arg(qRound(humidityVar.toDouble()));
    reading.source = kSourceOpenMeteo;
    reading.observedAt = current.value(QStringLiteral("time")).toString().trimmed();
    reading.detail = payload.toMap().value(QStringLiteral("timezone")).toString().trimmed();
    return {reading, {}};
}

QString failureText(const QString &city, const QList<WeatherFailure> &failures) {
    QStringList details;
    for (const WeatherFailure &failure : failures)
        details.append(QStringLiteral("%1：%2").arg(failure.source, failure.reason));
    const QString head = city.isEmpty()
                             ? QStringLiteral("天气获取失败")
                             : QStringLiteral("天气获取失败（%1）").arg(city);
    return details.isEmpty() ? head : QStringLiteral("%1：%2").arg(head, details.join(
                                                                QStringLiteral("；")));
}

// ---------------------------------------------------------------- 取数客户端

WeatherClient::WeatherClient(HttpGetter http)
    : m_http(http ? std::move(http) : defaultHttpGet) {}

QString WeatherClient::get(const QString &url, bool useProxy, double &budget,
                           const QString &referer, QString *error) {
    if (budget <= 0) {
        if (error != nullptr)
            *error = QStringLiteral("请求超时：已超过本次取数的时间预算");
        return {};
    }
    QMap<QString, QString> headers;
    headers.insert(QStringLiteral("User-Agent"), QString::fromUtf8(kUserAgent));
    headers.insert(QStringLiteral("Accept"), QStringLiteral("*/*"));
    if (!referer.isEmpty())
        headers.insert(QStringLiteral("Referer"), referer);
    const double timeoutSec = std::min(kHttpTimeout, budget);
    QString err;
    const QString body = m_http(url, headers, useProxy, timeoutSec, &err);
    // 预算按请求数近似扣减（旧版按真实墙钟）：成功 1s / 立即失败 0.25s，
    // 单请求 6s 超时是硬上界（与旧版一致）；不清零——单次请求失败不应烧光
    // 整个预算（后续源/回退还要用）。
    const bool failed = body.isEmpty() && !err.isEmpty();
    budget -= failed ? 0.25 : 1.0;
    if (budget < 0)
        budget = 0;
    if (failed) {
        if (error != nullptr)
            *error = err;
        return {};
    }
    return body;
}

std::pair<QList<CityCandidate>, QString> WeatherClient::searchCities(
    const QString &query, double remainingBudgetSec) {
    const QStringList variants = cityNameVariants(baseCityName(query));
    for (int index = 0; index < variants.size(); ++index) {
        double budget = remainingBudgetSec;
        QString error;
        const QString payload =
            get(cnSearchUrl(variants.at(index)), /*useProxy=*/false, budget,
                QStringLiteral("http://www.weather.com.cn/"), &error);
        if (payload.isEmpty())
            return {{}, describeErrorText(error)};
        const QList<CityCandidate> candidates = parseSearchPayload(payload);
        const CityCandidate picked =
            pickCandidate(candidates, variants.at(index), /*exactOnly=*/index > 0);
        if (!picked.code.isEmpty()) {
            QList<CityCandidate> result;
            result.append(picked);
            for (const CityCandidate &candidate : candidates) {
                if (!(candidate.code == picked.code && candidate.name == picked.name &&
                      candidate.region == picked.region))
                    result.append(candidate);
            }
            return {result, {}};
        }
    }
    return {{}, {}};
}

std::pair<WeatherReading, QString> WeatherClient::fetchCn(const QString &city,
                                                          double &budget,
                                                          const QString &code) {
    // 已知地区码就直接按码取（同名城市靠它区分）；失败回落城市检索。
    if (!code.isEmpty()) {
        QString error;
        const QString payload =
            get(cnCurrentUrl(code), false, budget,
                QStringLiteral("http://www.weather.com.cn/"), &error);
        if (!payload.isEmpty()) {
            auto [reading, err] = parseCnReading(payload, baseCityName(city));
            if (err.isEmpty())
                return {reading, {}};
        }
    }
    auto [candidates, reason] = searchCities(city, budget);
    if (!reason.isEmpty())
        return {{}, QStringLiteral("城市检索失败：%1").arg(reason)};
    CityCandidate picked = pickCandidate(candidates, baseCityName(city));
    if (picked.code.isEmpty() && !candidates.isEmpty())
        picked = candidates.first();
    if (picked.code.isEmpty())
        return {{}, QStringLiteral("没有找到这个城市")};
    QString error;
    const QString payload =
        get(cnCurrentUrl(picked.code), false, budget,
            QStringLiteral("http://www.weather.com.cn/"), &error);
    if (payload.isEmpty())
        return {{}, describeErrorText(error)};
    auto [reading, err] = parseCnReading(payload, picked.name);
    if (!err.isEmpty())
        return {{}, err};
    return {reading, {}};
}

std::pair<WeatherReading, QString> WeatherClient::fetchOpenMeteo(const QString &city,
                                                                 double &budget) {
    const QString name = baseCityName(city);  // 歧义标签不能整串当地名查
    QString error;
    const QString geocodePayload = get(omGeocodeUrl(name), /*useProxy=*/true, budget,
                                       {}, &error);
    if (geocodePayload.isEmpty())
        return {{}, describeErrorText(error)};
    QJsonParseError parseError;
    const QJsonDocument geoDoc = QJsonDocument::fromJson(geocodePayload.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return {{}, QStringLiteral("返回数据无效")};
    const QJsonArray results =
        geoDoc.object().value(QStringLiteral("results")).toArray();
    if (results.isEmpty())
        return {{}, QStringLiteral("没有找到这个城市")};
    const QJsonObject first = results.first().toObject();
    if (!first.contains(QStringLiteral("latitude")) ||
        !first.contains(QStringLiteral("longitude")))
        return {{}, QStringLiteral("返回数据里没有坐标")};
    const QString display = [&]() {
        const QString n = first.value(QStringLiteral("name")).toString().trimmed();
        return n.isEmpty() ? name : n;
    }();
    const QString forecastPayload =
        get(omForecastUrl(first.value(QStringLiteral("latitude")).toDouble(),
                          first.value(QStringLiteral("longitude")).toDouble()),
            true, budget, {}, &error);
    if (forecastPayload.isEmpty())
        return {{}, describeErrorText(error)};
    const QJsonDocument forecastDoc =
        QJsonDocument::fromJson(forecastPayload.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError)
        return {{}, QStringLiteral("返回数据无效")};
    auto [reading, err] =
        parseOpenMeteoReading(forecastDoc.toVariant(), display);
    if (!err.isEmpty())
        return {{}, err};
    return {reading, {}};
}

std::pair<WeatherReading, QString> WeatherClient::fetch(const QString &city,
                                                        const QString &code,
                                                        double budgetSec) {
    QList<WeatherFailure> failures;
    double budget = budgetSec;
    {
        auto [reading, error] = fetchCn(city, budget, code);
        if (error.isEmpty())
            return {reading, {}};
        failures.append({kSourceCn, error});
    }
    {
        auto [reading, error] = fetchOpenMeteo(city, budget);
        if (error.isEmpty())
            return {reading, {}};
        failures.append({kSourceOpenMeteo, error});
    }
    return {{}, failureText(city, failures)};
}

QString defaultHttpGet(const QString &url, const QMap<QString, QString> &headers,
                       bool useProxy, double timeoutSec, QString *error) {
    QNetworkAccessManager nam;
    QNetworkRequest request((QUrl(url)));
    for (auto it = headers.constBegin(); it != headers.constEnd(); ++it)
        request.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    // 国内源（useProxy=false）显式绕过系统代理：2026-10-07 实测走代理慢 7~11 倍。
    if (!useProxy)
        nam.setProxy(QNetworkProxy::NoProxy);
    request.setTransferTimeout(static_cast<int>(timeoutSec * 1000));
    QEventLoop loop;
    QNetworkReply *reply = nam.get(request);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    reply->deleteLater();
    if (reply->error() != QNetworkReply::NoError) {
        if (error != nullptr) {
            if (reply->error() == QNetworkReply::OperationCanceledError)
                *error = QStringLiteral("请求超时");
            else
                *error = QStringLiteral("网络连接失败：%1")
                             .arg(reply->errorString().left(60));
        }
        return {};
    }
    const QByteArray body = reply->readAll();
    if (body.size() > 2 * 1024 * 1024) {
        if (error != nullptr)
            *error = QStringLiteral("响应体过大（超过 2MB）");
        return {};
    }
    return QString::fromUtf8(body);
}

}  // namespace pet::weather
