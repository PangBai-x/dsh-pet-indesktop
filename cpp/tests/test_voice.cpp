#include <QtTest>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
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
#include "core/ReplySpeechReader.h"
#include "core/SpeechText.h"
#include "core/VoiceChannel.h"
#include "core/VoicePlayer.h"
#include "platform/AudioOut.h"

namespace {

struct FakeHttpServer {
    QTcpServer server;
    std::function<QByteArray(const QString &method, const QString &path, const QByteArray &body)>
        handler;
    QList<QPair<QString, QString>> requests;
    QList<QByteArray> rawRequests;
    QList<QByteArray> bodies;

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
                    const QString method = firstLine.value(0).toUpper();
                    const QString path = QString::fromUtf8(firstLine.value(1));
                    requests.append({method, path});
                    rawRequests.append(head);
                    bodies.append(body);
                    const QByteArray response = handler(method, path, body);
                    sock->write(response);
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

/// 假语音播放器：不依赖真实音频设备，记录 PCM 并由测试手动触发播完。
class FakeVoicePlayer : public pet::VoicePlayer {
public:
    int plays = 0;
    bool playing = false;
    bool failPlay = false;
    pet::PcmClip lastClip;

    bool play(const pet::PcmClip &clip, int, QString *error) override {
        if (failPlay) {
            if (error != nullptr)
                *error = QStringLiteral("fake no device");
            return false;
        }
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

}  // namespace

class TestVoice : public QObject {
    Q_OBJECT

private slots:
    void speechTextCleanAndSplit();
    void audioClipDecodesWav();
    void audioClipDecodesMp3Fixture();
    void dshTtsFakeServerAndVerdicts();
    void voiceChannelSpeaksAndHandlesFailures();
    void replySpeechReaderDripsSentences();
    void voiceConfigFlagRoundTrip();
    void dshTtsRealServerProbe();
};

void TestVoice::speechTextCleanAndSplit() {
    using namespace pet::speech;
    QCOMPARE(stripActions(QStringLiteral("你好（尾巴摇）世界")), QStringLiteral("你好世界"));
    QCOMPARE(stripActions(QStringLiteral("（外（内）层）好")), QStringLiteral("好"));
    QCOMPARE(stripActions(QStringLiteral("hello（waving")), QStringLiteral("hello（waving"));
    QCOMPARE(stripActions(QStringLiteral("Hello (waving) world")), QStringLiteral("Hello world"));
    QCOMPARE(stripActions(QStringLiteral("【标题】留着")), QStringLiteral("【标题】留着"));

    const QString markdown = QStringLiteral(
        "## 标题\n**粗体** 文本 `code(x)` 和 [链接](http://example.com)\n![图](a.png)\n"
        "```\nint x = 1;\n```\n（笑）好呀。");
    const QString cleaned = cleanForSpeech(markdown);
    QVERIFY(cleaned.contains(QStringLiteral("标题")));
    QVERIFY(cleaned.contains(QStringLiteral("粗体 文本 code(x) 和 链接")));
    QVERIFY(cleaned.contains(QStringLiteral("代码略")));
    QVERIFY(!cleaned.contains(QStringLiteral("http://example.com")));
    QVERIFY(!cleaned.contains(QStringLiteral("（笑）")));
    QVERIFY(!cleaned.contains(QStringLiteral("##")));

    QCOMPARE(splitSentences(QStringLiteral("第一句。第二句！（动作）第三句？")),
             (QStringList{QStringLiteral("第一句。"), QStringLiteral("第二句！"),
                          QStringLiteral("第三句？")}));
    QVERIFY(splitSentences(QStringLiteral("（只有动作）")).isEmpty());
    QVERIFY(splitSentences(QStringLiteral("。。。")).isEmpty());
    QString longText;
    for (int i = 0; i < 30; ++i)
        longText += QStringLiteral("一二三四，");
    const QStringList parts = splitSentences(longText, 40);
    QVERIFY(parts.size() >= 2);
    for (const QString &part : parts)
        QVERIFY(part.size() <= 40);
    // 句尾动作剥掉后没有句号：尾巴按清洗后的文本取。
    QCOMPARE(tailSentence(QStringLiteral("你好（摇尾巴）。再见啦（挥手）")), QStringLiteral("再见啦"));
}

void TestVoice::audioClipDecodesWav() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QString wavPath = QDir(tmp.path()).filePath(QStringLiteral("tone.wav"));
    {
        QFile file(wavPath);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(makeTestWav(60, 8000, 1));
    }
    pet::PcmClip clip;
    QString error;
    QVERIFY2(pet::decodeAudioFile(wavPath, &clip, &error), qPrintable(error));
    QCOMPARE(clip.sampleRate, 8000);
    QCOMPARE(clip.channels, 1);
    QVERIFY(qAbs(clip.durationMs() - 60) <= 2);
    QCOMPARE(clip.pcm.size(), 8000 * 60 / 1000 * 2);

    // 非音频文件：显式失败，不崩。
    const QString junkPath = QDir(tmp.path()).filePath(QStringLiteral("junk.mp3"));
    {
        QFile junk(junkPath);
        QVERIFY(junk.open(QIODevice::WriteOnly));
        junk.write(QByteArray(400, 'z'));
    }
    pet::PcmClip bad;
    QVERIFY(!pet::decodeAudioFile(junkPath, &bad, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(bad.isEmpty());
}

void TestVoice::audioClipDecodesMp3Fixture() {
    // M4-T9-2 裁剪 FFmpeg 回归：真实 mp3（tests/data/audio_sample.mp3，24000 Hz
    // 单声道 1 s 正弦，libmp3lame 生成）必须继续解码成功——mp3float 解码器与
    // swresample 在裁剪配置里不可缺席。
    const QString mp3Path = QDir(QStringLiteral(PET_CPP_TEST_DATA_DIR))
                                .filePath(QStringLiteral("audio_sample.mp3"));
    QVERIFY(QFileInfo::exists(mp3Path));
    pet::PcmClip clip;
    QString error;
    QVERIFY2(pet::decodeAudioFile(mp3Path, &clip, &error), qPrintable(error));
    QCOMPARE(clip.sampleRate, 24000);
    QCOMPARE(clip.channels, 1);
    QVERIFY(qAbs(clip.durationMs() - 1000) <= 120);  // mp3 帧边界允许少量偏差
    QVERIFY(clip.pcm.size() >= 24000);               // ≥1s * 24000 * 2B 的一半（防静音截断）
}

void TestVoice::voiceConfigFlagRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().chatReplyVoiceEnabled, false);
        store.config().chatReplyVoiceEnabled = true;
        QVERIFY(store.save());
        QFile reread(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
        QVERIFY(reread.open(QIODevice::ReadOnly));
        const QJsonObject root = QJsonDocument::fromJson(reread.readAll()).object();
        QCOMPARE(root.value(QStringLiteral("chat_reply_voice_enabled")).toBool(false), true);
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.config().chatReplyVoiceEnabled);

    QTemporaryDir dirtyDir;
    QVERIFY(dirtyDir.isValid());
    QFile dirty(QDir(dirtyDir.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(dirty.open(QIODevice::WriteOnly));
    dirty.write(R"({"chat_reply_voice_enabled":"yes"})");
    dirty.close();
    pet::ConfigStore dirtyStore(dirtyDir.path());
    QVERIFY(dirtyStore.load());
    QCOMPARE(dirtyStore.config().chatReplyVoiceEnabled, false);
}

void TestVoice::dshTtsFakeServerAndVerdicts() {
    QVERIFY(!pet::DshTts::looksPlayableAudio(QByteArray(16, '\x01')));
    const QByteArray mp3 = QByteArray("\xff\xf3\xc4\xc4", 4) + QByteArray(400, '\x11');
    QVERIFY(pet::DshTts::looksPlayableAudio(mp3));
    QCOMPARE(pet::DshTts::fallbackCategory(QStringLiteral("DSH /pet/v1/tts HTTP 502：boom")),
             QStringLiteral("插件返回 HTTP 502"));
    QCOMPARE(pet::DshTts::fallbackCategory(QStringLiteral("DSH 语音合成请求失败：Connection timed out")),
             QStringLiteral("请求超时"));

    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    FakeHttpServer srv;
    srv.handler = [](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/tts")) {
            const QString text = QJsonDocument::fromJson(body).object().value(QStringLiteral("text")).toString();
            if (text == QStringLiteral("拒"))
                return httpResponse(403, "application/json", QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-disabled\",\"message\":\"这个档关了语音生成\"}}"));
            if (text == QStringLiteral("无言"))
                return httpResponse(422, "application/json", QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-nothing-to-speak\",\"message\":\"都是括号动作\"}}"));
            if (text == QStringLiteral("失败"))
                return httpResponse(502, "application/json", QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-failed\",\"message\":\"重试用完\"}}"));
            if (text == QStringLiteral("坏音频"))
                return httpResponse(200, "application/json", QByteArrayLiteral("{\"ok\":true,\"url\":\"/pet/v1/tts/deadbeefdeadbeef.mp3\",\"key\":\"deadbeefdeadbeef\",\"ring\":\"breeze-tts\"}"));
            return httpResponse(200, "application/json", QByteArrayLiteral("{\"ok\":true,\"url\":\"/pet/v1/tts/abcdef0123456789.mp3\",\"key\":\"abcdef0123456789\",\"cached\":false,\"ms\":123,\"ring\":\"breeze-tts\",\"ringName\":\"breeze\"}"));
        }
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/tts/abcdef0123456789.mp3"))
            return httpResponse(200, "audio/mpeg", QByteArray("\xff\xf3\xc4\xc4", 4) + QByteArray(400, '\x11'));
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/tts/deadbeefdeadbeef.mp3"))
            return httpResponse(200, "audio/mpeg", QByteArray(120, 'q'));
        return httpResponse(404, "application/json", QByteArrayLiteral("{}"));
    };
    QVERIFY(srv.listen());

    pet::DshTts ts;
    ts.setConnection({true, srv.baseUrl(), QStringLiteral("tok"), QStringLiteral("pet-ai")});
    QSignalSpy spy(&ts, &pet::DshTts::finished);

    QVERIFY(ts.synthesize(QStringLiteral("你好"), pet::TtsScope{QStringLiteral("sess-1"), QStringLiteral("pet-ai")}, cacheDir.path()));
    QVERIFY(ts.isBusy());
    QVERIFY(!ts.synthesize(QStringLiteral("忙"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 10000);
    pet::TtsOutcome out = spy.at(0).at(0).value<pet::TtsOutcome>();
    QCOMPARE(out.kind, pet::TtsOutcome::Kind::Audio);
    QCOMPARE(out.audioPath, QDir(cacheDir.path()).filePath(QStringLiteral("dsh-abcdef0123456789.mp3")));
    QCOMPARE(QFileInfo(out.audioPath).size(), 404);
    QCOMPARE(out.ringName, QStringLiteral("breeze"));
    QCOMPARE(srv.requests.size(), 2);
    const QByteArray firstHead = srv.rawRequests.at(0).toLower();
    QVERIFY(firstHead.contains("x-pet-strips-actions: 1"));
    QVERIFY(firstHead.contains("authorization: bearer tok"));
    const QJsonObject postBody = QJsonDocument::fromJson(srv.bodies.at(0)).object();
    QCOMPARE(postBody.value(QStringLiteral("text")).toString(), QStringLiteral("你好"));
    QCOMPARE(postBody.value(QStringLiteral("session_id")).toString(), QStringLiteral("sess-1"));
    QCOMPARE(postBody.value(QStringLiteral("entry")).toString(), QStringLiteral("pet-ai"));
    QVERIFY(!ts.isBusy());

    // 同 key 再合成：本地缓存命中，只发 POST、不再 GET。
    QVERIFY(ts.synthesize(QStringLiteral("你好"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 2, 10000);
    QCOMPARE(spy.at(1).at(0).value<pet::TtsOutcome>().kind, pet::TtsOutcome::Kind::Audio);
    QCOMPARE(srv.requests.size(), 3);
    QCOMPARE(srv.requests.last().first, QStringLiteral("POST"));

    QVERIFY(ts.synthesize(QStringLiteral("拒"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 3, 10000);
    out = spy.at(2).at(0).value<pet::TtsOutcome>();
    QCOMPARE(out.kind, pet::TtsOutcome::Kind::Refused);
    QVERIFY(out.message.contains(QStringLiteral("关了语音生成")));

    QVERIFY(ts.synthesize(QStringLiteral("无言"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 4, 10000);
    QCOMPARE(spy.at(3).at(0).value<pet::TtsOutcome>().kind, pet::TtsOutcome::Kind::NothingToSpeak);

    QVERIFY(ts.synthesize(QStringLiteral("失败"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 5, 10000);
    out = spy.at(4).at(0).value<pet::TtsOutcome>();
    QCOMPARE(out.kind, pet::TtsOutcome::Kind::Failed);
    QVERIFY(out.message.contains(QStringLiteral("HTTP 502")));
    QCOMPARE(out.category, QStringLiteral("插件合成失败（重试后仍失败）"));

    QVERIFY(ts.synthesize(QStringLiteral("坏音频"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 6, 10000);
    out = spy.at(5).at(0).value<pet::TtsOutcome>();
    QCOMPARE(out.kind, pet::TtsOutcome::Kind::Failed);
    QVERIFY(out.message.contains(QStringLiteral("不是可播放音频")));
    QVERIFY(!QFileInfo::exists(QDir(cacheDir.path()).filePath(QStringLiteral("dsh-deadbeefdeadbeef.mp3"))));
}

void TestVoice::voiceChannelSpeaksAndHandlesFailures() {
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    const QByteArray wav = makeTestWav(120, 8000, 1);
    FakeHttpServer srv;
    srv.handler = [](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/tts")) {
            const QString text = QJsonDocument::fromJson(body).object().value(QStringLiteral("text")).toString();
            if (text == QStringLiteral("拒"))
                return httpResponse(403, "application/json", QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-disabled\",\"message\":\"这个档关了语音生成\"}}"));
            if (text == QStringLiteral("坏"))
                return httpResponse(502, "application/json", QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"tts-failed\",\"message\":\"重试用完\"}}"));
            if (text == QStringLiteral("假音频"))
                return httpResponse(200, "application/json", QByteArrayLiteral("{\"ok\":true,\"url\":\"/pet/v1/tts/1111222233334444.mp3\",\"key\":\"1111222233334444\"}"));
            return httpResponse(200, "application/json", QByteArrayLiteral("{\"ok\":true,\"url\":\"/pet/v1/tts/abcdef0123456789.mp3\",\"key\":\"abcdef0123456789\",\"ringName\":\"breeze\"}"));
        }
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/tts/abcdef0123456789.mp3"))
            return httpResponse(200, "audio/mpeg", makeTestWav(120, 8000, 1));
        if (method == QLatin1String("GET") && path == QLatin1String("/pet/v1/tts/1111222233334444.mp3"))
            return httpResponse(200, "audio/mpeg", QByteArray("\xff\xf3\xc4\xc4", 4) + QByteArray(400, 'z'));
        return httpResponse(404, "application/json", QByteArrayLiteral("{}"));
    };
    QVERIFY(srv.listen());

    FakeVoicePlayer player;
    pet::VoiceChannel channel(cacheDir.path(), &player);
    channel.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QSignalSpy finished(&channel, &pet::VoiceChannel::speechFinished);
    QSignalSpy failed(&channel, &pet::VoiceChannel::speechFailed);
    QSignalSpy refused(&channel, &pet::VoiceChannel::speechRefused);
    QSignalSpy duck(&channel, &pet::VoiceChannel::speakingChanged);

    QVERIFY(channel.speak(QStringLiteral("你好。"), QStringLiteral("s1"), QStringLiteral("pet-ai"), QStringLiteral("测试")));
    QVERIFY(channel.isBusy());
    QVERIFY(!channel.speak(QStringLiteral("忙"), {}, {}, {}));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 1, 10000);
    QVERIFY(channel.isSpeaking());
    QCOMPARE(player.lastClip.sampleRate, 8000);
    QCOMPARE(player.lastClip.channels, 1);
    QVERIFY(qAbs(player.lastClip.durationMs() - 120) <= 2);
    QCOMPARE(duck.count(), 1);
    QCOMPARE(duck.at(0).at(0).toBool(), true);
    player.completePlayback();
    QCOMPARE(finished.count(), 1);
    QCOMPARE(finished.at(0).at(0).toString(), QStringLiteral("你好。"));
    QVERIFY(!channel.isBusy());
    QCOMPARE(duck.count(), 2);
    QCOMPARE(duck.at(1).at(0).toBool(), false);
    QCOMPARE(failed.count(), 0);

    // 播放失败（无设备）：显式报错；此时还没注入兜底钩子。
    player.failPlay = true;
    QVERIFY(channel.speak(QStringLiteral("再试。")));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 10000);
    QVERIFY(failed.at(0).at(1).toString().contains(QStringLiteral("语音播放失败")));
    QVERIFY(!channel.isBusy());
    player.failPlay = false;

    QVERIFY(channel.speak(QStringLiteral("拒")));
    QTRY_COMPARE_WITH_TIMEOUT(refused.count(), 1, 10000);
    QVERIFY(refused.at(0).at(1).toString().contains(QStringLiteral("关了语音生成")));
    QCOMPARE(failed.count(), 1);
    QVERIFY(!channel.isBusy());

    QVERIFY(channel.speak(QStringLiteral("坏")));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 2, 10000);
    QVERIFY(failed.at(1).at(1).toString().contains(QStringLiteral("HTTP 502")));
    QVERIFY(!channel.isBusy());

    QVERIFY(channel.speak(QStringLiteral("假音频")));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 3, 10000);
    QVERIFY(failed.at(2).at(1).toString().contains(QStringLiteral("语音解码失败")));
    QVERIFY(!channel.isBusy());

    // DSH 未启用：显式提示，不阻塞。
    channel.setConnection({false, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    QVERIFY(channel.speak(QStringLiteral("离线")));
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 4, 10000);
    QVERIFY(failed.at(3).at(1).toString().contains(QStringLiteral("还没连接 DSH")));
    QVERIFY(!channel.isBusy());

    // 注入兜底钩子后：失败改走兜底（返回同一 WAV 路径）→ 正常播放念完。
    channel.setConnection({true, srv.baseUrl(), QString(), QStringLiteral("pet-ai")});
    const QString fallbackWav = QDir(cacheDir.path()).filePath(QStringLiteral("fallback.wav"));
    {
        QFile file(fallbackWav);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(wav);
    }
    bool fallbackCalled = false;
    channel.setFallbackSynth(
        [&](const QString &, std::function<void(bool, const QString &, const QString &)> done) {
            fallbackCalled = true;
            done(true, fallbackWav, QString());
        });
    QVERIFY(channel.speak(QStringLiteral("坏")));
    QTRY_COMPARE_WITH_TIMEOUT(player.plays, 2, 10000);
    QVERIFY(fallbackCalled);
    QVERIFY(channel.isSpeaking());
    QCOMPARE(failed.count(), 4);
    player.completePlayback();
    QCOMPARE(finished.count(), 2);
    QVERIFY(!channel.isBusy());
}

void TestVoice::replySpeechReaderDripsSentences() {
    pet::ReplySpeechReader reader;
    bool enabled = true;
    bool idle = true;
    QStringList spoken;
    reader.setEnabled([&enabled]() { return enabled; });
    reader.setIdle([&idle]() { return idle; });
    reader.setSpeak([&spoken](const QString &sentence, const QString &sessionId, const QString &entry) {
        spoken.append(sentence + QLatin1Char('|') + sessionId + QLatin1Char('|') + entry);
        return true;
    });

    QSignalSpy fedSpy(&reader, &pet::ReplySpeechReader::fed);
    reader.feed(QStringLiteral("第一句。第二句！"), QStringLiteral("sess"), QStringLiteral("pet-ai"));
    QCOMPARE(fedSpy.count(), 1);
    QCOMPARE(fedSpy.at(0).at(0).toInt(), 2);
    QCOMPARE(spoken.size(), 1);
    QCOMPARE(spoken.at(0), QStringLiteral("第一句。|sess|pet-ai"));
    QCOMPARE(reader.pending(), 1);

    // 通道忙：250ms 后重试，忙时不丢不抢。
    idle = false;
    QTest::qWait(340);
    QCOMPARE(spoken.size(), 1);
    QCOMPARE(reader.pending(), 1);
    idle = true;
    QTRY_COMPARE_WITH_TIMEOUT(spoken.size(), 2, 2000);
    QCOMPARE(spoken.at(1), QStringLiteral("第二句！|sess|pet-ai"));
    QCOMPARE(reader.pending(), 0);

    // 新回复替换未播句。
    idle = false;
    reader.feed(QStringLiteral("新一。新二。"), QStringLiteral("s2"), QStringLiteral("pet-ai"));
    QCOMPARE(reader.pending(), 2);
    reader.feed(QStringLiteral("替换句。"), QStringLiteral("s3"), QStringLiteral("pet-ai"));
    QCOMPARE(reader.pending(), 1);
    idle = true;
    QTRY_COMPARE_WITH_TIMEOUT(spoken.size(), 3, 2000);
    QCOMPARE(spoken.last(), QStringLiteral("替换句。|s3|pet-ai"));

    // 关掉开关：清队不再念；整句动作拆不出句子不送。
    enabled = false;
    reader.feed(QStringLiteral("不该念。"));
    reader.pump();
    QCOMPARE(reader.pending(), 0);
    enabled = true;
    reader.feed(QStringLiteral("（只有动作）"));
    QCOMPARE(reader.pending(), 0);

    // stop：清掉排队与已排的延迟重试。
    idle = false;
    reader.feed(QStringLiteral("A。B。"), QStringLiteral("s4"), QStringLiteral("pet-ai"));
    QCOMPARE(reader.pending(), 2);
    reader.stop();
    QCOMPARE(reader.pending(), 0);
    idle = true;
    QTest::qWait(320);
    QCOMPARE(spoken.size(), 3);

    // speakNow 返回值（4.4.195 点击语音门禁用）：排入句子 true、拆不出句子 false。
    QVERIFY(reader.speakNow(QStringLiteral("手动一句。")));
    QCOMPARE(spoken.size(), 4);
    QCOMPARE(spoken.last(), QStringLiteral("手动一句。||"));
    QVERIFY(!reader.speakNow(QStringLiteral("（只有动作）")));
    QCOMPARE(spoken.size(), 4);

    // 来源替换 + 优先级排序：同来源只留最新一条；高优先（数值小）先念。
    idle = false;
    reader.feed(QStringLiteral("低优先。"), QStringLiteral("sA"), QStringLiteral("pet-ai"),
                QStringLiteral("normal"), 2);
    reader.feed(QStringLiteral("高优先旧。"), QStringLiteral("sB"), QStringLiteral("pet-ai"),
                QStringLiteral("proactive:pet-ai"), 0);
    reader.feed(QStringLiteral("高优先新。"), QStringLiteral("sC"), QStringLiteral("pet-ai"),
                QStringLiteral("proactive:pet-ai"), 0);
    QCOMPARE(reader.pending(), 2);
    idle = true;
    QTRY_COMPARE_WITH_TIMEOUT(spoken.size(), 6, 2000);
    QCOMPARE(spoken.at(4), QStringLiteral("高优先新。|sC|pet-ai"));
    QCOMPARE(spoken.at(5), QStringLiteral("低优先。|sA|pet-ai"));
}

void TestVoice::dshTtsRealServerProbe() {
    // 真实 DSH TTS 联调用例：默认跳过；设 PET_CPP_DSH_URL=http://<host>:3001 后运行。
    const QString url = qEnvironmentVariable("PET_CPP_DSH_URL").trimmed();
    if (url.isEmpty())
        QSKIP("未设置 PET_CPP_DSH_URL，跳过真实 DSH TTS 联调");
    const QString token = qEnvironmentVariable("PET_CPP_DSH_TOKEN").trimmed();
    QTemporaryDir cacheDir;
    QVERIFY(cacheDir.isValid());
    pet::DshTts ts;
    ts.setConnection({true, url, token, QStringLiteral("pet-ai")});
    QSignalSpy spy(&ts, &pet::DshTts::finished);
    QVERIFY(ts.synthesize(QStringLiteral("你好，我是鲸鱼娘。"), {}, cacheDir.path()));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 40000);
    const pet::TtsOutcome out = spy.at(0).at(0).value<pet::TtsOutcome>();
    QCOMPARE(out.kind, pet::TtsOutcome::Kind::Audio);
    QVERIFY2(!out.audioPath.isEmpty(), qPrintable(out.message));
    QVERIFY(!out.ringName.isEmpty());
    pet::PcmClip clip;
    QString error;
    QVERIFY2(pet::decodeAudioFile(out.audioPath, &clip, &error), qPrintable(error));
    QVERIFY(clip.durationMs() > 300);
    qInfo().noquote()
        << QStringLiteral("真实 DSH TTS：环=%1 key=%2 时长=%3ms 采样率=%4 声道=%5 缓存=%6")
               .arg(out.ringName, out.key)
               .arg(clip.durationMs())
               .arg(clip.sampleRate)
               .arg(clip.channels)
               .arg(out.cached ? QStringLiteral("插件命中") : QStringLiteral("新合成"));
    if (qEnvironmentVariableIsSet("PET_CPP_DSH_PLAY")) {
        // 真实设备播放探针（默认关闭，仅真机听感核对时开）：winmm waveOut 播完整段
        pet::AudioOut audioOut;
        QSignalSpy playSpy(&audioOut, &pet::AudioOut::finished);
        QString playError;
        QVERIFY2(audioOut.play(clip, 100, &playError), qPrintable(playError));
        QTRY_COMPARE_WITH_TIMEOUT(playSpy.count(), 1, clip.durationMs() + 3000);
        qInfo().noquote() << QStringLiteral("真实设备播放完成：%1ms").arg(clip.durationMs());
    }
}

QTEST_MAIN(TestVoice)
#include "test_voice.moc"
