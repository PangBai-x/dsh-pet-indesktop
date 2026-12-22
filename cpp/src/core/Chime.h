#pragma once

#include <QDateTime>
#include <QSet>
#include <QString>
#include <QStringList>

#include "core/Config.h"

namespace pet {

/// 语音报时纯逻辑（M3c-1）：配置清洗、调度判定、口播/气泡文本、台词确定性洗牌。
/// 口径对齐旧 Python `pet/voice_chime.py`（零 IO、零 Qt 定时器，可独立单测）。
struct ChimeConfig {
    bool enabled = false;
    QString schedule = QStringLiteral("hourly");  ///< hourly / every_30 / every_15 / every_5 / every_minute / custom
    QSet<QString> customTimes;                    ///< 规范化 HH:MM
    int volume = 80;
    bool showBubble = true;
    bool showQuote = true;
    QStringList customQuotesZh;
    QStringList customQuotesEn;
    QString voice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    int rate = 0;
    int pitch = 0;
};

/// 调度模式键与中文标签（顺序同设置页下拉）。
const QStringList &chimeScheduleKeys();
QString chimeScheduleLabel(const QString &key);

/// 逐项清洗（与旧 Python 同口径；非法回落默认、越界夹取）。
QString cleanChimeSchedule(const QString &value);
QSet<QString> cleanCustomTimes(const QString &value);
QStringList cleanCustomQuotes(const QString &value);
int cleanChimeVolume(int value);
int cleanChimeRate(int value);
int cleanChimePitch(int value);

/// 从 Config 组装（`voice_chime_*` 平铺键；音色/语速/音调取自 `edgeTts*` 同源键）。
ChimeConfig chimeConfigFrom(const Config &cfg);

/// 当前分钟是否命中报时点。
bool isChimeMinute(const QDateTime &now, const ChimeConfig &cfg);
/// 距下一报时点的秒数（1..3600；自定义模式 1..86400）。
int nextChimeInSeconds(const QDateTime &now, const ChimeConfig &cfg);
/// 命中时返回去重槽位 `YYYY-MM-DDTHH:MM#模式`，否则空串。
QString chimeSlot(const QDateTime &now, const ChimeConfig &cfg);
/// 当天第几次报时（0 起，含当前这一次），作为台词游标。
int chimeIndexInDay(const QDateTime &now, const ChimeConfig &cfg);

/// 日期序数（对齐 Python `date.toordinal()`：0001-01-01 = 1）。
qint64 dayOrdinal(const QDate &date);
/// 按日期把台词库确定性洗成当天固定排列（64 位 LCG + Fisher–Yates，跨进程一致）。
QStringList quoteDayOrder(const QStringList &pool, qint64 ordinal);
/// 按「音色语言 + 当天排列 + 日内序号」选一句台词/歌词；无可用库返回空串。
QString pickChimeQuote(const QDateTime &now, const ChimeConfig &cfg);

/// 中文口播文本（「现在是上午九点整」/「现在上午九点05分」）。
QString buildChimeText(const QDateTime &now);
/// 气泡展示文本（阿拉伯数字：「现在下午 15:45」）。
QString buildChimeBubbleText(const QDateTime &now);
/// 完整报时语句（口播 + 台词；`showQuote=false` 时只报时）。
QString buildChimeSentence(const QDateTime &now, const ChimeConfig &cfg);
/// 完整气泡文本（阿拉伯数字报时 + 同一句台词）。
QString buildChimeBubbleSentence(const QDateTime &now, const ChimeConfig &cfg);

}  // namespace pet
