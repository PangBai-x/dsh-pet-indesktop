#include <QtTest>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtEndian>
#include <QtMath>

#include <functional>
#include <memory>

#include "core/AudioClip.h"
#include "core/Config.h"
#include "core/DshTts.h"
#include "core/EdgeTts.h"
#include "core/TtsDiagnostics.h"
#include "core/VoiceChannel.h"
#include "core/VoicePlayer.h"
#include "core/VoiceInput.h"
#include "ui/SettingsDialog.h"
#include "ui/UiTheme.h"

namespace {

/// 生成一段 16-bit PCM 单声道正弦 WAV（测试音频解码与语音通道用）。
QByteArray makeTestWav(int ms, int sampleRate = 8000, int channels = 1) {
    const int frames = sampleRate * ms / 1000;
    QByteArray pcm(frames * channels * 2, Qt::Uninitialized);
    auto *dst = reinterpret_cast<uchar *>(pcm.data());
    for (int i = 0; i < frames; ++i) {
        const qint16 sample =
            static_cast<qint16>(3000.0 * qSin(2.0 * 3.14159265358979 * 440.0 * i / sampleRate));
        for (int c = 0; c < channels; ++c)
            qToLittleEndian<qint16>(sample, dst + (i * channels + c) * 2);
    }
    QByteArray wav;
    auto appendU32 = [&wav](quint32 v) {
        uchar buf[4];
        qToLittleEndian<quint32>(v, buf);
        wav.append(reinterpret_cast<const char *>(buf), 4);
    };
    auto appendU16 = [&wav](quint16 v) {
        uchar buf[2];
        qToLittleEndian<quint16>(v, buf);
        wav.append(reinterpret_cast<const char *>(buf), 2);
    };
    wav += QByteArrayLiteral("RIFF");
    appendU32(static_cast<quint32>(36 + pcm.size()));
    wav += QByteArrayLiteral("WAVE");
    wav += QByteArrayLiteral("fmt ");
    appendU32(16);
    appendU16(1);
    appendU16(static_cast<quint16>(channels));
    appendU32(static_cast<quint32>(sampleRate));
    appendU32(static_cast<quint32>(sampleRate * channels * 2));
    appendU16(static_cast<quint16>(channels * 2));
    appendU16(16);
    wav += QByteArrayLiteral("data");
    appendU32(static_cast<quint32>(pcm.size()));
    wav += pcm;
    return wav;
}

/// 假 MP3（≥256 字节、帧同步头，过 looksPlayableAudio 准入）。
QByteArray fakeMp3(int extraBytes = 400, char fill = '\x11') {
    return QByteArray("\xff\xf3\xc4\xc4", 4) + QByteArray(extraBytes, fill);
}

/// 假语音播放器：不依赖真实音频设备，记录 PCM 并由测试手动触发播完。
class FakeVoicePlayer : public pet::VoicePlayer {
public:
    int plays = 0;
    bool playing = false;
    pet::PcmClip lastClip;

    bool play(const pet::PcmClip &clip, int, QString *) override {
        ++plays;
        lastClip = clip;
        playing = true;
        return true;
    }
    void stop() override { playing = false; }
    bool isPlaying() const override { return playing; }
    void completePlayback() {
        playing = false;
        emit finished();
    }
};

/// 最小 WebSocket 服务端（仅测试用）：101 握手 + 解析客户端掩码帧 + 发未掩码帧。
/// 按 edge 协议回：turn.start / 两帧音频（Path:audio，头长含自身 2 字节）/ 终止空帧 / turn.end。
struct FakeWsServer {
    struct Conn {
        QTcpSocket *sock = nullptr;
        QByteArray buffer;
        QByteArray handshake;
        QString target;
        QList<QPair<QString, QString>> headerPairs;
        QMap<QString, QString> headers;
        bool upgraded = false;
    };

    QTcpServer server;
    QList<QSharedPointer<Conn>> conns;
    QStringList targets;
    QStringList commandRequests;
    QStringList ssmlRequests;
    QStringList ssmlVoices;
    /// 给定连接序号（从 0 起）与收到的 SSML，返回音频字节；空 = 只发 turn.end（无音频失败）。
    std::function<QByteArray(int index, const QString &ssml)> audioFor;
    /// 返回 false = 101 之前直接断开（模拟握手失败）。
    std::function<bool(int index)> acceptFor;

    bool listen() {
        if (!server.listen(QHostAddress::LocalHost, 0))
            return false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this]() {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto conn = QSharedPointer<Conn>::create();
                conn->sock = sock;
                const int index = static_cast<int>(conns.size());
                conns.append(conn);
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, conn, index]() {
                    conn->buffer.append(conn->sock->readAll());
                    process(conn, index);
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }

    QString endpoint() const {
        return QStringLiteral(
                   "ws://127.0.0.1:%1/edge/v1?TrustedClientToken=6A5AA1D4EAFF4E9FB37E23D68491D6F4")
            .arg(server.serverPort());
    }

    static QString extractVoice(const QString &ssml) {
        static const QRegularExpression re(QStringLiteral("<voice name='([^']+)'>"));
        const QRegularExpressionMatch m = re.match(ssml);
        return m.hasMatch() ? m.captured(1) : QString();
    }

    static QByteArray buildFrame(int opcode, const QByteArray &payload) {
        QByteArray out;
        out.append(static_cast<char>(0x80 | (opcode & 0x0F)));
        const int len = static_cast<int>(payload.size());
        if (len < 126) {
            out.append(static_cast<char>(len));
        } else if (len <= 0xFFFF) {
            out.append(static_cast<char>(126));
            out.append(static_cast<char>((len >> 8) & 0xFF));
            out.append(static_cast<char>(len & 0xFF));
        } else {
            out.append(static_cast<char>(127));
            for (int shift = 56; shift >= 0; shift -= 8)
                out.append(static_cast<char>((static_cast<quint64>(len) >> shift) & 0xFF));
        }
        out.append(payload);
        return out;
    }

    static bool takeFrame(QByteArray &buf, int *opcode, QByteArray *payload) {
        if (buf.size() < 2)
            return false;
        const uchar b0 = static_cast<uchar>(buf.at(0));
        const uchar b1 = static_cast<uchar>(buf.at(1));
        const int op = b0 & 0x0F;
        const bool masked = (b1 & 0x80) != 0;
        quint64 len = b1 & 0x7F;
        int pos = 2;
        if (len == 126) {
            if (buf.size() < 4)
                return false;
            len = (static_cast<quint64>(static_cast<uchar>(buf.at(2))) << 8) |
                  static_cast<uchar>(buf.at(3));
            pos = 4;
        } else if (len == 127) {
            if (buf.size() < 10)
                return false;
            len = 0;
            for (int i = 0; i < 8; ++i)
                len = (len << 8) | static_cast<uchar>(buf.at(2 + i));
            pos = 10;
        }
        const int maskLen = masked ? 4 : 0;
        if (static_cast<quint64>(buf.size()) < static_cast<quint64>(pos + maskLen) + len)
            return false;
        const QByteArray mask = masked ? buf.mid(pos, 4) : QByteArray();
        pos += maskLen;
        QByteArray data = buf.mid(pos, static_cast<int>(len));
        if (masked) {
            for (int i = 0; i < data.size(); ++i)
                data[i] = static_cast<char>(data.at(i) ^ mask.at(i % 4));
        }
        buf.remove(0, pos + static_cast<int>(len));
        *opcode = op;
        *payload = data;
        return true;
    }

    static QByteArray audioMessage(const QByteArray &headerText, const QByteArray &audio) {
        const int headerLen = 2 + static_cast<int>(headerText.size());
        QByteArray msg;
        msg.append(static_cast<char>((headerLen >> 8) & 0xFF));
        msg.append(static_cast<char>(headerLen & 0xFF));
        msg.append(headerText);
        msg.append("\r\n");
        msg.append(audio);
        return msg;
    }

    void process(const QSharedPointer<Conn> &conn, int index) {
        if (!conn->upgraded) {
            const int end = conn->buffer.indexOf("\r\n\r\n");
            if (end < 0)
                return;
            conn->handshake = conn->buffer.left(end);
            conn->buffer.remove(0, end + 4);
            const QList<QByteArray> lines = conn->handshake.split('\n');
            const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
            conn->target = QString::fromUtf8(first.value(1));
            for (int i = 1; i < lines.size(); ++i) {
                const QByteArray line = lines.at(i).trimmed();
                const int colon = line.indexOf(':');
                if (colon <= 0)
                    continue;
                const QString key = QString::fromLatin1(line.left(colon)).trimmed().toLower();
                const QString value = QString::fromUtf8(line.mid(colon + 1)).trimmed();
                conn->headerPairs.append({key, value});
                conn->headers.insert(key, value);
            }
            targets.append(conn->target);
            if (acceptFor && !acceptFor(index)) {
                conn->sock->disconnectFromHost();
                return;
            }
            const QByteArray key = conn->headers.value(QStringLiteral("sec-websocket-key")).toLatin1();
            const QByteArray accept =
                QCryptographicHash::hash(key + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11",
                                         QCryptographicHash::Sha1)
                    .toBase64();
            conn->sock->write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\n"
                              "Connection: Upgrade\r\nSec-WebSocket-Accept: " +
                              accept + "\r\n\r\n");
            conn->sock->flush();
            conn->upgraded = true;
        }
        while (true) {
            int opcode = 0;
            QByteArray payload;
            if (!takeFrame(conn->buffer, &opcode, &payload))
                break;
            if (opcode == 8) {
                conn->sock->disconnectFromHost();
                break;
            }
            if (opcode != 1)
                continue;
            const QString text = QString::fromUtf8(payload);
            if (text.contains(QStringLiteral("Path:speech.config"))) {
                commandRequests.append(text);
            } else if (text.contains(QStringLiteral("Path:ssml"))) {
                ssmlRequests.append(text);
                ssmlVoices.append(extractVoice(text));
                respond(conn, index, text);
            }
        }
    }

    void respond(const QSharedPointer<Conn> &conn, int index, const QString &ssmlText) {
        QTcpSocket *sock = conn->sock;
        sock->write(buildFrame(1, "X-RequestId:req-1\r\nPath:turn.start\r\n\r\n{}"));
        const QByteArray audio = audioFor ? audioFor(index, ssmlText) : QByteArray();
        if (!audio.isEmpty()) {
            const int split = static_cast<int>(audio.size() / 2);
            sock->write(buildFrame(1, "X-RequestId:req-1\r\nPath:response\r\n\r\n{}"));
            sock->write(buildFrame(2, audioMessage(
                                          "X-RequestId:req-1\r\nPath:audio\r\nContent-Type:audio/mpeg",
                                          audio.left(split))));
            sock->write(buildFrame(1, "X-RequestId:req-1\r\nPath:audio.metadata\r\n\r\n"
                                      "{\"Metadata\":[]}"));
            sock->write(buildFrame(2, audioMessage(
                                          "X-RequestId:req-1\r\nPath:audio\r\nContent-Type:audio/mpeg",
                                          audio.mid(split))));
            // 服务端流终止空帧（无 Content-Type、无数据）
            sock->write(buildFrame(2, audioMessage("X-RequestId:req-1\r\nPath:audio", QByteArray())));
        }
        sock->write(buildFrame(1, "X-RequestId:req-1\r\nPath:turn.end\r\n\r\n{}"));
        sock->flush();
    }
};

/// 最小假 HTTP 服务端（VoiceChannel 主链用）。
struct FakeHttpServer {
    QTcpServer server;
    std::function<QByteArray(const QString &method, const QString &path, const QByteArray &body)>
        handler;
    QList<QPair<QString, QString>> requests;

    bool listen() {
        if (!server.listen(QHostAddress::LocalHost, 0))
            return false;
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this]() {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buffer]() {
                    buffer->append(sock->readAll());
                    const int headerEnd = buffer->indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QByteArray head = buffer->left(headerEnd);
                    int contentLength = 0;
                    for (const QByteArray &line : head.split('\n')) {
                        if (line.toLower().startsWith("content-length:"))
                            contentLength = line.mid(15).trimmed().toInt();
                    }
                    if (buffer->size() < headerEnd + 4 + contentLength)
                        return;
                    const QByteArray body = buffer->mid(headerEnd + 4, contentLength);
                    const QList<QByteArray> firstLine =
                        head.split('\n').first().trimmed().split(' ');
                    const QString method = QString::fromLatin1(firstLine.value(0)).toUpper();
                    const QString path = QString::fromUtf8(firstLine.value(1));
                    requests.append({method, path});
                    sock->write(handler(method, path, body));
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }
    QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()); }
};

QByteArray httpResponse(int status, const QByteArray &contentType, const QByteArray &body) {
    return "HTTP/1.1 " + QByteArray::number(status) + " X\r\n"
           "Content-Type: " + contentType + "\r\n"
           "Content-Length: " + QByteArray::number(body.size()) + "\r\n"
           "Connection: close\r\n\r\n" + body;
}

}  // namespace

class TestM3b2 : public QObject {
    Q_OBJECT

private slots:
    void secMsGecMatchesPythonVectors();
    void edgeTextSsmlAndOptions();
    void edgeConfigAndSettingsRoundTrip();
    void edgeTtsFakeServerSynthesizesAndCaches();
    void edgeTtsRetriesAndFallsBackToDefaultVoice();
    void edgeTtsFailsExplicitly();
    void ttsDiagnosticsClassification();
    void edgeTtsChunksLongText();
    void voiceChannelUsesEdgeFallbackWhenDshDisabled();
    void voiceChannelDoesNotFallbackOnRefusedOrSkipped();
    void edgeTtsLiveProbe();
};

void TestM3b2::secMsGecMatchesPythonVectors() {
    // 向量由 .venv/Lib/site-packages/edge_tts/drm.py 的 generate_sec_ms_gec_v2 生成。
    QCOMPARE(pet::EdgeTts::generateSecMsGec(0),
             QStringLiteral("52BC7A17B50DFEC9-28C4394775C8751CD2F6859C030C06DB1489ACAB3B3A7651831FC26895177ED6"));
    QCOMPARE(pet::EdgeTts::generateSecMsGec(1700000000),
             QStringLiteral("2CD23A2CA0B2595A-F3C846C370E05F9CC83ACC5F995C5F5D87A4D0F14CE8936A0F902E64099E38A2"));
    QCOMPARE(pet::EdgeTts::generateSecMsGec(1766400000),
             QStringLiteral("FD647B89CB4589B2-60103B750EC7109A7C9A581C817578D476C2367DB5B457E5F4F5FD9394F14507"));
    QCOMPARE(pet::EdgeTts::generateSecMsGec(1798761600),
             QStringLiteral("B1838611B8A4B007-929AC37669BE72A0012D6B88631034534A4CEE2D347BB68B74D7C64AC72C88B6"));
    // 300 秒桶内同值、跨桶不同值；格式 <16 hex>-<64 hex>。
    QCOMPARE(pet::EdgeTts::generateSecMsGec(1798761700), pet::EdgeTts::generateSecMsGec(1798761600));
    QVERIFY(pet::EdgeTts::generateSecMsGec(1798761900) != pet::EdgeTts::generateSecMsGec(1798761600));
    static const QRegularExpression format(QStringLiteral("^[0-9A-F]{16}-[0-9A-F]{64}$"));
    QVERIFY(format.match(pet::EdgeTts::generateSecMsGec(QDateTime::currentSecsSinceEpoch())).hasMatch());
}

void TestM3b2::edgeTextSsmlAndOptions() {
    using pet::EdgeTts;
    QCOMPARE(EdgeTts::cleanText(QStringLiteral("a\x01" "b\x0b" "c\td\ne")),
             QStringLiteral("a b c\td\ne"));
    QCOMPARE(EdgeTts::escapeXml(QStringLiteral("a & b < c > d")),
             QStringLiteral("a &amp; b &lt; c &gt; d"));
    QCOMPARE(EdgeTts::rateArg(10), QStringLiteral("+10%"));
    QCOMPARE(EdgeTts::rateArg(-20), QStringLiteral("-20%"));
    QCOMPARE(EdgeTts::rateArg(0), QStringLiteral("+0%"));
    QCOMPARE(EdgeTts::rateArg(250), QStringLiteral("+100%"));
    QCOMPARE(EdgeTts::pitchArg(5), QStringLiteral("+5Hz"));
    QCOMPARE(EdgeTts::pitchArg(-10), QStringLiteral("-10Hz"));
    QCOMPARE(EdgeTts::pitchArg(0), QStringLiteral("+0Hz"));
    QCOMPARE(EdgeTts::normalizeVoice(QStringLiteral("   ")), EdgeTts::defaultVoice());
    QCOMPARE(EdgeTts::normalizeVoice(QStringLiteral("  zh-CN-YunxiNeural  ")),
             QStringLiteral("zh-CN-YunxiNeural"));
    QCOMPARE(EdgeTts::normalizeVoice(QString(80, QLatin1Char('v'))).size(), 64);

    const QString ssml = EdgeTts::buildSsml(QStringLiteral("你好 <&> 世界"),
                                            QStringLiteral("zh-CN-YunxiNeural"), 10, -5);
    QVERIFY(ssml.startsWith(QStringLiteral(
        "<speak version='1.0' xmlns='http://www.w3.org/2001/10/synthesis' xml:lang='en-US'>")));
    QVERIFY(ssml.contains(QStringLiteral("<voice name='zh-CN-YunxiNeural'>")));
    QVERIFY(ssml.contains(QStringLiteral("<prosody pitch='-5Hz' rate='+10%' volume='+0%'>")));
    QVERIFY(ssml.contains(QStringLiteral("你好 &lt;&amp;&gt; 世界")));

    // 长文本分片：每片 ≤4096 字节、不拆实体、拼回与整段转义一致。
    QString longText;
    for (int i = 0; i < 1500; ++i)
        longText += QStringLiteral("长");
    const QStringList chunks = EdgeTts::splitForSsml(longText);
    QVERIFY(chunks.size() >= 2);
    for (const QString &chunk : chunks) {
        QVERIFY(chunk.toUtf8().size() <= 4096);
        QVERIFY(!QRegularExpression(QStringLiteral("&[a-zA-Z]*$")).match(chunk).hasMatch());
    }
    QCOMPARE(chunks.join(QString()), longText);
    const QStringList ampChunks = EdgeTts::splitForSsml(QStringLiteral("a&b<").repeated(900));
    for (const QString &chunk : ampChunks) {
        QVERIFY(chunk.toUtf8().size() <= 4096);
        QVERIFY(!QRegularExpression(QStringLiteral("&[a-zA-Z]*$")).match(chunk).hasMatch());
    }

    const QString command = EdgeTts::buildCommandRequest(QStringLiteral("TS"));
    QVERIFY(command.startsWith(QStringLiteral("X-Timestamp:TS\r\n")));
    QVERIFY(command.contains(QStringLiteral("Path:speech.config\r\n\r\n")));
    QVERIFY(command.contains(QStringLiteral("\"sentenceBoundaryEnabled\":\"true\"")));
    QVERIFY(command.contains(QStringLiteral("\"wordBoundaryEnabled\":\"false\"")));
    QVERIFY(command.contains(QStringLiteral("\"outputFormat\":\"audio-24khz-48kbitrate-mono-mp3\"")));
    QVERIFY(command.endsWith(QStringLiteral("\r\n")));
    QCOMPARE(EdgeTts::buildSsmlRequest(QStringLiteral("rid"), QStringLiteral("TS"),
                                       QStringLiteral("<speak/>")),
             QStringLiteral("X-RequestId:rid\r\nContent-Type:application/ssml+xml\r\n"
                            "X-Timestamp:TSZ\r\nPath:ssml\r\n\r\n<speak/>"));
    static const QRegularExpression tsRe(QStringLiteral(
        "^(Mon|Tue|Wed|Thu|Fri|Sat|Sun) (Jan|Feb|Mar|Apr|May|Jun|Jul|Aug|Sep|Oct|Nov|Dec) "
        "\\d{2} \\d{4} \\d{2}:\\d{2}:\\d{2} GMT\\+0000 \\(Coordinated Universal Time\\)$"));
    QVERIFY2(tsRe.match(EdgeTts::timestampText()).hasMatch(),
             qPrintable(EdgeTts::timestampText()));
    QVERIFY(EdgeTts::defaultEndpoint().startsWith(QStringLiteral("wss://speech.platform.bing.com/")));
    QVERIFY(EdgeTts::defaultEndpoint().contains(
        QStringLiteral("TrustedClientToken=6A5AA1D4EAFF4E9FB37E23D68491D6F4")));
    QVERIFY(EdgeTts::voiceOptions().size() >= 30);
    QVERIFY(EdgeTts::voiceOptions().first().first == EdgeTts::defaultVoice());

    pet::EdgeTtsOptions options;
    const QString key1 = EdgeTts::cacheKey(QStringLiteral("你好"), options);
    QCOMPARE(key1.size(), 64);
    QCOMPARE(EdgeTts::cacheKey(QStringLiteral("你好"), options), key1);
    pet::EdgeTtsOptions other = options;
    other.voice = QStringLiteral("zh-CN-YunxiNeural");
    QVERIFY(EdgeTts::cacheKey(QStringLiteral("你好"), other) != key1);
    other = options;
    other.rate = 10;
    QVERIFY(EdgeTts::cacheKey(QStringLiteral("你好"), other) != key1);
    other = options;
    other.pitch = 5;
    QVERIFY(EdgeTts::cacheKey(QStringLiteral("你好"), other) != key1);
}

void TestM3b2::edgeConfigAndSettingsRoundTrip() {
    const pet::Config defaults = pet::Config::defaults();
    QCOMPARE(defaults.edgeTtsVoice, pet::EdgeTts::defaultVoice());
    QCOMPARE(defaults.edgeTtsRate, 0);
    QCOMPARE(defaults.edgeTtsPitch, 0);
    const QJsonObject dirty{
        {QStringLiteral("voice_chime_voice"), QStringLiteral("  zh-CN-YunxiNeural  ")},
        {QStringLiteral("voice_chime_rate"), 250},
        {QStringLiteral("voice_chime_pitch"), -80},
    };
    const pet::Config cfg = pet::Config::fromJson(dirty);
    QCOMPARE(cfg.edgeTtsVoice, QStringLiteral("zh-CN-YunxiNeural"));
    QCOMPARE(cfg.edgeTtsRate, 100);
    QCOMPARE(cfg.edgeTtsPitch, -50);
    const QJsonObject out = cfg.toJson();
    QCOMPARE(out.value(QStringLiteral("voice_chime_voice")).toString(),
             QStringLiteral("zh-CN-YunxiNeural"));
    QCOMPARE(out.value(QStringLiteral("voice_chime_rate")).toInt(), 100);
    QCOMPARE(out.value(QStringLiteral("voice_chime_pitch")).toInt(), -50);

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        store.config().edgeTtsVoice = QStringLiteral("zh-CN-XiaoyiNeural");
        store.config().edgeTtsRate = 15;
        store.config().edgeTtsPitch = -3;
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.config().edgeTtsVoice, QStringLiteral("zh-CN-XiaoyiNeural"));
    QCOMPARE(reloaded.config().edgeTtsRate, 15);
    QCOMPARE(reloaded.config().edgeTtsPitch, -3);

    // 设置页：配置值回读后原样写回。
    pet::Config dialogCfg = pet::Config::defaults();
    dialogCfg.edgeTtsVoice = QStringLiteral("zh-CN-YunxiNeural");
    dialogCfg.edgeTtsRate = -10;
    dialogCfg.edgeTtsPitch = 5;
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), QString(), dialogCfg);
    QSignalSpy spy(&dialog, &pet::SettingsDialog::settingsApplied);
    dialog.accept();
    QCOMPARE(spy.count(), 1);
    const pet::Config applied = spy.at(0).at(0).value<pet::Config>();
    QCOMPARE(applied.edgeTtsVoice, QStringLiteral("zh-CN-YunxiNeural"));
    QCOMPARE(applied.edgeTtsRate, -10);
    QCOMPARE(applied.edgeTtsPitch, 5);
}

void TestM3b2::edgeTtsFakeServerSynthesizesAndCaches() {
    FakeWsServer srv;
    const QByteArray audio = fakeMp3(400);
    srv.audioFor = [&audio](int, const QString &) { return audio; };
    QVERIFY(srv.listen());

    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    pet::EdgeTts tts;
    pet::EdgeTtsOptions options;
    options.endpoint = srv.endpoint();
    tts.setOptions(options);
    tts.setRetryPolicy(2, 5);
    QSignalSpy spy(&tts, &pet::EdgeTts::finished);

    QVERIFY(tts.synthesize(QStringLiteral("你好，世界。"), cacheDir.path()));
    QVERIFY(tts.isBusy());
    QVERIFY(!tts.synthesize(QStringLiteral("忙"), cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 10000);
    const pet::EdgeTtsResult result = spy.at(0).at(0).value<pet::EdgeTtsResult>();
    QCOMPARE(result.kind, pet::EdgeTtsResult::Kind::Audio);
    QVERIFY2(result.kind == pet::EdgeTtsResult::Kind::Audio, qPrintable(result.message));
    QVERIFY(!result.cached);
    QVERIFY(!result.fallbackVoice);
    QCOMPARE(result.attempts, 1);
    QCOMPARE(result.voice, pet::EdgeTts::defaultVoice());
    const QString expectedPath = QDir(cacheDir.path())
                                     .filePath(QStringLiteral("edge-%1.mp3")
                                                   .arg(pet::EdgeTts::cacheKey(
                                                       QStringLiteral("你好，世界。"), options)));
    QCOMPARE(result.audioPath, expectedPath);
    QFile file(result.audioPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), audio);
    file.close();
    QVERIFY(!tts.isBusy());

    // 握手请求：URL 动态参数 + 自定义请求头（直连、无代理）。
    QCOMPARE(srv.targets.size(), 1);
    const QString target = srv.targets.at(0);
    QVERIFY(target.startsWith(QStringLiteral("/edge/v1?")));
    QVERIFY(target.contains(QStringLiteral("TrustedClientToken=6A5AA1D4EAFF4E9FB37E23D68491D6F4")));
    QVERIFY(target.contains(QStringLiteral("&ConnectionId=")));
    QVERIFY(target.contains(QStringLiteral("&Sec-MS-GEC-Version=2-143.0.3650.75")));
    static const QRegularExpression gecRe(QStringLiteral("Sec-MS-GEC=([0-9A-F]{16}-[0-9A-F]{64})"));
    const QRegularExpressionMatch gec = gecRe.match(target);
    QVERIFY2(gec.hasMatch(), qPrintable(target));
    static const QRegularExpression connRe(QStringLiteral("ConnectionId=([0-9a-f]{32})"));
    QVERIFY(connRe.match(target).hasMatch());

    const auto &conn = srv.conns.at(0);
    QCOMPARE(conn->headers.value(QStringLiteral("pragma")), QStringLiteral("no-cache"));
    QCOMPARE(conn->headers.value(QStringLiteral("cache-control")), QStringLiteral("no-cache"));
    QCOMPARE(conn->headers.value(QStringLiteral("origin")),
             QStringLiteral("chrome-extension://jdiccldimpdaibmpdkjnbmckianbfold"));
    QVERIFY(conn->headers.value(QStringLiteral("user-agent")).contains(QStringLiteral("Edg/143.0.0.0")));
    QVERIFY(conn->headers.value(QStringLiteral("user-agent")).contains(QStringLiteral("Chrome/143.0.0.0")));
    QCOMPARE(conn->headers.value(QStringLiteral("accept-language")),
             QStringLiteral("en-US,en;q=0.9"));
    QVERIFY(QRegularExpression(QStringLiteral("^muid=[0-9A-F]{32};$"))
                .match(conn->headers.value(QStringLiteral("cookie")))
                .hasMatch());
    // Origin 只出现一次（不能与 QWebSocket 自带的重复）。
    int originCount = 0;
    for (const auto &pair : conn->headerPairs) {
        if (pair.first == QLatin1String("origin"))
            ++originCount;
    }
    QCOMPARE(originCount, 1);

    // 帧内容：speech.config + SSML。
    QCOMPARE(srv.commandRequests.size(), 1);
    QCOMPARE(srv.ssmlRequests.size(), 1);
    QVERIFY(srv.commandRequests.at(0).contains(QStringLiteral("Path:speech.config")));
    QVERIFY(srv.commandRequests.at(0).contains(
        QStringLiteral("\"outputFormat\":\"audio-24khz-48kbitrate-mono-mp3\"")));
    const QString ssmlReq = srv.ssmlRequests.at(0);
    QVERIFY(ssmlReq.contains(QStringLiteral("X-RequestId:")));
    QVERIFY(ssmlReq.contains(QStringLiteral("Content-Type:application/ssml+xml")));
    QVERIFY(ssmlReq.contains(QStringLiteral("Path:ssml\r\n\r\n")));
    QVERIFY(ssmlReq.contains(QStringLiteral("<voice name='zh-CN-XiaoxiaoNeural'>")));
    QVERIFY(ssmlReq.contains(QStringLiteral("你好，世界。")));
    QVERIFY(ssmlReq.contains(QStringLiteral("X-Timestamp:")));
    QVERIFY(ssmlReq.contains(QStringLiteral("(Coordinated Universal Time)Z\r\n")));

    // 本地缓存命中：不再新建连接。
    pet::EdgeTts tts2;
    tts2.setOptions(options);
    tts2.setRetryPolicy(2, 5);
    QSignalSpy spy2(&tts2, &pet::EdgeTts::finished);
    QVERIFY(tts2.synthesize(QStringLiteral("你好，世界。"), cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy2.count(), 1, 3000);
    const pet::EdgeTtsResult cached = spy2.at(0).at(0).value<pet::EdgeTtsResult>();
    QCOMPARE(cached.kind, pet::EdgeTtsResult::Kind::Audio);
    QVERIFY(cached.cached);
    QCOMPARE(cached.audioPath, expectedPath);
    QCOMPARE(srv.targets.size(), 1);
}

void TestM3b2::edgeTtsRetriesAndFallsBackToDefaultVoice() {
    FakeWsServer srv;
    const QByteArray audio = fakeMp3(400);
    // 连接 0：101 前断开（握手失败）；连接 1：只回 turn.end 无音频；连接 2：成功。
    srv.acceptFor = [](int index) { return index != 0; };
    srv.audioFor = [&audio](int index, const QString &) {
        return index >= 2 ? audio : QByteArray();
    };
    QVERIFY(srv.listen());

    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    pet::EdgeTts tts;
    pet::EdgeTtsOptions options;
    options.endpoint = srv.endpoint();
    options.voice = QStringLiteral("zh-CN-YunxiNeural");
    tts.setOptions(options);
    tts.setRetryPolicy(2, 5);
    QSignalSpy spy(&tts, &pet::EdgeTts::finished);
    QVERIFY(tts.synthesize(QStringLiteral("测试重试。"), cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 15000);
    const pet::EdgeTtsResult result = spy.at(0).at(0).value<pet::EdgeTtsResult>();
    QCOMPARE(result.kind, pet::EdgeTtsResult::Kind::Audio);
    QVERIFY2(result.kind == pet::EdgeTtsResult::Kind::Audio, qPrintable(result.message));
    QVERIFY(result.fallbackVoice);
    QCOMPARE(result.voice, pet::EdgeTts::defaultVoice());
    QCOMPARE(result.attempts, 3);
    QCOMPARE(srv.targets.size(), 3);  // 连接 0 在 101 前断开，未发出 SSML
    QCOMPARE(srv.ssmlVoices,
             (QStringList{QStringLiteral("zh-CN-YunxiNeural"), pet::EdgeTts::defaultVoice()}));
    QCOMPARE(srv.ssmlRequests.size(), 2);
    QVERIFY(srv.ssmlRequests.at(0).contains(QStringLiteral("<voice name='zh-CN-YunxiNeural'>")));
    QVERIFY(srv.ssmlRequests.at(1).contains(
        QStringLiteral("<voice name='zh-CN-XiaoxiaoNeural'>")));
}

void TestM3b2::edgeTtsFailsExplicitly() {
    // 端口无人监听：连不上（重试 1 次、默认音色 → 1 次尝试）。
    quint16 deadPort = 0;
    {
        QTcpServer probe;
        QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
        deadPort = probe.serverPort();
        probe.close();
    }
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    {
        pet::EdgeTts tts;
        pet::EdgeTtsOptions options;
        options.endpoint = QStringLiteral("ws://127.0.0.1:%1/edge/v1?TrustedClientToken=x").arg(deadPort);
        tts.setOptions(options);
        tts.setRetryPolicy(1, 5);
        QSignalSpy spy(&tts, &pet::EdgeTts::finished);
        QVERIFY(tts.synthesize(QStringLiteral("连不上。"), cacheDir.path()));
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 10000);
        const pet::EdgeTtsResult result = spy.at(0).at(0).value<pet::EdgeTtsResult>();
        QCOMPARE(result.kind, pet::EdgeTtsResult::Kind::Failed);
        QVERIFY(!result.message.isEmpty());
        QVERIFY(result.message.contains(QStringLiteral("本地 edge 语音合成失败")));
        QVERIFY(result.category.contains(QStringLiteral("连不上")) ||
                result.category.contains(QStringLiteral("超时")) ||
                result.category.contains(QStringLiteral("中断")));
        QCOMPARE(result.attempts, 1);
        QVERIFY(!tts.isBusy());
    }
    // 空文本 / 纯控制字符：直接拒绝，不发信号。
    {
        pet::EdgeTts tts;
        QSignalSpy spy(&tts, &pet::EdgeTts::finished);
        QVERIFY(!tts.synthesize(QStringLiteral("   "), cacheDir.path()));
        QVERIFY(!tts.synthesize(QStringLiteral("\x01\x02"), cacheDir.path()));
        QTest::qWait(30);
        QCOMPARE(spy.count(), 0);
    }
    // 服务端返回的音频不可播（<256 字节）：显式失败且不留缓存。
    {
        FakeWsServer srv;
        srv.audioFor = [](int, const QString &) { return QByteArray(120, 'q'); };
        QVERIFY(srv.listen());
        pet::EdgeTts tts;
        pet::EdgeTtsOptions options;
        options.endpoint = srv.endpoint();
        tts.setOptions(options);
        tts.setRetryPolicy(1, 5);
        QSignalSpy spy(&tts, &pet::EdgeTts::finished);
        QVERIFY(tts.synthesize(QStringLiteral("坏音频。"), cacheDir.path()));
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 10000);
        const pet::EdgeTtsResult result = spy.at(0).at(0).value<pet::EdgeTtsResult>();
        QCOMPARE(result.kind, pet::EdgeTtsResult::Kind::Failed);
        QCOMPARE(result.category, QStringLiteral("没返回音频"));
        QVERIFY(result.message.contains(QStringLiteral("不是可播放音频")));
        QVERIFY(result.message.contains(QStringLiteral("在线语音未返回音频")));
        const QString expectedPath =
            QDir(cacheDir.path())
                .filePath(QStringLiteral("edge-%1.mp3")
                              .arg(pet::EdgeTts::cacheKey(QStringLiteral("坏音频。"), options)));
        QVERIFY(!QFileInfo::exists(expectedPath));
    }
    // 取消：不发 finished，可再次合成。
    {
        FakeWsServer srv;
        srv.audioFor = [](int, const QString &) { return fakeMp3(400); };
        QVERIFY(srv.listen());
        pet::EdgeTts tts;
        pet::EdgeTtsOptions options;
        options.endpoint = srv.endpoint();
        tts.setOptions(options);
        QSignalSpy spy(&tts, &pet::EdgeTts::finished);
        QVERIFY(tts.synthesize(QStringLiteral("取消测试。"), cacheDir.path()));
        tts.cancel();
        QVERIFY(!tts.isBusy());
        QTest::qWait(80);
        QCOMPARE(spy.count(), 0);
    }
}

void TestM3b2::ttsDiagnosticsClassification() {
    using namespace pet::ttsdiagnostics;
    const QString ver = QStringLiteral("4.4.191");
    {
        const auto d = describeFailure(QStringLiteral("HTTP403Error"), 403, false, ver);
        QCOMPARE(d.message, QStringLiteral("在线语音握手被拒绝（HTTP 403）"));
        QCOMPARE(d.diagnostic,
                 QStringLiteral("在线语音握手被拒绝（HTTP 403）; type=HTTP403Error version=4.4.191"
                                " http=403 route=direct"));
    }
    {
        const auto d = describeFailure(QStringLiteral("TimeoutError"), 0, true, ver);
        QCOMPARE(d.message, QStringLiteral("在线语音连接超时"));
        QVERIFY(d.diagnostic.contains(QStringLiteral("http=None route=system_proxy")));
    }
    {
        const auto d = describeFailure(QStringLiteral("ProxyError"), 0, std::nullopt, ver);
        QCOMPARE(d.message, QStringLiteral("在线语音代理连接失败"));
        QVERIFY(d.diagnostic.contains(QStringLiteral("route=unknown")));
    }
    QCOMPARE(describeFailure(QStringLiteral("NoAudioReceived"), 0, false, ver).message,
             QStringLiteral("在线语音未返回音频"));
    QCOMPARE(describeFailure(QStringLiteral("HTTPError"), 502, false, ver).message,
             QStringLiteral("在线语音连接失败（HTTP 502）"));
    QCOMPARE(describeFailure(QStringLiteral("WebSocketError"), 0, false, ver).message,
             QStringLiteral("在线语音处理失败（WebSocketError）"));
    QCOMPARE(httpStatusFromError(QStringLiteral("WebSocket handshake failed: HTTP 403 Forbidden")),
             403);
    QCOMPARE(httpStatusFromError(QStringLiteral("server status=502 bad gateway")), 502);
    QCOMPARE(httpStatusFromError(QStringLiteral("Connection refused")), 0);
}

void TestM3b2::edgeTtsChunksLongText() {
    FakeWsServer srv;
    const QByteArray partA = fakeMp3(300, '\x21');
    const QByteArray partB = fakeMp3(280, '\x22');
    srv.audioFor = [&partA, &partB](int index, const QString &) {
        return index == 0 ? partA : partB;
    };
    QVERIFY(srv.listen());
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    pet::EdgeTts tts;
    pet::EdgeTtsOptions options;
    options.endpoint = srv.endpoint();
    tts.setOptions(options);
    tts.setRetryPolicy(1, 5);
    QSignalSpy spy(&tts, &pet::EdgeTts::finished);

    QString longText;
    for (int i = 0; i < 1500; ++i)
        longText += QStringLiteral("长");
    QVERIFY(tts.synthesize(longText, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 10000);
    const pet::EdgeTtsResult result = spy.at(0).at(0).value<pet::EdgeTtsResult>();
    QCOMPARE(result.kind, pet::EdgeTtsResult::Kind::Audio);
    QVERIFY2(result.kind == pet::EdgeTtsResult::Kind::Audio, qPrintable(result.message));
    QCOMPARE(srv.ssmlRequests.size(), 2);
    QCOMPARE(srv.commandRequests.size(), 2);
    QVERIFY(srv.ssmlRequests.at(0) != srv.ssmlRequests.at(1));
    QFile file(result.audioPath);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    QCOMPARE(bytes, partA + partB);
    QCOMPARE(result.attempts, 2);
}

void TestM3b2::voiceChannelUsesEdgeFallbackWhenDshDisabled() {
    FakeWsServer srv;
    const QByteArray wav = makeTestWav(120, 8000, 1);
    srv.audioFor = [&wav](int, const QString &) { return wav; };
    QVERIFY(srv.listen());
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());

    pet::EdgeTts edge;
    pet::EdgeTtsOptions options;
    options.endpoint = srv.endpoint();
    edge.setOptions(options);
    edge.setRetryPolicy(1, 5);

    FakeVoicePlayer player;
    pet::VoiceChannel channel(cacheDir.path(), &player);
    channel.setConnection({false, QStringLiteral("http://127.0.0.1:3001"), QString(),
                           QStringLiteral("pet-ai")});
    std::function<void(bool, const QString &, const QString &)> pending;
    QObject::connect(&edge, &pet::EdgeTts::finished, &edge, [&pending](const pet::EdgeTtsResult &r) {
        auto done = std::move(pending);
        pending = nullptr;
        if (!done)
            return;
        if (r.kind == pet::EdgeTtsResult::Kind::Audio)
            done(true, r.audioPath, QString());
        else
            done(false, QString(), r.message);
    });
    bool fallbackCalled = false;
    channel.setFallbackSynth(
        [&](const QString &text, std::function<void(bool, const QString &, const QString &)> done) {
            fallbackCalled = true;
            pending = std::move(done);
            if (!edge.synthesize(text, cacheDir.path())) {
                auto d = std::move(pending);
                pending = nullptr;
                if (d)
                    d(false, QString(), QStringLiteral("忙"));
            }
        });
    QSignalSpy finished(&channel, &pet::VoiceChannel::speechFinished);
    QSignalSpy failed(&channel, &pet::VoiceChannel::speechFailed);
    QSignalSpy fallbackNotice(&channel, &pet::VoiceChannel::speechFallbackNotice);

    QVERIFY(channel.speak(QStringLiteral("你好。"), QStringLiteral("s1"),
                          QStringLiteral("pet-ai"), QStringLiteral("测试")));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 1, 10000);
    QVERIFY(fallbackCalled);
    QCOMPARE(fallbackNotice.count(), 0);  // DSH 未启用（纯本地）不冒泡降级说明
    QVERIFY(channel.isSpeaking());
    QCOMPARE(player.lastClip.sampleRate, 8000);
    QCOMPARE(player.lastClip.channels, 1);
    QVERIFY(qAbs(player.lastClip.durationMs() - 120) <= 2);
    QCOMPARE(failed.count(), 0);
    player.completePlayback();
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("你好。"));
    QVERIFY(!channel.isBusy());
}

void TestM3b2::voiceChannelDoesNotFallbackOnRefusedOrSkipped() {
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    const QByteArray wav = makeTestWav(80, 8000, 1);
    const QString fallbackWav = QDir(cacheDir.path()).filePath(QStringLiteral("fallback.wav"));
    {
        QFile file(fallbackWav);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(wav);
    }
    FakeHttpServer srv;
    srv.handler = [](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/tts")) {
            const QString text =
                QJsonDocument::fromJson(body).object().value(QStringLiteral("text")).toString();
            if (text == QStringLiteral("拒"))
                return httpResponse(403, "application/json",
                                    QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-disabled\",\"message\":\"这个档关了语音生成\"}}"));
            if (text == QStringLiteral("空"))
                return httpResponse(422, "application/json",
                                    QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-nothing-to-speak\",\"message\":\"都是括号动作\"}}"));
            return httpResponse(502, "application/json",
                                QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-failed\",\"message\":\"重试用完\"}}"));
        }
        return httpResponse(404, "application/json", QByteArrayLiteral("{}"));
    };
    QVERIFY(srv.listen());

    FakeVoicePlayer player;
    pet::VoiceChannel channel(cacheDir.path(), &player);
    channel.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    int fallbackCalls = 0;
    bool fallbackOk = true;
    channel.setFallbackSynth(
        [&](const QString &, std::function<void(bool, const QString &, const QString &)> done) {
            ++fallbackCalls;
            done(fallbackOk, fallbackWav, fallbackOk ? QString() : QStringLiteral("本地也失败"));
        });
    QSignalSpy refused(&channel, &pet::VoiceChannel::speechRefused);
    QSignalSpy skipped(&channel, &pet::VoiceChannel::speechSkipped);
    QSignalSpy failed(&channel, &pet::VoiceChannel::speechFailed);
    QSignalSpy fallbackNotice(&channel, &pet::VoiceChannel::speechFallbackNotice);

    QVERIFY(channel.speak(QStringLiteral("拒")));
    QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 10000);
    QCOMPARE(fallbackCalls, 0);
    QVERIFY(!channel.isBusy());

    QVERIFY(channel.speak(QStringLiteral("空")));
    QTRY_COMPARE_WITH_TIMEOUT(skipped.count(), 1, 10000);
    QCOMPARE(fallbackCalls, 0);
    QVERIFY(!channel.isBusy());

    // Failed（502 tts-failed）才触发兜底，并带出人话分类供一次性说明气泡消费。
    QVERIFY(channel.speak(QStringLiteral("坏")));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 1, 10000);
    QCOMPARE(fallbackCalls, 1);
    QCOMPARE(failed.count(), 0);
    QCOMPARE(fallbackNotice.count(), 1);
    QCOMPARE(fallbackNotice.at(0).at(0).toString(),
             QStringLiteral("插件合成失败（重试后仍失败）"));
    player.completePlayback();
    QVERIFY(!channel.isBusy());

    // 双链都失败 → speechFailed（AppController 据此冒头顶气泡）。
    fallbackOk = false;
    QVERIFY(channel.speak(QStringLiteral("再坏")));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
    QCOMPARE(fallbackCalls, 2);
    QCOMPARE(fallbackNotice.count(), 1);  // 兜底没出声，不发「改用本地语音」
    QVERIFY(!channel.isBusy());
}

void TestM3b2::edgeTtsLiveProbe() {
    // 真实微软 edge 联调用例：默认跳过；设 PET_CPP_EDGE_LIVE=1 后运行（需可直连外网）。
    if (qEnvironmentVariable("PET_CPP_EDGE_LIVE").trimmed().isEmpty())
        QSKIP("未设置 PET_CPP_EDGE_LIVE，跳过真实 edge 合成联调");
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    pet::EdgeTts tts;
    QSignalSpy spy(&tts, &pet::EdgeTts::finished);
    QVERIFY(tts.synthesize(QStringLiteral("你好，我是鲸鱼娘。"), cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 55000);
    const pet::EdgeTtsResult result = spy.at(0).at(0).value<pet::EdgeTtsResult>();
    QVERIFY2(result.kind == pet::EdgeTtsResult::Kind::Audio, qPrintable(result.message));
    pet::PcmClip clip;
    QString error;
    QVERIFY2(pet::decodeAudioFile(result.audioPath, &clip, &error), qPrintable(error));
    QVERIFY(clip.durationMs() > 300);
    qInfo().noquote() << QStringLiteral("真实 edge TTS：音色=%1 时长=%2ms 采样率=%3 尝试=%4")
                             .arg(result.voice)
                             .arg(clip.durationMs())
                             .arg(clip.sampleRate)
                             .arg(result.attempts);
}

QTEST_MAIN(TestM3b2)
#include "test_m3b2.moc"
