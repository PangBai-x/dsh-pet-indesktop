#include <QtTest>
#include <QCheckBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "core/Config.h"
#include "core/Weather.h"
#include "core/WeatherService.h"
#include "ui/PetWindow.h"
#include "ui/SettingsDialog.h"

namespace weather = pet::weather;
using namespace pet::weather;
using pet::WeatherService;

namespace {

/// 假 HTTP 出口：按 URL 前缀路由 canned 响应；记录调用（对齐旧版 ``http=`` 注入）。
struct FakeHttp {
    struct Route {
        QString prefix;
        QString body;   // 空串 + failReason 非空 = 网络失败
        QString failReason;
        bool useProxyExpected = false;  // 断言出口分流（国内源必须直连）
    };
    QList<Route> routes;
    QList<QPair<QString, QString>> calls;  // (url, headers["Referer"])

    HttpGetter getter() {
        return [this](const QString &url, const QMap<QString, QString> &headers,
                      bool useProxy, double, QString *error) -> QString {
            calls.append({url, headers.value(QStringLiteral("Referer"))});
            for (const Route &route : routes) {
                if (!url.startsWith(route.prefix))
                    continue;
                if (route.useProxyExpected != useProxy) {
                    if (error != nullptr)
                        *error = QStringLiteral("出口分流断言失败");
                    return {};
                }
                if (!route.failReason.isEmpty()) {
                    if (error != nullptr)
                        *error = route.failReason;
                    return {};
                }
                return route.body;
            }
            if (error != nullptr)
                *error = QStringLiteral("没有路由命中");
            return {};
        };
    }
};

}  // namespace

class TestWeather : public QObject {
    Q_OBJECT

private slots:
    // ---- 城市名与列表 ----
    void normalizeAndSuffixVariants();
    void cityListManagement();
    void cityCodesLookup();
    // ---- 文案表 ----
    void textTables();
    // ---- 响应解析与候选挑选 ----
    void searchPayloadAndPick();
    void cnReadingParsing();
    void openMeteoParsing();
    // ---- 客户端取数 ----
    void clientFetchCnByCode();
    void clientFetchCnSearchFallback();
    void clientFetchOpenMeteoFallback();
    void clientBothSourcesFail();
    // ---- 配置与服务 ----
    void configRoundTrip();
    void serviceDisabledAndNoCity();
    void serviceFetchSuccess();
    // ---- M4-T66：菜单运行时置灰与设置页天气三行 ----
    void menuRuntimeDisabledReason();
    void settingsDialogWeatherRows();
};

void TestWeather::normalizeAndSuffixVariants() {
    QCOMPARE(normalizeCityName(QStringLiteral("  杭州 ")), QStringLiteral("杭州"));
    QCOMPARE(normalizeCityName(QStringLiteral("ｈｚ")).left(1), QStringLiteral("h"));  // NFKC 全角折半角
    // 剥后缀：鹿城区 → 鹿城；真名「景德镇市」查询变体含原名（存储不剥）。
    QCOMPARE(stripCitySuffix(QStringLiteral("鹿城区")), QStringLiteral("鹿城"));
    QCOMPARE(stripCitySuffix(QStringLiteral("内蒙古")), QStringLiteral("内蒙古"));
    QCOMPARE(cityNameVariants(QStringLiteral("鹿城区")),
             QStringList({QStringLiteral("鹿城区"), QStringLiteral("鹿城")}));
    QCOMPARE(cityNameVariants(QStringLiteral("杭州")),
             QStringList{QStringLiteral("杭州")});
    // baseCityName：歧义标签去地区。
    QCOMPARE(baseCityName(QStringLiteral("朝阳 · 辽宁")), QStringLiteral("朝阳"));
    QCOMPARE(baseCityName(QStringLiteral("朝阳")), QStringLiteral("朝阳"));
    // sameCity：后缀变体等价。
    QVERIFY(sameCity(QStringLiteral("鹿城"), QStringLiteral("鹿城区")));
    QVERIFY(sameCity(QStringLiteral("朝阳"), QStringLiteral("朝阳县")));  // 旧版口径：后缀变体算同一城
    // 存储归一化绝不剥后缀（终审 M1：景德镇市不能被侵蚀）。
    QCOMPARE(normalizeCityName(QStringLiteral("景德镇市")), QStringLiteral("景德镇市"));
}

void TestWeather::cityListManagement() {
    QCOMPARE(normalizeCityList(QVariant(QStringList({QStringLiteral("杭州"), QStringLiteral("鹿城区"),
                                                     QStringLiteral("鹿城"), QStringLiteral("")}))),
             QStringList({QStringLiteral("杭州"), QStringLiteral("鹿城区")}));
    // addCity：空名 / 重复 / 上限。
    auto added = addCity({}, QStringLiteral("杭州"));
    QVERIFY(added.second.isEmpty());
    QCOMPARE(added.first, QStringList{QStringLiteral("杭州")});
    QCOMPARE(addCity({QStringLiteral("杭州")}, QStringLiteral("杭州市")).second,
             kCityExistsText);
    QCOMPARE(addCity({}, QStringLiteral("  ")).second, kCityEmptyText);
    QStringList full;
    for (int i = 0; i < kMaxCities; ++i)
        full.append(QStringLiteral("城%1").arg(i));
    QCOMPARE(addCity(full, QStringLiteral("新城市")).second,
             QStringLiteral("最多只能有 %1 个城市").arg(kMaxCities));
    // removeCity：删掉当前城市切列表首个；空列表清当前。
    auto removed = removeCity({QStringLiteral("杭州"), QStringLiteral("北京")},
                              QStringLiteral("杭州市"), QStringLiteral("杭州"));
    QCOMPARE(removed.first, QStringList{QStringLiteral("北京")});
    QCOMPARE(removed.second, QStringLiteral("北京"));
    auto emptied = removeCity({QStringLiteral("杭州")}, QStringLiteral("杭州市"),
                              QStringLiteral("杭州"));
    QVERIFY(emptied.first.isEmpty());
    QVERIFY(emptied.second.isEmpty());
}

void TestWeather::cityCodesLookup() {
    QMap<QString, QString> codes;
    codes.insert(QStringLiteral("朝阳 · 辽宁"), QStringLiteral("101070601"));
    codes.insert(QStringLiteral("杭州"), QStringLiteral("101210101"));
    QCOMPARE(cityCodeFor(codes, QStringLiteral("朝阳 · 辽宁")), QStringLiteral("101070601"));
    QCOMPARE(cityCodeFor(codes, QStringLiteral("杭州")), QStringLiteral("101210101"));
    QVERIFY(cityCodeFor(codes, QStringLiteral("上海")).isEmpty());
}

void TestWeather::textTables() {
    QCOMPARE(wmoText(0), QStringLiteral("晴"));
    QCOMPARE(wmoText(95), QStringLiteral("雷阵雨"));
    QCOMPARE(wmoText(42), QStringLiteral("未知"));
    QCOMPARE(windDirectionText(0.0), QStringLiteral("北"));
    QCOMPARE(windDirectionText(45.0), QStringLiteral("东北"));
    QCOMPARE(windDirectionText(350.0), QStringLiteral("北"));
    QCOMPARE(beaufortText(0.0), QStringLiteral("0级"));
    QCOMPARE(beaufortText(15.0), QStringLiteral("3级"));
    QCOMPARE(beaufortText(120.0), QStringLiteral("12级"));
}

void TestWeather::searchPayloadAndPick() {
    const QString payload = QStringLiteral(
        "null([{\"ref\":\"101210101~浙江~杭州~hangzhou~杭州~hangzhou~0571~310000"
        "~HZ~浙江\"},{\"ref\":\"101070601A~辽宁~朝阳景区~cy~朝阳~cy~0421~122000"
        "~CY~辽宁\"},{\"ref\":\"101070601~辽宁~朝阳朝阳县~cyx~朝阳县~cyx~0421"
        "~122600~CYX~辽宁\"}])");
    const QList<CityCandidate> candidates = parseSearchPayload(payload);
    QCOMPARE(candidates.size(), 2);  // 景点码（尾缀 A）剔除
    QCOMPARE(candidates.first().code, QStringLiteral("101210101"));
    QCOMPARE(candidates.first().name, QStringLiteral("杭州"));
    QCOMPARE(candidates.first().region, QStringLiteral("浙江"));
    // 精确 > 前缀：query「杭州」命中第一个。
    const CityCandidate picked = pickCandidate(candidates, QStringLiteral("杭州"));
    QCOMPARE(picked.code, QStringLiteral("101210101"));
    // 剥后缀回退查询要求精确命中（exact_only）：「鹿城」不认「鹿城x」候选。
    const QList<CityCandidate> two = {
        {QStringLiteral("1010101"), QStringLiteral("新余"), QStringLiteral("江西")},
        {QStringLiteral("1010102"), QStringLiteral("新乡"), QStringLiteral("河南")},
    };
    QVERIFY(pickCandidate(two, QStringLiteral("新"), /*exactOnly=*/true).code.isEmpty());
    QCOMPARE(pickCandidate(two, QStringLiteral("新乡")).code, QStringLiteral("1010102"));
    // 空查询不挑。
    QVERIFY(pickCandidate(two, QString()).code.isEmpty());
}

void TestWeather::cnReadingParsing() {
    const QString payload = QStringLiteral(
        "var dataSK = {\"name\":\"杭州\",\"cityname\":\"杭州\",\"city\":\"101210101\","
        "\"temp\":\"25\",\"time\":\"20:00\",\"date\":\"20261223\",\"weather\":\"晴\","
        "\"WD\":\"东南风\",\"WS\":\"3级\",\"SD\":\"62%\"}");
    auto [reading, error] = parseCnReading(payload, QStringLiteral("杭州"));
    QVERIFY(error.isEmpty());
    QCOMPARE(reading.city, QStringLiteral("杭州"));
    QCOMPARE(reading.temperature, QStringLiteral("25.0℃"));
    QCOMPARE(reading.condition, QStringLiteral("晴"));
    QCOMPARE(reading.wind, QStringLiteral("东南风 3级"));
    QCOMPARE(reading.humidity, QStringLiteral("62%"));
    QCOMPARE(reading.source, kSourceCn);
    QVERIFY(reading.bubbleText().contains(QStringLiteral("杭州 晴 25.0℃")));
    QVERIFY(reading.bubbleText().endsWith(QStringLiteral("（中国天气网）")));
    // 缺温度视为不可用。
    auto [bad, badError] = parseCnReading(QStringLiteral("var dataSK = {\"cityname\":\"X\"}"));
    QVERIFY(!badError.isEmpty());
    QVERIFY(bad.city.isEmpty());
}

void TestWeather::openMeteoParsing() {
    const QVariantMap payload{
        {QStringLiteral("timezone"), QStringLiteral("Asia/Shanghai")},
        {QStringLiteral("current"),
         QVariantMap{
             {QStringLiteral("temperature_2m"), 21.4},
             {QStringLiteral("weather_code"), 3},
             {QStringLiteral("wind_speed_10m"), 15.0},
             {QStringLiteral("wind_direction_10m"), 90.0},
             {QStringLiteral("relative_humidity_2m"), 58.0},
             {QStringLiteral("time"), QStringLiteral("2026-12-23T20:00")}}}};
    auto [reading, error] = parseOpenMeteoReading(payload, QStringLiteral("杭州"));
    QVERIFY(error.isEmpty());
    QCOMPARE(reading.temperature, QStringLiteral("21.4℃"));
    QCOMPARE(reading.condition, QStringLiteral("阴"));
    QCOMPARE(reading.wind, QStringLiteral("东风 3级"));
    QCOMPARE(reading.humidity, QStringLiteral("58%"));
    QCOMPARE(reading.source, kSourceOpenMeteo);
    QVERIFY(reading.bubbleText().endsWith(QStringLiteral("（open-meteo）")));
    // 缺实况块 → 失败。
    auto [bad, badError] = parseOpenMeteoReading(QVariantMap{});
    QVERIFY(!badError.isEmpty());
}

void TestWeather::clientFetchCnByCode() {
    FakeHttp http;
    http.routes.append({QStringLiteral("http://d1.weather.com.cn/sk_2d/101210101"),
                        QStringLiteral("var dataSK = {\"temp\":\"18\",\"cityname\":\"杭州\","
                                       "\"weather\":\"多云\",\"WD\":\"北风\",\"WS\":\"2级\","
                                       "\"SD\":\"50%\"}"),
                        {}, /*useProxyExpected=*/false});
    WeatherClient client(http.getter());
    auto [reading, error] = client.fetch(QStringLiteral("杭州"), QStringLiteral("101210101"));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(reading.temperature, QStringLiteral("18.0℃"));
    QCOMPARE(reading.source, kSourceCn);
    QCOMPARE(http.calls.size(), 1);
    // 国内源必须直连（禁代理）。
    QVERIFY(!http.routes.first().useProxyExpected);
}

void TestWeather::clientFetchCnSearchFallback() {
    FakeHttp http;
    http.routes.append({QStringLiteral("http://toy1.weather.com.cn/search"),
                        QStringLiteral(R"([{"ref":"101210101~浙江~杭州~hz~杭州~hz~0571~310000~HZ~浙江"}])"),
                        {}, false});
    http.routes.append({QStringLiteral("http://d1.weather.com.cn/sk_2d/101210101"),
                        QStringLiteral("var dataSK = {\"temp\":\"19\",\"cityname\":\"杭州\"}"),
                        {}, false});
    WeatherClient client(http.getter());
    // 无地区码：走城市检索 → 按候选码取实况。
    auto [reading, error] = client.fetch(QStringLiteral("杭州市"));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(reading.temperature, QStringLiteral("19.0℃"));
    QCOMPARE(http.calls.size(), 2);
}

void TestWeather::clientFetchOpenMeteoFallback() {
    FakeHttp http;
    // 源 A 全线失败（出口分流断言通过后再失败）。
    http.routes.append({QStringLiteral("http://toy1.weather.com.cn"), QString(),
                        QStringLiteral("网络连接失败：DNS"), false});
    http.routes.append({QStringLiteral("http://d1.weather.com.cn"), QString(),
                        QStringLiteral("网络连接失败：DNS"), false});
    http.routes.append(
        {QStringLiteral("https://geocoding-api.open-meteo.com"),
         QStringLiteral(R"({"results":[{"name":"杭州","latitude":30.25,"longitude":120.17}]})"),
         {}, true});
    const QString forecastBody = QStringLiteral(
        "{\"timezone\":\"Asia/Shanghai\",\"current\":{"
        "\"temperature_2m\":20.0,\"weather_code\":1,\"wind_speed_10m\":6.0,"
        "\"wind_direction_10m\":180.0,\"relative_humidity_2m\":60.0,"
        "\"time\":\"2026-12-23T20:00\"}}");
    http.routes.append(
        {QStringLiteral("https://api.open-meteo.com/v1/forecast"), forecastBody,
         {}, true});
    WeatherClient client(http.getter());
    auto [reading, error] = client.fetch(QStringLiteral("杭州"));
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(reading.source, kSourceOpenMeteo);
    QCOMPARE(reading.temperature, QStringLiteral("20.0℃"));
    // 国外源跟随代理（useProxyExpected=true 路由已断言）。
    QVERIFY(http.routes.at(2).useProxyExpected);
}

void TestWeather::clientBothSourcesFail() {
    FakeHttp http;
    http.routes.append({QStringLiteral("http://toy1.weather.com.cn"), QString(),
                        QStringLiteral("请求超时"), false});
    http.routes.append({QStringLiteral("http://d1.weather.com.cn"), QString(),
                        QStringLiteral("请求超时"), false});
    http.routes.append({QStringLiteral("https://geocoding-api.open-meteo.com"), QString(),
                        QStringLiteral("没有找到这个城市"), true});
    WeatherClient client(http.getter());
    auto [reading, error] = client.fetch(QStringLiteral("杭州"), QStringLiteral("101210101"));
    QVERIFY(reading.city.isEmpty());
    // 两源都失败：气泡文案点名每个源（红线 7 不静默）。
    QVERIFY(error.contains(QStringLiteral("中国天气网：城市检索失败：请求超时")));
    QVERIFY(error.contains(QStringLiteral("open-meteo")));
    QVERIFY(error.startsWith(QStringLiteral("天气获取失败（杭州）")));
}

void TestWeather::configRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(store.config().weatherEnabled);
        QVERIFY(store.config().weatherCity.isEmpty());
        store.config().weatherEnabled = false;
        store.config().weatherCity = QStringLiteral("杭州");
        store.config().weatherCityList = {QStringLiteral("杭州"), QStringLiteral("鹿城区")};
        store.config().weatherCityCodes.insert(QStringLiteral("杭州"),
                                               QStringLiteral("101210101"));
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QVERIFY(!reloaded.config().weatherEnabled);
    QCOMPARE(reloaded.config().weatherCity, QStringLiteral("杭州"));
    QCOMPARE(reloaded.config().weatherCityList,
             QStringList({QStringLiteral("杭州"), QStringLiteral("鹿城区")}));
    QCOMPARE(reloaded.config().weatherCityCodes.value(QStringLiteral("杭州")),
             QStringLiteral("101210101"));
    // 城市列表清洗 + 当前城市空退回首项。
    const QJsonObject root{{QStringLiteral("weather_enabled"), true},
                           {QStringLiteral("weather_city"), QStringLiteral("  ")},
                           {QStringLiteral("weather_city_list"),
                            QJsonArray{QStringLiteral("北京"), QStringLiteral("北京")}}};
    const pet::Config cfg = pet::Config::fromJson(root);
    QVERIFY(cfg.weatherEnabled);
    QCOMPARE(cfg.weatherCity, QStringLiteral("北京"));
    QCOMPARE(cfg.weatherCityList, QStringList{QStringLiteral("北京")});
}

void TestWeather::serviceDisabledAndNoCity() {
    WeatherService service(weather::HttpGetter(), this);
    QSignalSpy spy(&service, &WeatherService::weatherReady);
    service.showWeather(false, QStringLiteral("杭州"), {});
    QCOMPARE(spy.size(), 1);
    QVERIFY(!spy.first().at(0).toBool());
    QCOMPARE(spy.first().at(1).toString(), weather::kDisabledText);
    service.showWeather(true, QString(), {});
    QCOMPARE(spy.size(), 2);
    QVERIFY(!spy.at(1).at(0).toBool());
    QCOMPARE(spy.at(1).at(1).toString(), weather::kNoCityText);
}

void TestWeather::serviceFetchSuccess() {
    FakeHttp http;
    http.routes.append({QStringLiteral("http://d1.weather.com.cn/sk_2d/101210101"),
                        QStringLiteral("var dataSK = {\"temp\":\"20\",\"cityname\":\"杭州\","
                                       "\"weather\":\"晴\",\"SD\":\"40%\"}"),
                        {}, false});
    WeatherService service(http.getter(), this);
    QSignalSpy spy(&service, &WeatherService::weatherReady);
    service.showWeather(true, QStringLiteral("杭州"), QStringLiteral("101210101"));
    QVERIFY(spy.wait(15000));
    QCOMPARE(spy.size(), 1);
    QVERIFY(spy.first().at(0).toBool());
    QVERIFY(spy.first().at(1).toString().contains(QStringLiteral("晴")));
    QVERIFY(!service.isBusy());
}

void TestWeather::menuRuntimeDisabledReason() {
    pet::Config cfg = pet::Config::defaults();
    QVERIFY(pet::PetWindow::runtimeDisabledReason(QStringLiteral("weather"), cfg).isEmpty());
    QVERIFY(pet::PetWindow::runtimeDisabledReason(QStringLiteral("weather_cities"), cfg).isEmpty());
    QVERIFY(pet::PetWindow::runtimeDisabledReason(QStringLiteral("network_info"), cfg).isEmpty());
    cfg.weatherEnabled = false;
    cfg.networkInfoMenuEnabled = false;
    QCOMPARE(pet::PetWindow::runtimeDisabledReason(QStringLiteral("weather"), cfg),
             QStringLiteral("天气功能已在设置中关闭"));
    QCOMPARE(pet::PetWindow::runtimeDisabledReason(QStringLiteral("weather_cities"), cfg),
             QStringLiteral("天气功能已在设置中关闭"));
    QCOMPARE(pet::PetWindow::runtimeDisabledReason(QStringLiteral("network_info"), cfg),
             QStringLiteral("已在设置里关闭「网络信息」菜单入口"));
    QVERIFY(pet::PetWindow::runtimeDisabledReason(QStringLiteral("chat"), cfg).isEmpty());
}

void TestWeather::settingsDialogWeatherRows() {
    pet::Config cfg = pet::Config::defaults();
    cfg.weatherEnabled = false;
    cfg.weatherCity = QStringLiteral("杭州");
    cfg.weatherCityList = {QStringLiteral("杭州"), QStringLiteral("北京")};
    pet::uitheme::Theme theme;
    pet::SettingsDialog dialog(theme, QString(), cfg);
    auto *enabled = dialog.findChild<QCheckBox *>(QStringLiteral("weatherEnabled"));
    auto *city = dialog.findChild<QLineEdit *>(QStringLiteral("weatherCity"));
    auto *list = dialog.findChild<QPlainTextEdit *>(QStringLiteral("weatherCityList"));
    QVERIFY(enabled != nullptr);
    QVERIFY(city != nullptr);
    QVERIFY(list != nullptr);
    QVERIFY(!enabled->isChecked());
    QCOMPARE(city->text(), QStringLiteral("杭州"));
    QVERIFY(list->toPlainText().contains(QStringLiteral("北京")));

    enabled->setChecked(true);
    city->setText(QStringLiteral("上海"));
    list->setPlainText(QStringLiteral("上海\n北京\n上海"));
    pet::Config captured;
    bool applied = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     &dialog, [&](const pet::Config &out) {
                         captured = out;
                         applied = true;
                     });
    dialog.accept();
    QVERIFY(applied);
    QVERIFY(captured.weatherEnabled);
    QCOMPARE(captured.weatherCity, QStringLiteral("上海"));
    QCOMPARE(captured.weatherCityList.size(), 2);
    QVERIFY(captured.weatherCityList.contains(QStringLiteral("北京")));
}

QTEST_MAIN(TestWeather)
#include "test_weather.moc"
