#include "core/Chime.h"

#include <QRegularExpression>

#include "core/ProactiveData.h"

namespace pet {
namespace {

constexpr qint64 kMaxCustomQuoteLen = 120;
constexpr quint64 kShuffleMul = 6364136223846793005ULL;
constexpr quint64 kShuffleAdd = 1442695040888963407ULL;
constexpr quint64 kShuffleSalt = 0x9E3779B97F4A7C15ULL;

const char *const kHourCn[12] = {"十二", "一", "二", "三", "四", "五",
                                 "六",   "七", "八", "九", "十", "十一"};

QString periodCn(int hour) {
    if (hour < 5)
        return QStringLiteral("凌晨");
    if (hour < 9)
        return QStringLiteral("早上");
    if (hour < 12)
        return QStringLiteral("上午");
    if (hour == 12)
        return QStringLiteral("中午");
    if (hour < 18)
        return QStringLiteral("下午");
    return QStringLiteral("晚上");
}

}  // namespace

const QStringList &chimeScheduleKeys() {
    static const QStringList keys = {
        QStringLiteral("hourly"),      QStringLiteral("every_30"), QStringLiteral("every_15"),
        QStringLiteral("every_5"),     QStringLiteral("every_minute"), QStringLiteral("custom"),
    };
    return keys;
}

QString chimeScheduleLabel(const QString &key) {
    if (key == QLatin1String("every_30"))
        return QStringLiteral("每 30 分钟");
    if (key == QLatin1String("every_15"))
        return QStringLiteral("每 15 分钟");
    if (key == QLatin1String("every_5"))
        return QStringLiteral("每 5 分钟");
    if (key == QLatin1String("every_minute"))
        return QStringLiteral("每分钟");
    if (key == QLatin1String("custom"))
        return QStringLiteral("自定义时间点");
    return QStringLiteral("整点报时");
}

QString cleanChimeSchedule(const QString &value) {
    const QString text = value.trimmed();
    return chimeScheduleKeys().contains(text) ? text : QStringLiteral("hourly");
}

QSet<QString> cleanCustomTimes(const QString &value) {
    static const QRegularExpression re(QStringLiteral("^([01]?\\d|2[0-3]):([0-5]\\d)$"));
    static const QRegularExpression split(QStringLiteral("[,，;；\\s]+"));
    QSet<QString> times;
    const QStringList parts = value.trimmed().split(split, Qt::SkipEmptyParts);
    for (const QString &raw : parts) {
        const QRegularExpressionMatch match = re.match(raw.trimmed());
        if (match.hasMatch()) {
            times.insert(QStringLiteral("%1:%2")
                             .arg(match.captured(1).toInt(), 2, 10, QLatin1Char('0'))
                             .arg(match.captured(2)));
        }
    }
    return times;
}

QStringList cleanCustomQuotes(const QString &value) {
    static const QRegularExpression ctrl(QStringLiteral("[\\x00-\\x08\\x0b\\x0c\\x0e-\\x1f\\x7f]"));
    QStringList quotes;
    const QStringList lines = value.split(QRegularExpression(QStringLiteral("\\r\\n|\\r|\\n")));
    for (const QString &line : lines) {
        QString text = line;
        text.remove(ctrl);
        text = text.trimmed();
        if (text.isEmpty())
            continue;
        text = text.left(static_cast<int>(kMaxCustomQuoteLen)).trimmed();
        if (!text.isEmpty() && !quotes.contains(text))
            quotes.append(text);
    }
    return quotes;
}

int cleanChimeVolume(int value) {
    return qBound(0, value, 100);
}

int cleanChimeRate(int value) {
    return qBound(-100, value, 100);
}

int cleanChimePitch(int value) {
    return qBound(-50, value, 50);
}

ChimeConfig chimeConfigFrom(const Config &cfg) {
    ChimeConfig out;
    out.enabled = cfg.chimeEnabled;
    out.schedule = cleanChimeSchedule(cfg.chimeSchedule);
    out.customTimes = cleanCustomTimes(cfg.chimeCustomTimes);
    out.volume = cleanChimeVolume(cfg.chimeVolume);
    out.showBubble = cfg.chimeShowBubble;
    out.showQuote = cfg.chimeShowQuote;
    out.customQuotesZh = cleanCustomQuotes(cfg.chimeCustomQuotesZh);
    out.customQuotesEn = cleanCustomQuotes(cfg.chimeCustomQuotesEn);
    out.voice = cfg.edgeTtsVoice.trimmed().isEmpty() ? QStringLiteral("zh-CN-XiaoxiaoNeural")
                                                     : cfg.edgeTtsVoice.trimmed();
    out.rate = cleanChimeRate(cfg.edgeTtsRate);
    out.pitch = cleanChimePitch(cfg.edgeTtsPitch);
    return out;
}

bool isChimeMinute(const QDateTime &now, const ChimeConfig &cfg) {
    const int minute = now.time().minute();
    if (cfg.schedule == QLatin1String("hourly"))
        return minute == 0;
    if (cfg.schedule == QLatin1String("every_30"))
        return minute % 30 == 0;
    if (cfg.schedule == QLatin1String("every_15"))
        return minute % 15 == 0;
    if (cfg.schedule == QLatin1String("every_5"))
        return minute % 5 == 0;
    if (cfg.schedule == QLatin1String("every_minute"))
        return true;
    if (cfg.schedule == QLatin1String("custom")) {
        const QString hhmm = QStringLiteral("%1:%2")
                                 .arg(now.time().hour(), 2, 10, QLatin1Char('0'))
                                 .arg(minute, 2, 10, QLatin1Char('0'));
        return cfg.customTimes.contains(hhmm);
    }
    return false;
}

int nextChimeInSeconds(const QDateTime &now, const ChimeConfig &cfg) {
    const QTime time = now.time();
    if (cfg.schedule == QLatin1String("custom")) {
        QStringList times = cfg.customTimes.values();
        times.sort();
        if (times.isEmpty())
            return 3600 * 24;
        for (const QString &hhmm : times) {
            const QStringList parts = hhmm.split(QLatin1Char(':'));
            const QDateTime candidate(now.date(), QTime(parts.at(0).toInt(), parts.at(1).toInt(), 0));
            if (candidate > now)
                return qMax(1, static_cast<int>(now.secsTo(candidate)));
        }
        const QStringList parts = times.first().split(QLatin1Char(':'));
        const QDateTime tomorrow(now.date().addDays(1),
                                 QTime(parts.at(0).toInt(), parts.at(1).toInt(), 0));
        return qMax(1, static_cast<int>(now.secsTo(tomorrow)));
    }
    if (cfg.schedule == QLatin1String("every_minute"))
        return time.second() > 0 ? 60 - time.second() : 60;
    int step = 60;
    if (cfg.schedule == QLatin1String("every_30"))
        step = 30;
    else if (cfg.schedule == QLatin1String("every_15"))
        step = 15;
    else if (cfg.schedule == QLatin1String("every_5"))
        step = 5;
    const int minute = time.minute();
    const int nextMinute = minute - (minute % step) + step;
    QDateTime base;
    if (nextMinute >= 60) {
        base = QDateTime(now.date(), QTime(time.hour(), 0, 0)).addSecs(3600);
    } else {
        base = QDateTime(now.date(), QTime(time.hour(), nextMinute, 0));
    }
    return qMax(1, static_cast<int>(now.secsTo(base)));
}

QString chimeSlot(const QDateTime &now, const ChimeConfig &cfg) {
    if (!isChimeMinute(now, cfg))
        return QString();
    return QStringLiteral("%1#%2")
        .arg(now.toString(QStringLiteral("yyyy-MM-ddTHH:mm")), cfg.schedule);
}

int chimeIndexInDay(const QDateTime &now, const ChimeConfig &cfg) {
    const int minute = now.time().minute();
    const int hour = now.time().hour();
    if (cfg.schedule == QLatin1String("every_30"))
        return hour * 2 + (minute >= 30 ? 1 : 0);
    if (cfg.schedule == QLatin1String("every_15"))
        return hour * 4 + minute / 15;
    if (cfg.schedule == QLatin1String("every_5"))
        return hour * 12 + minute / 5;
    if (cfg.schedule == QLatin1String("every_minute"))
        return hour * 60 + minute;
    if (cfg.schedule == QLatin1String("custom")) {
        const QString hhmm = QStringLiteral("%1:%2")
                                 .arg(hour, 2, 10, QLatin1Char('0'))
                                 .arg(minute, 2, 10, QLatin1Char('0'));
        int passed = 0;
        for (const QString &item : cfg.customTimes) {
            if (item <= hhmm)
                ++passed;
        }
        return qMax(passed - 1, 0);
    }
    return hour;
}

qint64 dayOrdinal(const QDate &date) {
    if (!date.isValid())
        return 0;
    return QDate(1, 1, 1).daysTo(date) + 1;
}

QStringList quoteDayOrder(const QStringList &pool, qint64 ordinal) {
    QStringList items = pool;
    quint64 state = static_cast<quint64>(ordinal) * kShuffleMul + kShuffleSalt;
    for (int i = items.size() - 1; i > 0; --i) {
        state = state * kShuffleMul + kShuffleAdd;
        const int j = static_cast<int>((state >> 33) % static_cast<quint64>(i + 1));
        items.swapItemsAt(i, j);
    }
    return items;
}

QString pickChimeQuote(const QDateTime &now, const ChimeConfig &cfg) {
    const bool chinese = cfg.voice.toLower().startsWith(QLatin1String("zh"));
    const QStringList custom = chinese ? cfg.customQuotesZh : cfg.customQuotesEn;
    const QStringList pool = custom.isEmpty()
                                 ? (chinese ? data::chimeQuotesZh() : data::chimeQuotesEn())
                                 : custom;
    if (pool.isEmpty())
        return QString();
    const QStringList order = quoteDayOrder(pool, dayOrdinal(now.date()));
    const int index = chimeIndexInDay(now, cfg);
    return order.at(index % order.size());
}

QString buildChimeText(const QDateTime &now) {
    const int hour = now.time().hour();
    const int hour12 = hour % 12 == 0 ? 12 : hour % 12;
    const QString hourCn = QString::fromUtf8(kHourCn[hour12 % 12]);
    const QString period = periodCn(hour);
    if (now.time().minute() == 0)
        return QStringLiteral("现在是%1%2点整").arg(period, hourCn);
    return QStringLiteral("现在%1%2点%3分")
        .arg(period, hourCn)
        .arg(now.time().minute(), 2, 10, QLatin1Char('0'));
}

QString buildChimeBubbleText(const QDateTime &now) {
    const int hour = now.time().hour();
    return QStringLiteral("现在%1 %2:%3")
        .arg(periodCn(hour))
        .arg(hour, 2, 10, QLatin1Char('0'))
        .arg(now.time().minute(), 2, 10, QLatin1Char('0'));
}

QString buildChimeSentence(const QDateTime &now, const ChimeConfig &cfg) {
    const QString text = buildChimeText(now);
    if (!cfg.showQuote)
        return text;
    const QString quote = pickChimeQuote(now, cfg);
    return quote.isEmpty() ? text : QStringLiteral("%1。%2").arg(text, quote);
}

QString buildChimeBubbleSentence(const QDateTime &now, const ChimeConfig &cfg) {
    const QString text = buildChimeBubbleText(now);
    if (!cfg.showQuote)
        return text;
    const QString quote = pickChimeQuote(now, cfg);
    return quote.isEmpty() ? text : QStringLiteral("%1。%2").arg(text, quote);
}

}  // namespace pet
