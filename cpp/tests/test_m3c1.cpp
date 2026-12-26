#include <QtTest>
#include <QDir>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <functional>
#include <memory>

#include "core/Chime.h"
#include "core/Config.h"
#include "core/Divination.h"
#include "core/DshClient.h"
#include "core/Festival.h"
#include "core/FestivalCalendar.h"
#include "core/ProactiveData.h"
#include "core/ProactiveScheduler.h"
#include "core/ReplySpeechReader.h"
#include "core/VoiceChannel.h"
#include "core/VoicePlayer.h"
#include "ui/SettingsDialog.h"
#include "ui/UiTheme.h"

namespace {

struct FakeHttpServer {
    QTcpServer server;
    std::function<QByteArray(const QString &method, const QString &path, const QByteArray &body)>
        handler;
    QList<QPair<QString, QString>> requests;
    QList<QByteArray> bodies;

    bool listen() {
        if (!server.listen(QHostAddress::LocalHost, 0))
            return false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this]() {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buffer]() {
                    buffer->append(sock->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QByteArray head = buffer->left(headerEnd);
                    int contentLength = 0;
                    for (const QByteArray &line : head.split('\n')) {
                        if (line.toLower().startsWith("content-length:"))
                            contentLength = line.mid(15).trimmed().toInt();
                    }
                    if (buffer->size() < headerEnd + 4 + contentLength)
                        return;
                    const QByteArray body = buffer->mid(headerEnd + 4, contentLength);
                    const QList<QByteArray> firstLine =
                        head.split('\n').first().trimmed().split(' ');
                    const QString method = firstLine.value(0).toUpper();
                    const QString path = QString::fromUtf8(firstLine.value(1));
                    requests.append({method, path});
                    bodies.append(body);
                    const QByteArray response =
                        handler ? handler(method, path, body) : QByteArrayLiteral("{\"ok\":true}");
                    sock->write(response);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
};

QByteArray httpResponse(int status, const QByteArray &contentType, const QByteArray &body) {
    return "HTTP/1.1 " + QByteArray::number(status) + " X\r\n"
           "Content-Type: " + contentType + "\r\n"
           "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
           "Connection: close\r\n\r\n" + body;
}

/// 生成一段 16-bit PCM 单声道 WAV（测试音频解码与语音通道用）。
QByteArray makeTestWav(int ms, int sampleRate = 8000) {
    const int frames = sampleRate * ms / 1000;
    QByteArray wav;
    wav += QByteArrayLiteral("RIFF");
    auto putU32 = [&wav](quint32 v) {
        uchar buf[4];
        buf[0] = static_cast<uchar>(v & 0xFF);
        buf[1] = static_cast<uchar>((v >> 8) & 0xFF);
        buf[2] = static_cast<uchar>((v >> 16) & 0xFF);
        buf[3] = static_cast<uchar>((v >> 24) & 0xFF);
        wav.append(reinterpret_cast<const char *>(buf), 4);
    };
    auto putU16 = [&wav](quint16 v) {
        uchar buf[2];
        buf[0] = static_cast<uchar>(v & 0xFF);
        buf[1] = static_cast<uchar>((v >> 8) & 0xFF);
        wav.append(reinterpret_cast<const char *>(buf), 2);
    };
    putU32(static_cast<quint32>(36 + frames * 2));
    wav += QByteArrayLiteral("WAVE");
    wav += QByteArrayLiteral("fmt ");
    putU32(16);
    putU16(1);
    putU16(1);
    putU32(static_cast<quint32>(sampleRate));
    putU32(static_cast<quint32>(sampleRate * 2));
    putU16(2);
    putU16(16);
    wav += QByteArrayLiteral("data");
    putU32(static_cast<quint32>(frames * 2));
    wav += QByteArray(frames * 2, '\0');
    return wav;
}

/// 假语音播放器：不依赖真实音频设备，记录 PCM 并由测试手动触发播完。
class FakeVoicePlayer : public pet::VoicePlayer {
public:
    int plays = 0;
    bool playing = false;
    pet::PcmClip lastClip;

    bool play(const pet::PcmClip &clip, int, QString *) override {
        ++plays;
        lastClip = clip;
        playing = true;
        return true;
    }
    void stop() override { playing = false; }
    bool isPlaying() const override { return playing; }
    void completePlayback() {
        playing = false;
        emit finished();
    }
};

}  // namespace

class TestM3c1 : public QObject {
    Q_OBJECT

private slots:
    void chimeScheduleAndText();
    void festivalCalendarMatchesPython();
    void festivalRulesAndText();
    void divinationDeterministicNoRepeat();
    void configRoundTripAndDefaults();
    void settingsDialogProactiveFields();
    void dshClientProactiveClaim();
    void schedulerChimeAndFestivalSlots();
    void schedulerDivinationFlow();
    void schedulerDivinationRespectsQuietDefer();
    void schedulerProactivePolling();
    void voiceChannelIntegration();
};

void TestM3c1::chimeScheduleAndText() {
    const QDateTime morning(QDate(2026, 1, 1), QTime(9, 0));
    const QDateTime minute(QDate(2026, 1, 1), QTime(9, 5));
    const QDateTime afternoon(QDate(2026, 1, 1), QTime(15, 45));
    QCOMPARE(pet::buildChimeText(morning), QStringLiteral("现在是上午九点整"));
    QCOMPARE(pet::buildChimeText(minute), QStringLiteral("现在上午九点05分"));
    QCOMPARE(pet::buildChimeText(QDateTime(QDate(2026, 1, 1), QTime(0, 0))),
             QStringLiteral("现在是凌晨十二点整"));
    QCOMPARE(pet::buildChimeText(QDateTime(QDate(2026, 1, 1), QTime(12, 30))),
             QStringLiteral("现在中午十二点30分"));
    QCOMPARE(pet::buildChimeText(QDateTime(QDate(2026, 1, 1), QTime(23, 59))),
             QStringLiteral("现在晚上十一点59分"));
    QCOMPARE(pet::buildChimeBubbleText(afternoon), QStringLiteral("现在下午 15:45"));

    const pet::ChimeConfig defaults = pet::chimeConfigFrom(pet::Config::defaults());
    QCOMPARE(defaults.schedule, QStringLiteral("hourly"));
    QCOMPARE(defaults.voice, QStringLiteral("zh-CN-XiaoxiaoNeural"));
    QCOMPARE(pet::buildChimeSentence(morning, defaults),
             QStringLiteral("现在是上午九点整。认真摸鱼，好好生活。"));
    QCOMPARE(pet::buildChimeBubbleSentence(morning, defaults),
             QStringLiteral("现在上午 09:00。认真摸鱼，好好生活。"));
    pet::ChimeConfig noQuote = defaults;
    noQuote.showQuote = false;
    QCOMPARE(pet::buildChimeSentence(morning, noQuote), QStringLiteral("现在是上午九点整"));
    QCOMPARE(pet::buildChimeBubbleSentence(morning, noQuote), QStringLiteral("现在上午 09:00"));

    // 台词库与确定性洗牌（对齐旧 Python 向量）
    QCOMPARE(pet::data::chimeQuotesZh().size(), 120);
    QCOMPARE(pet::data::chimeQuotesEn().size(), 96);
    const QStringList order =
        pet::quoteDayOrder(pet::data::chimeQuotesZh(), pet::dayOrdinal(QDate(2026, 1, 1)));
    QCOMPARE(order.size(), 120);
    QCOMPARE(order.at(0), QStringLiteral("莫愁前路无知己，天下谁人不识君。"));
    QCOMPARE(order.at(1), QStringLiteral("平安喜乐，万事顺遂。"));
    QCOMPARE(order.at(2), QStringLiteral("别急，你正在成为你想成为的人。"));
    QCOMPARE(pet::pickChimeQuote(morning, defaults), QStringLiteral("认真摸鱼，好好生活。"));
    QCOMPARE(pet::pickChimeQuote(QDateTime(QDate(2026, 1, 1), QTime(10, 0)), defaults),
             QStringLiteral("岁月漫长，值得等待。"));
    QCOMPARE(pet::pickChimeQuote(QDateTime(QDate(2026, 1, 1), QTime(11, 0)), defaults),
             QStringLiteral("生活明朗，万物可爱。"));
    pet::ChimeConfig en = defaults;
    en.voice = QStringLiteral("en-US-AriaNeural");
    QCOMPARE(pet::pickChimeQuote(morning, en), QStringLiteral("It's alive! It's alive!"));
    pet::ChimeConfig custom = defaults;
    custom.customQuotesZh = QStringList({QStringLiteral("甲"), QStringLiteral("乙"), QStringLiteral("丙")});
    QCOMPARE(pet::pickChimeQuote(morning, custom), QStringLiteral("甲"));
    QCOMPARE(pet::cleanCustomQuotes(QStringLiteral(" 甲 \n甲\n乙")),
             QStringList({QStringLiteral("甲"), QStringLiteral("乙")}));

    // 调度判定与槽位
    QVERIFY(pet::isChimeMinute(morning, defaults));
    QVERIFY(!pet::isChimeMinute(morning.addSecs(1800), defaults));
    QCOMPARE(pet::chimeSlot(morning, defaults), QStringLiteral("2026-01-01T09:00#hourly"));
    QVERIFY(pet::chimeSlot(morning.addSecs(1800), defaults).isEmpty());
    QCOMPARE(pet::chimeIndexInDay(morning, defaults), 9);
    QCOMPARE(pet::nextChimeInSeconds(QDateTime(QDate(2026, 1, 1), QTime(9, 30, 20)), defaults), 1780);

    const QDateTime half(QDate(2026, 1, 1), QTime(9, 30, 20));
    pet::ChimeConfig every30 = defaults;
    every30.schedule = QStringLiteral("every_30");
    QVERIFY(pet::isChimeMinute(half, every30));
    QCOMPARE(pet::chimeSlot(half, every30), QStringLiteral("2026-01-01T09:30#every_30"));
    QCOMPARE(pet::chimeIndexInDay(half, every30), 19);
    QCOMPARE(pet::nextChimeInSeconds(half, every30), 1780);
    pet::ChimeConfig every15 = defaults;
    every15.schedule = QStringLiteral("every_15");
    QCOMPARE(pet::chimeIndexInDay(half, every15), 38);
    QCOMPARE(pet::nextChimeInSeconds(half, every15), 880);
    pet::ChimeConfig every5 = defaults;
    every5.schedule = QStringLiteral("every_5");
    QCOMPARE(pet::chimeIndexInDay(half, every5), 114);
    QCOMPARE(pet::nextChimeInSeconds(half, every5), 280);
    pet::ChimeConfig everyMinute = defaults;
    everyMinute.schedule = QStringLiteral("every_minute");
    QCOMPARE(pet::chimeIndexInDay(half, everyMinute), 570);
    QCOMPARE(pet::nextChimeInSeconds(half, everyMinute), 40);

    const QSet<QString> times = pet::cleanCustomTimes(QStringLiteral("9:00, 12:30, 99:99"));
    QCOMPARE(times.size(), 2);
    QVERIFY(times.contains(QStringLiteral("09:00")));
    QVERIFY(times.contains(QStringLiteral("12:30")));
    pet::ChimeConfig customSchedule = defaults;
    customSchedule.schedule = QStringLiteral("custom");
    customSchedule.customTimes = times;
    const QDateTime noon(QDate(2026, 1, 1), QTime(12, 30));
    QVERIFY(pet::isChimeMinute(noon, customSchedule));
    QCOMPARE(pet::chimeSlot(noon, customSchedule), QStringLiteral("2026-01-01T12:30#custom"));
    QCOMPARE(pet::chimeIndexInDay(noon, customSchedule), 1);
    QCOMPARE(pet::nextChimeInSeconds(QDateTime(QDate(2026, 1, 1), QTime(10, 0)), customSchedule),
             9000);
    QCOMPARE(pet::cleanChimeSchedule(QStringLiteral("bogus")), QStringLiteral("hourly"));
    QCOMPARE(pet::cleanChimeVolume(200), 100);
    QCOMPARE(pet::cleanChimeVolume(-5), 0);
    QCOMPARE(pet::cleanChimeRate(-500), -100);
    QCOMPARE(pet::cleanChimePitch(500), 50);
}

void TestM3c1::festivalCalendarMatchesPython() {
    const pet::LunarDate leap = pet::solarToLunar(QDate(2025, 7, 25));
    QVERIFY(leap.isValid());
    QCOMPARE(leap.year, 2025);
    QCOMPARE(leap.month, 6);
    QCOMPARE(leap.day, 1);
    QVERIFY(leap.isLeap);

    const pet::LunarDate afterLeap = pet::solarToLunar(QDate(2025, 8, 25));
    QVERIFY(afterLeap.isValid());
    QCOMPARE(afterLeap.month, 7);
    QCOMPARE(afterLeap.day, 3);
    QVERIFY(!afterLeap.isLeap);

    const pet::LunarDate sf = pet::solarToLunar(QDate(2026, 2, 17));
    QVERIFY(sf.isValid());
    QCOMPARE(sf.year, 2026);
    QCOMPARE(sf.month, 1);
    QCOMPARE(sf.day, 1);

    const pet::LunarDate qingming = pet::solarToLunar(QDate(2026, 4, 5));
    QVERIFY(qingming.isValid());
    QCOMPARE(qingming.month, 2);
    QCOMPARE(qingming.day, 18);
    QCOMPARE(pet::solarTermOn(QDate(2026, 4, 5)), QStringLiteral("清明"));

    const pet::LunarDate newYear = pet::solarToLunar(QDate(2026, 1, 1));
    QVERIFY(newYear.isValid());
    QCOMPARE(newYear.year, 2025);
    QCOMPARE(newYear.month, 11);
    QCOMPARE(newYear.day, 13);

    const pet::LunarDate yearEnd = pet::solarToLunar(QDate(2026, 12, 31));
    QVERIFY(yearEnd.isValid());
    QCOMPARE(yearEnd.year, 2026);
    QCOMPARE(yearEnd.month, 11);
    QCOMPARE(yearEnd.day, 23);

    QCOMPARE(pet::lunarToSolar(2025, 6, 1, true), QDate(2025, 7, 25));
    QCOMPARE(pet::lunarToSolar(2026, 1, 1, false), QDate(2026, 2, 17));
    QVERIFY(!pet::lunarToSolar(2025, 5, 1, true).isValid());
    QVERIFY(!pet::lunarToSolar(2026, 2, 30, false).isValid());

    // 2026 全年 24 个节气（公历日，对齐 lunar-python）
    const QList<QPair<QDate, QString>> terms2026 = {
        {QDate(2026, 1, 5), QStringLiteral("小寒")},   {QDate(2026, 1, 20), QStringLiteral("大寒")},
        {QDate(2026, 2, 4), QStringLiteral("立春")},   {QDate(2026, 2, 18), QStringLiteral("雨水")},
        {QDate(2026, 3, 5), QStringLiteral("惊蛰")},   {QDate(2026, 3, 20), QStringLiteral("春分")},
        {QDate(2026, 4, 5), QStringLiteral("清明")},   {QDate(2026, 4, 20), QStringLiteral("谷雨")},
        {QDate(2026, 5, 5), QStringLiteral("立夏")},   {QDate(2026, 5, 21), QStringLiteral("小满")},
        {QDate(2026, 6, 5), QStringLiteral("芒种")},   {QDate(2026, 6, 21), QStringLiteral("夏至")},
        {QDate(2026, 7, 7), QStringLiteral("小暑")},   {QDate(2026, 7, 23), QStringLiteral("大暑")},
        {QDate(2026, 8, 7), QStringLiteral("立秋")},   {QDate(2026, 8, 23), QStringLiteral("处暑")},
        {QDate(2026, 9, 7), QStringLiteral("白露")},   {QDate(2026, 9, 23), QStringLiteral("秋分")},
        {QDate(2026, 10, 8), QStringLiteral("寒露")},  {QDate(2026, 10, 23), QStringLiteral("霜降")},
        {QDate(2026, 11, 7), QStringLiteral("立冬")},  {QDate(2026, 11, 22), QStringLiteral("小雪")},
        {QDate(2026, 12, 7), QStringLiteral("大雪")},  {QDate(2026, 12, 22), QStringLiteral("冬至")},
    };
    int hit = 0;
    for (int dayOfYear = 1; dayOfYear <= 365; ++dayOfYear) {
        const QDate day(2026, 1, 1);
        const QDate current = day.addDays(dayOfYear - 1);
        const QString term = pet::solarTermOn(current);
        if (term.isEmpty())
            continue;
        ++hit;
        bool matched = false;
        for (const auto &pair : terms2026) {
            if (pair.first == current && pair.second == term) {
                matched = true;
                break;
            }
        }
        QVERIFY2(matched, qPrintable(current.toString(Qt::ISODate) + QStringLiteral(" ") + term));
    }
    QCOMPARE(hit, 24);
    QCOMPARE(pet::solarTerms().size(), 24);

    QCOMPARE(pet::springFestival(2026), QDate(2026, 2, 17));
    QCOMPARE(pet::newYearEve(2026), QDate(2026, 2, 16));
    QCOMPARE(pet::easter(2026), QDate(2026, 4, 5));
    QCOMPARE(pet::nthWeekday(2026, 5, 6, 2), QDate(2026, 5, 10));
    QCOMPARE(pet::nthWeekday(2026, 6, 6, 3), QDate(2026, 6, 21));
    QVERIFY(!pet::solarToLunar(QDate(1899, 12, 31)).isValid());
    QVERIFY(!pet::springFestival(2200).isValid());
}

void TestM3c1::festivalRulesAndText() {
    QCOMPARE(pet::festivals().size(), 46);
    const QStringList expectedIds = {
        QStringLiteral("yuandan"),     QStringLiteral("chunjie"),     QStringLiteral("yuanxiao"),
        QStringLiteral("longtaitou"),  QStringLiteral("laodongjie"),  QStringLiteral("duanwu"),
        QStringLiteral("ertongjie"),   QStringLiteral("qixi"),        QStringLiteral("zhongyuan"),
        QStringLiteral("zhongqiu"),    QStringLiteral("chongyang"),   QStringLiteral("guoqingjie"),
        QStringLiteral("labajie"),     QStringLiteral("chuxi"),       QStringLiteral("term_00"),
        QStringLiteral("term_01"),     QStringLiteral("term_02"),     QStringLiteral("term_03"),
        QStringLiteral("term_04"),     QStringLiteral("term_05"),     QStringLiteral("qingming"),
        QStringLiteral("term_07"),     QStringLiteral("term_08"),     QStringLiteral("term_09"),
        QStringLiteral("term_10"),     QStringLiteral("term_11"),     QStringLiteral("term_12"),
        QStringLiteral("term_13"),     QStringLiteral("term_14"),     QStringLiteral("term_15"),
        QStringLiteral("term_16"),     QStringLiteral("term_17"),     QStringLiteral("term_18"),
        QStringLiteral("term_19"),     QStringLiteral("term_20"),     QStringLiteral("term_21"),
        QStringLiteral("term_22"),     QStringLiteral("term_23"),     QStringLiteral("valentine"),
        QStringLiteral("april_fools"), QStringLiteral("easter"),      QStringLiteral("mothers_day"),
        QStringLiteral("fathers_day"), QStringLiteral("halloween"),   QStringLiteral("christmas_eve"),
        QStringLiteral("christmas"),
    };
    QStringList actualIds;
    for (const pet::Festival &festival : pet::festivals())
        actualIds.append(festival.id);
    QCOMPARE(actualIds, expectedIds);

    const pet::Festival *qingming = pet::festivalById(QStringLiteral("qingming"));
    QVERIFY(qingming != nullptr);
    QCOMPARE(qingming->name, QStringLiteral("清明节"));
    QVERIFY(qingming->categories.contains(QStringLiteral("solar_term")));
    QVERIFY(qingming->categories.contains(QStringLiteral("cn")));
    QVERIFY(pet::festivalById(QStringLiteral("nope")) == nullptr);

    const pet::FestivalConfig cfg = pet::festivalConfigFrom(pet::Config::defaults());
    QCOMPARE(pet::festivalReminderTimes(cfg),
             QStringList({QStringLiteral("09:00"), QStringLiteral("21:00")}));

    auto hitIds = [&cfg](const QDate &day) {
        QStringList ids;
        for (const pet::Festival *festival : pet::festivalsOn(day, cfg))
            ids.append(festival->id);
        return ids;
    };
    QCOMPARE(hitIds(QDate(2026, 2, 17)), QStringList({QStringLiteral("chunjie")}));
    QCOMPARE(hitIds(QDate(2026, 2, 16)), QStringList({QStringLiteral("chuxi")}));
    QCOMPARE(hitIds(QDate(2026, 4, 5)),
             QStringList({QStringLiteral("qingming"), QStringLiteral("easter")}));
    QCOMPARE(hitIds(QDate(2026, 6, 21)),
             QStringList({QStringLiteral("term_11"), QStringLiteral("fathers_day")}));
    QCOMPARE(hitIds(QDate(2026, 2, 14)), QStringList({QStringLiteral("valentine")}));
    QCOMPARE(hitIds(QDate(2026, 10, 1)), QStringList({QStringLiteral("guoqingjie")}));
    QCOMPARE(hitIds(QDate(2026, 3, 3)), QStringList({QStringLiteral("yuanxiao")}));
    QCOMPARE(hitIds(QDate(2026, 5, 10)), QStringList({QStringLiteral("mothers_day")}));
    QVERIFY(hitIds(QDate(2026, 3, 3)).size() == 1);

    // 类别开关：关掉西方后 2026-04-05 只剩清明
    pet::FestivalConfig noWest = cfg;
    noWest.west = false;
    QStringList noWestIds;
    for (const pet::Festival *festival : pet::festivalsOn(QDate(2026, 4, 5), noWest))
        noWestIds.append(festival->id);
    QCOMPARE(noWestIds, QStringList({QStringLiteral("qingming")}));
    pet::FestivalConfig noCn = cfg;
    noCn.cn = false;
    noCn.solarTerms = false;
    QCOMPARE(pet::festivalsOn(QDate(2026, 2, 17), noCn).size(), 0);
    QVERIFY(pet::buildFestivalText(QDate(2026, 2, 17), noCn).isEmpty());

    QCOMPARE(pet::buildFestivalText(QDate(2026, 2, 17), cfg),
             QStringLiteral("今天是春节。对此欢终宴，倾壶待曙光。"));
    QCOMPARE(pet::buildFestivalText(QDate(2026, 4, 5), cfg),
             QStringLiteral("今天是清明节、复活节。借问酒家何处有？牧童遥指杏花村。"));
    QCOMPARE(pet::buildFestivalText(QDate(2026, 2, 14), cfg),
             QStringLiteral("今天是情人节。Don't you dare go Hollow."));
    pet::FestivalConfig noQuote = cfg;
    noQuote.showQuote = false;
    QCOMPARE(pet::buildFestivalText(QDate(2026, 2, 17), noQuote), QStringLiteral("今天是春节。"));

    // 文案池：中国 5 条、西方 14 条（公有领域 + 电影 + 游戏 + 歌曲）；自定义追加在后
    const pet::Festival *chunjie = pet::festivalById(QStringLiteral("chunjie"));
    const pet::Festival *valentine = pet::festivalById(QStringLiteral("valentine"));
    QVERIFY(chunjie != nullptr && valentine != nullptr);
    QCOMPARE(pet::festivalQuotePool(*chunjie, cfg).size(), 5);
    QCOMPARE(pet::festivalQuotePool(*valentine, cfg).size(), 14);
    QCOMPARE(pet::pickFestivalQuote(*chunjie, QDate(2026, 2, 17), 0, cfg),
             QStringLiteral("对此欢终宴，倾壶待曙光。"));
    QCOMPARE(pet::pickFestivalQuote(*chunjie, QDate(2026, 2, 17), 1, cfg),
             QStringLiteral("千门万户曈曈日，总把新桃换旧符。"));
    pet::FestivalConfig custom = cfg;
    custom.customQuotesCn = QStringList({QStringLiteral("自定义一")});
    const QStringList customPool = pet::festivalQuotePool(*chunjie, custom);
    QCOMPARE(customPool.size(), 6);
    QCOMPARE(customPool.last(), QStringLiteral("自定义一"));

    // 提醒时间
    for (int count = 1; count <= 6; ++count) {
        pet::FestivalConfig c = cfg;
        c.count = count;
        const QStringList times = pet::festivalReminderTimes(c);
        QCOMPARE(times.size(), count);
    }
    pet::FestivalConfig c1 = cfg;
    c1.count = 1;
    QCOMPARE(pet::festivalReminderTimes(c1), QStringList({QStringLiteral("09:00")}));
    pet::FestivalConfig c3 = cfg;
    c3.count = 3;
    QCOMPARE(pet::festivalReminderTimes(c3),
             QStringList({QStringLiteral("09:00"), QStringLiteral("15:00"), QStringLiteral("21:00")}));
    pet::FestivalConfig c6 = cfg;
    c6.count = 6;
    QCOMPARE(pet::festivalReminderTimes(c6),
             QStringList({QStringLiteral("09:00"), QStringLiteral("11:24"), QStringLiteral("13:48"),
                          QStringLiteral("16:12"), QStringLiteral("18:36"), QStringLiteral("21:00")}));
    pet::FestivalConfig customTimes = cfg;
    customTimes.mode = QStringLiteral("custom");
    customTimes.times = pet::cleanCustomTimes(QStringLiteral("9:00,20:00"));
    QCOMPARE(pet::festivalReminderTimes(customTimes),
             QStringList({QStringLiteral("09:00"), QStringLiteral("20:00")}));
    customTimes.times.clear();
    QCOMPARE(pet::festivalReminderTimes(customTimes), QStringList({QStringLiteral("09:00")}));

    // 槽位
    QCOMPARE(pet::festivalReminderSlot(QDateTime(QDate(2026, 2, 17), QTime(9, 0)), cfg),
             QStringLiteral("2026-02-17T09:00"));
    QVERIFY(pet::festivalReminderSlot(QDateTime(QDate(2026, 2, 17), QTime(9, 1)), cfg).isEmpty());
    QVERIFY(pet::festivalReminderSlot(QDateTime(QDate(2026, 3, 10), QTime(9, 0)), cfg).isEmpty());
    QVERIFY(pet::festivalStartupSlot(QDateTime(QDate(2026, 2, 17), QTime(8, 59)), cfg).isEmpty());
    QCOMPARE(pet::festivalStartupSlot(QDateTime(QDate(2026, 2, 17), QTime(9, 0)), cfg),
             QStringLiteral("2026-02-17#startup"));
    QCOMPARE(pet::festivalStartupSlot(QDateTime(QDate(2026, 2, 17), QTime(12, 0)), cfg),
             QStringLiteral("2026-02-17#startup"));
    QVERIFY(pet::festivalStartupSlot(QDateTime(QDate(2026, 3, 10), QTime(12, 0)), cfg).isEmpty());
    QCOMPARE(pet::noFestivalText(), QStringLiteral("今天没有特别的节日或节气。"));
    QCOMPARE(pet::cleanFestivalMode(QStringLiteral("bogus")), QStringLiteral("times"));
}

void TestM3c1::divinationDeterministicNoRepeat() {
    QCOMPARE(pet::divinationQuotes().size(), 48);
    QCOMPARE(pet::divinationTiers(),
             QStringList({QStringLiteral("上上"), QStringLiteral("上"), QStringLiteral("中平"),
                          QStringLiteral("下")}));
    const QHash<QString, double> probs = pet::divinationTierProbabilities();
    QVERIFY(qAbs(probs.value(QStringLiteral("上上")) - 0.04) < 1e-9);
    QVERIFY(qAbs(probs.value(QStringLiteral("上")) - 0.18) < 1e-9);
    QVERIFY(qAbs(probs.value(QStringLiteral("中平")) - 0.56) < 1e-9);
    QVERIFY(qAbs(probs.value(QStringLiteral("下")) - 0.22) < 1e-9);

    const pet::DivinationQuote &q = pet::drawDivinationForDay(QDate(2026, 1, 1), {});
    QCOMPARE(q.id, 37);
    QCOMPARE(q.tier, QStringLiteral("中平"));
    QCOMPARE(q.title, QStringLiteral("朝三暮四"));
    QCOMPARE(pet::drawDivinationForDay(QDate(2026, 1, 1), {}).id, 37);
    QCOMPARE(pet::drawDivinationForDay(QDate(2026, 1, 1), QSet<int>{37}).id, 32);
    QVERIFY(pet::divinationQuoteById(37) != nullptr);
    QCOMPARE(pet::divinationQuoteById(37)->title, q.title);
    QVERIFY(pet::divinationQuoteById(0) == nullptr);
    QVERIFY(pet::divinationQuoteById(999) == nullptr);

    const QList<int> expected = {37, 20, 35, 48, 31, 34, 43, 5, 16, 8};
    for (int i = 0; i < expected.size(); ++i) {
        const QDate day = QDate(2026, 1, 1).addDays(i);
        const pet::DivinationQuote &draw = pet::drawDivinationForDay(day, {});
        QCOMPARE(draw.id, expected.at(i));
    }
    // 已抽过 37 后：2026-01-01 重抽得 32、2026-01-02 得 36（对齐旧 Python）
    QCOMPARE(pet::drawDivinationForDay(QDate(2026, 1, 2), QSet<int>{37}).id, 36);

    // 一轮 48 天不重复
    QSet<int> seen;
    QList<int> drawnIds;
    for (int i = 0; i < 48; ++i) {
        const QDate day = QDate(2026, 1, 1).addDays(i);
        QSet<int> exclude;
        for (int id : drawnIds)
            exclude.insert(id);
        const pet::DivinationQuote &draw = pet::drawDivinationForDay(day, exclude);
        QVERIFY(!seen.contains(draw.id));
        seen.insert(draw.id);
        drawnIds.append(draw.id);
    }
    QCOMPARE(seen.size(), 48);
    // 全部抽过：调用方清空后从池中重抽，仍返回有效签
    const pet::DivinationQuote &again = pet::drawDivinationForDay(QDate(2026, 1, 1), seen);
    QVERIFY(again.id >= 1 && again.id <= 48);

    QCOMPARE(pet::splitmix64(1), 10451216379200822465ULL);
    QCOMPARE(pet::divinationSeedForDay(QDate(2026, 1, 1)), 3759583562122738536ULL);

    const QStringList bubble = pet::divinationBubbleLines(q);
    QCOMPARE(bubble.size(), 2);
    QCOMPARE(bubble.at(0), QStringLiteral("〔中平〕朝三暮四"));
    QCOMPARE(bubble.at(1), QStringLiteral("今天改来改去，只会白忙。定下来就别再动。"));
    const QStringList card = pet::divinationCardLines(q);
    QCOMPARE(card.size(), 6);
    QCOMPARE(card.at(0), QStringLiteral("〔中平〕朝三暮四"));
    QCOMPARE(card.at(1), QStringLiteral("主意一日换三遍"));
    QCOMPARE(card.at(2), QStringLiteral("到头什么都没成"));
    QCOMPARE(card.at(3), QStringLiteral("变来变去非灵活"));
    QCOMPARE(card.at(4), QStringLiteral("其实是没想清楚"));
    QCOMPARE(card.at(5), QStringLiteral("解签：今天改来改去，只会白忙。定下来就别再动。"));
    QCOMPARE(pet::divinationSpeechText(q),
             QStringLiteral("今日中平签，朝三暮四。签文：主意一日换三遍，到头什么都没成。变来变去非灵活，"
                            "其实是没想清楚。解签：今天改来改去，只会白忙。定下来就别再动。"));
    QCOMPARE(pet::divinationWaitingText(), QStringLiteral("抽签中..."));
    QCOMPARE(pet::divinationHintText(), QStringLiteral("今日的签还没看 · 右键点「抽支签」"));

    const QJsonObject dirty{
        {QStringLiteral("date"), QStringLiteral("2026-01-01")},
        {QStringLiteral("quote_id"), 37},
        {QStringLiteral("hint_date"), QStringLiteral("bad")},
        {QStringLiteral("drawn"), QJsonArray{1, 2, QStringLiteral("x"), -1, 0}},
    };
    const pet::DivinationState state = pet::cleanDivinationState(dirty);
    QCOMPARE(state.date, QStringLiteral("2026-01-01"));
    QCOMPARE(state.quoteId, 37);
    QVERIFY(state.hintDate.isEmpty());
    QVERIFY(state.drawn == QList<int>({1, 2}));
    const QJsonObject round = pet::divinationStateToJson(state);
    QCOMPARE(round.value(QStringLiteral("quote_id")).toInt(), 37);
    QCOMPARE(round.value(QStringLiteral("drawn")).toArray().size(), 2);
    QVERIFY(pet::cleanDivinationState(QJsonObject{{QStringLiteral("date"), QStringLiteral("nope")}})
                .date.isEmpty());
}

void TestM3c1::configRoundTripAndDefaults() {
    const pet::Config defaults = pet::Config::defaults();
    QCOMPARE(defaults.chimeEnabled, false);
    QCOMPARE(defaults.chimeSchedule, QStringLiteral("hourly"));
    QCOMPARE(defaults.chimeVolume, 80);
    QCOMPARE(defaults.chimeShowBubble, true);
    QCOMPARE(defaults.chimeShowQuote, true);
    QCOMPARE(defaults.festivalReminderEnabled, false);
    QCOMPARE(defaults.festivalReminderCn, true);
    QCOMPARE(defaults.festivalReminderSolarTerms, true);
    QCOMPARE(defaults.festivalReminderWest, true);
    QCOMPARE(defaults.festivalReminderMode, QStringLiteral("times"));
    QCOMPARE(defaults.festivalReminderCount, 2);
    QCOMPARE(defaults.festivalReminderTimes, QStringLiteral("09:00"));
    QCOMPARE(defaults.festivalReminderShowQuote, true);
    QCOMPARE(defaults.festivalReminderSpeak, false);
    QCOMPARE(defaults.divinationEnabled, true);
    QCOMPARE(defaults.divinationSpeak, false);
    QCOMPARE(defaults.divinationHint, true);
    QVERIFY(defaults.divinationState.isEmpty());

    const QJsonObject json = defaults.toJson();
    QCOMPARE(json.value(QStringLiteral("voice_chime_enabled")).toBool(true), false);
    QCOMPARE(json.value(QStringLiteral("voice_chime_schedule")).toString(),
             QStringLiteral("hourly"));
    QCOMPARE(json.value(QStringLiteral("voice_chime_volume")).toInt(), 80);
    QCOMPARE(json.value(QStringLiteral("festival_reminder_count")).toInt(), 2);
    QCOMPARE(json.value(QStringLiteral("divination_enabled")).toBool(false), true);
    QVERIFY(json.value(QStringLiteral("divination_state")).isObject());

    const QJsonObject dirty{
        {QStringLiteral("voice_chime_enabled"), true},
        {QStringLiteral("voice_chime_schedule"), QStringLiteral("custom")},
        {QStringLiteral("voice_chime_custom_times"), QStringLiteral("9:00,12:30")},
        {QStringLiteral("voice_chime_volume"), 150},
        {QStringLiteral("voice_chime_show_bubble"), false},
        {QStringLiteral("voice_chime_show_quote"), false},
        {QStringLiteral("festival_reminder_enabled"), true},
        {QStringLiteral("festival_reminder_cn"), false},
        {QStringLiteral("festival_reminder_solar_terms"), false},
        {QStringLiteral("festival_reminder_west"), false},
        {QStringLiteral("festival_reminder_mode"), QStringLiteral("custom")},
        {QStringLiteral("festival_reminder_count"), 99},
        {QStringLiteral("festival_reminder_times"), QStringLiteral("09:00,20:00")},
        {QStringLiteral("festival_reminder_show_quote"), false},
        {QStringLiteral("festival_reminder_speak"), true},
        {QStringLiteral("festival_custom_quotes_cn"), QStringLiteral("甲\n乙")},
        {QStringLiteral("festival_custom_quotes_west"), QStringLiteral("丙")},
        {QStringLiteral("divination_enabled"), false},
        {QStringLiteral("divination_speak"), true},
        {QStringLiteral("divination_hint"), false},
        {QStringLiteral("divination_state"),
         QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-01-01")},
                     {QStringLiteral("quote_id"), 37}}},
    };
    const pet::Config parsed = pet::Config::fromJson(dirty);
    QCOMPARE(parsed.chimeEnabled, true);
    QCOMPARE(parsed.chimeSchedule, QStringLiteral("custom"));
    QCOMPARE(parsed.chimeCustomTimes, QStringLiteral("9:00,12:30"));
    QCOMPARE(parsed.chimeVolume, 100);
    QCOMPARE(parsed.chimeShowBubble, false);
    QCOMPARE(parsed.chimeShowQuote, false);
    QCOMPARE(parsed.festivalReminderEnabled, true);
    QCOMPARE(parsed.festivalReminderCn, false);
    QCOMPARE(parsed.festivalReminderSolarTerms, false);
    QCOMPARE(parsed.festivalReminderWest, false);
    QCOMPARE(parsed.festivalReminderMode, QStringLiteral("custom"));
    QCOMPARE(parsed.festivalReminderCount, 6);
    QCOMPARE(parsed.festivalReminderTimes, QStringLiteral("09:00,20:00"));
    QCOMPARE(parsed.festivalReminderShowQuote, false);
    QCOMPARE(parsed.festivalReminderSpeak, true);
    QCOMPARE(parsed.festivalCustomQuotesCn, QStringLiteral("甲\n乙"));
    QCOMPARE(parsed.festivalCustomQuotesWest, QStringLiteral("丙"));
    QCOMPARE(parsed.divinationEnabled, false);
    QCOMPARE(parsed.divinationSpeak, true);
    QCOMPARE(parsed.divinationHint, false);
    QCOMPARE(parsed.divinationState.value(QStringLiteral("quote_id")).toInt(), 37);

    const pet::Config badTypes = pet::Config::fromJson(QJsonObject{
        {QStringLiteral("voice_chime_enabled"), QStringLiteral("yes")},
        {QStringLiteral("voice_chime_volume"), QStringLiteral("loud")},
        {QStringLiteral("festival_reminder_count"), 0},
        {QStringLiteral("divination_state"), QStringLiteral("nope")},
    });
    QCOMPARE(badTypes.chimeEnabled, false);
    QCOMPARE(badTypes.chimeVolume, 80);
    QCOMPARE(badTypes.festivalReminderCount, 1);
    QVERIFY(badTypes.divinationState.isEmpty());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    pet::ConfigStore store(dir.path());
    QVERIFY(store.load());
    store.config().chimeEnabled = true;
    store.config().chimeSchedule = QStringLiteral("every_15");
    store.config().festivalReminderEnabled = true;
    store.config().festivalReminderCount = 4;
    store.config().divinationState = QJsonObject{{QStringLiteral("quote_id"), 37}};
    QVERIFY(store.save());
    pet::ConfigStore reloaded(dir.path());
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.config().chimeEnabled, true);
    QCOMPARE(reloaded.config().chimeSchedule, QStringLiteral("every_15"));
    QCOMPARE(reloaded.config().festivalReminderEnabled, true);
    QCOMPARE(reloaded.config().festivalReminderCount, 4);
    QCOMPARE(reloaded.config().divinationState.value(QStringLiteral("quote_id")).toInt(), 37);
}

void TestM3c1::settingsDialogProactiveFields() {
    pet::Config cfg = pet::Config::defaults();
    cfg.chimeEnabled = true;
    cfg.chimeSchedule = QStringLiteral("every_5");
    cfg.chimeCustomTimes = QStringLiteral("09:00,12:30");
    cfg.chimeShowBubble = false;
    cfg.chimeShowQuote = false;
    cfg.festivalReminderEnabled = true;
    cfg.festivalReminderCn = false;
    cfg.festivalReminderSolarTerms = false;
    cfg.festivalReminderWest = true;
    cfg.festivalReminderMode = QStringLiteral("custom");
    cfg.festivalReminderCount = 4;
    cfg.festivalReminderTimes = QStringLiteral("10:00,20:00");
    cfg.festivalReminderShowQuote = false;
    cfg.festivalReminderSpeak = true;
    cfg.divinationEnabled = false;
    cfg.divinationSpeak = true;
    cfg.divinationHint = false;
    cfg.divinationState = QJsonObject{{QStringLiteral("date"), QStringLiteral("2026-01-01")},
                                      {QStringLiteral("quote_id"), 37}};

    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), QString(), cfg);
    QSignalSpy spy(&dialog, &pet::SettingsDialog::settingsApplied);
    dialog.accept();
    QCOMPARE(spy.count(), 1);
    const pet::Config out = spy.at(0).at(0).value<pet::Config>();
    QCOMPARE(out.chimeEnabled, true);
    QCOMPARE(out.chimeSchedule, QStringLiteral("every_5"));
    QCOMPARE(out.chimeCustomTimes, QStringLiteral("09:00,12:30"));
    QCOMPARE(out.chimeShowBubble, false);
    QCOMPARE(out.chimeShowQuote, false);
    QCOMPARE(out.festivalReminderEnabled, true);
    QCOMPARE(out.festivalReminderCn, false);
    QCOMPARE(out.festivalReminderSolarTerms, false);
    QCOMPARE(out.festivalReminderWest, true);
    QCOMPARE(out.festivalReminderMode, QStringLiteral("custom"));
    QCOMPARE(out.festivalReminderCount, 4);
    QCOMPARE(out.festivalReminderTimes, QStringLiteral("10:00,20:00"));
    QCOMPARE(out.festivalReminderShowQuote, false);
    QCOMPARE(out.festivalReminderSpeak, true);
    QCOMPARE(out.divinationEnabled, false);
    QCOMPARE(out.divinationSpeak, true);
    QCOMPARE(out.divinationHint, false);
    QCOMPARE(out.divinationState.value(QStringLiteral("quote_id")).toInt(), 37);
    QCOMPARE(out.edgeTtsVoice, cfg.edgeTtsVoice);
}

void TestM3c1::dshClientProactiveClaim() {
    FakeHttpServer server;
    QVERIFY(server.listen());
    server.handler = [](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/proactive/claim")) {
            if (body.trimmed() != QByteArrayLiteral("{}"))
                return httpResponse(400, "application/json",
                                    QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"bad\",\"message\":\"bad body\"}}"));
            return httpResponse(
                200, "application/json",
                QByteArrayLiteral("{\"ok\":true,\"enabled\":true,\"time\":\"2026-01-01T09:00:00\","
                                  "\"items\":[{\"id\":\"m1\",\"text\":\"  在忙吗？ \",\"createdAt\":1700000000000,"
                                  "\"entry\":\"pet-ai\",\"slotId\":\"slot-1\"},"
                                  "{\"id\":\"m2\",\"text\":\"   \",\"createdAt\":1700000000001,"
                                  "\"entry\":\"pet-ai\",\"slotId\":\"slot-2\"}]}"));
        }
        return httpResponse(404, "application/json", QByteArrayLiteral("{}"));
    };

    pet::DshClient client;
    QVERIFY(!client.claimProactive());  // 未启用：不发请求
    QCOMPARE(server.requests.size(), 0);

    pet::DshConnection conn;
    conn.enabled = true;
    conn.baseUrl = server.baseUrl();
    conn.entry = QStringLiteral("pet-ai");
    client.setConnection(conn);
    bool called = false;
    bool ok = false;
    bool enabled = false;
    QList<pet::ProactiveItem> got;
    QString error;
    connect(&client, &pet::DshClient::proactiveClaimed, this,
            [&](bool callOk, bool callEnabled, const QList<pet::ProactiveItem> &items,
                const QString &callError) {
                called = true;
                ok = callOk;
                enabled = callEnabled;
                got = items;
                error = callError;
            });
    QVERIFY(client.claimProactive());
    QTRY_VERIFY_WITH_TIMEOUT(called, 5000);
    QVERIFY(ok);
    QVERIFY(enabled);
    QVERIFY(error.isEmpty());
    QCOMPARE(got.size(), 1);
    QCOMPARE(got.at(0).id, QStringLiteral("m1"));
    QCOMPARE(got.at(0).text, QStringLiteral("在忙吗？"));
    QCOMPARE(got.at(0).entry, QStringLiteral("pet-ai"));
    QCOMPARE(got.at(0).slotId, QStringLiteral("slot-1"));
    QCOMPARE(got.at(0).createdAt, 1700000000000LL);
    QCOMPARE(server.requests.at(0).second, QStringLiteral("/pet/v1/proactive/claim"));

    // 服务端错误 → 显式失败原因
    server.handler = [](const QString &, const QString &, const QByteArray &) {
        return httpResponse(500, "application/json",
                            QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"boom\",\"message\":\"插件炸了\"}}"));
    };
    called = false;
    QVERIFY(client.claimProactive());
    QTRY_VERIFY_WITH_TIMEOUT(called, 5000);
    QVERIFY(!ok);
    QVERIFY(!error.isEmpty());
    QVERIFY(error.contains(QStringLiteral("插件炸了")));
    QVERIFY(got.isEmpty());
}

void TestM3c1::schedulerChimeAndFestivalSlots() {
    QDateTime fakeNow(QDate(2026, 2, 17), QTime(9, 0));
    pet::ProactiveScheduler scheduler;
    scheduler.setNowProvider([&fakeNow]() { return fakeNow; });
    scheduler.setTickIntervalMs(20);
    QStringList bubbles;
    scheduler.setBubbleHandler([&bubbles](const QString &text, int) { bubbles.append(text); });
    QSignalSpy chimeSpy(&scheduler, &pet::ProactiveScheduler::chimeSpoken);
    QSignalSpy festivalSpy(&scheduler, &pet::ProactiveScheduler::festivalSpoken);

    // 只有报时：同一分钟只报一次；跨到下一个整点再报
    pet::Config cfg = pet::Config::defaults();
    cfg.chimeEnabled = true;
    cfg.chimeSchedule = QStringLiteral("hourly");
    cfg.festivalReminderEnabled = false;
    scheduler.setConfig(cfg);
    scheduler.start();
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.chimeFires(), 1, 1000);
    QTest::qWait(80);
    QCOMPARE(scheduler.chimeFires(), 1);
    QCOMPARE(chimeSpy.count(), 1);
    QCOMPARE(chimeSpy.at(0).at(0).toString(),
             QStringLiteral("现在是上午九点整。人生如逆旅，我亦是行人。"));
    QVERIFY(!bubbles.isEmpty());
    QCOMPARE(bubbles.last(), QStringLiteral("现在上午 09:00。人生如逆旅，我亦是行人。"));

    fakeNow = QDateTime(QDate(2026, 2, 17), QTime(10, 0));
    QTRY_COMPARE_WITH_TIMEOUT(scheduler.chimeFires(), 2, 1000);
    QTest::qWait(80);
    QCOMPARE(scheduler.chimeFires(), 2);
    scheduler.stop();

    // 节日 + 语音：同一分钟报时让位给节日；节日只播一次
    fakeNow = QDateTime(QDate(2026, 2, 17), QTime(9, 0));
    pet::ProactiveScheduler festivalScheduler;
    festivalScheduler.setNowProvider([&fakeNow]() { return fakeNow; });
    festivalScheduler.setTickIntervalMs(20);
    QStringList festBubbles;
    festivalScheduler.setBubbleHandler(
        [&festBubbles](const QString &text, int) { festBubbles.append(text); });
    QSignalSpy festSpy(&festivalScheduler, &pet::ProactiveScheduler::festivalSpoken);
    pet::Config festCfg = pet::Config::defaults();
    festCfg.chimeEnabled = true;
    festCfg.chimeSchedule = QStringLiteral("hourly");
    festCfg.festivalReminderEnabled = true;
    festCfg.festivalReminderSpeak = true;
    festCfg.festivalReminderCount = 2;
    festCfg.festivalReminderMode = QStringLiteral("times");
    festivalScheduler.setConfig(festCfg);
    // 启动补提醒（12:00 已过首个提醒点）→ 立即补一次；本分钟（09:00）槽位一并盖戳
    fakeNow = QDateTime(QDate(2026, 2, 17), QTime(12, 0));
    festivalScheduler.start();
    QTRY_VERIFY_WITH_TIMEOUT(festSpy.count() >= 1, 1000);
    QCOMPARE(festSpy.at(0).at(0).toString(),
             QStringLiteral("今天是春节。对此欢终宴，倾壶待曙光。"));
    const int afterStartup = festivalScheduler.festivalFires();
    QCOMPARE(afterStartup, 1);
    QTest::qWait(80);
    QCOMPARE(festivalScheduler.festivalFires(), 1);
    // 12:00 不是节日提醒点：整点报时照常（一次）
    QTRY_COMPARE_WITH_TIMEOUT(festivalScheduler.chimeFires(), 1, 1000);
    QTest::qWait(80);
    QCOMPARE(festivalScheduler.chimeFires(), 1);

    // 到点 21:00：节日提醒第二次；报时让位（chimeFires 仍为 1）
    fakeNow = QDateTime(QDate(2026, 2, 17), QTime(21, 0));
    QTRY_COMPARE_WITH_TIMEOUT(festivalScheduler.festivalFires(), 2, 1000);
    QTest::qWait(80);
    QCOMPARE(festivalScheduler.festivalFires(), 2);
    QCOMPARE(festivalScheduler.chimeFires(), 1);
    festivalScheduler.stop();

    // 启动时刻恰好落在提醒分钟：只补一次，不在同分钟双播
    fakeNow = QDateTime(QDate(2026, 2, 17), QTime(9, 0));
    pet::ProactiveScheduler startupScheduler;
    startupScheduler.setNowProvider([&fakeNow]() { return fakeNow; });
    startupScheduler.setTickIntervalMs(20);
    startupScheduler.setConfig(festCfg);
    startupScheduler.start();
    QTRY_VERIFY_WITH_TIMEOUT(startupScheduler.festivalFires() >= 1, 1000);
    QTest::qWait(100);
    QCOMPARE(startupScheduler.festivalFires(), 1);
    startupScheduler.stop();

    // 手动入口：无视总开关
    pet::ProactiveScheduler manual;
    manual.setNowProvider([&fakeNow]() { return fakeNow; });
    manual.setConfig(pet::Config::defaults());
    QSignalSpy manualChime(&manual, &pet::ProactiveScheduler::chimeSpoken);
    QSignalSpy manualFest(&manual, &pet::ProactiveScheduler::festivalSpoken);
    manual.sayChimeNow();
    QCOMPARE(manualChime.count(), 1);
    fakeNow = QDateTime(QDate(2026, 3, 10), QTime(12, 0));
    manual.remindFestivalNow();
    QCOMPARE(manualFest.count(), 1);
    QCOMPARE(manualFest.at(0).at(0).toString(), QStringLiteral("今天没有特别的节日或节气。"));
}

void TestM3c1::schedulerDivinationFlow() {
    QDateTime fakeNow(QDate(2026, 1, 1), QTime(12, 0));
    pet::ProactiveScheduler scheduler;
    scheduler.setNowProvider([&fakeNow]() { return fakeNow; });
    scheduler.setDivinationTiming(20, 5, 300);
    QStringList bubbles;
    scheduler.setBubbleHandler([&bubbles](const QString &text, int) { bubbles.append(text); });
    QSignalSpy drawnSpy(&scheduler, &pet::ProactiveScheduler::divinationDrawn);
    QSignalSpy stateSpy(&scheduler, &pet::ProactiveScheduler::divinationStateChanged);

    pet::Config cfg = pet::Config::defaults();
    cfg.divinationEnabled = true;
    cfg.divinationSpeak = false;
    scheduler.setConfig(cfg);

    // 点击提示：当天没看签时一天只提示一次
    QVERIFY(scheduler.hintOnInteraction());
    QVERIFY(!scheduler.hintOnInteraction());
    QCOMPARE(bubbles.size(), 1);
    QCOMPARE(bubbles.at(0), QStringLiteral("今日的签还没看 · 右键点「抽支签」"));
    QCOMPARE(stateSpy.count(), 1);
    QCOMPARE(stateSpy.at(0).at(0).toJsonObject().value(QStringLiteral("hint_date")).toString(),
             QStringLiteral("2026-01-01"));

    // 抽签：先冒「抽签中...」，静 20ms 后揭签
    scheduler.drawDivinationNow();
    QVERIFY(scheduler.divinationRevealing());
    QCOMPARE(bubbles.last(), QStringLiteral("抽签中..."));
    QTRY_VERIFY_WITH_TIMEOUT(drawnSpy.count() == 1, 1000);
    QCOMPARE(drawnSpy.at(0).at(0).toInt(), 37);
    QVERIFY(!scheduler.divinationRevealing());
    QVERIFY(scheduler.lastDivinationQuote() != nullptr);
    QCOMPARE(scheduler.lastDivinationQuote()->id, 37);
    const QString revealed = bubbles.last();
    QVERIFY(revealed.contains(QStringLiteral("〔中平〕朝三暮四")));
    QVERIFY(revealed.contains(QStringLiteral("解签：")));
    QCOMPARE(scheduler.divinationDraws(), 1);
    // 状态已持久化到 config 的 divinationState（经信号发出）
    const QJsonObject saved = stateSpy.last().at(0).toJsonObject();
    QCOMPARE(saved.value(QStringLiteral("date")).toString(), QStringLiteral("2026-01-01"));
    QCOMPARE(saved.value(QStringLiteral("quote_id")).toInt(), 37);
    QCOMPARE(saved.value(QStringLiteral("drawn")).toArray().size(), 1);

    // 当天再抽：同一支签（不换签），但照常重新揭签
    scheduler.drawDivinationNow();
    QTRY_COMPARE_WITH_TIMEOUT(drawnSpy.count(), 2, 1000);
    QCOMPARE(drawnSpy.at(1).at(0).toInt(), 37);
    QCOMPARE(stateSpy.last().at(0).toJsonObject().value(QStringLiteral("drawn")).toArray().size(), 1);
    // 当天已看过签：点击不再提示
    QVERIFY(!scheduler.hintOnInteraction());

    // 跨天：新的一天抽到新签（不同签号）
    fakeNow = QDateTime(QDate(2026, 1, 2), QTime(12, 0));
    scheduler.drawDivinationNow();
    QTRY_COMPARE_WITH_TIMEOUT(drawnSpy.count(), 3, 1000);
    QCOMPARE(drawnSpy.at(2).at(0).toInt(), 36);
    QCOMPARE(stateSpy.last().at(0).toJsonObject().value(QStringLiteral("drawn")).toArray().size(), 2);

    // 关掉每日一签：手动入口也拒绝
    cfg.divinationEnabled = false;
    scheduler.setConfig(cfg);
    scheduler.drawDivinationNow();
    QTest::qWait(60);
    QCOMPARE(scheduler.divinationDraws(), 3);
}

void TestM3c1::schedulerDivinationRespectsQuietDefer() {
    // 4.4.195（旧版 divination/service.py：_bubble → defer_quiet、_speak respect_quiet）：
    // 免打扰期间每日一签的提示/抽签中/揭签气泡全部进暂存、语音静音，状态照常推进。
    QDateTime fakeNow(QDate(2026, 1, 1), QTime(12, 0));
    pet::ProactiveScheduler scheduler;
    scheduler.setNowProvider([&fakeNow]() { return fakeNow; });
    scheduler.setDivinationTiming(10, 5, 200);
    QStringList bubbles;
    scheduler.setBubbleHandler([&bubbles](const QString &text, int) { bubbles.append(text); });
    QStringList deferred;
    bool quiet = true;
    scheduler.setQuietDeferHandler([&deferred, &quiet](const QString &text) {
        if (!quiet)
            return false;
        deferred.append(text);
        return true;
    });
    QSignalSpy drawnSpy(&scheduler, &pet::ProactiveScheduler::divinationDrawn);
    QSignalSpy stateSpy(&scheduler, &pet::ProactiveScheduler::divinationStateChanged);
    pet::Config cfg = pet::Config::defaults();
    cfg.divinationEnabled = true;
    cfg.divinationSpeak = true;
    scheduler.setConfig(cfg);

    // 点击提示：免打扰期间进暂存，hint_date 照常落状态，一天仍只提示一次。
    QVERIFY(scheduler.hintOnInteraction());
    QVERIFY(!scheduler.hintOnInteraction());
    QVERIFY(bubbles.isEmpty());
    QCOMPARE(deferred.size(), 1);
    QCOMPARE(deferred.at(0), QStringLiteral("今日的签还没看 · 右键点「抽支签」"));
    QCOMPARE(stateSpy.last().at(0).toJsonObject().value(QStringLiteral("hint_date")).toString(),
             QStringLiteral("2026-01-01"));

    // 抽签：抽签中/揭签文案进暂存，不冒泡、不排语音（lastSpeechVolume 保持 -1）。
    scheduler.drawDivinationNow();
    QVERIFY(scheduler.divinationRevealing());
    QCOMPARE(bubbles.size(), 0);
    QCOMPARE(deferred.size(), 2);
    QCOMPARE(deferred.at(1), QStringLiteral("抽签中..."));
    QCOMPARE(scheduler.lastSpeechVolume(), -1);
    QTRY_COMPARE_WITH_TIMEOUT(drawnSpy.count(), 1, 1000);
    QCOMPARE(bubbles.size(), 0);
    QCOMPARE(deferred.size(), 3);
    QVERIFY(deferred.at(2).contains(QStringLiteral("〔中平〕朝三暮四")));
    QVERIFY(deferred.at(2).contains(QStringLiteral("解签：")));
    QCOMPARE(scheduler.lastSpeechVolume(), -1);
    QCOMPARE(stateSpy.last().at(0).toJsonObject().value(QStringLiteral("quote_id")).toInt(), 37);
    QVERIFY(scheduler.lastDivinationQuote() != nullptr);

    // 免打扰结束：恢复正常冒泡与语音（跨天再抽一支新签）。
    quiet = false;
    fakeNow = QDateTime(QDate(2026, 1, 2), QTime(12, 0));
    scheduler.drawDivinationNow();
    QTRY_COMPARE_WITH_TIMEOUT(drawnSpy.count(), 2, 1000);
    QVERIFY(bubbles.size() >= 2);
    QCOMPARE(bubbles.first(), QStringLiteral("抽签中..."));
    QVERIFY(bubbles.last().contains(QStringLiteral("解签：")));
    QCOMPARE(scheduler.lastSpeechVolume(), 80);
    QCOMPARE(deferred.size(), 3);  // 恢复后不再暂存
}

void TestM3c1::schedulerProactivePolling() {
    pet::ProactiveScheduler scheduler;
    scheduler.setClaimTiming(30, 120);
    QSignalSpy claimSpy(&scheduler, &pet::ProactiveScheduler::claimRequested);
    QList<pet::ProactiveItem> arrived;
    connect(&scheduler, &pet::ProactiveScheduler::proactiveItemsArrived, this,
            [&arrived](const QList<pet::ProactiveItem> &items) { arrived = items; });

    QVERIFY(!scheduler.claimEnabled());
    scheduler.setClaimEnabled(true);
    QVERIFY(scheduler.claimEnabled());
    QCOMPARE(scheduler.claimIntervalMs(), 120);  // 未知插件状态 → 慢轮询
    scheduler.start();
    QTRY_VERIFY_WITH_TIMEOUT(claimSpy.count() >= 1, 1000);
    scheduler.stop();

    // 成功且 enabled=true → 快轮询；带件 → 发出 proactiveItemsArrived
    scheduler.setClaimEnabled(true);
    scheduler.start();
    QTRY_VERIFY_WITH_TIMEOUT(claimSpy.count() >= 2, 1000);
    pet::ProactiveItem item;
    item.id = QStringLiteral("m1");
    item.text = QStringLiteral("在忙吗？");
    item.entry = QStringLiteral("pet-ai");
    item.slotId = QStringLiteral("slot-1");
    item.createdAt = 1700000000000LL;
    scheduler.onProactiveClaim(true, true, {item}, QString());
    QCOMPARE(scheduler.claimIntervalMs(), 30);
    QCOMPARE(arrived.size(), 1);
    QCOMPARE(arrived.at(0).text, QStringLiteral("在忙吗？"));
    QCOMPARE(arrived.at(0).entry, QStringLiteral("pet-ai"));

    // 失败：指数退避 ×2，封顶 ×20；恢复成功归 1
    scheduler.onProactiveClaim(false, false, {}, QStringLiteral("连不上"));
    QCOMPARE(scheduler.claimIntervalMs(), 30 * 2);
    scheduler.onProactiveClaim(false, false, {}, QStringLiteral("连不上"));
    QCOMPARE(scheduler.claimIntervalMs(), 30 * 4);
    scheduler.onProactiveClaim(false, false, {}, QStringLiteral("连不上"));
    QCOMPARE(scheduler.claimIntervalMs(), 30 * 8);
    scheduler.onProactiveClaim(false, false, {}, QStringLiteral("连不上"));
    QCOMPARE(scheduler.claimIntervalMs(), 30 * 16);
    scheduler.onProactiveClaim(false, false, {}, QStringLiteral("连不上"));
    QCOMPARE(scheduler.claimIntervalMs(), 30 * 20);
    scheduler.onProactiveClaim(false, false, {}, QStringLiteral("连不上"));
    QCOMPARE(scheduler.claimIntervalMs(), 30 * 20);

    // 恢复：归 1，且插件 enabled=false → 慢轮询
    scheduler.onProactiveClaim(true, false, {}, QString());
    QCOMPARE(scheduler.claimIntervalMs(), 120);
    scheduler.onProactiveClaim(true, true, {}, QString());
    QCOMPARE(scheduler.claimIntervalMs(), 30);
    scheduler.stop();

    // 停用取件：定时器停掉、不再发 claimRequested
    scheduler.setClaimEnabled(false);
    QVERIFY(!scheduler.claimEnabled());
    const int before = claimSpy.count();
    QTest::qWait(120);
    QCOMPARE(claimSpy.count(), before);
}

void TestM3c1::voiceChannelIntegration() {
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    const QByteArray wav = makeTestWav(100);
    FakeHttpServer ttsServer;
    ttsServer.handler = [&wav](const QString &method, const QString &path, const QByteArray &) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/tts")) {
            return httpResponse(200, "application/json",
                                QByteArrayLiteral("{\"ok\":true,\"url\":\"/pet/v1/tts/abcdef0123456789.mp3\","
                                                  "\"key\":\"abcdef0123456789\",\"ringName\":\"breeze\"}"));
        }
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/tts/abcdef0123456789.mp3"))
            return httpResponse(200, "audio/mpeg", wav);
        return httpResponse(404, "application/json", QByteArrayLiteral("{}"));
    };
    QVERIFY(ttsServer.listen());

    FakeVoicePlayer player;
    pet::VoiceChannel channel(cacheDir.path(), &player);
    channel.setConnection({true, ttsServer.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QStringList started;
    connect(&channel, &pet::VoiceChannel::speechStarted, this,
            [&started](const QString &text) { started.append(text); });
    QSignalSpy finished(&channel, &pet::VoiceChannel::speechFinished);

    // 报时经真实语音通道念出（气泡 + 语音）
    QDateTime fakeNow(QDate(2026, 1, 1), QTime(9, 0));
    pet::ProactiveScheduler scheduler;
    scheduler.setNowProvider([&fakeNow]() { return fakeNow; });
    scheduler.setVoiceChannel(&channel);
    QStringList bubbles;
    scheduler.setBubbleHandler([&bubbles](const QString &text, int) { bubbles.append(text); });
    pet::Config cfg = pet::Config::defaults();
    cfg.chimeEnabled = true;
    cfg.chimeShowQuote = true;
    scheduler.setConfig(cfg);
    scheduler.sayChimeNow();
    QCOMPARE(bubbles.last(), QStringLiteral("现在上午 09:00。认真摸鱼，好好生活。"));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 1, 10000);
    QCOMPARE(started.size(), 1);
    QCOMPARE(started.at(0), QStringLiteral("现在是上午九点整。认真摸鱼，好好生活。"));
    QVERIFY(channel.isBusy());
    player.completePlayback();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("现在是上午九点整。认真摸鱼，好好生活。"));
    QVERIFY(!channel.isBusy());

    // 通道忙时，新报时只留最新一条待播（后来的覆盖前面的），通道空闲后自动补播
    QVERIFY(channel.speak(QStringLiteral("占着通道。"), QString(), QString(), QStringLiteral("测试")));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 2, 10000);
    scheduler.sayChimeNow();
    fakeNow = QDateTime(QDate(2026, 1, 1), QTime(10, 0));
    scheduler.sayChimeNow();
    QCOMPARE(player.plays, 2);  // 通道忙，没有新播
    player.completePlayback();
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 3, 5000);
    QCOMPARE(started.last(), QStringLiteral("现在是上午十点整。岁月漫长，值得等待。"));
    player.completePlayback();
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 3, 5000);

    // 主动唤醒消息：经 ReplySpeechReader 受「念出回复」开关控制
    bool autoRead = false;
    pet::ReplySpeechReader reader;
    reader.setEnabled([&autoRead]() { return autoRead; });
    reader.setIdle([&channel]() { return !channel.isBusy(); });
    reader.setSpeak([&channel](const QString &sentence, const QString &sessionId,
                               const QString &entry) {
        return channel.speak(sentence, sessionId, entry, QStringLiteral("回复朗读"));
    });
    reader.feed(QStringLiteral("在忙吗？"), QString(), QStringLiteral("pet-ai"));
    QCOMPARE(reader.pending(), 0);
    QTest::qWait(60);
    QCOMPARE(player.plays, 3);

    autoRead = true;
    reader.feed(QStringLiteral("在忙吗？"), QString(), QStringLiteral("pet-ai"));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 4, 5000);
    QCOMPARE(started.last(), QStringLiteral("在忙吗？"));
    player.completePlayback();
    QTRY_VERIFY_WITH_TIMEOUT(!channel.isBusy(), 5000);
    reader.stop();
}

QTEST_MAIN(TestM3c1)
#include "test_m3c1.moc"
