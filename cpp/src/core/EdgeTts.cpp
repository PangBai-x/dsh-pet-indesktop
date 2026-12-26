#include "core/EdgeTts.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QMap>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QTimer>
#include <QUrl>
#include <QUuid>
#include <QWebSocket>
#include <QtEndian>

#include <array>
#include <utility>

#include "core/DshTts.h"
#include "core/TtsDiagnostics.h"
#include "core/ClientVersion.h"

namespace pet {

namespace {

constexpr int kAttemptTimeoutMs = 12000;
constexpr qsizetype kMaxAudioBytes = 20 * 1024 * 1024;
constexpr int kMinCachedBytes = 256;
constexpr const char *kTrustedClientToken = "6A5AA1D4EAFF4E9FB37E23D68491D6F4";
constexpr const char *kChromiumFullVersion = "143.0.3650.75";
constexpr const char *kSecMsGecVersion = "2-143.0.3650.75";
constexpr const char *kOrigin = "chrome-extension://jdiccldimpdaibmpdkjnbmckianbfold";
constexpr const char *kUserAgent =
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) "
    "Chrome/143.0.0.0 Safari/537.36 Edg/143.0.0.0";
constexpr const char *kDefaultVoice = "zh-CN-XiaoxiaoNeural";

// ---- Sec-MS-GEC v2：逐行移植自 edge_tts/drm.py（改造 SHA-256 + CS64）----

constexpr quint32 kShaInitial[8] = {
    0x6A09E667u, 0xBB67AE85u, 0x3C6EF372u, 0xA54FF53Au,
    0x510E527Fu, 0x9B05688Cu, 0x1F83D9ABu, 0x5BE0CD19u,
};
constexpr std::array<quint32, 8> kShaState = {
    0xFD9FBEA2u, 0x91243CE7u, 0xBE499094u, 0xCD2E1E0Au,
    0x6C006F49u, 0x04BD35ABu, 0xFEB0A7E4u, 0x03EFFBD2u,
};
constexpr quint32 kShaSchedule[14] = {
    0xEB24BF9Eu, 0x1558691Fu, 0xA0C09EE2u, 0x0CFA32BAu, 0xA622EE8Cu,
    0xD1DD9491u, 0xC0DD25A0u, 0xF9E70AB6u, 0xF0C31573u, 0x7058CE4Eu,
    0x7188E606u, 0x00E5AB33u, 0xD258B060u, 0x72766564u,
};
constexpr quint32 kShaRoundConstants[64] = {
    0x428A2F98u, 0x71374491u, 0xB5C0FBCFu, 0xE9B5DBA5u, 0x3956C25Bu, 0x59F111F1u, 0x923F82A4u,
    0xAB1C5ED5u, 0xD807AA98u, 0x12835B01u, 0x243185BEu, 0x550C7DC3u, 0x72BE5D74u, 0x80DEB1FEu,
    0x9BDC06A7u, 0xC19BF174u, 0xE49B69C1u, 0xEFBE4786u, 0x0FC19DC6u, 0x240CA1CCu, 0x2DE92C6Fu,
    0x4A7484AAu, 0x5CB0A9DCu, 0x76F988DAu, 0x983E5152u, 0xA831C66Du, 0xB00327C8u, 0xBF597FC7u,
    0xC6E00BF3u, 0xD5A79147u, 0x06CA6351u, 0x14292967u, 0x27B70A85u, 0x2E1B2138u, 0x4D2C6DFCu,
    0x53380D13u, 0x650A7354u, 0x766A0ABBu, 0x81C2C92Eu, 0x92722C85u, 0xA2BFE8A1u, 0xA81A664Bu,
    0xC24B8B70u, 0xC76C51A3u, 0xD192E819u, 0xD6990624u, 0xF40E3585u, 0x106AA070u, 0x19A4C116u,
    0x1E376C08u, 0x2748774Cu, 0x34B0BCB5u, 0x391C0CB3u, 0x4ED8AA4Au, 0x5B9CCA4Fu, 0x682E6FF3u,
    0x748F82EEu, 0x78A5636Fu, 0x84C87814u, 0x8CC70208u, 0x90BEFFFAu, 0xA4506CEBu, 0xBEF9A3F7u,
    0xC67178F2u,
};
constexpr quint32 kShaAdjustment = 0xC9DC06A7u;
constexpr quint32 kShaSigma0Adjustment = 0x059C0B80u;
constexpr quint32 kShaSigma1Adjustment = 0x000B92C0u;

constexpr quint32 kCs64Coefficients[14][2] = {
    {0xE82E91B1u, 0xB32700D0u}, {0x44DE24C6u, 0x88DFF51Du}, {0x3BEB65BCu, 0x29514038u},
    {0xC89C5933u, 0xB328CBDFu}, {0x8D1EC211u, 0xD405B4D5u}, {0x314EF5D5u, 0x26E55F3Cu},
    {0xE92491B1u, 0x607801C6u}, {0xF0A5B9D5u, 0x82B2C1FBu}, {0x06064CF3u, 0xFA51A3DAu},
    {0xDA79FA60u, 0x207CC464u}, {0xBED20560u, 0x3C3C74F3u}, {0x89F9C9F8u, 0xD2D14B61u},
    {0x35FA38C6u, 0xBB04A2C1u}, {0xCB49E3C6u, 0xC5626167u},
};
constexpr quint32 kCs64Factor = 0x82893933u;
constexpr quint32 kCs64Adjustment0 = 0xF2F90B1Au;
constexpr quint32 kCs64Adjustment1 = 0x0B1A0000u;

inline quint32 rol16(quint32 value) { return (value << 16) | (value >> 16); }
inline quint32 bigSigma0(quint32 v) { return (v >> 2) ^ (v << 30) ^ (v >> 13) ^ (v << 19) ^ (v >> 22) ^ (v << 10); }
inline quint32 bigSigma1(quint32 v) { return (v >> 6) ^ (v << 26) ^ (v >> 11) ^ (v << 21) ^ (v >> 25) ^ (v << 7); }
inline quint32 smallSigma0(quint32 v) { return (v >> 7) ^ (v << 25) ^ (v >> 18) ^ (v << 14) ^ (v >> 3); }
inline quint32 smallSigma1(quint32 v) { return (v >> 17) ^ (v << 15) ^ (v >> 19) ^ (v << 13) ^ (v >> 10); }

void expandSchedule(std::array<quint32, 64> &words, int firstWord) {
    for (int i = firstWord; i < 64; ++i)
        words[static_cast<size_t>(i)] = smallSigma1(words[static_cast<size_t>(i - 2)]) +
                                        words[static_cast<size_t>(i - 7)] +
                                        smallSigma0(words[static_cast<size_t>(i - 15)]) +
                                        words[static_cast<size_t>(i - 16)];
}

std::array<quint32, 8> sha256Rounds(const std::array<quint32, 8> &state,
                                    const std::array<quint32, 64> &words, int firstRound) {
    quint32 a = state[0], b = state[1], c = state[2], d = state[3];
    quint32 e = state[4], f = state[5], g = state[6], h = state[7];
    for (int i = firstRound; i < 64; ++i) {
        const quint32 k = (firstRound == 14 && i == 14) ? kShaAdjustment
                                                        : kShaRoundConstants[i];
        const quint32 t1 = h + bigSigma1(e) + (g ^ (e & (f ^ g))) + k + words[static_cast<size_t>(i)];
        const quint32 t2 = bigSigma0(a) + ((a & b) | (c & (a | b)));
        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    return {a, b, c, d, e, f, g, h};
}

std::array<quint32, 8> sha256Init(const QByteArray &prefix) {
    std::array<quint32, 64> words{};
    const uchar *p = reinterpret_cast<const uchar *>(prefix.constData());
    words[14] = (quint32(p[0]) << 16) | (quint32(p[1]) << 8) | quint32(p[2]);
    words[15] = (quint32(p[3]) << 24) | (quint32(p[4]) << 16) | (quint32(p[5]) << 8) | quint32(p[6]);
    for (int i = 16; i < 30; ++i) {
        quint32 value = kShaSchedule[static_cast<size_t>(i - 16)];
        if (i == 16)
            value += smallSigma1(words[static_cast<size_t>(i - 2)]) ^ kShaSigma1Adjustment;
        else
            value += smallSigma1(words[static_cast<size_t>(i - 2)]);
        if (i - 7 >= 14)
            value += words[static_cast<size_t>(i - 7)];
        if (i - 15 >= 14) {
            if (i == 29)
                value += smallSigma0(words[static_cast<size_t>(i - 15)]) ^ kShaSigma0Adjustment;
            else
                value += smallSigma0(words[static_cast<size_t>(i - 15)]);
        }
        words[static_cast<size_t>(i)] = value;
    }
    words[30] = smallSigma1(words[28]) + words[23] + smallSigma0(words[15]) + words[14] +
                kShaAdjustment - kShaRoundConstants[14];
    expandSchedule(words, 31);
    const std::array<quint32, 8> working = sha256Rounds(kShaState, words, 14);
    std::array<quint32, 8> result{};
    for (size_t i = 0; i < 8; ++i)
        result[i] = kShaInitial[i] + working[i];
    return result;
}

QByteArray sha256Digest(const QByteArray &data) {
    // 调用方保证 data.size() >= 7。
    const int length = 57 + static_cast<int>(data.size());
    QByteArray padded = data.mid(7);
    padded.append('\x80');
    const int zeroCount = ((55 - length) % 64 + 64) % 64;
    padded.append(QByteArray(zeroCount, '\0'));
    const quint64 bits = static_cast<quint64>(length) * 8u;
    for (int shift = 56; shift >= 0; shift -= 8)
        padded.append(static_cast<char>((bits >> shift) & 0xFFu));

    std::array<quint32, 8> state = sha256Init(data.left(7));
    for (int offset = 0; offset + 64 <= padded.size(); offset += 64) {
        std::array<quint32, 64> words{};
        const uchar *block = reinterpret_cast<const uchar *>(padded.constData()) + offset;
        for (int i = 0; i < 16; ++i)
            words[static_cast<size_t>(i)] = qFromBigEndian<quint32>(block + i * 4);
        expandSchedule(words, 16);
        const std::array<quint32, 8> working = sha256Rounds(state, words, 0);
        for (size_t i = 0; i < 8; ++i)
            state[i] += working[i];
    }
    QByteArray digest(32, '\0');
    for (int i = 0; i < 8; ++i)
        qToBigEndian<quint32>(state[static_cast<size_t>(i)],
                              reinterpret_cast<uchar *>(digest.data()) + i * 4);
    return digest;
}

std::pair<quint32, quint32> cs64Digest(const QByteArray &data, const QByteArray &digest) {
    const uchar *d = reinterpret_cast<const uchar *>(digest.constData());
    quint32 keyA = qFromLittleEndian<quint32>(d) | 1u;
    quint32 keyB = qFromLittleEndian<quint32>(d + 4) | 1u;
    const quint32 factors[2] = {keyA * kCs64Factor, keyB * kCs64Factor};

    QList<quint32> terms;
    QList<quint32> offsets;
    terms.reserve(64);
    offsets.reserve(64);
    for (int i = 0; i < 14; ++i) {
        terms.append(kCs64Coefficients[i][0] * factors[i % 2]);
        offsets.append(kCs64Coefficients[i][1]);
    }

    QByteArray buf(1, '\0');
    buf.append(data);
    while (buf.size() % 4 != 0)
        buf.append('\0');
    const int wordCount = static_cast<int>(buf.size() / 4);
    auto appendWord = [&](quint32 word, int index) {
        quint32 term = word * (index % 2 == 0 ? keyA : keyB);
        quint32 offset = rol16(word) * (index % 2 == 0 ? 0xEF0569FBu : 0xC31713DBu);
        if (index == 0) {
            term += kCs64Adjustment0 * factors[0];
            offset += kCs64Adjustment1;
        }
        terms.append(term);
        offsets.append(offset);
    };
    for (int i = 0; i < wordCount; ++i) {
        const quint32 word = qFromLittleEndian<quint32>(
            reinterpret_cast<const uchar *>(buf.constData()) + i * 4);
        appendWord(word, i);
    }
    if (wordCount % 2 != 0)
        appendWord(0, wordCount);

    quint32 swapAcc = 0;
    quint32 swapLast = 0;
    quint32 state = 0;
    quint32 acc = 0;
    for (int index = 0; index + 1 < static_cast<int>(terms.size()); index += 2) {
        const quint32 x = terms.at(index);
        const quint32 y = terms.at(index + 1);
        quint32 t = rol16(offsets.at(index) + x);
        quint32 q = t * 0x76F50F34u;
        swapAcc += rol16(q) * 0xC3EFEA97u + q;
        t = rol16(offsets.at(index + 1) + y);
        q = t * 0x1881CE3Cu;
        swapLast = rol16(q) * 0x35BD1EC9u + q;
        swapAcc = swapAcc + swapLast;

        state = state * keyA + x;
        state = rol16(state) * 0xCF98B111u;
        state = rol16(state) * 0x87085B9Fu;
        state = rol16(state) * 0x12CEB96Du;
        state = rol16(state) * 0x257E1D83u;
        acc += state;
        t = state * keyB + y;
        t = rol16(t) * 0xA27416F5u;
        t = rol16(t) * 0xD38396FFu;
        state = rol16(rol16(t) * 0x7C932B89u) * 0xBFA49F69u;
        acc = acc + state;
    }
    return {swapLast ^ state, swapAcc ^ acc};
}

QString muidHex() {
    const QByteArray bytes = QUuid::createUuid().toRfc4122();
    return QString::fromLatin1(bytes.toHex().toUpper());
}

QMap<QString, QString> parseHeaderLines(const QByteArray &raw) {
    QMap<QString, QString> out;
    const QList<QByteArray> lines = raw.split('\n');
    for (const QByteArray &line : lines) {
        const QByteArray trimmed = line.trimmed();
        const int colon = trimmed.indexOf(':');
        if (colon <= 0)
            continue;
        const QString key = QString::fromLatin1(trimmed.left(colon)).trimmed().toLower();
        const QString value = QString::fromUtf8(trimmed.mid(colon + 1)).trimmed();
        if (!key.isEmpty())
            out.insert(key, value);
    }
    return out;
}

}  // namespace

EdgeTts::EdgeTts(QObject *parent) : QObject(parent) {
    m_attemptTimer = new QTimer(this);
    m_attemptTimer->setSingleShot(true);
    connect(m_attemptTimer, &QTimer::timeout, this, &EdgeTts::onAttemptTimeout);
    m_retryTimer = new QTimer(this);
    m_retryTimer->setSingleShot(true);
    connect(m_retryTimer, &QTimer::timeout, this, &EdgeTts::onRetryTimer);
}

EdgeTts::~EdgeTts() {
    closeSocket();
}

void EdgeTts::setOptions(const EdgeTtsOptions &options) {
    m_options = options;
    m_options.voice = normalizeVoice(options.voice);
    m_options.rate = qBound(-100, options.rate, 100);
    m_options.pitch = qBound(-50, options.pitch, 50);
}

void EdgeTts::setRetryPolicy(int times, int delayMs) {
    m_retryTimes = qMax(1, times);
    m_retryDelayMs = qMax(0, delayMs);
}

QString EdgeTts::defaultVoice() {
    return QString::fromLatin1(kDefaultVoice);
}

QList<QPair<QString, QString>> EdgeTts::voiceOptions() {
    return {
        {QStringLiteral("zh-CN-XiaoxiaoNeural"), QStringLiteral("晓晓（女 · 自然）")},
        {QStringLiteral("zh-CN-XiaoyiNeural"), QStringLiteral("晓伊（女 · 活泼）")},
        {QStringLiteral("zh-CN-YunjianNeural"), QStringLiteral("云健（男 · 浑厚）")},
        {QStringLiteral("zh-CN-YunxiNeural"), QStringLiteral("云希（男 · 阳光）")},
        {QStringLiteral("zh-CN-YunxiaNeural"), QStringLiteral("云夏（男 · 少年）")},
        {QStringLiteral("zh-CN-YunyangNeural"), QStringLiteral("云扬（男 · 新闻播报）")},
        {QStringLiteral("zh-CN-liaoning-XiaobeiNeural"), QStringLiteral("晓北（女 · 东北腔）")},
        {QStringLiteral("zh-CN-shaanxi-XiaoniNeural"), QStringLiteral("晓妮（女 · 陕西腔）")},
        {QStringLiteral("zh-TW-HsiaoChenNeural"), QStringLiteral("曉臻（女 · 台灣腔）")},
        {QStringLiteral("zh-TW-HsiaoYuNeural"), QStringLiteral("曉雨（女 · 台灣腔）")},
        {QStringLiteral("zh-TW-YunJheNeural"), QStringLiteral("雲哲（男 · 台灣腔）")},
        {QStringLiteral("zh-HK-HiuGaaiNeural"), QStringLiteral("曉佳（女 · 粵語）")},
        {QStringLiteral("zh-HK-HiuMaanNeural"), QStringLiteral("曉文（女 · 粵語）")},
        {QStringLiteral("zh-HK-WanLungNeural"), QStringLiteral("雲龍（男 · 粵語）")},
        {QStringLiteral("en-US-AriaNeural"), QStringLiteral("Aria（英文女声 · 自然）")},
        {QStringLiteral("en-US-JennyNeural"), QStringLiteral("Jenny（英文女声 · 甜美）")},
        {QStringLiteral("en-US-MichelleNeural"), QStringLiteral("Michelle（英文女声 · 温暖）")},
        {QStringLiteral("en-US-AnaNeural"), QStringLiteral("Ana（英文女声 · 童声）")},
        {QStringLiteral("en-US-AvaNeural"), QStringLiteral("Ava（英文女声 · 新一代）")},
        {QStringLiteral("en-US-EmmaNeural"), QStringLiteral("Emma（英文女声 · 新一代）")},
        {QStringLiteral("en-US-GuyNeural"), QStringLiteral("Guy（英文男声 · 沉稳）")},
        {QStringLiteral("en-US-ChristopherNeural"), QStringLiteral("Christopher（英文男声 · 沉稳）")},
        {QStringLiteral("en-US-EricNeural"), QStringLiteral("Eric（英文男声 · 年轻）")},
        {QStringLiteral("en-US-RogerNeural"), QStringLiteral("Roger（英文男声 · 成熟）")},
        {QStringLiteral("en-US-AndrewNeural"), QStringLiteral("Andrew（英文男声 · 新一代）")},
        {QStringLiteral("en-US-BrianNeural"), QStringLiteral("Brian（英文男声 · 新一代）")},
        {QStringLiteral("en-US-SteffanNeural"), QStringLiteral("Steffan（英文男声 · 沉稳）")},
        {QStringLiteral("en-US-AvaMultilingualNeural"), QStringLiteral("Ava（多语言女声）")},
        {QStringLiteral("en-US-EmmaMultilingualNeural"), QStringLiteral("Emma（多语言女声）")},
        {QStringLiteral("en-US-AndrewMultilingualNeural"), QStringLiteral("Andrew（多语言男声）")},
        {QStringLiteral("en-US-BrianMultilingualNeural"), QStringLiteral("Brian（多语言男声）")},
        {QStringLiteral("en-GB-SoniaNeural"), QStringLiteral("Sonia（英音女声）")},
        {QStringLiteral("en-GB-RyanNeural"), QStringLiteral("Ryan（英音男声）")},
        {QStringLiteral("en-GB-LibbyNeural"), QStringLiteral("Libby（英音女声）")},
        {QStringLiteral("en-GB-MaisieNeural"), QStringLiteral("Maisie（英音女童）")},
        {QStringLiteral("en-GB-ThomasNeural"), QStringLiteral("Thomas（英音男声）")},
    };
}

QString EdgeTts::normalizeVoice(const QString &voice) {
    const QString trimmed = voice.trimmed();
    return trimmed.isEmpty() ? defaultVoice() : trimmed.left(64);
}

QString EdgeTts::rateArg(int rate) {
    const int value = qBound(-100, rate, 100);
    return QStringLiteral("%1%2%").arg(value >= 0 ? QStringLiteral("+") : QString(), QString::number(value));
}

QString EdgeTts::pitchArg(int pitch) {
    const int value = qBound(-50, pitch, 50);
    return QStringLiteral("%1%2Hz").arg(value >= 0 ? QStringLiteral("+") : QString(), QString::number(value));
}

QString EdgeTts::cleanText(const QString &text) {
    QString out = text;
    for (int i = 0; i < out.size(); ++i) {
        const ushort code = out.at(i).unicode();
        if (code <= 8 || code == 11 || code == 12 || (code >= 14 && code <= 31))
            out[i] = QLatin1Char(' ');
    }
    return out;
}

QString EdgeTts::escapeXml(const QString &text) {
    QString out;
    out.reserve(text.size() + 8);
    for (const QChar ch : text) {
        switch (ch.unicode()) {
        case '&': out += QStringLiteral("&amp;"); break;
        case '<': out += QStringLiteral("&lt;"); break;
        case '>': out += QStringLiteral("&gt;"); break;
        default: out += ch; break;
        }
    }
    return out;
}

QStringList EdgeTts::splitForSsml(const QString &text, int maxBytes) {
    const int limit = maxBytes > 0 ? maxBytes : 4096;
    const QString cleaned = cleanText(text);
    QStringList chunks;
    QString current;
    int currentBytes = 0;
    auto flush = [&]() {
        const QString trimmed = current.trimmed();
        if (!trimmed.isEmpty())
            chunks.append(trimmed);
        current.clear();
        currentBytes = 0;
    };
    for (const QChar ch : cleaned) {
        QString piece;
        switch (ch.unicode()) {
        case '&': piece = QStringLiteral("&amp;"); break;
        case '<': piece = QStringLiteral("&lt;"); break;
        case '>': piece = QStringLiteral("&gt;"); break;
        default: piece = QString(ch); break;
        }
        const int pieceBytes = piece.toUtf8().size();
        if (currentBytes + pieceBytes > limit && currentBytes > 0)
            flush();
        current += piece;
        currentBytes += pieceBytes;
    }
    flush();
    return chunks;
}

QString EdgeTts::buildSsml(const QString &text, const QString &voice, int rate, int pitch) {
    return buildSsmlEscaped(escapeXml(cleanText(text)), voice, rate, pitch);
}

QString EdgeTts::buildSsmlEscaped(const QString &escapedText, const QString &voice, int rate,
                                  int pitch) {
    return QStringLiteral(
               "<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' "
               "xml:lang='en-US'><voice name='%1'><prosody pitch='%2' rate='%3' "
               "volume='+0%'>%4</prosody></voice></speak>")
        .arg(normalizeVoice(voice), pitchArg(pitch), rateArg(rate), escapedText);
}

QString EdgeTts::buildCommandRequest(const QString &timestamp) {
    return QStringLiteral(
               "X-Timestamp:%1\r\n"
               "Content-Type:application/json; charset=utf-8\r\n"
               "Path:speech.config\r\n\r\n"
               "{\"context\":{\"synthesis\":{\"audio\":{\"metadataoptions\":{"
               "\"sentenceBoundaryEnabled\":\"true\",\"wordBoundaryEnabled\":\"false\"},"
               "\"outputFormat\":\"audio-24khz-48kbitrate-mono-mp3\"}}}}\r\n")
        .arg(timestamp);
}

QString EdgeTts::buildSsmlRequest(const QString &requestId, const QString &timestamp,
                                  const QString &ssml) {
    return QStringLiteral(
               "X-RequestId:%1\r\n"
               "Content-Type:application/ssml+xml\r\n"
               "X-Timestamp:%2Z\r\n"
               "Path:ssml\r\n\r\n"
               "%3")
        .arg(requestId, timestamp, ssml);
}

QString EdgeTts::timestampText() {
    const QDateTime now = QDateTime::currentDateTimeUtc();
    return QLocale::c().toString(now, QStringLiteral("ddd MMM dd yyyy HH:mm:ss")) +
           QStringLiteral(" GMT+0000 (Coordinated Universal Time)");
}

QString EdgeTts::generateSecMsGec(qint64 unixSeconds) {
    const qint64 ticks = ((unixSeconds + 11644473600LL) / 300LL) * 300LL * 10000000LL;
    const QByteArray data = QByteArray::number(ticks) + kTrustedClientToken;
    const QByteArray digest = sha256Digest(data);
    const auto cs = cs64Digest(data, digest);
    QByteArray csBytes(8, '\0');
    qToLittleEndian<quint32>(cs.first, reinterpret_cast<uchar *>(csBytes.data()));
    qToLittleEndian<quint32>(cs.second, reinterpret_cast<uchar *>(csBytes.data()) + 4);
    return QString::fromLatin1(csBytes.toHex().toUpper()) + QStringLiteral("-") +
           QString::fromLatin1(digest.toHex().toUpper());
}

QString EdgeTts::cacheKey(const QString &text, const EdgeTtsOptions &options) {
    const QString flavor = normalizeVoice(options.voice) + QLatin1Char('|') +
                           rateArg(options.rate) + QLatin1Char('|') + pitchArg(options.pitch);
    const QByteArray raw = flavor.toUtf8() + QLatin1Char('|').toLatin1() + text.toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(raw, QCryptographicHash::Sha256).toHex());
}

QString EdgeTts::defaultEndpoint() {
    return QStringLiteral("wss://speech.platform.bing.com/consumer/speech/synthesize/readaloud/"
                          "edge/v1?TrustedClientToken=6A5AA1D4EAFF4E9FB37E23D68491D6F4");
}

QString voiceLabel(const QString &id) {
    for (const auto &item : EdgeTts::voiceOptions()) {
        if (item.first == id)
            return item.second;
    }
    return id;
}

QStringList EdgeTts::builtinVoiceIds() {
    QStringList ids;
    for (const auto &item : voiceOptions())
        ids.append(item.first);
    return ids;
}

QString EdgeTts::resolveDeprecatedVoice(const QString &voice,
                                        const QStringList &onlineVoices, QString *note) {
    if (note != nullptr)
        note->clear();
    if (onlineVoices.isEmpty())
        return voice;
    const QString normalized = normalizeVoice(voice);
    if (normalized.isEmpty() || onlineVoices.contains(normalized))
        return normalized;
    if (note != nullptr) {
        *note = QStringLiteral("音色「%1」已不在微软在线音色表里（多半被下架了），"
                               "本次改用默认音色「%2」；可在设置里换一个可用的。")
                    .arg(normalized, voiceLabel(defaultVoice()));
    }
    return defaultVoice();
}

void EdgeTts::setOnlineVoices(const QStringList &voices) {
    m_onlineVoices.clear();
    for (const QString &v : voices) {
        const QString id = v.trimmed();
        if (!id.isEmpty() && !m_onlineVoices.contains(id))
            m_onlineVoices.append(id);
    }
    m_onlineVoicesFetchedAt = QDateTime::currentSecsSinceEpoch();
}

void EdgeTts::refreshVoiceList() {
    constexpr qint64 kVoiceListTtlSec = 6 * 3600;  // 旧版 VOICE_LIST_TTL_S
    if (!m_onlineVoices.isEmpty() &&
        QDateTime::currentSecsSinceEpoch() - m_onlineVoicesFetchedAt < kVoiceListTtlSec)
        return;
    if (m_voiceListNam == nullptr) {
        m_voiceListNam = new QNetworkAccessManager(this);
        m_voiceListNam->setTransferTimeout(10000);
    }
    const QString url = QStringLiteral(
        "https://speech.platform.bing.com/consumer/speech/synthesize/readaloud/voices/list"
        "?trustedclienttoken=%1").arg(QLatin1String(kTrustedClientToken));
    QNetworkRequest req{QUrl(url)};
    req.setRawHeader("Origin", kOrigin);
    req.setRawHeader("User-Agent", kUserAgent);
    QNetworkReply *reply = m_voiceListNam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError)
            return;  // 拉不到不是错误，沿用内置/旧表
        const QJsonArray array = QJsonDocument::fromJson(reply->readAll()).array();
        QStringList ids;
        for (const QJsonValue &v : array) {
            const QString id = v.toObject().value(QStringLiteral("ShortName")).toString().trimmed();
            if (!id.isEmpty())
                ids.append(id);
        }
        if (!ids.isEmpty())
            setOnlineVoices(ids);
    });
}

bool EdgeTts::synthesize(const QString &text, const QString &cacheDir) {
    if (m_phase != Phase::Idle)
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QString cleaned = cleanText(trimmed).trimmed();
    if (cleaned.isEmpty())
        return false;

    ++m_generation;
    m_active = m_options;
    m_lastVoiceNote.clear();
    m_active.voice = resolveDeprecatedVoice(normalizeVoice(m_active.voice),
                                            m_onlineVoices, &m_lastVoiceNote);
    if (!m_lastVoiceNote.isEmpty())
        qWarning().noquote() << m_lastVoiceNote;
    refreshVoiceList();
    m_text = trimmed;
    m_cacheDir = cacheDir;
    m_chunks = splitForSsml(trimmed);
    m_chunkIndex = 0;
    m_audio.clear();
    m_chunkAudio = false;
    m_totalAttempts = 0;
    m_attempt = 1;
    m_lastErrorType = QStringLiteral("WebSocketError");
    m_lastHttpStatus = 0;
    m_candidateIndex = 0;
    m_lastError.clear();
    m_lastCategory.clear();
    m_candidates.clear();
    m_candidates.append(m_active.voice);
    if (m_active.voice != defaultVoice())
        m_candidates.append(defaultVoice());

    if (cacheDir.trimmed().isEmpty()) {
        failFinal(QStringLiteral("未配置语音缓存目录"), QStringLiteral("写入失败"));
        return true;
    }
    const QString cachedPath =
        QDir(cacheDir).filePath(QStringLiteral("edge-%1.mp3").arg(cacheKey(trimmed, m_active)));
    const QFileInfo info(cachedPath);
    if (info.isFile() && info.size() >= kMinCachedBytes) {
        EdgeTtsResult result;
        result.kind = EdgeTtsResult::Kind::Audio;
        result.audioPath = cachedPath;
        result.voice = m_active.voice;
        result.cached = true;
        deliverLater(result);
        return true;
    }
    startAttempt();
    return true;
}

void EdgeTts::cancel() {
    if (m_phase == Phase::Idle)
        return;
    ++m_generation;
    m_phase = Phase::Idle;
    stopTimers();
    closeSocket();
    m_chunks.clear();
    m_audio.clear();
    m_candidates.clear();
}

void EdgeTts::startAttempt() {
    closeSocket();
    stopTimers();
    m_phase = Phase::Connecting;
    ++m_totalAttempts;
    m_chunkAudio = false;

    m_socket = new QWebSocket(QString(), QWebSocketProtocol::VersionLatest, this);
    // 直连：绕开系统代理（旧 Python 版被本机系统代理拦了 32 次）。
    m_socket->setProxy(QNetworkProxy::NoProxy);
    m_proxyUsed = false;  // 直连口径：diagnostic 里 route=direct
    connect(m_socket, &QWebSocket::connected, this, &EdgeTts::onConnected);
    connect(m_socket, &QWebSocket::disconnected, this, &EdgeTts::onDisconnected);
    connect(m_socket, &QWebSocket::textMessageReceived, this, &EdgeTts::onTextMessage);
    connect(m_socket, &QWebSocket::binaryMessageReceived, this, &EdgeTts::onBinaryMessage);
    connect(m_socket, &QWebSocket::errorOccurred, this, &EdgeTts::onSocketError);

    QNetworkRequest req{QUrl(buildUrl())};
    req.setRawHeader("Pragma", "no-cache");
    req.setRawHeader("Cache-Control", "no-cache");
    req.setRawHeader("Origin", kOrigin);
    req.setRawHeader("User-Agent", kUserAgent);
    req.setRawHeader("Accept-Language", "en-US,en;q=0.9");
    req.setRawHeader("Cookie", QByteArrayLiteral("muid=") + muidHex().toLatin1() + ";");
    m_socket->open(req);
    m_attemptTimer->start(kAttemptTimeoutMs);
}

QString EdgeTts::buildUrl() const {
    const QString base =
        m_active.endpoint.trimmed().isEmpty() ? defaultEndpoint() : m_active.endpoint.trimmed();
    const QString sep = base.contains(QLatin1Char('?')) ? QStringLiteral("&") : QStringLiteral("?");
    const QString connId = QUuid::createUuid().toString(QUuid::Id128);
    const QString token = generateSecMsGec(QDateTime::currentSecsSinceEpoch());
    return base + sep + QStringLiteral("ConnectionId=") + connId +
           QStringLiteral("&Sec-MS-GEC=") + token +
           QStringLiteral("&Sec-MS-GEC-Version=") + QString::fromLatin1(kSecMsGecVersion);
}

QString EdgeTts::currentVoice() const {
    return m_candidates.value(m_candidateIndex, normalizeVoice(m_active.voice));
}

void EdgeTts::onConnected() {
    if (m_phase != Phase::Connecting || m_socket == nullptr)
        return;
    m_phase = Phase::Streaming;
    const QString timestamp = timestampText();
    m_socket->sendTextMessage(buildCommandRequest(timestamp));
    const QString ssml = buildSsmlEscaped(m_chunks.value(m_chunkIndex), currentVoice(),
                                          m_active.rate, m_active.pitch);
    m_socket->sendTextMessage(
        buildSsmlRequest(QUuid::createUuid().toString(QUuid::Id128), timestamp, ssml));
}

void EdgeTts::onDisconnected() {
    if (m_phase != Phase::Connecting && m_phase != Phase::Streaming)
        return;
    attemptFailed(QStringLiteral("连接被关闭（未收到 turn.end）"), QStringLiteral("连接被中断"));
}

void EdgeTts::onTextMessage(const QString &message) {
    if (m_phase != Phase::Streaming)
        return;
    const QString sep = QStringLiteral("\r\n\r\n");
    const int split = message.indexOf(sep);
    const QString headerPart = split >= 0 ? message.left(split) : message;
    const QMap<QString, QString> headers = parseHeaderLines(headerPart.toUtf8());
    const QString path = headers.value(QStringLiteral("path"));
    if (path == QLatin1String("turn.end")) {
        finishChunk();
        return;
    }
    if (path == QLatin1String("turn.start") || path == QLatin1String("response") ||
        path == QLatin1String("audio.metadata"))
        return;
    attemptFailed(QStringLiteral("服务端返回了未知帧（Path=%1）")
                      .arg(path.isEmpty() ? QStringLiteral("?") : path),
                  QStringLiteral("服务端响应异常"));
}

void EdgeTts::onBinaryMessage(const QByteArray &message) {
    if (m_phase != Phase::Streaming)
        return;
    if (message.size() < 2) {
        attemptFailed(QStringLiteral("音频帧缺少头长度"), QStringLiteral("服务端响应异常"));
        return;
    }
    const int headerLen = (quint8(message.at(0)) << 8) | quint8(message.at(1));
    if (headerLen < 2 || headerLen > message.size()) {
        attemptFailed(QStringLiteral("音频帧头长度不合法"), QStringLiteral("服务端响应异常"));
        return;
    }
    const QMap<QString, QString> headers = parseHeaderLines(message.mid(2, headerLen - 2));
    if (headers.value(QStringLiteral("path")) != QLatin1String("audio")) {
        attemptFailed(QStringLiteral("收到非音频二进制帧"), QStringLiteral("服务端响应异常"));
        return;
    }
    const QString contentType = headers.value(QStringLiteral("content-type"));
    if (!contentType.isEmpty() && contentType != QLatin1String("audio/mpeg")) {
        attemptFailed(QStringLiteral("音频帧 Content-Type 异常（%1）").arg(contentType),
                      QStringLiteral("服务端响应异常"));
        return;
    }
    const int payloadStart = headerLen + 2 <= message.size() ? headerLen + 2 : message.size();
    const QByteArray payload = message.mid(payloadStart);
    if (contentType.isEmpty()) {
        if (payload.isEmpty())
            return;  // 流终止空帧（服务端约定）
        attemptFailed(QStringLiteral("音频帧缺少 Content-Type"), QStringLiteral("服务端响应异常"));
        return;
    }
    if (payload.isEmpty()) {
        attemptFailed(QStringLiteral("音频帧没有音频数据"), QStringLiteral("服务端响应异常"));
        return;
    }
    if (m_audio.size() + payload.size() > kMaxAudioBytes) {
        attemptFailed(QStringLiteral("服务端返回的音频过大"), QStringLiteral("服务端响应异常"));
        return;
    }
    m_audio.append(payload);
    m_chunkAudio = true;
}

void EdgeTts::onSocketError() {
    if (m_phase != Phase::Connecting && m_phase != Phase::Streaming)
        return;
    const QString err = m_socket != nullptr ? m_socket->errorString() : QString();
    const QString low = err.toLower();
    const int status = ttsdiagnostics::httpStatusFromError(err);
    QString errorType = QStringLiteral("WebSocketError");
    QString category = QStringLiteral("连不上 edge 语音服务");
    if (low.contains(QStringLiteral("proxy")) || low.contains(QStringLiteral("代理"))) {
        errorType = QStringLiteral("ProxyError");
        category = QStringLiteral("代理连接失败");
    } else if (low.contains(QStringLiteral("timed out")) || low.contains(QStringLiteral("timeout"))
               || low.contains(QStringLiteral("超时"))) {
        errorType = QStringLiteral("TimeoutError");
        category = QStringLiteral("请求超时");
    } else if (status == 403) {
        errorType = QStringLiteral("HTTP403Error");
        category = QStringLiteral("被服务拒绝（403）");
    } else if (status > 0) {
        errorType = QStringLiteral("HTTPError");
        category = QStringLiteral("连接失败（HTTP %1）").arg(status);
    } else if (low.contains(QStringLiteral("ssl")) || low.contains(QStringLiteral("tls"))) {
        errorType = QStringLiteral("SslHandshakeError");
        category = QStringLiteral("TLS 握手失败");
    }
    attemptFailedClassified(errorType, status,
                            err.isEmpty() ? QStringLiteral("未知错误") : err, category);
}

void EdgeTts::onAttemptTimeout() {
    if (m_phase != Phase::Connecting && m_phase != Phase::Streaming)
        return;
    attemptFailedClassified(QStringLiteral("TimeoutError"), 0,
                            QStringLiteral("连接或接收超时"), QStringLiteral("请求超时"));
}

void EdgeTts::onRetryTimer() {
    if (m_phase != Phase::Retrying)
        return;
    startAttempt();
}

void EdgeTts::finishChunk() {
    closeSocket();
    m_attemptTimer->stop();
    if (!m_chunkAudio) {
        attemptFailedClassified(QStringLiteral("NoAudioReceived"), 0,
                                QStringLiteral("服务端没返回音频"), QStringLiteral("没返回音频"));
        return;
    }
    ++m_chunkIndex;
    if (m_chunkIndex < m_chunks.size()) {
        startAttempt();
        return;
    }
    if (!DshTts::looksPlayableAudio(m_audio)) {
        attemptFailedClassified(
            QStringLiteral("NoAudioReceived"), 0,
            QStringLiteral("服务端返回的不是可播放音频（%1 字节）").arg(m_audio.size()),
            QStringLiteral("没返回音频"));
        return;
    }
    if (!QDir().mkpath(m_cacheDir)) {
        m_lastErrorType = QStringLiteral("WriteError");
        failFinal(QStringLiteral("无法创建语音缓存目录：%1").arg(m_cacheDir),
                  QStringLiteral("写入失败"));
        return;
    }
    const QString target = QDir(m_cacheDir).filePath(
        QStringLiteral("edge-%1.mp3").arg(cacheKey(m_text, m_active)));
    QSaveFile file(target);
    if (!file.open(QIODevice::WriteOnly) || file.write(m_audio) != m_audio.size() ||
        !file.commit()) {
        m_lastErrorType = QStringLiteral("WriteError");
        failFinal(QStringLiteral("语音缓存写入失败：%1").arg(target), QStringLiteral("写入失败"));
        return;
    }
    EdgeTtsResult result;
    result.kind = EdgeTtsResult::Kind::Audio;
    result.audioPath = target;
    result.voice = currentVoice();
    result.cached = false;
    result.fallbackVoice = m_candidateIndex > 0;
    result.attempts = m_totalAttempts;
    if (result.fallbackVoice) {
        qWarning().noquote() << QStringLiteral("本地 edge：音色 %1 合成失败，已改用默认音色 %2")
                                    .arg(m_candidates.value(0), result.voice);
    }
    deliverLater(result);
}

void EdgeTts::attemptFailed(const QString &message, const QString &category, bool retryable) {
    closeSocket();
    m_attemptTimer->stop();
    m_lastError = message;
    m_lastCategory = category;
    qWarning().noquote() << QStringLiteral("本地 edge 合成失败（音色 %1 第 %2 次，累计 %3 次）：%4")
                                .arg(currentVoice())
                                .arg(m_attempt)
                                .arg(m_totalAttempts)
                                .arg(message);
    if (!retryable) {
        failFinal(message, category);
        return;
    }
    if (m_attempt < m_retryTimes) {
        ++m_attempt;
        m_phase = Phase::Retrying;
        m_retryTimer->start(m_retryDelayMs);
        return;
    }
    if (m_candidateIndex + 1 < m_candidates.size()) {
        ++m_candidateIndex;
        m_attempt = 1;
        m_chunkIndex = 0;
        m_audio.clear();
        m_chunkAudio = false;
        m_phase = Phase::Retrying;
        m_retryTimer->start(m_retryDelayMs);
        return;
    }
    failFinal(message, category);
}

void EdgeTts::attemptFailedClassified(const QString &errorType, int httpStatus,
                                      const QString &detail, const QString &category,
                                      bool retryable) {
    m_lastErrorType = errorType;
    m_lastHttpStatus = httpStatus;
    const auto desc = ttsdiagnostics::describeFailure(
        errorType, httpStatus, m_proxyUsed, QStringLiteral(PET_CPP_VERSION));
    const QString message = detail.trimmed().isEmpty()
                                ? desc.message
                                : QStringLiteral("%1：%2").arg(desc.message, detail);
    attemptFailed(message, category, retryable);
}

void EdgeTts::failFinal(const QString &message, const QString &category) {
    const auto desc = ttsdiagnostics::describeFailure(
        m_lastErrorType, m_lastHttpStatus, m_proxyUsed, QStringLiteral(PET_CPP_VERSION));
    EdgeTtsResult result;
    result.kind = EdgeTtsResult::Kind::Failed;
    result.message = QStringLiteral("本地 edge 语音合成失败：%1")
                         .arg(message.isEmpty() ? desc.message : message);
    result.category = category;
    result.voice = currentVoice();
    result.attempts = m_totalAttempts;
    qWarning().noquote() << result.message;
    qInfo().noquote() << QStringLiteral("本地 edge 诊断：%1").arg(desc.diagnostic);
    deliverLater(result);
}

void EdgeTts::deliverLater(const EdgeTtsResult &result) {
    stopTimers();
    closeSocket();
    m_phase = Phase::Finishing;
    const quint64 gen = m_generation;
    QTimer::singleShot(0, this, [this, gen, result]() {
        if (m_phase != Phase::Finishing || m_generation != gen)
            return;
        m_phase = Phase::Idle;
        m_chunks.clear();
        m_audio.clear();
        m_candidates.clear();
        emit finished(result);
    });
}

void EdgeTts::closeSocket() {
    if (m_socket == nullptr)
        return;
    QWebSocket *sock = m_socket;
    m_socket = nullptr;
    sock->disconnect(this);
    sock->abort();
    sock->deleteLater();
}

void EdgeTts::stopTimers() {
    if (m_attemptTimer != nullptr)
        m_attemptTimer->stop();
    if (m_retryTimer != nullptr)
        m_retryTimer->stop();
}

}  // namespace pet
