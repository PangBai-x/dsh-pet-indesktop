#pragma once

#include <QDate>
#include <QDateTime>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include "core/Config.h"

namespace pet {

/// 节日提醒纯逻辑（M3c-1）：节日定义表、今日命中判定、文案挑选、提醒时间与槽位。
/// 口径对齐旧 Python `pet/festival/__init__.py` + `data.py`（农历/节气查表见 FestivalCalendar）。
enum class FestivalKind { Solar, Lunar, LunarLast, SolarTerm, Easter, NthWeekday };

struct Festival {
    QString id;
    QString name;
    QStringList categories;  ///< cn / solar_term / west（清明同时带 solar_term 与 cn）
    FestivalKind kind = FestivalKind::Solar;
    int month = 0;        ///< Solar / NthWeekday
    int day = 0;          ///< Solar
    int lunarMonth = 0;   ///< Lunar
    int lunarDay = 0;     ///< Lunar
    int weekday = 0;      ///< NthWeekday：周一=0 … 周日=6
    int nth = 0;          ///< NthWeekday
    QString term;         ///< SolarTerm
};

const QVector<Festival> &festivals();
const Festival *festivalById(const QString &id);

struct FestivalConfig {
    bool enabled = false;
    bool cn = true;
    bool solarTerms = true;
    bool west = true;
    QString mode = QStringLiteral("times");  ///< times（按次数）/ custom（自定义时间点）
    int count = 2;
    QSet<QString> times;
    bool showQuote = true;
    bool speak = false;
    QStringList customQuotesCn;
    QStringList customQuotesWest;
};

constexpr int kFestivalMinCount = 1;
constexpr int kFestivalMaxCount = 6;
constexpr int kFestivalDefaultCount = 2;

/// 手动「今日节日」在当天无任何命中时的提示文案。
QString noFestivalText();
QString cleanFestivalMode(const QString &value);
FestivalConfig festivalConfigFrom(const Config &cfg);

/// 启用类别集合；节日任一类别被启用即启用。
QSet<QString> enabledFestivalCategories(const FestivalConfig &cfg);
bool isFestivalEnabled(const Festival &festival, const FestivalConfig &cfg);
/// 该公历日命中的全部节日/节气（中国节日 → 节气 → 西方节日，同类按名字）。
QVector<const Festival *> festivalsOn(const QDate &day, const FestivalConfig &cfg);
/// 当天提醒时间点（HH:MM，升序去重）。
QStringList festivalReminderTimes(const FestivalConfig &cfg);
/// 该节日生效的文案池（内置 + 用户自定义追加）。
QStringList festivalQuotePool(const Festival &festival, const FestivalConfig &cfg);
/// 确定性挑一句文案（日期序数 + 当天第几次提醒取模）。
QString pickFestivalQuote(const Festival &festival, const QDate &day, int index,
                          const FestivalConfig &cfg);
/// 组装提醒文案（「今天是X、Y。文案」）；无命中返回空串。
QString buildFestivalText(const QDate &day, const FestivalConfig &cfg, int index = 0);
/// 到点提醒的幂等槽位（`YYYY-MM-DDTHH:MM`）；不该提醒时返回空串。
QString festivalReminderSlot(const QDateTime &now, const FestivalConfig &cfg);
/// 启动补提醒槽位（`YYYY-MM-DD#startup`）；当天无节日或未到首个提醒点返回空串。
QString festivalStartupSlot(const QDateTime &now, const FestivalConfig &cfg);

}  // namespace pet
