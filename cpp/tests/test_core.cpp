#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "core/CharacterLibrary.h"
#include "core/ClipPlayer.h"
#include "core/Config.h"
#include "core/Paths.h"
#include "ui/PetWindow.h"
#include "ui/SpeechBubble.h"

class TestCore : public QObject {
    Q_OBJECT

private slots:
    void configDefaultsWhenMissing();
    void configRoundTrip();
    void configCorruptFallsBackToDefaults();
    void configPartialAndDirtyFields();
    void assetsDirResolvesFromRepo();
    void windowFlagsAndTrayIcon();
    void configSelfTalkFieldsRoundTrip();
    void characterLibraryIndexesClips();
    void webmDecodeKeepsAlphaAndRewindWorks();
    void clipPlayerPlaysFramesAndFinishes();
    void clipPlayerLoopKeepsProducingFrames();
    void speechBubbleHoldPausesAutoHide();
    void speechBubbleNewContentClearsHold();
    void petWindowClickGateAndBubble();
    void petWindowShowsIdleAndClickByMouse();
};

void TestCore::configDefaultsWhenMissing() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().character, QStringLiteral("dafeiyu"));
    QCOMPARE(store.config().windowPos, QPoint(-1, -1));
    QCOMPARE(store.config().clickSoundVolume, 70);
    QVERIFY(store.config().clickSoundEnabled);
    QVERIFY(!store.config().clickThrough);
    QVERIFY(store.filePath().endsWith(QStringLiteral("cpp-config.json")));
}

void TestCore::configRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        store.config().character = QStringLiteral("dafeiyu");
        store.config().windowPos = QPoint(200, 150);
        store.config().clickThrough = true;
        store.config().clickSoundEnabled = false;
        store.config().clickSoundVolume = 35;
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QCOMPARE(reloaded.config().character, QStringLiteral("dafeiyu"));
    QCOMPARE(reloaded.config().windowPos, QPoint(200, 150));
    QCOMPARE(reloaded.config().clickThrough, true);
    QCOMPARE(reloaded.config().clickSoundEnabled, false);
    QCOMPARE(reloaded.config().clickSoundVolume, 35);
}

void TestCore::configCorruptFallsBackToDefaults() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ this is not json");
    file.close();

    pet::ConfigStore store(tmp.path());
    QVERIFY(!store.load());
    QVERIFY(!store.lastError().isEmpty());
    QCOMPARE(store.config().character, QStringLiteral("dafeiyu"));
    QCOMPARE(store.config().windowPos, QPoint(-1, -1));
}

void TestCore::configPartialAndDirtyFields() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    const QJsonObject window{{QStringLiteral("x"), QStringLiteral("bad")}, {QStringLiteral("y"), 42}};
    const QJsonObject root{{QStringLiteral("character"), QStringLiteral("  xiaoke  ")},
                           {QStringLiteral("window"), window},
                           {QStringLiteral("click_sound_volume"), 250},
                           {QStringLiteral("click_through"), QStringLiteral("yes")}};
    QFile file(QDir(tmp.path()).filePath(QStringLiteral("cpp-config.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QJsonDocument(root).toJson());
    file.close();

    pet::ConfigStore store(tmp.path());
    QVERIFY(store.load());
    QCOMPARE(store.config().character, QStringLiteral("xiaoke"));
    QCOMPARE(store.config().windowPos, QPoint(-1, 42));   // 脏 x 回退 -1，好字段 y 保留
    QCOMPARE(store.config().clickSoundVolume, 100);       // 越界夹到 0-100
    QCOMPARE(store.config().clickThrough, false);         // 类型不对取默认
}

void TestCore::assetsDirResolvesFromRepo() {
    const QString repoAssets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    const QString resolved = pet::resolveAssetsDir(repoAssets);
    QVERIFY2(!resolved.isEmpty(), qPrintable(repoAssets));
    QVERIFY(QFileInfo::exists(QDir(resolved).filePath(QStringLiteral("icon.ico"))));
    QVERIFY(QFileInfo::exists(
        QDir(resolved).filePath(QStringLiteral("characters/dafeiyu/videos/manifest.json"))));
    QVERIFY(pet::resolveAssetsDir(QDir(QStringLiteral(PET_CPP_REPO_ROOT))
                                      .filePath(QStringLiteral("no-such-assets")))
                .isEmpty());
}

void TestCore::windowFlagsAndTrayIcon() {
    const QString assets =
        QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    const Qt::WindowFlags flags = window.windowFlags();
    QVERIFY(flags.testFlag(Qt::FramelessWindowHint));
    QVERIFY(flags.testFlag(Qt::WindowStaysOnTopHint));
    QVERIFY(flags.testFlag(Qt::Tool));
    QVERIFY(flags.testFlag(Qt::WindowDoesNotAcceptFocus));
    QVERIFY(window.testAttribute(Qt::WA_TranslucentBackground));
    QVERIFY(!window.trayIcon().isNull());
    QCOMPARE(window.size(), QSize(461, 259));
}


void TestCore::configSelfTalkFieldsRoundTrip() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QVERIFY(!store.config().clickShowSelfTalk);
        QVERIFY(!store.config().selfTalkEnabled);
        QCOMPARE(store.config().selfTalkTexts.size(), 5);
        QCOMPARE(store.config().selfTalkTexts.first(), QStringLiteral("好女孩……"));
        QCOMPARE(store.config().selfTalkDurationSeconds, 3.2);
        store.config().clickShowSelfTalk = true;
        store.config().selfTalkEnabled = true;
        store.config().selfTalkTexts = {QStringLiteral("第一句"), QStringLiteral("第二句")};
        store.config().selfTalkDurationSeconds = 5.5;
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.config().clickShowSelfTalk);
    QVERIFY(reloaded.config().selfTalkEnabled);
    QCOMPARE(reloaded.config().selfTalkTexts, QStringList({QStringLiteral("第一句"), QStringLiteral("第二句")}));
    QCOMPARE(reloaded.config().selfTalkDurationSeconds, 5.5);

    // 脏字段容错：类型不对/越界回退默认，不崩。
    const QJsonObject root{{QStringLiteral("click_show_self_talk"), QStringLiteral("yes")},
                           {QStringLiteral("self_talk_texts"), QStringLiteral("not-array")},
                           {QStringLiteral("self_talk_duration_seconds"), 9999.0}};
    const pet::Config cfg = pet::Config::fromJson(root);
    QCOMPARE(cfg.clickShowSelfTalk, false);
    QCOMPARE(cfg.selfTalkTexts.size(), 5);
    QCOMPARE(cfg.selfTalkDurationSeconds, 300.0);
}

void TestCore::characterLibraryIndexesClips() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QString error;
    QVERIFY2(lib.load(assets, QStringLiteral("shenshen"), &error), qPrintable(error));
    QCOMPARE(lib.characterId(), QStringLiteral("dafeiyu"));
    QVERIFY(!lib.idleClip().path.isEmpty());
    QVERIFY(lib.idleClip().path.endsWith(QStringLiteral("待机呼吸休闲.webm")));
    QCOMPARE(lib.clickClips().size(), 5);
    QVERIFY(!lib.dragClip().path.isEmpty());
    QCOMPARE(lib.turnClips().size(), 1);
    QCOMPARE(lib.moveClips().size(), 3);
    QCOMPARE(lib.randomClips().size(), 89);
    QVERIFY(lib.bodyBox().isValid());
    QCOMPARE(lib.bodyBox().x(), 212);
    QCOMPARE(lib.bodyBox().width(), 428 - 212);
    QVERIFY(lib.headBox().isValid());

    pet::CharacterLibrary missing;
    QVERIFY(!missing.load(assets, QStringLiteral("no-such-character"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!missing.isValid());
}

void TestCore::webmDecodeKeepsAlphaAndRewindWorks() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    pet::media::WebmClip clip;
    QString error;
    QVERIFY2(clip.open(lib.idleClip().path, &error), qPrintable(error));
    QCOMPARE(clip.info().codec, QStringLiteral("libvpx-vp9"));
    QVERIFY(clip.info().fps > 23.0 && clip.info().fps < 25.0);
    QVERIFY(clip.info().durationSeconds > 9.0);

    QImage frame;
    QVERIFY(clip.decodeNext(&frame));
    QCOMPARE(frame.size(), QSize(640, 360));
    QCOMPARE(frame.format(), QImage::Format_RGBA8888);
    QVERIFY2(qAlpha(frame.pixel(2, 2)) < 16, "背景角落必须透明（alpha 保留）");
    QVERIFY2(qAlpha(frame.pixel(320, 180)) > 200, "角色身体区域必须不透明");
    QVERIFY(clip.info().hasAlpha);

    QImage second;
    QVERIFY(clip.decodeNext(&second));
    QCOMPARE(second.size(), QSize(640, 360));

    QVERIFY(clip.rewind());
    QImage again;
    QVERIFY(clip.decodeNext(&again));
    QCOMPARE(again.size(), QSize(640, 360));
    QVERIFY2(qAlpha(again.pixel(2, 2)) < 16, "rewind 后仍保留 alpha");
}

void TestCore::clipPlayerPlaysFramesAndFinishes() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    pet::ClipPlayer player;
    QSignalSpy frames(&player, &pet::ClipPlayer::frameReady);
    QSignalSpy finished(&player, &pet::ClipPlayer::clipFinished);
    QString error;
    QVERIFY2(player.playFile(lib.idleClip().path, /*loop=*/false, /*frameLimit=*/3, &error),
             qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 1, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(finished.count(), 1, 5000);
    QVERIFY(frames.count() >= 1);
    const QImage first = frames.at(0).at(0).value<QImage>();
    QCOMPARE(first.size(), QSize(640, 360));
    QVERIFY(!player.isPlaying());
}

void TestCore::clipPlayerLoopKeepsProducingFrames() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    pet::ClipPlayer player;
    QSignalSpy frames(&player, &pet::ClipPlayer::frameReady);
    QSignalSpy finished(&player, &pet::ClipPlayer::clipFinished);
    QString error;
    QVERIFY2(player.playFile(lib.idleClip().path, /*loop=*/true, 0, &error), qPrintable(error));
    QTRY_VERIFY_WITH_TIMEOUT(frames.count() >= 4, 5000);
    QVERIFY(frames.count() >= 4);
    QCOMPARE(finished.count(), 0);
    QVERIFY(player.isPlaying());
    QVERIFY(player.isLooping());
    player.stop();
    QVERIFY(!player.isPlaying());

    // 打不开的文件：返回 false 并给原因，不启动线程。
    QVERIFY(!player.playFile(QDir(assets).filePath(QStringLiteral("no-such.webm")), true, 0, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!player.isPlaying());
}

void TestCore::speechBubbleHoldPausesAutoHide() {
    pet::SpeechBubble bubble;
    bubble.showText(QStringLiteral("很长的回复"), QPoint(400, 400), 60000);
    QVERIFY(bubble.isVisible());
    QCOMPARE(bubble.text(), QStringLiteral("很长的回复"));
    QVERIFY(bubble.remainingAutoHideMs() > 0);

    QVERIFY(bubble.holdAutoHide());
    QVERIFY(bubble.isHoldingAutoHide());
    const int held = bubble.remainingAutoHideMs();
    QVERIFY(held > 0 && held <= 60000);
    QVERIFY(bubble.holdAutoHide());  // 幂等：重复暂停不覆盖剩余
    QCOMPARE(bubble.remainingAutoHideMs(), held);
    QTest::qWait(350);  // 暂停期间不受倒计时影响
    QVERIFY(bubble.isVisible());
    QCOMPARE(bubble.remainingAutoHideMs(), held);

    QVERIFY(bubble.releaseAutoHide());
    QVERIFY(!bubble.isHoldingAutoHide());
    QVERIFY(bubble.remainingAutoHideMs() > 0);
    QVERIFY(bubble.remainingAutoHideMs() <= held);
    QVERIFY(!bubble.releaseAutoHide());  // 没暂停时恢复是 no-op
    bubble.dismiss();
    QVERIFY(!bubble.isVisible());
    QVERIFY(!bubble.isHoldingAutoHide());
}

void TestCore::speechBubbleNewContentClearsHold() {
    pet::SpeechBubble bubble;
    bubble.showText(QStringLiteral("旧气泡"), QPoint(400, 400), 60000);
    QVERIFY(bubble.holdAutoHide());
    QVERIFY(bubble.isHoldingAutoHide());
    bubble.showText(QStringLiteral("新气泡"), QPoint(400, 400), 60000);
    QVERIFY(!bubble.isHoldingAutoHide());
    QCOMPARE(bubble.text(), QStringLiteral("新气泡"));
    QVERIFY(bubble.remainingAutoHideMs() > 59000);
    bubble.dismiss();
    QVERIFY(!bubble.isHoldingAutoHide());
    QVERIFY(bubble.remainingAutoHideMs() == 0);
}

void TestCore::petWindowClickGateAndBubble() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;  // 单测不出声
    cfg.clickShowSelfTalk = false;
    window.applyConfig(cfg);

    QVERIFY(window.triggerClickReaction());
    QVERIFY(window.clickGateActive());
    QVERIFY2(!window.triggerClickReaction(), "点击回应未结束再次点击必须被门禁忽略");

    // 模拟点击动画播完（私有槽可经元对象调用）：无气泡 → 门禁解除。
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QVERIFY(!window.clickGateActive());

    // 开启点击自言自语：动画播完但气泡还在屏上，门禁仍生效；气泡消失才解除。
    cfg.clickShowSelfTalk = true;
    cfg.selfTalkDurationSeconds = 60.0;
    window.applyConfig(cfg);
    QVERIFY(window.triggerClickReaction());
    QVERIFY(window.clickGateActive());
    QVERIFY(window.bubble()->isVisible());
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QVERIFY2(window.clickGateActive(), "气泡还在屏上时门禁不能解除");
    QVERIFY2(!window.triggerClickReaction(), "气泡还在时再次点击仍被忽略");
    window.bubble()->dismiss();
    QVERIFY(!window.clickGateActive());
    QVERIFY(!window.bubble()->isVisible());
}

void TestCore::petWindowShowsIdleAndClickByMouse() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.clickShowSelfTalk = true;
    cfg.selfTalkDurationSeconds = 60.0;
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    // 真实绘制路径：透明角落 + 角色主体不透明（说明 webm alpha 确实画进了窗口）。
    const QImage shot = window.grab().toImage().convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(shot.size(), QSize(461, 259));
    QVERIFY2(qAlpha(shot.pixel(2, 2)) < 16, "窗口角落应透明");
    QVERIFY2(qAlpha(shot.pixel(230, 130)) > 200, "角色身体中心应不透明");

    // 鼠标真点击（不透明区）→ 触发点击回应 + 气泡 + 门禁。
    QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    QTRY_VERIFY_WITH_TIMEOUT(window.clickGateActive(), 2000);
    QVERIFY(window.bubble()->isVisible());
    QVERIFY(!window.triggerClickReaction());

    if (qEnvironmentVariableIsSet("PET_CPP_TEST_SHOT")) {
        const QString dir = qEnvironmentVariable("PET_CPP_TEST_SHOT");
        shot.save(QDir(dir).filePath(QStringLiteral("pet-window.png")));
        window.grab().toImage().save(QDir(dir).filePath(QStringLiteral("pet-window-click.png")));
        window.bubble()->grab().toImage().save(QDir(dir).filePath(QStringLiteral("bubble.png")));
    }
    window.close();
    QVERIFY(!window.isVisible());
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
