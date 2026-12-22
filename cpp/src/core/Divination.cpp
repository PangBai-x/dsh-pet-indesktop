#include "core/Divination.h"

#include <QJsonArray>

#include "core/ProactiveData.h"

namespace pet {
namespace {

const char *const kTiers[4] = {"上上", "上", "中平", "下"};
constexpr int kWeights[4] = {4, 18, 56, 22};

QVector<DivinationQuote> buildQuotes() {
    QVector<DivinationQuote> out;
    const QVector<data::RawDivinationQuote> &raw = data::divinationQuotes();
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        DivinationQuote quote;
        quote.id = i + 1;
        quote.tier = raw.at(i).tier;
        quote.title = raw.at(i).title;
        for (int v = 0; v < 4; ++v)
            quote.verses[v] = raw.at(i).verses[v];
        quote.reading = raw.at(i).reading;
        out.append(quote);
    }
    return out;
}

int tierIndex(const QString &tier) {
    for (int i = 0; i < 4; ++i) {
        if (tier == QString::fromUtf8(kTiers[i]))
            return i;
    }
    return -1;
}

QString tierFor(quint64 seed, const QSet<QString> &available) {
    QList<int> tiers;
    for (int i = 0; i < 4; ++i) {
        const QString tier = QString::fromUtf8(kTiers[i]);
        if (available.contains(tier))
            tiers.append(i);
    }
    if (tiers.isEmpty()) {
        for (int i = 0; i < 4; ++i)
            tiers.append(i);
    }
    int total = 0;
    for (int index : tiers)
        total += kWeights[index];
    const int point = static_cast<int>((seed >> 11) % static_cast<quint64>(total));
    int acc = 0;
    for (int index : tiers) {
        acc += kWeights[index];
        if (point < acc)
            return QString::fromUtf8(kTiers[index]);
    }
    return QString::fromUtf8(kTiers[tiers.last()]);
}

const DivinationQuote &pickInTier(const QString &tier, quint64 seed,
                                  const QVector<const DivinationQuote *> &pool) {
    QVector<const DivinationQuote *> candidates;
    for (const DivinationQuote *quote : pool) {
        if (quote->tier == tier)
            candidates.append(quote);
    }
    if (candidates.isEmpty())
        candidates = pool;
    const int index = tierIndex(tier);
    const int idx = static_cast<int>(
        splitmix64(seed ^ static_cast<quint64>(index < 0 ? 0 : index)) %
        static_cast<quint64>(candidates.size()));
    return *candidates.at(idx);
}

}  // namespace

const QVector<DivinationQuote> &divinationQuotes() {
    static const QVector<DivinationQuote> quotes = buildQuotes();
    return quotes;
}

const DivinationQuote *divinationQuoteById(int id) {
    for (const DivinationQuote &quote : divinationQuotes()) {
        if (quote.id == id)
            return &quote;
    }
    return nullptr;
}

const QStringList &divinationTiers() {
    static const QStringList tiers = {QStringLiteral("上上"), QStringLiteral("上"),
                                      QStringLiteral("中平"), QStringLiteral("下")};
    return tiers;
}

QHash<QString, double> divinationTierProbabilities() {
    QHash<QString, double> out;
    for (int i = 0; i < 4; ++i)
        out.insert(QString::fromUtf8(kTiers[i]), kWeights[i] / 100.0);
    return out;
}

quint64 splitmix64(quint64 x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}

quint64 divinationSeedForDay(const QDate &day) {
    const qint64 ordinal = QDate(1, 1, 1).daysTo(day) + 1;
    return splitmix64(static_cast<quint64>(ordinal) * 0x2545F4914F6CDD1DULL);
}

const DivinationQuote &drawDivinationForDay(const QDate &day, const QSet<int> &drawnIds) {
    const QVector<DivinationQuote> &quotes = divinationQuotes();
    QVector<const DivinationQuote *> remaining;
    for (const DivinationQuote &quote : quotes) {
        if (!drawnIds.contains(quote.id))
            remaining.append(&quote);
    }
    if (remaining.isEmpty()) {
        for (const DivinationQuote &quote : quotes)
            remaining.append(&quote);
    }
    const quint64 seed = divinationSeedForDay(day);
    QSet<QString> available;
    for (const DivinationQuote *quote : remaining)
        available.insert(quote->tier);
    const QString tier = tierFor(seed, available);
    return pickInTier(tier, seed, remaining);
}

DivinationConfig divinationConfigFrom(const Config &cfg) {
    DivinationConfig out;
    out.enabled = cfg.divinationEnabled;
    out.speak = cfg.divinationSpeak;
    out.hint = cfg.divinationHint;
    return out;
}

DivinationState cleanDivinationState(const QJsonObject &raw) {
    DivinationState out;
    auto validDate = [](const QString &text) {
        return QDate::fromString(text, Qt::ISODate).isValid();
    };
    const QJsonValue dateValue = raw.value(QStringLiteral("date"));
    if (dateValue.isString() && validDate(dateValue.toString()))
        out.date = dateValue.toString();
    const QJsonValue quoteValue = raw.value(QStringLiteral("quote_id"));
    if (quoteValue.isDouble()) {
        const int id = quoteValue.toInt();
        if (id > 0)
            out.quoteId = id;
    }
    const QJsonValue hintValue = raw.value(QStringLiteral("hint_date"));
    if (hintValue.isString() && validDate(hintValue.toString()))
        out.hintDate = hintValue.toString();
    const QJsonValue drawnValue = raw.value(QStringLiteral("drawn"));
    if (drawnValue.isArray()) {
        for (const QJsonValue &item : drawnValue.toArray()) {
            if (item.isDouble() && item.toInt() > 0)
                out.drawn.append(item.toInt());
        }
    }
    return out;
}

QJsonObject divinationStateToJson(const DivinationState &state) {
    QJsonObject out;
    if (!state.date.isEmpty())
        out.insert(QStringLiteral("date"), state.date);
    if (state.quoteId > 0)
        out.insert(QStringLiteral("quote_id"), state.quoteId);
    if (!state.hintDate.isEmpty())
        out.insert(QStringLiteral("hint_date"), state.hintDate);
    if (!state.drawn.isEmpty()) {
        QJsonArray drawn;
        for (int id : state.drawn)
            drawn.append(id);
        out.insert(QStringLiteral("drawn"), drawn);
    }
    return out;
}

QString divinationWaitingText() {
    return QStringLiteral("抽签中...");
}

QString divinationHintText() {
    return QStringLiteral("今日的签还没看 · 右键点「抽支签」");
}

QStringList divinationBubbleLines(const DivinationQuote &quote) {
    return {QStringLiteral("〔%1〕%2").arg(quote.tier, quote.title), quote.reading};
}

QStringList divinationCardLines(const DivinationQuote &quote) {
    return {QStringLiteral("〔%1〕%2").arg(quote.tier, quote.title), quote.verses[0],
            quote.verses[1], quote.verses[2], quote.verses[3],
            QStringLiteral("解签：%1").arg(quote.reading)};
}

QString divinationSpeechText(const DivinationQuote &quote) {
    const QString upper = QStringLiteral("%1，%2").arg(quote.verses[0], quote.verses[1]);
    const QString lower = QStringLiteral("%1，%2").arg(quote.verses[2], quote.verses[3]);
    return QStringLiteral("今日%1签，%2。签文：%3。%4。解签：%5")
        .arg(quote.tier, quote.title, upper, lower, quote.reading);
}

}  // namespace pet
