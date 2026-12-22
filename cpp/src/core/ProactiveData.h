#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace pet::data {

/// 语音报时台词库（旧 Python `voice_chime_quotes.py`：中文 120 条 / 英文 96 条）。
const QStringList &chimeQuotesZh();
const QStringList &chimeQuotesEn();

/// 节日文案（旧 Python `pet/festival/quotes_*.py`，按 festival id 取）。
QStringList festivalQuotes(const QString &id);       ///< 中国节日与节气（QUOTES_CN）
QStringList festivalQuotesWest(const QString &id);   ///< 西方公有领域引文（QUOTES_WEST）
QStringList festivalQuotesMovie(const QString &id);  ///< 电影台词（QUOTES_WEST_MOVIE）
QStringList festivalQuotesGame(const QString &id);   ///< 游戏台词（QUOTES_WEST_GAME）
QStringList festivalQuotesSong(const QString &id);   ///< 歌曲歌词（QUOTES_WEST_SONG）

/// 每日一签原始数据（旧 Python `pet/divination/quotes.py`；签号 = 下标 + 1，只许追加）。
struct RawDivinationQuote {
    QString tier;
    QString title;
    QString verses[4];
    QString reading;
};
const QVector<RawDivinationQuote> &divinationQuotes();

}  // namespace pet::data
