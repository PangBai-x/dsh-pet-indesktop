#include "core/Festival.h"

#include <QHash>
#include <QRegularExpression>

#include <algorithm>

#include "core/Chime.h"
#include "core/FestivalCalendar.h"
#include "core/ProactiveData.h"

namespace pet {
namespace {

const QString kCatCn = QStringLiteral("cn");
const QString kCatSolarTerm = QStringLiteral("solar_term");
const QString kCatWest = QStringLiteral("west");

constexpr int kWindowStartMinute = 9 * 60;
constexpr int kWindowEndMinute = 21 * 60;

QString fmtMinutes(int minutes) {
    minutes = qBound(0, minutes, 23 * 60 + 59);
    return QStringLiteral("%1:%2")
        .arg(minutes / 60, 2, 10, QLatin1Char('0'))
        .arg(minutes % 60, 2, 10, QLatin1Char('0'));
}

QVector<Festival> buildFestivals() {
    QVector<Festival> out;
    auto addSolar = [&out](const char *id, const char *name, const QStringList &cats, int month,
                           int day) {
        Festival f;
        f.id = QString::fromUtf8(id);
        f.name = QString::fromUtf8(name);
        f.categories = cats;
        f.kind = FestivalKind::Solar;
        f.month = month;
        f.day = day;
        out.append(f);
    };
    auto addLunar = [&out](const char *id, const char *name, int month, int day) {
        Festival f;
        f.id = QString::fromUtf8(id);
        f.name = QString::fromUtf8(name);
        f.categories = {kCatCn};
        f.kind = FestivalKind::Lunar;
        f.lunarMonth = month;
        f.lunarDay = day;
        out.append(f);
    };

    // —— 中国节日（14 项；清明节见下方节气表，带 cn 类别）——
    addSolar("yuandan", "元旦", {kCatCn}, 1, 1);
    addLunar("chunjie", "春节", 1, 1);
    addLunar("yuanxiao", "元宵节", 1, 15);
    addLunar("longtaitou", "龙抬头", 2, 2);
    addSolar("laodongjie", "劳动节", {kCatCn}, 5, 1);
    addLunar("duanwu", "端午节", 5, 5);
    addSolar("ertongjie", "儿童节", {kCatCn}, 6, 1);
    addLunar("qixi", "七夕节", 7, 7);
    addLunar("zhongyuan", "中元节", 7, 15);
    addLunar("zhongqiu", "中秋节", 8, 15);
    addLunar("chongyang", "重阳节", 9, 9);
    addSolar("guoqingjie", "国庆节", {kCatCn}, 10, 1);
    addLunar("labajie", "腊八节", 12, 8);
    {
        Festival f;
        f.id = QStringLiteral("chuxi");
        f.name = QStringLiteral("除夕");
        f.categories = {kCatCn};
        f.kind = FestivalKind::LunarLast;
        out.append(f);
    }

    // —— 24 节气（清明 id/名字用节日口径，并附带 cn 类别）——
    const QStringList &terms = solarTerms();
    for (int i = 0; i < terms.size(); ++i) {
        Festival f;
        const QString &term = terms.at(i);
        if (term == QStringLiteral("清明")) {
            f.id = QStringLiteral("qingming");
            f.name = QStringLiteral("清明节");
            f.categories = {kCatSolarTerm, kCatCn};
        } else {
            f.id = QStringLiteral("term_%1").arg(i, 2, 10, QLatin1Char('0'));
            f.name = term;
            f.categories = {kCatSolarTerm};
        }
        f.kind = FestivalKind::SolarTerm;
        f.term = term;
        out.append(f);
    }

    // —— 西方节日（8 项）——
    addSolar("valentine", "情人节", {kCatWest}, 2, 14);
    addSolar("april_fools", "愚人节", {kCatWest}, 4, 1);
    {
        Festival f;
        f.id = QStringLiteral("easter");
        f.name = QStringLiteral("复活节");
        f.categories = {kCatWest};
        f.kind = FestivalKind::Easter;
        out.append(f);
    }
    {
        Festival f;
        f.id = QStringLiteral("mothers_day");
        f.name = QStringLiteral("母亲节");
        f.categories = {kCatWest};
        f.kind = FestivalKind::NthWeekday;
        f.month = 5;
        f.weekday = 6;
        f.nth = 2;
        out.append(f);
    }
    {
        Festival f;
        f.id = QStringLiteral("fathers_day");
        f.name = QStringLiteral("父亲节");
        f.categories = {kCatWest};
        f.kind = FestivalKind::NthWeekday;
        f.month = 6;
        f.weekday = 6;
        f.nth = 3;
        out.append(f);
    }
    addSolar("halloween", "万圣节", {kCatWest}, 10, 31);
    addSolar("christmas_eve", "平安夜", {kCatWest}, 12, 24);
    addSolar("christmas", "圣诞节", {kCatWest}, 12, 25);
    return out;
}

bool matches(const Festival &festival, const QDate &day) {
    switch (festival.kind) {
    case FestivalKind::Solar:
        return day.month() == festival.month && day.day() == festival.day;
    case FestivalKind::Lunar: {
        const LunarDate lunar = solarToLunar(day);
        if (!lunar.isValid() || lunar.isLeap)
            return false;
        return lunar.month == festival.lunarMonth && lunar.day == festival.lunarDay;
    }
    case FestivalKind::LunarLast:
        return day == newYearEve(day.year());
    case FestivalKind::SolarTerm:
        return solarTermOn(day) == festival.term;
    case FestivalKind::Easter:
        return day == easter(day.year());
    case FestivalKind::NthWeekday:
        return day == nthWeekday(day.year(), festival.month, festival.weekday, festival.nth);
    }
    return false;
}

bool birthdayMatches(const QDate &day, const QString &birthday) {
    if (!day.isValid())
        return false;
    const QString clean = cleanFestivalBirthday(birthday);
    if (clean.isEmpty())
        return false;
    const QStringList parts = clean.split(QLatin1Char('-'));
    return parts.size() == 2 && day.month() == parts.at(0).toInt() &&
           day.day() == parts.at(1).toInt();
}

int categoryRank(const QString &category) {
    if (category == kCatCn)
        return 0;
    if (category == kCatSolarTerm)
        return 1;
    if (category == kCatWest)
        return 2;
    return 99;
}

int festivalRank(const Festival &festival) {
    int best = 99;
    for (const QString &cat : festival.categories)
        best = qMin(best, categoryRank(cat));
    return best;
}

}  // namespace

const QVector<Festival> &festivals() {
    static const QVector<Festival> table = buildFestivals();
    return table;
}

const Festival *festivalById(const QString &id) {
    for (const Festival &festival : festivals()) {
        if (festival.id == id)
            return &festival;
    }
    return nullptr;
}

QString noFestivalText() {
    return QStringLiteral("今天没有特别的节日或节气。");
}

QString cleanFestivalBirthday(const QString &value) {
    QString text = value.trimmed();
    if (text.isEmpty())
        return QString();
    text.replace(QStringLiteral("月"), QStringLiteral("-"));
    text.replace(QStringLiteral("日"), QString());
    text.replace(QStringLiteral("号"), QString());
    text.replace(QLatin1Char('/'), QLatin1Char('-'));
    text.replace(QLatin1Char('.'), QLatin1Char('-'));
    text = text.trimmed();
    int month = 0;
    int day = 0;
    static const QRegularExpression dashed(QStringLiteral("^(\\d{1,2})\\s*-\\s*(\\d{1,2})$"));
    static const QRegularExpression compact(QStringLiteral("^(\\d{2})(\\d{2})$"));
    const QRegularExpressionMatch m = dashed.match(text);
    if (m.hasMatch()) {
        month = m.captured(1).toInt();
        day = m.captured(2).toInt();
    } else {
        const QRegularExpressionMatch m2 = compact.match(text);
        if (!m2.hasMatch())
            return QString();
        month = m2.captured(1).toInt();
        day = m2.captured(2).toInt();
    }
    if (month < 1 || month > 12)
        return QString();
    static const int kDays[] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (day < 1 || day > kDays[month - 1])
        return QString();
    return QStringLiteral("%1-%2")
        .arg(month, 2, 10, QLatin1Char('0'))
        .arg(day, 2, 10, QLatin1Char('0'));
}

QStringList festivalClipKeywords(const QString &festivalName, bool birthday) {
    QStringList keywords;
    const QString name = festivalName.trimmed();
    if (!name.isEmpty()) {
        keywords.append(name);
        if (name.endsWith(QStringLiteral("节")) && name.size() > 2) {
            const QString stem = name.left(name.size() - 1);
            if (!keywords.contains(stem))
                keywords.append(stem);
        }
    }
    if (birthday) {
        for (const QString &word : {QStringLiteral("生日"), QStringLiteral("蛋糕"),
                                   QStringLiteral("长寿面")}) {
            if (!keywords.contains(word))
                keywords.append(word);
        }
    }
    return keywords;
}

QString matchFestivalClip(const QStringList &clipNames, const QString &festivalName,
                          bool birthday) {
    const QStringList keywords = festivalClipKeywords(festivalName, birthday);
    if (keywords.isEmpty())
        return QString();
    for (const QString &clip : clipNames) {
        for (const QString &keyword : keywords) {
            if (clip.contains(keyword))
                return clip;
        }
    }
    return QString();
}

QString cleanFestivalMode(const QString &value) {
    const QString text = value.trimmed();
    return text == QLatin1String("custom") ? text : QStringLiteral("times");
}

FestivalConfig festivalConfigFrom(const Config &cfg) {
    FestivalConfig out;
    out.enabled = cfg.festivalReminderEnabled;
    out.cn = cfg.festivalReminderCn;
    out.solarTerms = cfg.festivalReminderSolarTerms;
    out.west = cfg.festivalReminderWest;
    out.mode = cleanFestivalMode(cfg.festivalReminderMode);
    out.count = qBound(kFestivalMinCount, cfg.festivalReminderCount, kFestivalMaxCount);
    out.times = cleanCustomTimes(cfg.festivalReminderTimes);
    out.showQuote = cfg.festivalReminderShowQuote;
    out.speak = cfg.festivalReminderSpeak;
    out.animation = cfg.festivalReminderAnimation;
    out.birthday = cleanFestivalBirthday(cfg.festivalBirthday);
    out.customQuotesCn = cleanCustomQuotes(cfg.festivalCustomQuotesCn);
    out.customQuotesWest = cleanCustomQuotes(cfg.festivalCustomQuotesWest);
    return out;
}

QSet<QString> enabledFestivalCategories(const FestivalConfig &cfg) {
    QSet<QString> result;
    if (cfg.cn)
        result.insert(kCatCn);
    if (cfg.solarTerms)
        result.insert(kCatSolarTerm);
    if (cfg.west)
        result.insert(kCatWest);
    return result;
}

bool isFestivalEnabled(const Festival &festival, const FestivalConfig &cfg) {
    const QSet<QString> enabled = enabledFestivalCategories(cfg);
    for (const QString &cat : festival.categories) {
        if (enabled.contains(cat))
            return true;
    }
    return false;
}

QVector<const Festival *> festivalsOn(const QDate &day, const FestivalConfig &cfg) {
    QVector<const Festival *> hits;
    if (!day.isValid())
        return hits;
    for (const Festival &festival : festivals()) {
        if (isFestivalEnabled(festival, cfg) && matches(festival, day))
            hits.append(&festival);
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Festival *a, const Festival *b) {
        const int ra = festivalRank(*a);
        const int rb = festivalRank(*b);
        if (ra != rb)
            return ra < rb;
        return a->name < b->name;
    });
    // 生日（M4-T30，旧键 festival_birthday）：动态节日，不受三类开关约束，命中日排最前。
    if (birthdayMatches(day, cfg.birthday)) {
        static const Festival birthdayFestival = []() {
            Festival f;
            f.id = QStringLiteral("birthday");
            f.name = QStringLiteral("你的生日");
            f.kind = FestivalKind::Solar;
            return f;
        }();
        hits.prepend(&birthdayFestival);
    }
    return hits;
}

QStringList festivalReminderTimes(const FestivalConfig &cfg) {
    if (cfg.mode == QLatin1String("custom")) {
        QStringList times = cfg.times.values();
        times.sort();
        if (times.isEmpty())
            return {QStringLiteral("09:00")};
        return times;
    }
    const int count = qBound(kFestivalMinCount, cfg.count, kFestivalMaxCount);
    if (count == 1)
        return {fmtMinutes(kWindowStartMinute)};
    const int span = kWindowEndMinute - kWindowStartMinute;
    QStringList out;
    for (int index = 0; index < count; ++index) {
        const double step = static_cast<double>(span) / static_cast<double>(count - 1);
        out.append(fmtMinutes(static_cast<int>(qRound(kWindowStartMinute + index * step))));
    }
    return out;
}

QStringList festivalQuotePool(const Festival &festival, const FestivalConfig &cfg) {
    const bool westOnly = festival.categories.contains(kCatWest) && !festival.categories.contains(kCatCn) &&
                          !festival.categories.contains(kCatSolarTerm);
    QStringList pool;
    QStringList custom;
    if (westOnly) {
        pool << data::festivalQuotesWest(festival.id) << data::festivalQuotesMovie(festival.id)
             << data::festivalQuotesGame(festival.id) << data::festivalQuotesSong(festival.id);
        custom = cfg.customQuotesWest;
    } else {
        pool = data::festivalQuotes(festival.id);
        custom = cfg.customQuotesCn;
    }
    // 生日的内置祝福（M4-T30）：无专门文案库，给一句默认祝福再追加自定义文案。
    if (pool.isEmpty() && festival.id == QLatin1String("birthday"))
        pool << QStringLiteral("生日快乐！");
    pool << custom;
    return pool;
}

QString pickFestivalQuote(const Festival &festival, const QDate &day, int index,
                          const FestivalConfig &cfg) {
    const QStringList pool = festivalQuotePool(festival, cfg);
    if (pool.isEmpty())
        return QString();
    const qint64 pos = (dayOrdinal(day) + index) % pool.size();
    return pool.at(static_cast<int>(pos));
}

QString buildFestivalText(const QDate &day, const FestivalConfig &cfg, int index) {
    const QVector<const Festival *> hits = festivalsOn(day, cfg);
    if (hits.isEmpty())
        return QString();
    QStringList names;
    for (const Festival *festival : hits)
        names.append(festival->name);
    QString text = QStringLiteral("今天是%1。").arg(names.join(QStringLiteral("、")));
    if (cfg.showQuote) {
        const QString quote = pickFestivalQuote(*hits.first(), day, index, cfg);
        if (!quote.isEmpty())
            text += quote;
    }
    return text;
}

QString festivalReminderSlot(const QDateTime &now, const FestivalConfig &cfg) {
    const QDate day = now.date();
    const QString hhmm = now.toString(QStringLiteral("HH:mm"));
    if (!festivalReminderTimes(cfg).contains(hhmm))
        return QString();
    if (festivalsOn(day, cfg).isEmpty())
        return QString();
    return QStringLiteral("%1T%2").arg(day.toString(Qt::ISODate), hhmm);
}

QString festivalStartupSlot(const QDateTime &now, const FestivalConfig &cfg) {
    const QDate day = now.date();
    if (festivalsOn(day, cfg).isEmpty())
        return QString();
    const QStringList times = festivalReminderTimes(cfg);
    if (times.isEmpty())
        return QString();
    if (now.toString(QStringLiteral("HH:mm")) < times.first())
        return QString();
    return QStringLiteral("%1#startup").arg(day.toString(Qt::ISODate));
}

}  // namespace pet
