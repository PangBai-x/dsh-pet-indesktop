#include "core/FestivalCalendar.h"

#include <QtGlobal>

#include "core/FestivalTables.h"

namespace pet {
namespace {

const QStringList &termNames() {
    static const QStringList names = {
        QStringLiteral("小寒"), QStringLiteral("大寒"), QStringLiteral("立春"), QStringLiteral("雨水"),
        QStringLiteral("惊蛰"), QStringLiteral("春分"), QStringLiteral("清明"), QStringLiteral("谷雨"),
        QStringLiteral("立夏"), QStringLiteral("小满"), QStringLiteral("芒种"), QStringLiteral("夏至"),
        QStringLiteral("小暑"), QStringLiteral("大暑"), QStringLiteral("立秋"), QStringLiteral("处暑"),
        QStringLiteral("白露"), QStringLiteral("秋分"), QStringLiteral("寒露"), QStringLiteral("霜降"),
        QStringLiteral("立冬"), QStringLiteral("小雪"), QStringLiteral("大雪"), QStringLiteral("冬至"),
    };
    return names;
}

bool inRange(int year) {
    return year >= tables::kFirstYear && year <= tables::kLastYear;
}

int leapMonthOf(int lunarYear) {
    return static_cast<int>(tables::kLunarYearInfo[lunarYear - tables::kFirstYear] & 0xFu);
}

int monthDaysOf(int lunarYear, int month) {
    const quint32 info = tables::kLunarYearInfo[lunarYear - tables::kFirstYear];
    return ((info >> (4 + (month - 1))) & 1u) != 0 ? 30 : 29;
}

int leapDaysOf(int lunarYear) {
    const quint32 info = tables::kLunarYearInfo[lunarYear - tables::kFirstYear];
    return ((info >> 16) & 1u) != 0 ? 30 : 29;
}

}  // namespace

const QStringList &solarTerms() {
    return termNames();
}

LunarDate solarToLunar(const QDate &day) {
    if (!day.isValid())
        return {};
    const int gregorianYear = day.year();
    if (!inRange(gregorianYear))
        return {};
    int lunarYear = gregorianYear;
    const QDate sf = springFestival(gregorianYear);
    if (!sf.isValid())
        return {};
    if (day < sf)
        lunarYear = gregorianYear - 1;
    if (!inRange(lunarYear))
        return {};
    const QDate lunarNewYear = springFestival(lunarYear);
    if (!lunarNewYear.isValid() || day < lunarNewYear)
        return {};
    int days = static_cast<int>(lunarNewYear.daysTo(day));
    const int leap = leapMonthOf(lunarYear);
    for (int month = 1; month <= 12; ++month) {
        const int len = monthDaysOf(lunarYear, month);
        if (days < len)
            return LunarDate{lunarYear, month, days + 1, false};
        days -= len;
        if (leap == month) {
            const int leapLen = leapDaysOf(lunarYear);
            if (days < leapLen)
                return LunarDate{lunarYear, month, days + 1, true};
            days -= leapLen;
        }
    }
    return {};
}

QDate lunarToSolar(int year, int month, int day, bool isLeap) {
    if (!inRange(year) || month < 1 || month > 12 || day < 1)
        return {};
    const int leap = leapMonthOf(year);
    if (isLeap && leap != month)
        return {};
    QDate cursor = springFestival(year);
    if (!cursor.isValid())
        return {};
    for (int m = 1; m <= 12; ++m) {
        if (m == month && !isLeap) {
            if (day > monthDaysOf(year, m))
                return {};
            return cursor.addDays(day - 1);
        }
        cursor = cursor.addDays(monthDaysOf(year, m));
        if (leap == m) {
            if (m == month && isLeap) {
                if (day > leapDaysOf(year))
                    return {};
                return cursor.addDays(day - 1);
            }
            cursor = cursor.addDays(leapDaysOf(year));
        }
    }
    return {};
}

QString solarTermOn(const QDate &day) {
    if (!day.isValid() || !inRange(day.year()))
        return {};
    const int month = day.month();
    const unsigned char *row = tables::kSolarTermDays[day.year() - tables::kFirstYear];
    for (int i = 0; i < 24; ++i) {
        if (i / 2 + 1 == month && static_cast<int>(row[i]) == day.day())
            return termNames().at(i);
    }
    return {};
}

QDate springFestival(int lunarYear) {
    if (!inRange(lunarYear))
        return {};
    const int code = static_cast<int>(tables::kSpringFestival[lunarYear - tables::kFirstYear]);
    return QDate(lunarYear, code / 32, code % 32);
}

QDate newYearEve(int gregorianYear) {
    const QDate sf = springFestival(gregorianYear);
    return sf.isValid() ? sf.addDays(-1) : QDate();
}

QDate easter(int year) {
    const int a = year % 19;
    const int b = year / 100;
    const int c = year % 100;
    const int d = b / 4;
    const int e = b % 4;
    const int f = (b + 8) / 25;
    const int g = (b - f + 1) / 3;
    const int h = (19 * a + b - d - g + 15) % 30;
    const int i = c / 4;
    const int k = c % 4;
    const int l = (32 + 2 * e + 2 * i - h - k) % 7;
    const int m = (a + 11 * h + 22 * l) / 451;
    const int month = (h + l - 7 * m + 114) / 31;
    const int day = ((h + l - 7 * m + 114) % 31) + 1;
    return QDate(year, month, day);
}

QDate nthWeekday(int year, int month, int weekday, int nth) {
    const QDate first(year, month, 1);
    if (!first.isValid())
        return {};
    const int offset = ((weekday - (first.dayOfWeek() - 1)) % 7 + 7) % 7;
    return first.addDays(offset + 7 * (nth - 1));
}

}  // namespace pet
