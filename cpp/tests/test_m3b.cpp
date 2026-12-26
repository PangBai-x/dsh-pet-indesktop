#include <QtTest>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>

#include <functional>

#include "core/Config.h"
#include "core/DshClient.h"
#include "core/HotkeySpec.h"
#include "core/ReplySpeechReader.h"
#include "core/VoiceChannel.h"
#include "core/VoiceInput.h"
#include "platform/AudioIn.h"
#include "platform/RawInputHotkeys.h"
#include "ui/ChatWindow.h"
#include "ui/UiTheme.h"
#include "ui/SettingsDialog.h"

namespace {

struct FakeHttpServer {
    QTcpServer server;
    std::function<QByteArray(const QString &method, const QString &path, const QByteArray &body)>
        handler;
    QList<QPair<QString, QString>> requests;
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
                    bodies.append(body);
                    const QByteArray response =
                        handler ? handler(method, path, body)
                                : QByteArrayLiteral("{\"ok\":true}");
                    const QByteArray header =
                        "HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: " +
                        QByteArray::number(response.size()) + "\r\nConnection: close\r\n\r\n";
                    sock->write(header + response);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
        return true;
    }

    QString baseUrl() const {
        return QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort());
    }
};

}  // namespace

class TestM3b : public QObject {
    Q_OBJECT

private slots:
    void hotkeySpecParseNormalize();
    void voiceInputHelpersAndStateMachine();
    void configVoiceVolumeAndHotkeysRoundTrip();
    void chatWindowManualReadButtons();
    void settingsDialogVoiceAndHotkeys();
    void rawInputHotkeysApplyReinstallAndDispatch();
    void rawInputHotkeysLegacyFallback();
    void dshClientTranscribeFakeServer();
    void replySpeechReaderSpeakNowBypassesAutoSwitch();
    void audioInStartStopOrExplicitError();
    void dshTranscribeRealServerProbe();
};

void TestM3b::hotkeySpecParseNormalize() {
    const auto parsed = pet::hotkey::parse(QStringLiteral("ctrl+alt+p"));
    QVERIFY(parsed.has_value());
    QCOMPARE(parsed->mods, pet::hotkey::kModControl | pet::hotkey::kModAlt);
    QCOMPARE(parsed->vk, int('P'));
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("alt+shift+ctrl+p")),
             QStringLiteral("Ctrl+Alt+Shift+P"));
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("P")), QString());
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("Ctrl+Alt")), QString());
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("Ctrl+Alt+é")), QString());
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("F9")), QStringLiteral("F9"));
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("Ctrl+Num+")), QStringLiteral("Ctrl+numplus"));
    QCOMPARE(pet::hotkey::display(QString()), QStringLiteral("未设置"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_P,
                                       Qt::ControlModifier | Qt::AltModifier),
             QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_F9, Qt::NoModifier), QStringLiteral("F9"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_Control, Qt::ControlModifier), QString());
    // R37：小键盘录制（KeypadModifier）与主键盘数字/运算符区分开，且可经 normalize 往返
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_5,
                                       Qt::ControlModifier | Qt::KeypadModifier),
             QStringLiteral("Ctrl+num5"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_5, Qt::ControlModifier),
             QStringLiteral("Ctrl+5"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_Plus,
                                       Qt::AltModifier | Qt::KeypadModifier),
             QStringLiteral("Alt+numplus"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_multiply,
                                       Qt::ControlModifier | Qt::KeypadModifier),
             QStringLiteral("Ctrl+num*"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_Minus,
                                       Qt::ControlModifier | Qt::KeypadModifier),
             QStringLiteral("Ctrl+num-"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_Period,
                                       Qt::ControlModifier | Qt::KeypadModifier),
             QStringLiteral("Ctrl+num."));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_Slash,
                                       Qt::ControlModifier | Qt::KeypadModifier),
             QStringLiteral("Ctrl+num/"));
    QCOMPARE(pet::hotkey::normalize(QStringLiteral("Ctrl+num5")),
             QStringLiteral("Ctrl+num5"));
    QCOMPARE(pet::hotkey::fromKeyEvent(Qt::Key_A,
                                       Qt::ControlModifier | Qt::KeypadModifier),
             QStringLiteral("Ctrl+A"));  // 非小键盘按键带 KeypadModifier 回退主键盘
    QCOMPARE(pet::hotkey::actionLabel(QStringLiteral("voice_record")),
             QStringLiteral("语音输入·录音开关"));
    QCOMPARE(pet::hotkey::configKey(QStringLiteral("voice_capture_send")),
             QStringLiteral("hotkey_voice_capture"));
}

void TestM3b::voiceInputHelpersAndStateMachine() {
    QByteArray pcm(3200, '\0');
    const QByteArray wav = pet::voiceinput::pcmToWav(pcm);
    QCOMPARE(wav.size(), 44 + pcm.size());
    QCOMPARE(wav.left(4), QByteArrayLiteral("RIFF"));
    QVERIFY(!pet::voiceinput::wavHasSpeech(wav));  // 纯静音
    QVERIFY(!pet::voiceinput::wavHasSpeech(pet::voiceinput::pcmToWav(QByteArray(100, '\0'))));

    QByteArray speech(3200, '\0');
    qToLittleEndian<qint16>(1200, reinterpret_cast<uchar *>(speech.data()));
    QVERIFY(pet::voiceinput::wavHasSpeech(pet::voiceinput::pcmToWav(speech)));

    pet::voiceinput::VoiceStateMachine sm;
    QCOMPARE(sm.toggleRecord().effect, QStringLiteral("start"));
    QCOMPARE(sm.state(), QStringLiteral("recording"));
    QCOMPARE(sm.send().effect, QStringLiteral("stop_send"));
    sm.forceSending();
    QCOMPARE(sm.succeedSend().state, QStringLiteral("idle"));
    QCOMPARE(sm.send().error, QStringLiteral("no_pending"));
    sm.toggleRecord();
    QCOMPARE(sm.toggleRecord().effect, QStringLiteral("cancel"));
    QCOMPARE(sm.state(), QStringLiteral("idle"));
    sm.toggleRecord();
    sm.forceSending();
    QCOMPARE(sm.failSend().state, QStringLiteral("pending"));
    QCOMPARE(sm.captureSend().effect, QStringLiteral("capture_send"));
}

void TestM3b::configVoiceVolumeAndHotkeysRoundTrip() {
    const pet::Config defaults = pet::Config::defaults();
    QCOMPARE(defaults.chatReplyVoiceVolume, 100);
    QVERIFY(defaults.hotkeyVoiceRecord.isEmpty());
    const QJsonObject dirty{
        {QStringLiteral("chat_reply_voice_volume"), 250},
        {QStringLiteral("hotkey_voice_record"), QStringLiteral("f9")},
        {QStringLiteral("hotkey_voice_send"), QStringLiteral("alt+ctrl+p")},
        {QStringLiteral("hotkey_voice_capture"), QStringLiteral("bad")},
    };
    const pet::Config cfg = pet::Config::fromJson(dirty);
    QCOMPARE(cfg.chatReplyVoiceVolume, 100);
    QCOMPARE(cfg.hotkeyVoiceRecord, QStringLiteral("F9"));
    QCOMPARE(cfg.hotkeyVoiceSend, QStringLiteral("Ctrl+Alt+P"));
    QCOMPARE(cfg.hotkeyVoiceCapture, QString());
    const QJsonObject out = cfg.toJson();
    QCOMPARE(out.value(QStringLiteral("chat_reply_voice_volume")).toInt(), 100);
    QCOMPARE(out.value(QStringLiteral("hotkey_voice_send")).toString(),
             QStringLiteral("Ctrl+Alt+P"));
    const QJsonObject low{{QStringLiteral("chat_reply_voice_volume"), -5}};
    QCOMPARE(pet::Config::fromJson(low).chatReplyVoiceVolume, 0);
}

void TestM3b::chatWindowManualReadButtons() {
    pet::ChatWindow window(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}));
    QVERIFY(!window.readAloudEnabled());
    QVERIFY(!window.stopReadEnabled());
    window.appendAssistantMessage(QStringLiteral("你好呀。"));
    QCOMPARE(window.lastAssistantText(), QStringLiteral("你好呀。"));
    QVERIFY(window.readAloudEnabled());

    QSignalSpy readSpy(&window, &pet::ChatWindow::readAloudRequested);
    QSignalSpy stopSpy(&window, &pet::ChatWindow::stopReadRequested);
    QPushButton *readBtn = nullptr;
    QPushButton *stopBtn = nullptr;
    for (QPushButton *button : window.findChildren<QPushButton *>()) {
        if (button->text() == QStringLiteral("朗读"))
            readBtn = button;
        else if (button->text() == QStringLiteral("停止朗读"))
            stopBtn = button;
    }
    QVERIFY(readBtn != nullptr && stopBtn != nullptr);
    readBtn->click();
    QCOMPARE(readSpy.count(), 1);
    window.setReadingState(true);
    QVERIFY(!window.readAloudEnabled());
    QVERIFY(window.stopReadEnabled());
    stopBtn->click();
    QCOMPARE(stopSpy.count(), 1);
    window.setReadingState(false);
    QVERIFY(window.readAloudEnabled());
    QVERIFY(!window.stopReadEnabled());

    window.beginAssistantReply();
    QVERIFY(!window.readAloudEnabled());
    window.appendAssistantDelta(QStringLiteral("流式"));
    window.appendAssistantDelta(QStringLiteral("回复"));
    window.finishAssistantReply(QStringLiteral("completed"));
    QCOMPARE(window.lastAssistantText(), QStringLiteral("流式回复"));
    QVERIFY(window.readAloudEnabled());
}

void TestM3b::settingsDialogVoiceAndHotkeys() {
    pet::Config cfg = pet::Config::defaults();
    cfg.chatReplyVoiceEnabled = true;
    cfg.chatReplyVoiceVolume = 42;
    cfg.hotkeyVoiceRecord = QStringLiteral("F9");
    cfg.hotkeyVoiceSend = QStringLiteral("Ctrl+Alt+P");
    pet::SettingsDialog dialog(pet::uitheme::themeForCharacter(QStringLiteral("dafeiyu"), {}, {}), QString(), cfg);
    QSignalSpy spy(&dialog, &pet::SettingsDialog::settingsApplied);
    dialog.accept();
    QCOMPARE(spy.count(), 1);
    const pet::Config out = spy.at(0).at(0).value<pet::Config>();
    QCOMPARE(out.chatReplyVoiceEnabled, true);
    QCOMPARE(out.chatReplyVoiceVolume, 42);
    QCOMPARE(out.hotkeyVoiceRecord, QStringLiteral("F9"));
    QCOMPARE(out.hotkeyVoiceSend, QStringLiteral("Ctrl+Alt+P"));
    QVERIFY(out.hotkeyLookScreen.isEmpty());
}

void TestM3b::rawInputHotkeysApplyReinstallAndDispatch() {
    if (!pet::RawInputHotkeys::isSupportedPlatform())
        QSKIP("非 Windows 平台不注册全局热键");
    pet::RawInputHotkeys hotkeys;
    QSignalSpy spy(&hotkeys, &pet::RawInputHotkeys::activated);
    QMap<QString, QString> bindings;
    bindings.insert(QStringLiteral("voice_send"), QStringLiteral("Ctrl+Alt+P"));
    const QList<pet::HotkeyFailure> failures = hotkeys.apply(bindings);
    QVERIFY2(failures.isEmpty(), qPrintable(failures.isEmpty() ? QString() : failures.first().reason));
    QCOMPARE(hotkeys.activeBindings().value(QStringLiteral("voice_send")),
             QStringLiteral("Ctrl+Alt+P"));
    if (hotkeys.rawInputActive()) {
        hotkeys.simulateRawKey(0x11, true);   // Ctrl
        hotkeys.simulateRawKey(0x12, true);   // Alt
        hotkeys.simulateRawKey(int('P'), true);
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("voice_send"));
        // 按住不放的自动重复只触发一次
        hotkeys.simulateRawKey(int('P'), true);
        QTest::qWait(80);
        QCOMPARE(spy.count(), 1);
        hotkeys.simulateRawKey(int('P'), false);
        hotkeys.simulateRawKey(0x11, false);
        hotkeys.simulateRawKey(0x12, false);
    } else {
        hotkeys.simulateHotkeyId(0xA5D0 + 3);  // voice_send = actions()[3]
        QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
        QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("voice_send"));
    }

    // 重装热键 100 次不崩溃，最终绑定仍正确。
    for (int i = 0; i < 100; ++i) {
        QMap<QString, QString> next;
        next.insert(QStringLiteral("voice_send"), i % 2 == 0 ? QStringLiteral("Ctrl+Alt+P")
                                                             : QStringLiteral("Ctrl+Alt+F9"));
        hotkeys.apply(next);
    }
    hotkeys.apply(bindings);
    QCOMPARE(hotkeys.activeBindings().value(QStringLiteral("voice_send")),
             QStringLiteral("Ctrl+Alt+P"));
    // 非法组合键报失败项，不影响合法项
    QMap<QString, QString> mixed = bindings;
    mixed.insert(QStringLiteral("voice_record"), QStringLiteral("bad"));
    const QList<pet::HotkeyFailure> mixedFailures = hotkeys.apply(mixed);
    QCOMPARE(mixedFailures.size(), 1);
    QCOMPARE(mixedFailures.first().action, QStringLiteral("voice_record"));
    hotkeys.clear();
    QVERIFY(hotkeys.activeBindings().isEmpty());
}

void TestM3b::rawInputHotkeysLegacyFallback() {
    if (!pet::RawInputHotkeys::isSupportedPlatform())
        QSKIP("非 Windows 平台不注册全局热键");
    pet::RawInputHotkeys hotkeys;
    QMap<QString, QString> bindings;
    bindings.insert(QStringLiteral("voice_send"), QStringLiteral("Ctrl+Alt+Shift+F23"));
    const QList<pet::HotkeyFailure> failures = hotkeys.apply(bindings, /*forceLegacy=*/true);
    QVERIFY(failures.isEmpty());
    QVERIFY(!hotkeys.rawInputActive());
    QVERIFY(hotkeys.legacyActive());
    QCOMPARE(hotkeys.activeBindings().value(QStringLiteral("voice_send")),
             QStringLiteral("Ctrl+Alt+Shift+F23"));
    QSignalSpy spy(&hotkeys, &pet::RawInputHotkeys::activated);
    if (hotkeys.hookActive()) {
        hotkeys.simulateLegacyKey(0x86, true,  // F23
                                  pet::hotkey::kModControl | pet::hotkey::kModAlt |
                                      pet::hotkey::kModShift);
    } else {
        hotkeys.simulateHotkeyId(0xA5D0 + 3);
    }
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    QCOMPARE(spy.at(0).at(0).toString(), QStringLiteral("voice_send"));
}

void TestM3b::dshClientTranscribeFakeServer() {
    FakeHttpServer server;
    QVERIFY(server.listen());
    server.handler = [](const QString &method, const QString &path, const QByteArray &body) {
        if (method == QLatin1String("POST") && path == QLatin1String("/pet/v1/stt")) {
            const QJsonObject obj = QJsonDocument::fromJson(body).object();
            if (obj.value(QStringLiteral("audio")).toString().isEmpty())
                return QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"invalid-audio\",\"message\":\"audio 必须是非空 base64 WAV\"}}");
            return QByteArrayLiteral("{\"ok\":true,\"text\":\"你好世界\"}");
        }
        return QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"not-found\",\"message\":\"nope\"}}");
    };

    pet::DshClient client;
    pet::DshConnection conn;
    conn.enabled = true;
    conn.baseUrl = server.baseUrl();
    conn.entry = QStringLiteral("pet-ai");
    client.setConnection(conn);
    QSignalSpy okSpy(&client, &pet::DshClient::transcribed);
    QSignalSpy failSpy(&client, &pet::DshClient::transcriptionFailed);
    QByteArray wav = pet::voiceinput::pcmToWav(QByteArray(320, '\0'));
    QVERIFY(client.transcribe(wav));
    QTRY_COMPARE_WITH_TIMEOUT(okSpy.count(), 1, 5000);
    QCOMPARE(okSpy.at(0).at(0).toString(), QStringLiteral("你好世界"));
    QCOMPARE(server.requests.size(), 1);
    QCOMPARE(server.requests.at(0).second, QStringLiteral("/pet/v1/stt"));
    const QJsonObject req = QJsonDocument::fromJson(server.bodies.at(0)).object();
    QCOMPARE(req.value(QStringLiteral("entry")).toString(), QStringLiteral("pet-ai"));
    QCOMPARE(QByteArray::fromBase64(req.value(QStringLiteral("audio")).toString().toLatin1()), wav);

    // 服务端返回错误体 → 显式 transcriptionFailed（带插件 message）
    server.handler = [](const QString &, const QString &, const QByteArray &) {
        return QByteArrayLiteral("{\"ok\":false,\"error\":{\"code\":\"stt-disabled\",\"message\":\"当前档未开放语音识别\"}}");
    };
    QVERIFY(client.transcribe(wav));
    QTRY_COMPARE_WITH_TIMEOUT(failSpy.count(), 1, 5000);
    QVERIFY(failSpy.at(0).at(0).toString().contains(QStringLiteral("当前档未开放语音识别")));
}

void TestM3b::replySpeechReaderSpeakNowBypassesAutoSwitch() {
    pet::ReplySpeechReader reader;
    bool idle = true;
    QStringList spoken;
    reader.setEnabled([]() { return false; });
    reader.setIdle([&idle]() { return idle; });
    reader.setSpeak([&spoken](const QString &sentence, const QString &, const QString &) {
        spoken.append(sentence);
        return true;
    });
    reader.feed(QStringLiteral("自动开关关着，不该念。"));
    QCOMPARE(reader.pending(), 0);
    reader.speakNow(QStringLiteral("第一句。第二句！"));
    QTRY_COMPARE_WITH_TIMEOUT(spoken.size(), 2, 2000);
    QCOMPARE(spoken.at(0), QStringLiteral("第一句。"));
    QCOMPARE(spoken.at(1), QStringLiteral("第二句！"));
    reader.stop();
    QCOMPARE(reader.pending(), 0);
}

void TestM3b::audioInStartStopOrExplicitError() {
    pet::AudioIn audio;
    QString error;
    if (!audio.start(&error)) {
        // 没有麦克风/被占用：必须显式报错（红线 7），不静默成功。
        QVERIFY(!error.isEmpty());
        QVERIFY(!audio.isRecording());
        return;
    }
    QVERIFY(audio.isRecording());
    QTest::qWait(200);
    const QByteArray wav = audio.stop(&error);
    QVERIFY(wav.size() > 44);
    QVERIFY(wav.startsWith("RIFF"));
    QVERIFY(!audio.isRecording());
}

void TestM3b::dshTranscribeRealServerProbe() {
    const QString url = qEnvironmentVariable("PET_CPP_DSH_URL").trimmed();
    if (url.isEmpty())
        QSKIP("未设置 PET_CPP_DSH_URL，跳过真实 DSH 语音转写联调");
    pet::DshClient client;
    pet::DshConnection conn;
    conn.enabled = true;
    conn.baseUrl = url;
    conn.token = qEnvironmentVariable("PET_CPP_DSH_TOKEN").trimmed();
    conn.entry = QStringLiteral("pet-ai");
    client.setConnection(conn);
    QSignalSpy okSpy(&client, &pet::DshClient::transcribed);
    QSignalSpy failSpy(&client, &pet::DshClient::transcriptionFailed);
    const QByteArray wav = pet::voiceinput::pcmToWav(QByteArray(3200, '\0'));
    QVERIFY(client.transcribe(wav, QStringLiteral("pet-ai")));
    QTRY_VERIFY_WITH_TIMEOUT(okSpy.count() + failSpy.count() >= 1, 20000);
    if (failSpy.count() > 0)
        QFAIL(qPrintable(failSpy.at(0).at(0).toString()));
    qInfo().noquote() << QStringLiteral("真实 DSH STT：转写=%1")
                             .arg(okSpy.at(0).at(0).toString());
}

QTEST_MAIN(TestM3b)
#include "test_m3b.moc"
