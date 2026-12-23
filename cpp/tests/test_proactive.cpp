#include <QtTest>
#include <QJsonArray>
#include <QJsonObject>
#include <QTemporaryDir>

#include "core/Config.h"
#include "core/LegacyConfigImport.h"
#include "core/ProactiveScreen.h"

using namespace pet::proactive;

namespace {

QDateTime at(const QString &iso) {
    return QDateTime::fromString(iso, QStringLiteral("yyyy-MM-ddTHH:mm"));
}

/// 注入时钟：epoch 起点 2026-03-05T00:00:00 + 大偏移（避开 last_request=0
/// 的「最小间隔」拒绝——真实 time.time() 永远是大值，对齐旧版口径）。
class FakeClock {
public:
    explicit FakeClock(double start = 1000000.0) : m_now(start) {}
    double tick(double seconds) { m_now += seconds; return m_now; }
    double now() const { return m_now; }
    QString today() const {
        return QDate(2026, 3, 5)
            .addDays(static_cast<int>(m_now) / 86400)
            .toString(QStringLiteral("yyyy-MM-dd"));
    }

private:
    double m_now;
};

}  // namespace

class TestProactive : public QObject {
    Q_OBJECT

private slots:
    void whitelistMatching();
    void effectiveConfigClamps();
    void dhashAndDistance();
    void classifyActivityKeywords();
    void contextAndMarker();
    void guardPredicates();
    void limiterBudgetAndCooldown();
    void limiterCircuitBreaker();
    void limiterCrossDayReset();
    void limiterCorruptState();
    void memoryStoreRoundTrip();
    void configRoundTripAndRaw();
    void legacyFlattenNestedDict();
};

void TestProactive::whitelistMatching() {
    QVERIFY(!matchProcessWhitelist({}, QStringLiteral("code.exe"), QStringLiteral("VS")));
    QVERIFY(!matchProcessWhitelist({QStringLiteral("")}, QStringLiteral("code.exe"),
                                   QStringLiteral("VS")));
    // 精确 / 大小写不敏感 / 通配
    QVERIFY(matchProcessWhitelist({QStringLiteral("code.exe")}, QStringLiteral("CODE.EXE"),
                                  QString()));
    QVERIFY(matchProcessWhitelist({QStringLiteral("*player*")},
                                  QStringLiteral("mediaplayer.exe"),
                                  QStringLiteral("Some Player")));
    QVERIFY(!matchProcessWhitelist({QStringLiteral("*player*")}, QStringLiteral("vlc.exe"),
                                   QStringLiteral("Some Player")));
    QVERIFY(matchProcessWhitelist({QStringLiteral("code.???")}, QStringLiteral("code.exe"),
                                  QString()));
    QVERIFY(!matchProcessWhitelist({QStringLiteral("code.???")}, QStringLiteral("code.ex"),
                                   QString()));
    // 无前缀规则只匹配进程名（隐私边界）
    QVERIFY(!matchProcessWhitelist({QStringLiteral("哔哩哔哩")}, QStringLiteral("chrome.exe"),
                                   QStringLiteral("哔哩哔哩 (゜-゜)つロ")));
    // title: 前缀只匹配标题
    QVERIFY(matchProcessWhitelist({QStringLiteral("title:哔哩哔哩*")}, QStringLiteral("chrome.exe"),
                                  QStringLiteral("哔哩哔哩 (゜-゜)つロ")));
    QVERIFY(!matchProcessWhitelist({QStringLiteral("title:哔哩哔哩*")}, QStringLiteral("chrome.exe"),
                                   QStringLiteral("GitHub")));
    QVERIFY(!matchProcessWhitelist({QStringLiteral("title:")}, QStringLiteral("x.exe"), QStringLiteral("t")));
    // 任一规则命中即可
    QVERIFY(matchProcessWhitelist({QStringLiteral("nope.exe"), QStringLiteral("code.exe")},
                                  QStringLiteral("code.exe"), QString()));
}

void TestProactive::effectiveConfigClamps() {
    // 空配置 = 默认（balanced 预设）
    const EffectiveConfig defaults = effectiveProactiveConfig({});
    QCOMPARE(defaults.enabled, false);
    QCOMPARE(defaults.preset, QStringLiteral("balanced"));
    QCOMPARE(defaults.dwellSeconds, 45);
    QCOMPARE(defaults.cooldownMinutes, 5.0);
    QCOMPARE(defaults.dailyCap, 15);
    QCOMPARE(defaults.minRequestIntervalSeconds, 60);
    QCOMPARE(defaults.changeThreshold, 8);
    QCOMPARE(defaults.minIdleSeconds, 0);  // requireIdle=false → 生效值 0
    QCOMPARE(defaults.preCue, true);
    // 预设覆盖三项
    const EffectiveConfig quiet = effectiveProactiveConfig(
        QJsonObject{{QStringLiteral("preset"), QStringLiteral("quiet")}});
    QCOMPARE(quiet.dwellSeconds, 90);
    QCOMPARE(quiet.cooldownMinutes, 10.0);
    QCOMPARE(quiet.dailyCap, 8);
    // 非法预设回退 balanced；custom 不覆盖
    QCOMPARE(effectiveProactiveConfig(QJsonObject{{QStringLiteral("preset"), QStringLiteral("warp")}})
                 .dwellSeconds,
             45);
    const EffectiveConfig custom = effectiveProactiveConfig(
        QJsonObject{{QStringLiteral("preset"), QStringLiteral("custom")},
                    {QStringLiteral("dwell_seconds"), 999},
                    {QStringLiteral("cooldown_minutes"), 0.1},
                    {QStringLiteral("daily_cap"), 99999},
                    {QStringLiteral("min_request_interval_seconds"), 5},
                    {QStringLiteral("change_threshold"), 99},
                    {QStringLiteral("min_idle_seconds"), 4000},
                    {QStringLiteral("require_idle"), true}});
    QCOMPARE(custom.dwellSeconds, 600);   // clamp 15-600
    QCOMPARE(custom.cooldownMinutes, 0.5);  // clamp 0.5-120
    QCOMPARE(custom.dailyCap, 9999);      // clamp 1-9999
    QCOMPARE(custom.minRequestIntervalSeconds, 30);  // clamp 30-3600
    QCOMPARE(custom.changeThreshold, 32);  // clamp 0-32
    QCOMPARE(custom.minIdleSeconds, 3600);  // clamp 0-3600 + requireIdle=true
    // 白名单清洗：trim + 丢空
    const EffectiveConfig wl = effectiveProactiveConfig(QJsonObject{
        {QStringLiteral("whitelist"),
         QJsonArray{QStringLiteral(" code.exe "), QStringLiteral(""), QStringLiteral("")}}});
    QCOMPARE(wl.whitelist.size(), 1);
    QCOMPARE(wl.whitelist.first(), QStringLiteral("code.exe"));
}

void TestProactive::dhashAndDistance() {
    // 相同图 → 距离 0
    QImage a(32, 32, QImage::Format_RGB32);
    a.fill(Qt::white);
    const quint64 ha = imageDhash(a);
    const quint64 hb = imageDhash(a);
    QCOMPARE(hammingDistance(ha, hb), 0);
    // 水平亮度递减 → 每行 8 位全 1（left > right）→ 固定模式
    QImage b(32, 32, QImage::Format_RGB32);
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) {
            const int v = 255 - x * 8;  // 255 → 1 递减
            b.setPixel(x, y, qRgb(v, v, v));
        }
    const quint64 hc = imageDhash(b);
    QVERIFY(hc != 0);
    // 均匀图（全白）dHash = 0（相邻像素相等 → 0）
    QCOMPARE(ha, quint64(0));
    // 距离上界 64；与 0 的距离 = 置位数量
    QVERIFY(hammingDistance(hc, 0) <= 64);
    QVERIFY(hammingDistance(hc, 0) >= 40);  // 每行 8 位全 1
    QVERIFY(hammingDistance(hc, ~quint64(0)) == 64 - hammingDistance(hc, 0));
    // 缩放/灰度链路稳定：同一渐变内容放大后 dHash 与小图一致（NEAREST 采样
    // 对齐旧版 Pillow 口径——渐变在采样下保持单调性）
    QImage big(320, 320, QImage::Format_RGB32);
    for (int y = 0; y < 320; ++y)
        for (int x = 0; x < 320; ++x) {
            const int v = 255 - x * 8 / 10;
            big.setPixel(x, y, qRgb(v, v, v));
        }
    QCOMPARE(imageDhash(big), hc);
}

void TestProactive::classifyActivityKeywords() {
    QCOMPARE(classifyActivity(QStringLiteral("Code.exe"), QString()),
             QStringLiteral("写代码"));
    QCOMPARE(classifyActivity(QString(), QStringLiteral("Visual Studio Code")),
             QStringLiteral("写代码"));
    QCOMPARE(classifyActivity(QStringLiteral("potplayer64.exe"), QString()),
             QStringLiteral("看视频"));
    QCOMPARE(classifyActivity(QStringLiteral("chrome.exe"), QStringLiteral("哔哩哔哩")),
             QStringLiteral("看视频"));
    QCOMPARE(classifyActivity(QStringLiteral("WINWORD.EXE"), QString()),
             QStringLiteral("办公或看文档"));
    QCOMPARE(classifyActivity(QStringLiteral("chrome.exe"), QStringLiteral("foo.pdf")),
             QStringLiteral("办公或看文档"));
    QCOMPARE(classifyActivity(QStringLiteral("steam.exe"), QString()),
             QStringLiteral("打游戏"));
    QCOMPARE(classifyActivity(QStringLiteral("chrome.exe"), QStringLiteral("首页")),
             QStringLiteral("上网"));
    QCOMPARE(classifyActivity(QString(), QString()), QStringLiteral("桌面上"));
    QCOMPARE(classifyActivity(QStringLiteral("notepad.exe"), QStringLiteral("无标题")),
             QStringLiteral("在电脑前"));
}

void TestProactive::contextAndMarker() {
    // 上次活动不同 → 一句话上下文；相同/无上次 → 空
    QCOMPARE(buildMemoryContext(QStringLiteral("写代码"), QStringLiteral("看视频")),
             QStringLiteral("上次看到你在写代码，这次看到你在看视频。"));
    QVERIFY(buildMemoryContext(QStringLiteral("看视频"), QStringLiteral("看视频")).isEmpty());
    QVERIFY(buildMemoryContext(QString(), QStringLiteral("看视频")).isEmpty());
    // 同步标记：无标题；进程名缺失补「未知」
    QCOMPARE(buildSyncMarker(QStringLiteral("code.exe"), QStringLiteral("写代码")),
             QStringLiteral("[主动识屏] 前台进程：code.exe（写代码）"));
    QCOMPARE(buildSyncMarker(QString(), QString()),
             QStringLiteral("[主动识屏] 前台进程：未知"));
}

void TestProactive::guardPredicates() {
    QVERIFY(!dwellSatisfied(0, 100, 45));  // 未进入
    QVERIFY(!dwellSatisfied(60, 100, 45));
    QVERIFY(dwellSatisfied(55, 100, 45));
    QVERIFY(!idleSatisfied(10, 30));
    QVERIFY(idleSatisfied(30, 30));
    QVERIFY(!shouldWatch(false, false, false, true));   // 隐藏
    QVERIFY(!shouldWatch(true, true, false, true));     // 交互中
    QVERIFY(!shouldWatch(true, false, true, false));    // 鼠穿且不允许
    QVERIFY(shouldWatch(true, false, true, true));      // 鼠穿但允许
    QVERIFY(shouldWatch(true, false, false, true));
}

void TestProactive::limiterBudgetAndCooldown() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    FakeClock clock;
    ProactiveLimiter limiter(
        QDir(tmp.path()).filePath(QStringLiteral("state.json")),
        [&clock] { return clock.now(); }, [&clock] { return clock.today(); });
    EffectiveConfig cfg = effectiveProactiveConfig(QJsonObject{
        {QStringLiteral("preset"), QStringLiteral("active")}});  // 冷却 3 分钟 cap 25
    cfg.minRequestIntervalSeconds = 60;
    limiter.updateConfig(cfg);

    // 放行 → 盖章 → 成功触发记冷却起点 → 最小间隔内拒绝
    auto [ok1, r1] = limiter.tryAcquire();
    QVERIFY(ok1);
    QCOMPARE(r1, QStringLiteral("ok"));
    limiter.recordSuccess();  // 记 last_trigger（冷却 3 分钟从这里起算）
    clock.tick(30);
    auto [ok2, r2] = limiter.allow();
    QVERIFY(!ok2);
    QCOMPARE(r2, QStringLiteral("min_request_interval_cooldown"));
    clock.tick(40);
    // 超过最小间隔（70s）但仍在冷却（3 分钟）内
    auto [ok3, r3] = limiter.allow();
    QVERIFY(!ok3);
    QCOMPARE(r3, QStringLiteral("cooldown_active"));
    clock.tick(110);
    // 冷却过：放行；消耗预算到上限
    auto [okMid, rMid] = limiter.allow();
    QVERIFY(okMid);
    QCOMPARE(rMid, QStringLiteral("ok"));
    bool exhausted = false;
    for (int i = 0; i < 26; ++i) {
        clock.tick(200);  // 每次跳过冷却与最小间隔
        if (!limiter.consumeBudget()) {
            exhausted = true;
            break;
        }
    }
    QVERIFY(exhausted);  // 25 次后超额
    auto [ok4, r4] = limiter.allow();
    QVERIFY(!ok4);
    QCOMPARE(r4, QStringLiteral("daily_cap_reached"));
    // 状态持久化：新实例读同一文件（跨实例共享口径）
    ProactiveLimiter again(QDir(tmp.path()).filePath(QStringLiteral("state.json")),
                           [&clock] { return clock.now(); },
                           [&clock] { return clock.today(); });
    again.updateConfig(cfg);
    auto [ok5, r5] = again.allow();
    QVERIFY(!ok5);
    QCOMPARE(r5, QStringLiteral("daily_cap_reached"));
}

void TestProactive::limiterCircuitBreaker() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    FakeClock clock;
    ProactiveLimiter limiter(
        QDir(tmp.path()).filePath(QStringLiteral("state.json")),
        [&clock] { return clock.now(); }, [&clock] { return clock.today(); });
    limiter.updateConfig(effectiveProactiveConfig({}));
    // 连续失败 3 次 → 当日熔断
    QVERIFY(!limiter.recordFailure());
    QVERIFY(!limiter.recordFailure());
    QVERIFY(limiter.recordFailure());
    auto [ok, reason] = limiter.allow();
    QVERIFY(!ok);
    QCOMPARE(reason, QStringLiteral("paused_by_circuit_breaker"));
    // 成功清零失败计数
    ProactiveLimiter limiter2(
        QDir(tmp.path()).filePath(QStringLiteral("state2.json")),
        [&clock] { return clock.now(); }, [&clock] { return clock.today(); });
    limiter2.updateConfig(effectiveProactiveConfig({}));
    limiter2.recordFailure();
    limiter2.recordFailure();
    limiter2.recordSuccess();
    QVERIFY(!limiter2.recordFailure());
}

void TestProactive::limiterCrossDayReset() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    FakeClock clock;
    const QString path = QDir(tmp.path()).filePath(QStringLiteral("state.json"));
    ProactiveLimiter limiter(path, [&clock] { return clock.now(); },
                             [&clock] { return clock.today(); });
    limiter.updateConfig(effectiveProactiveConfig({}));
    QVERIFY(limiter.consumeBudget());
    QVERIFY(!limiter.recordFailure());  // 单次失败不熔断（连续 3 次才触发）
    // 跨天（> 24h）：count 与熔断计数清零
    clock.tick(86401);
    const LimiterState state = limiter.loadState();
    QCOMPARE(state.count, 0);
    QCOMPARE(state.consecutiveFailures, 0);
    QVERIFY(state.pausedUntilDate.isEmpty());
    QCOMPARE(state.date, clock.today());
    auto [ok, reason] = limiter.allow();
    QVERIFY(ok);
    QCOMPARE(reason, QStringLiteral("ok"));
}

void TestProactive::limiterCorruptState() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString path = QDir(tmp.path()).filePath(QStringLiteral("state.json"));
    // 合法 JSON + 错字段类型（缺陷 17）→ 整份回退默认
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QByteArrayLiteral("{\"date\":\"2026-03-05\",\"count\":null}"));
    file.close();
    FakeClock clock;
    ProactiveLimiter limiter(path, [&clock] { return clock.now(); },
                             [&clock] { return clock.today(); });
    limiter.updateConfig(effectiveProactiveConfig({}));
    const LimiterState state = limiter.loadState();
    QCOMPARE(state.count, 0);
    QCOMPARE(state.date, clock.today());
    // 非 JSON 垃圾 → 同样回退默认
    QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QByteArrayLiteral("not json"));
    file.close();
    QCOMPARE(limiter.loadState().count, 0);
}

void TestProactive::memoryStoreRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    double ts = 1000.0;
    ProactiveMemory memory(QDir(tmp.path()).filePath(QStringLiteral("mem.json")),
                           [&ts] { return ts += 1.0; });
    // 空记忆：latest 有值（空条目）、上下文为空
    const std::optional<MemoryEntry> empty = memory.latestStrict();
    QVERIFY(empty.has_value());
    QVERIFY(empty->activity.isEmpty());
    QVERIFY(memory.record(QStringLiteral("code.exe"), QStringLiteral("写代码")));
    QVERIFY(memory.record(QStringLiteral("bilibili.exe"), QStringLiteral("看视频")));
    QCOMPARE(memory.load().size(), 2);
    QCOMPARE(memory.load().first().process, QStringLiteral("bilibili.exe"));  // 新在头部
    QCOMPARE(memory.load().first().ts, 1002.0);
    QCOMPARE(buildMemoryContext(memory.load().first().activity, QStringLiteral("打游戏")),
             QStringLiteral("上次看到你在看视频，这次看到你在打游戏。"));
    // 上限 20 截断
    for (int i = 0; i < 25; ++i)
        memory.record(QStringLiteral("p"), QStringLiteral("a"));
    QCOMPARE(memory.load().size(), 20);
    // 清空：文件不存在再清 = 目标状态已达成
    QVERIFY(memory.clear());
    QVERIFY(memory.load().isEmpty());
    QVERIFY(memory.clear());
}

void TestProactive::configRoundTripAndRaw() {
    QJsonObject root;
    root.insert(QStringLiteral("proactive_screen_enabled"), true);
    root.insert(QStringLiteral("proactive_screen_dry_run"), true);
    root.insert(QStringLiteral("proactive_screen_preset"), QStringLiteral("custom"));
    root.insert(QStringLiteral("proactive_screen_whitelist"),
                QJsonArray{QStringLiteral("code.exe"), QStringLiteral("title:哔哩哔哩*")});
    root.insert(QStringLiteral("proactive_screen_dwell_seconds"), 90);
    root.insert(QStringLiteral("proactive_screen_cooldown_minutes"), 7.5);
    root.insert(QStringLiteral("proactive_screen_daily_cap"), 30);
    root.insert(QStringLiteral("proactive_screen_change_threshold"), 12);
    const pet::Config cfg = pet::Config::fromJson(root);
    QCOMPARE(cfg.proactiveScreenEnabled, true);
    QCOMPARE(cfg.proactiveScreenDryRun, true);
    QCOMPARE(cfg.proactiveScreenPreset, QStringLiteral("custom"));
    QCOMPARE(cfg.proactiveScreenWhitelist.size(), 2);
    QCOMPARE(cfg.proactiveScreenDwellSeconds, 90);
    QCOMPARE(cfg.proactiveScreenCooldownMinutes, 7.5);
    QCOMPARE(cfg.proactiveScreenDailyCap, 30);
    QCOMPARE(cfg.proactiveScreenChangeThreshold, 12);
    // 默认值
    const pet::Config def = pet::Config::fromJson(QJsonObject{});
    QCOMPARE(def.proactiveScreenEnabled, false);
    QCOMPARE(def.proactiveScreenPreset, QStringLiteral("balanced"));
    QCOMPARE(def.proactiveScreenDwellSeconds, 45);
    // 平铺键 → raw dict → 有效配置（enabled + 白名单生效）
    const EffectiveConfig eff = effectiveProactiveConfig(cfg.proactiveScreenRaw());
    QCOMPARE(eff.enabled, true);
    QCOMPARE(eff.dryRun, true);
    QCOMPARE(eff.dwellSeconds, 90);  // custom 不覆盖 → 显式值
    QCOMPARE(eff.cooldownMinutes, 7.5);
    QVERIFY(matchProcessWhitelist(eff.whitelist, QStringLiteral("code.exe"), QString()));
    // toJson 往返
    const pet::Config round = pet::Config::fromJson(pet::Config::fromJson(root).toJson());
    QCOMPARE(round.proactiveScreenEnabled, true);
    QCOMPARE(round.proactiveScreenWhitelist.size(), 2);
}

void TestProactive::legacyFlattenNestedDict() {
    // 旧版 proactive_screen 是嵌套 dict → 展平进 C++ 平铺键
    QJsonObject legacy;
    legacy.insert(QStringLiteral("proactive_screen"),
                  QJsonObject{{QStringLiteral("enabled"), true},
                              {QStringLiteral("preset"), QStringLiteral("quiet")},
                              {QStringLiteral("whitelist"),
                               QJsonArray{QStringLiteral("idea64.exe")}},
                              {QStringLiteral("cooldown_minutes"), 12}});
    const pet::Config cfg = pet::legacy::importConfig(legacy);
    QCOMPARE(cfg.proactiveScreenEnabled, true);
    QCOMPARE(cfg.proactiveScreenPreset, QStringLiteral("quiet"));
    QCOMPARE(cfg.proactiveScreenWhitelist, QStringList{QStringLiteral("idea64.exe")});
    QCOMPARE(cfg.proactiveScreenCooldownMinutes, 12.0);
    // 显式平铺键优先于嵌套 dict（缺省不覆盖显式值）
    legacy.insert(QStringLiteral("proactive_screen_enabled"), false);
    const pet::Config cfg2 = pet::legacy::importConfig(legacy);
    QCOMPARE(cfg2.proactiveScreenEnabled, false);
    QCOMPARE(cfg2.proactiveScreenPreset, QStringLiteral("quiet"));
}

QTEST_MAIN(TestProactive)
#include "test_proactive.moc"
