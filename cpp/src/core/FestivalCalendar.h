#pragma once

#include <QDate>
#include <QString>
#include <QStringList>

namespace pet {

/// 农历日期（`isLeap` 为真表示闰月，`month` 恒为正数）。
struct LunarDate {
    int year = 0;
    int month = 0;
    int day = 0;
    bool isLeap = false;
    bool isValid() const { return year > 0; }
};

/// 24 节气（公历年内顺序：小寒起、冬至止）。
const QStringList &solarTerms();

/// 公历 → 农历（查表 1900–2100，数据由 lunar-python 生成；越界返回无效）。
LunarDate solarToLunar(const QDate &day);
/// 农历 → 公历（闰月需显式传 isLeap；越界 / 非法日期返回无效 QDate）。
QDate lunarToSolar(int year, int month, int day, bool isLeap = false);
/// 该公历日对应的节气名；不是节气日返回空串。
QString solarTermOn(const QDate &day);
/// 农历某年的正月初一（春节）。
QDate springFestival(int lunarYear);
/// 公历年 G 的除夕（该公历年春节前一天）。
QDate newYearEve(int gregorianYear);
/// 西方复活节（Anonymous Gregorian 算法）。
QDate easter(int year);
/// 某年某月的第 nth 个星期 weekday（周一=0 … 周日=6）。
QDate nthWeekday(int year, int month, int weekday, int nth);

}  // namespace pet
