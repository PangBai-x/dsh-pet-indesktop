#pragma once

#include <QDate>
#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

#include "core/Config.h"

namespace pet {

/// 每日一签（M3c-1）：抽签引擎（纯逻辑，零随机源）——同一天必得同一支、一轮不重复。
/// 口径对齐旧 Python `pet/divination/__init__.py`。
struct DivinationQuote {
    int id = 0;  ///< 签号 = 签库下标 + 1（只许追加）
    QString tier;
    QString title;
    QString verses[4];
    QString reading;
};

const QVector<DivinationQuote> &divinationQuotes();
const DivinationQuote *divinationQuoteById(int id);
/// 档位（由吉到平）与各档出签概率（权重 上上 4 / 上 18 / 中平 56 / 下 22）。
const QStringList &divinationTiers();
QHash<QString, double> divinationTierProbabilities();

quint64 splitmix64(quint64 x);
quint64 divinationSeedForDay(const QDate &day);
/// 取 `day` 这一天的签；`drawnIds` = 本轮已抽过的签号（一轮走满 48 支后由调用方清空）。
const DivinationQuote &drawDivinationForDay(const QDate &day, const QSet<int> &drawnIds);

struct DivinationConfig {
    bool enabled = false;
    bool speak = false;
    bool hint = true;
};
DivinationConfig divinationConfigFrom(const Config &cfg);

struct DivinationState {
    QString date;
    int quoteId = 0;
    QString hintDate;
    QList<int> drawn;
};
DivinationState cleanDivinationState(const QJsonObject &raw);
QJsonObject divinationStateToJson(const DivinationState &state);

QString divinationWaitingText();  ///< 「抽签中...」
QString divinationHintText();     ///< 「今日的签还没看 · 右键点「抽支签」」
/// 气泡两行：签头（〔档〕签题）+ 解签。
QStringList divinationBubbleLines(const DivinationQuote &quote);
/// 详版：签头 / 四句签诗 / 解签。
QStringList divinationCardLines(const DivinationQuote &quote);
/// 播报文本：「今日X签，签题。签文：上句，下句。下句，下句。解签：……」。
QString divinationSpeechText(const DivinationQuote &quote);

}  // namespace pet
