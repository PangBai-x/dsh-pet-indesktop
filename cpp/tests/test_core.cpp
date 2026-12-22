#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScreen>
#include <QSignalSpy>
#include <QTemporaryDir>

#include "core/CharacterLibrary.h"
#include "core/ClipPlayer.h"
#include "core/Config.h"
#include "core/Movement.h"
#include "core/Paths.h"
#include "core/Physics.h"
#include "ui/PetWindow.h"
#include "ui/SettingsDialog.h"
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
    void configBehaviorFieldsRoundTripAndClamp();
    void characterLibraryMoveMotions();
    void physicsReleaseVelocityAndThrow();
    void movementReachQuantizeProgress();
    void petWindowAutoTurnAndMove();
    void petWindowSelfTalkOnTimeout();
    void petWindowDragPhysicsThrow();
    void settingsDialogEmitsAppliedConfig();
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

void TestCore::configBehaviorFieldsRoundTripAndClamp() {
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());
    {
        pet::ConfigStore store(tmp.path());
        QVERIFY(store.load());
        QCOMPARE(store.config().selfTalkMinInterval, 20.0);
        QCOMPARE(store.config().selfTalkMaxInterval, 60.0);
        QVERIFY(!store.config().dragPhysics);
        QVERIFY(!store.config().noMove);
        QCOMPARE(store.config().throwStrength, QStringLiteral("standard"));
        QCOMPARE(store.config().facing, QStringLiteral("left"));

        store.config().dragPhysics = true;
        store.config().noMove = true;
        store.config().throwStrength = QStringLiteral("crazy");
        store.config().selfTalkMinInterval = 7.0;
        store.config().selfTalkMaxInterval = 9.0;
        store.config().facing = QStringLiteral("right");
        QVERIFY(store.save());
    }
    pet::ConfigStore reloaded(tmp.path());
    QVERIFY(reloaded.load());
    QVERIFY(reloaded.config().dragPhysics);
    QVERIFY(reloaded.config().noMove);
    QCOMPARE(reloaded.config().throwStrength, QStringLiteral("crazy"));
    QCOMPARE(reloaded.config().selfTalkMinInterval, 7.0);
    QCOMPARE(reloaded.config().selfTalkMaxInterval, 9.0);
    QCOMPARE(reloaded.config().facing, QStringLiteral("right"));

    // 脏字段容错：越界夹取、类型不对回默认、max<min 收成 min。
    const QJsonObject root{{QStringLiteral("drag_physics"), QStringLiteral("yes")},
                           {QStringLiteral("no_move"), 1},
                           {QStringLiteral("throw_strength"), QStringLiteral("ultra")},
                           {QStringLiteral("facing"), QStringLiteral("up")},
                           {QStringLiteral("self_talk_min_interval"), 99999.0},
                           {QStringLiteral("self_talk_max_interval"), 1.0}};
    const pet::Config cfg = pet::Config::fromJson(root);
    QVERIFY(!cfg.dragPhysics);
    QVERIFY(!cfg.noMove);
    QCOMPARE(cfg.throwStrength, QStringLiteral("standard"));
    QCOMPARE(cfg.facing, QStringLiteral("left"));
    QCOMPARE(cfg.selfTalkMinInterval, 3600.0);
    QCOMPARE(cfg.selfTalkMaxInterval, 3600.0);
}

void TestCore::characterLibraryMoveMotions() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::CharacterLibrary lib;
    QVERIFY(lib.load(assets, QStringLiteral("dafeiyu")));
    QCOMPARE(lib.moveStride(QStringLiteral("螃蟹走路")), 220.0);
    QCOMPARE(lib.moveStride(QStringLiteral("左转奔跑")), 240.0);
    QCOMPARE(lib.moveStride(QStringLiteral("漂浮踏步")), 90.0);
    QCOMPARE(lib.moveStride(QStringLiteral("没有这个动作")), 120.0);
    const QVector<double> curve = lib.moveCurve(QStringLiteral("左转奔跑"));
    QVERIFY(curve.size() > 100);
    QCOMPARE(curve.first(), 0.0);
    QCOMPARE(curve.last(), 1.0);
    QVERIFY(lib.moveCurve(QStringLiteral("没有这个动作")).isEmpty());
}

void TestCore::physicsReleaseVelocityAndThrow() {
    using namespace pet::physics;
    const QList<TrailSample> trail{{1.00, 0.0, 0.0},
                                   {1.03, 33.0, 0.0},
                                   {1.06, 66.0, 0.0},
                                   {1.08, 88.0, 0.0},
                                   {1.10, 110.0, 0.0}};
    const Velocity v = estimateReleaseVelocity(trail, 1.10, throwSpeedCap(QStringLiteral("standard")));
    QVERIFY(v.vx > 500.0);
    QVERIFY(qAbs(v.vy) < 1.0);
    // 快速甩动被软上限约束（不超过 cap）
    const Velocity capped = estimateReleaseVelocity(trail, 1.10, 800.0);
    QVERIFY(capped.speed() <= 800.0);
    QVERIFY(capped.vx > 0.0);
    // 停顿/样本不足/时间跨度过短 → 零速
    QCOMPARE(estimateReleaseVelocity(trail, 1.50).speed(), 0.0);
    QCOMPARE(estimateReleaseVelocity({TrailSample{1.0, 0.0, 0.0}}, 1.0).speed(), 0.0);
    QCOMPARE(estimateReleaseVelocity({TrailSample{1.0, 0.0, 0.0}, TrailSample{1.005, 1.0, 0.0}}, 1.005).speed(), 0.0);
    // 垂直抖动：无可靠方向 → 垂直下落
    const QList<TrailSample> jitter{{1.0, 10.0, 10.0}, {1.05, 10.0, 10.0}, {1.1, 10.0, 10.0}};
    const Velocity down = estimateReleaseVelocity(jitter, 1.1);
    QCOMPARE(down.vx, 0.0);
    QCOMPARE(down.vy, 0.0);  // 完全没有位移 → base_speed≈0 但 peak=0 → speed 0

    QCOMPARE(normalizeThrowStrength(QStringLiteral(" Gentle ")), QStringLiteral("gentle"));
    QCOMPARE(normalizeThrowStrength(QStringLiteral("warp")), QStringLiteral("standard"));
    QCOMPARE(throwSpeedCap(QStringLiteral("gentle")), 3600.0);
    QCOMPARE(throwSpeedCap(QStringLiteral("standard")), 4800.0);
    QCOMPARE(throwSpeedCap(QStringLiteral("strong")), 7200.0);
    QCOMPARE(throwSpeedCap(QStringLiteral("crazy")), 9000.0);

    // 抛掷积分：先下落再在底部反弹，最终落在边界内静止。
    ThrowState st{200.0, 100.0, 800.0, -300.0, false};
    const ThrowBounds b{0.0, 0.0, 1000.0, 500.0};
    bool sawBounce = false;
    for (int i = 0; i < 3000 && !isAtRest(st, b.bottom); ++i) {
        st = throwStep(st, 1.0 / 60.0, b);
        sawBounce = sawBounce || st.bounced;
    }
    QVERIFY(sawBounce);
    QVERIFY(isAtRest(st, b.bottom));
    QVERIFY(st.px >= -0.01 && st.px <= b.right + 0.01);
    QVERIFY(st.py <= b.bottom + 0.01);
    QVERIFY(st.px > 200.0);  // 水平速度把它带向右侧

    // 左墙低速截止：撞墙不反弹（vx 归零沿墙滑落）。
    ThrowState wall{0.2, 100.0, -30.0, 0.0, false};
    wall = throwStep(wall, 1.0 / 60.0, b);
    QCOMPARE(wall.px, b.left);
    QCOMPARE(wall.vx, 0.0);
}

void TestCore::movementReachQuantizeProgress() {
    using namespace pet::movement;
    const Reach reach = bodyReach(0.0, 799.0, 152.0, 156.0, 20.0);
    QCOMPARE(reach.cx, 230.0);
    QCOMPARE(reach.leftBound, 98.0);
    QCOMPARE(reach.rightBound, 701.0);

    // 两侧都可达 → 掷骰；单侧可达 → 该侧；都不可达 → 0。
    QCOMPARE(chooseMoveDirection(400.0, 98.0, 701.0, 60.0, []() { return 0.2; }), -1);
    QCOMPARE(chooseMoveDirection(400.0, 98.0, 701.0, 60.0, []() { return 0.9; }), 1);
    QCOMPARE(chooseMoveDirection(120.0, 98.0, 701.0, 60.0), 1);
    QCOMPARE(chooseMoveDirection(680.0, 98.0, 701.0, 60.0), -1);
    QCOMPARE(chooseMoveDirection(110.0, 98.0, 150.0, 60.0), 0);

    QCOMPARE(inwardFacing(230.0, 98.0, 701.0), QStringLiteral("right"));
    QCOMPARE(inwardFacing(400.0, 98.0, 701.0), QString());
    QCOMPARE(inwardFacing(650.0, 98.0, 701.0), QStringLiteral("left"));

    const QuantizedMove q1 = quantizeMove(200.0, 86.4, 500.0, 5.0);
    QCOMPARE(q1.loops, 2);
    QVERIFY(qAbs(q1.distance - 172.8) < 0.01);
    QVERIFY(qAbs(q1.duration - 10.0) < 0.01);
    const QuantizedMove q2 = quantizeMove(500.0, 86.4, 200.0, 5.0);  // 越界递减圈数
    QCOMPARE(q2.loops, 2);
    QVERIFY(qAbs(q2.distance - 172.8) < 0.01);
    const QuantizedMove q3 = quantizeMove(100.0, 120.0, 50.0, 4.0);  // 单圈仍越界 → 夹到 room
    QCOMPARE(q3.loops, 1);
    QCOMPARE(q3.distance, 50.0);
    QCOMPARE(q3.duration, 4.0);

    QVector<double> linear;
    QCOMPARE(moveProgressAtFrames(linear, 24, 1, 0.0), 0.0);
    QVERIFY(qAbs(moveProgressAtFrames(linear, 24, 1, 12.0) - 0.5) < 1e-9);
    QCOMPARE(moveProgressAtFrames(linear, 24, 1, 23.0), 1.0);
    QCOMPARE(moveProgressAtFrames(linear, 24, 1, 99.0), 1.0);

    const QVector<double> curve{0.0, 0.0, 0.5, 1.0};
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 0.0), 0.0);
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 1.0), 0.0);   // 静帧
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 2.0), 0.5);
    QCOMPARE(moveProgressAtFrames(curve, 4, 1, 3.0), 1.0);   // 末拍到位
    QCOMPARE(moveProgressAtFrames(curve, 4, 2, 4.0), 0.5);   // 第二圈开头
    QCOMPARE(moveProgressAtFrames(curve, 4, 2, 6.0), 0.75);
    QCOMPARE(moveProgressAtFrames(curve, 4, 2, 7.0), 1.0);

    // 纵向目标：钉死在 ±25%（至少 40px）并在可达高度内。
    QCOMPARE(wanderTargetY(300.0, 0.0, 600.0, 100.0, 20.0, [](int, int hi) { return hi; }),
             qMin(580 - 100, 300 + qMax(40, int((580 - 20 - 100) * 0.25))));
    QCOMPARE(wanderTargetY(300.0, 0.0, 600.0, 100.0, 20.0, [](int lo, int) { return lo; }),
             300 - qMax(40, int((580 - 20 - 100) * 0.25)));
    QCOMPARE(wanderTargetY(50.0, 0.0, 600.0, 100.0, 20.0, [](int, int) { return -9999; }), 20);
}

void TestCore::petWindowAutoTurnAndMove() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    const QScreen *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen != nullptr);
    const QRect avail = screen->availableGeometry();
    window.move(avail.center() - QPoint(window.width() / 2, window.height() / 2));
    QCOMPARE(window.facingName(), QStringLiteral("left"));

    // 转向：播完才翻朝向。
    QVERIFY(window.beginTurn());
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Turn);
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QCOMPARE(window.facingName(), QStringLiteral("right"));
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Idle);

    // 随机动作：一次性播完回待机。
    QVERIFY(window.beginRandomAction());
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Action);
    QVERIFY(QMetaObject::invokeMethod(&window, "onClipFinished", Qt::DirectConnection));
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Idle);

    // 自动走动：屏幕中央有空间 → 建立计划、由解码帧推动窗口位置、朝向跟随方向。
    const QPoint before = window.pos();
    QVERIFY2(window.beginMove(), "屏幕中央应能建立移动计划");
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Move);
    QTRY_VERIFY_WITH_TIMEOUT(window.pos() != before, 4000);
    const int dx = window.pos().x() - before.x();
    QVERIFY(dx != 0);
    QCOMPARE(window.facingName(), dx > 0 ? QStringLiteral("right") : QStringLiteral("left"));
    window.close();
    QVERIFY(!window.isVisible());
}

void TestCore::petWindowSelfTalkOnTimeout() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = true;
    cfg.selfTalkTexts = {QStringLiteral("自动一句")};
    cfg.selfTalkMinInterval = 5.0;
    cfg.selfTalkMaxInterval = 5.0;
    cfg.selfTalkDurationSeconds = 30.0;
    window.applyConfig(cfg);
    QVERIFY(window.selfTalkScheduled());
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);
    QVERIFY(window.selfTalkScheduled());

    QVERIFY(QMetaObject::invokeMethod(&window, "onSelfTalkTimeout", Qt::DirectConnection));
    QVERIFY(window.bubble()->isVisible());
    QCOMPARE(window.bubble()->text(), QStringLiteral("自动一句"));
    QVERIFY(window.selfTalkScheduled());  // 显示后重新排下一次

    // 关闭自动自言自语 → 不再排程；再把气泡收起。
    cfg.selfTalkEnabled = false;
    window.applyConfig(cfg);
    QVERIFY(!window.selfTalkScheduled());
    window.bubble()->dismiss();
    window.close();
}

void TestCore::petWindowDragPhysicsThrow() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::PetWindow window(assets);
    pet::Config cfg = pet::Config::defaults();
    cfg.clickSoundEnabled = false;
    cfg.selfTalkEnabled = false;
    cfg.dragPhysics = true;
    cfg.throwStrength = QStringLiteral("crazy");
    window.applyConfig(cfg);
    window.show();
    QTRY_VERIFY_WITH_TIMEOUT(window.animationReady(), 5000);

    const QScreen *screen = QGuiApplication::primaryScreen();
    QVERIFY(screen != nullptr);
    const QRect avail = screen->availableGeometry();
    window.move(avail.center() - QPoint(window.width() / 2, window.height() / 2));
    const QPoint startPos = window.pos();

    // 快速向右甩：按下 → 连续快速移动（弹簧跟随 + 轨迹采样）→ 松开。
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    for (int step = 1; step <= 10; ++step) {
        QTest::mouseMove(&window, QPoint(230 + step * 40, 130));
        QTest::qWait(16);
    }
    QVERIFY(window.pos() != startPos);
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230 + 10 * 40, 130));
    QVERIFY2(window.mode() == pet::PetWindow::Mode::Thrown,
             "快速甩动的松手初速应超过死区并进入抛掷");

    // 甩出进入抛掷：在屏幕边界内弹跳后落地回待机，位置不越界。
    QTRY_COMPARE_WITH_TIMEOUT(window.mode(), pet::PetWindow::Mode::Idle, 20000);
    QVERIFY(avail.contains(window.frameGeometry().center()));
    QVERIFY(window.pos().x() >= startPos.x() - window.width());
    QVERIFY(window.pos().x() <= avail.right());

    // 下方慢速拖拽后松手（低于死区）：原地放下、不进入抛掷、位置落盘。
    QSignalSpy committed(&window, &pet::PetWindow::positionCommitted);
    const QPoint beforeSlow = window.pos();
    QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230, 130));
    for (int step = 1; step <= 4; ++step) {
        QTest::mouseMove(&window, QPoint(230 + step * 8, 130));
        QTest::qWait(120);
    }
    QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, QPoint(230 + 4 * 8, 130));
    QCOMPARE(window.mode(), pet::PetWindow::Mode::Idle);
    QVERIFY(window.pos().x() > beforeSlow.x());
    QTRY_VERIFY_WITH_TIMEOUT(committed.count() >= 1, 2000);
    window.close();
}

void TestCore::settingsDialogEmitsAppliedConfig() {
    const QString assets = QDir(QStringLiteral(PET_CPP_REPO_ROOT)).filePath(QStringLiteral("assets"));
    pet::Config base = pet::Config::defaults();
    base.clickSoundVolume = 42;
    base.clickShowSelfTalk = true;
    base.selfTalkEnabled = true;
    base.selfTalkMinInterval = 8.0;
    base.selfTalkMaxInterval = 15.0;
    base.selfTalkDurationSeconds = 4.5;
    base.selfTalkTexts = {QStringLiteral("甲"), QStringLiteral("乙")};
    base.dragPhysics = true;
    base.throwStrength = QStringLiteral("crazy");
    base.noMove = true;
    base.facing = QStringLiteral("right");

    pet::SettingsDialog dialog(assets, base);
    pet::Config captured;
    bool called = false;
    QObject::connect(&dialog, &pet::SettingsDialog::settingsApplied,
                     [&](const pet::Config &cfg) {
                         captured = cfg;
                         called = true;
                     });
    dialog.accept();
    QVERIFY(called);
    QCOMPARE(captured.character, base.character);
    QCOMPARE(captured.clickSoundVolume, 42);
    QVERIFY(captured.clickShowSelfTalk);
    QVERIFY(captured.selfTalkEnabled);
    QCOMPARE(captured.selfTalkMinInterval, 8.0);
    QCOMPARE(captured.selfTalkMaxInterval, 15.0);
    QCOMPARE(captured.selfTalkDurationSeconds, 4.5);
    QCOMPARE(captured.selfTalkTexts, (QStringList{QStringLiteral("甲"), QStringLiteral("乙")}));
    QVERIFY(captured.dragPhysics);
    QCOMPARE(captured.throwStrength, QStringLiteral("crazy"));
    QVERIFY(captured.noMove);
    QCOMPARE(captured.facing, QStringLiteral("right"));  // 快照字段原样带出，由控制器用主窗值覆盖
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
