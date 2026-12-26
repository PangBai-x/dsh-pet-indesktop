#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <functional>

class QJsonObject;

namespace pet::weather {

/// 天气模块（M4-T12b，4.4.106）：逐项移植旧版 `pet/weather/__init__.py` 纯逻辑
/// —— 中国天气网（源 A，直连）+ open-meteo（源 B，跟随系统代理）双源取数、
/// 城市检索与候选挑选（后缀变体只试不改）、WMO/风向/风级文案、城市列表管理。
/// HTTP 出口可注入（测试口径对齐旧版 ``http=``）；无 Qt 网络依赖。

inline constexpr double kHttpTimeout = 6.0;          ///< 单请求超时（秒）
inline constexpr double kTotalBudgetSeconds = 15.0;  ///< 一次取数总预算（秒）
inline constexpr int kMaxCities = 12;                ///< 城市清单上限
inline constexpr int kMaxCityName = 24;              ///< 城市名长度截断

inline const QString kSourceCn = QStringLiteral("中国天气网");
inline const QString kSourceOpenMeteo = QStringLiteral("open-meteo");
inline const QString kNoCityText =
    QStringLiteral("还没选天气城市：右键菜单 → 天气城市 → 添加城市…");
inline const QString kDisabledText =
    QStringLiteral("天气功能已在设置中关闭（设置 → 互动 → 天气）");
inline const QString kCityExistsText = QStringLiteral("这个城市已经在列表里了");
inline const QString kCityEmptyText = QStringLiteral("城市名不能为空");
inline const QString kCityLimitText =
    QStringLiteral("最多只能有 %1 个城市").arg(kMaxCities);
inline const QString kCitySeparator = QStringLiteral(" · ");

/// 源 A 城市检索的一条候选（``code`` 是天气接口要的地区码）。
struct CityCandidate {
    QString code;
    QString name;
    QString region;
};

/// 一次取数的结果（两个源统一成同一形状）。
struct WeatherReading {
    QString city;
    QString condition;
    QString temperature;
    QString wind;
    QString humidity;
    QString source;
    QString observedAt;
    QString detail;

    /// 气泡文案（单行，对齐旧版 ``bubble_text``）。
    QString bubbleText() const;
};

/// 取数失败（含两源各自的失败原因，气泡里点名，不静默）。
struct WeatherFailure {
    QString source;
    QString reason;
};

// ---------------------------------------------------------------- 城市名与列表

/// 存储层城市名归一化：全角转半角、去空白、截断 24 字。**不剥后缀**（终审 M1）。
QString normalizeCityName(const QString &raw);
/// 剥掉一个行政区后缀（「鹿城区」→「鹿城」）；**只用于查询回退**。
QString stripCitySuffix(const QString &raw);
/// 查询候选名：原名在前，剥后缀变体在后（不变体时单元素）。
QStringList cityNameVariants(const QString &raw);
/// 显示标签 → 查询基础名：去掉歧义后缀（「朝阳 · 辽宁」→「朝阳」）。
QString baseCityName(const QString &label);
/// 城市显示标签：同名歧义才附地区（「朝阳 · 辽宁」），否则就是名字本身。
QString cityLabel(const QString &name, const QString &region, bool ambiguous);
/// 地区码表清洗：`{显示标签: 地区码}`，只留成对非空字符串（键归一化）。
QMap<QString, QString> normalizeCityCodes(const QMap<QString, QString> &raw);
/// 当前城市已知地区码（标签与基础名两种键都查；没有返回空串）。
QString cityCodeFor(const QMap<QString, QString> &codes, const QString &city);
/// 两个写法是否指同一座城（后缀变体算进来：「鹿城」≡「鹿城区」）。
bool sameCity(const QString &left, const QString &right);
/// 地区码表随城市列表收敛：不在列表里的城市（含基础名变体）一并清掉。
QMap<QString, QString> retainCodesForCities(const QMap<QString, QString> &codes,
                                            const QStringList &cities);
/// 城市列表清洗：归一化、去空、去重（sameCity）、上限 12；保留原名不剥后缀。
QStringList normalizeCityList(const QVariant &raw);
/// 往列表加城市，返回 `(新列表, 错误文案)`；错误时列表原样返回。
std::pair<QStringList, QString> addCity(const QStringList &cities, const QString &name);
/// 删城市，返回 `(新列表, 新的当前城市)`；删掉当前城市切到列表首个。
std::pair<QStringList, QString> removeCity(const QStringList &cities,
                                           const QString &name, const QString &current);

// ---------------------------------------------------------------- 文案表

/// WMO 天气码 → 中文；未知码返回「未知」。
QString wmoText(int code);
/// 风向角度 → 八方位；非法返回空串。
QString windDirectionText(double degrees);
/// 风速 km/h → Beaufort 风级中文（「4级」）；非法返回空串。
QString beaufortText(double kmh);

// ---------------------------------------------------------------- 响应解析

/// 解析源 A 城市检索响应 `([{"ref":"code~省~名称~..."}])`；景点码（尾缀 A）剔除。
QList<CityCandidate> parseSearchPayload(const QString &text);
/// 候选挑选：精确 > 前缀 > 包含；同档保持原顺序。`exactOnly` 只认主名。
CityCandidate pickCandidate(const QList<CityCandidate> &candidates,
                            const QString &query, bool exactOnly = false);
/// 解析源 A 实况响应（`var dataSK={...}`）；缺温度视为不可用（返回失败原因）。
/// `ok=false` 时 `error` 为原因文案。
std::pair<WeatherReading, QString> parseCnReading(const QString &text,
                                                  const QString &fallbackCity = {});
/// 解析源 B 实况（geocoding 坐标 → forecast `current` 块）。
std::pair<WeatherReading, QString> parseOpenMeteoReading(const QVariant &payload,
                                                         const QString &city = {});
/// 两源都失败的气泡文案（点名每个源的原因）。
QString failureText(const QString &city, const QList<WeatherFailure> &failures);

// ---------------------------------------------------------------- 取数客户端

/// HTTP 出口：`url` + 头 + 是否走系统代理 + 超时（秒）→ 响应体；
/// 失败时 `error` 填一句中文原因（对齐旧版 ``_default_http``/``describe_error``）。
using HttpGetter = std::function<QString(const QString &url,
                                         const QMap<QString, QString> &headers,
                                         bool useProxy, double timeoutSec, QString *error)>;

class WeatherClient {
public:
    explicit WeatherClient(HttpGetter http = {});

    /// 城市检索（源 A 独有）：返回 `(候选列表, 失败原因)`；失败不抛。
    /// 原名宽松匹配，剥后缀变体要求精确命中（旧版 ``search_cities`` 口径）。
    std::pair<QList<CityCandidate>, QString> searchCities(const QString &query,
                                                          double remainingBudgetSec = kHttpTimeout);
    /// 取当前天气：源 A → 源 B；都失败返回 ok=false 且 `error` 点名两源。
    std::pair<WeatherReading, QString> fetch(const QString &city, const QString &code = {},
                                             double budgetSec = kTotalBudgetSeconds);

private:
    std::pair<WeatherReading, QString> fetchCn(const QString &city, double &budget,
                                               const QString &code = {});
    std::pair<WeatherReading, QString> fetchOpenMeteo(const QString &city, double &budget);
    QString get(const QString &url, bool useProxy, double &budget, const QString &referer = {},
                QString *error = nullptr);

    HttpGetter m_http;
};

/// 默认 HTTP 出口（QNetworkAccessManager + 局部事件循环；国内源直连）。
QString defaultHttpGet(const QString &url, const QMap<QString, QString> &headers,
                       bool useProxy, double timeoutSec, QString *error);

}  // namespace pet::weather
