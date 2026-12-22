// 鲸鱼娘桌宠 C++ (Qt 6) 重构版入口。
// M0：配置/日志/透明置顶主窗/托盘/单实例/--self-test。

#include <QApplication>
#include <QDebug>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QFileInfo>
#include <QLockFile>
#include <QPoint>

#include "app/AppController.h"
#include "core/CharacterLibrary.h"
#include "core/ClipPlayer.h"
#include "core/Config.h"
#include "core/Logging.h"
#include "core/Movement.h"
#include "core/Paths.h"
#include "core/Physics.h"
#include "ui/PetWindow.h"
#include "ui/SpeechBubble.h"

namespace {

bool runSelfTest(const pet::LaunchPaths &paths) {
    bool ok = true;
    auto check = [&ok](bool cond, const QString &what) {
        qInfo().noquote() << (cond ? QStringLiteral("[self-test] PASS ") : QStringLiteral("[self-test] FAIL ")) + what;
        if (!cond)
            ok = false;
    };

    check(!paths.dataDir.isEmpty(), QStringLiteral("dataDir 非空"));
    check(!paths.assetsDir.isEmpty(), QStringLiteral("assetsDir 定位成功"));

    const QString testDataDir = QDir(paths.dataDir).filePath(QStringLiteral("selftest"));
    QDir(testDataDir).removeRecursively();
    pet::ConfigStore store(testDataDir);
    check(store.load(), QStringLiteral("ConfigStore.load() 首次启动默认值成功"));
    check(store.config().character == QStringLiteral("dafeiyu"), QStringLiteral("默认角色 dafeiyu"));
    check(store.config().windowPos == QPoint(-1, -1), QStringLiteral("默认窗口位置未记录"));
    check(store.config().selfTalkMinInterval == 20.0 && store.config().selfTalkMaxInterval == 60.0,
          QStringLiteral("默认自言自语间隔 20-60s"));
    check(!store.config().dragPhysics && !store.config().noMove &&
              store.config().throwStrength == QStringLiteral("standard") &&
              store.config().facing == QStringLiteral("left"),
          QStringLiteral("默认行为配置（拖拽物理关/可走动/力度标准/朝左）"));
    store.config().windowPos = QPoint(123, 456);
    store.config().clickSoundVolume = 55;
    store.config().dragPhysics = true;
    store.config().noMove = true;
    store.config().throwStrength = QStringLiteral("strong");
    store.config().selfTalkMinInterval = 12.0;
    store.config().selfTalkMaxInterval = 30.0;
    store.config().facing = QStringLiteral("right");
    check(store.save(), QStringLiteral("ConfigStore.save() 成功"));
    pet::ConfigStore reloaded(testDataDir);
    check(reloaded.load(), QStringLiteral("ConfigStore.load() 回读成功"));
    check(reloaded.config().windowPos == QPoint(123, 456), QStringLiteral("窗口位置回读一致"));
    check(reloaded.config().clickSoundVolume == 55, QStringLiteral("音量回读一致"));
    check(reloaded.config().dragPhysics && reloaded.config().noMove &&
              reloaded.config().throwStrength == QStringLiteral("strong") &&
              reloaded.config().facing == QStringLiteral("right"),
          QStringLiteral("行为配置回读一致"));
    check(reloaded.config().selfTalkMinInterval == 12.0 &&
              reloaded.config().selfTalkMaxInterval == 30.0,
          QStringLiteral("自言自语间隔回读一致"));

    pet::CharacterLibrary library;
    QString libError;
    const bool libraryOk = library.load(paths.assetsDir, QStringLiteral("dafeiyu"), &libError);
    check(libraryOk, QStringLiteral("角色素材索引加载成功 %1").arg(libError));
    check(!library.idleClip().path.isEmpty(), QStringLiteral("找到待机动画"));
    check(library.clickClips().size() == 5, QStringLiteral("找到 5 条点击回应动画"));
    check(!library.dragClip().path.isEmpty(), QStringLiteral("找到拖拽动画"));
    check(library.bodyBox().isValid(), QStringLiteral("manifest body_box 有效"));
    check(library.moveStride(QStringLiteral("螃蟹走路")) == 220.0,
          QStringLiteral("移动步幅表：螃蟹走路=220px"));
    check(library.moveCurve(QStringLiteral("左转奔跑")).size() >= 2,
          QStringLiteral("移动逐帧曲线已加载"));
    check(library.moveStride(QStringLiteral("不存在")) == 120.0,
          QStringLiteral("步幅缺省 120px"));

    pet::media::ClipInfo clipInfo;
    QImage probeFrame;
    QString probeError;
    const bool probeOk = pet::ClipPlayer::probe(library.idleClip().path, &clipInfo, &probeFrame,
                                                &probeError);
    check(probeOk, QStringLiteral("webm 首帧解码成功 %1").arg(probeError));
    check(probeFrame.size() == QSize(640, 360), QStringLiteral("首帧 640×360"));
    check(clipInfo.codec == QStringLiteral("libvpx-vp9"), QStringLiteral("VP9 走 libvpx-vp9"));
    check(qAlpha(probeFrame.pixel(2, 2)) < 16, QStringLiteral("首帧背景透明（alpha 保留）"));
    check(qAlpha(probeFrame.pixel(320, 180)) > 200, QStringLiteral("首帧角色区不透明"));

    pet::PetWindow window(paths.assetsDir);
    const Qt::WindowFlags flags = window.windowFlags();
    check(flags.testFlag(Qt::FramelessWindowHint), QStringLiteral("主窗无边框"));
    check(flags.testFlag(Qt::WindowStaysOnTopHint), QStringLiteral("主窗置顶"));
    check(flags.testFlag(Qt::Tool), QStringLiteral("主窗为工具窗（不进任务栏）"));
    check(flags.testFlag(Qt::WindowDoesNotAcceptFocus), QStringLiteral("主窗不抢前台焦点"));
    check(window.testAttribute(Qt::WA_TranslucentBackground), QStringLiteral("主窗透明背景"));
    check(window.size() == QSize(461, 259), QStringLiteral("主窗 640×360 × 0.72 缩放"));
    check(!window.trayIcon().isNull(), QStringLiteral("托盘图标可用"));
    check(window.library().clickClips().size() == 5, QStringLiteral("主窗素材索引就绪"));

    pet::SpeechBubble bubble;
    bubble.showText(QStringLiteral("自检气泡"), QPoint(400, 400), 60000);
    check(bubble.isVisible(), QStringLiteral("气泡显示成功"));
    check(bubble.holdAutoHide(), QStringLiteral("气泡自动隐藏可暂停"));
    check(bubble.isHoldingAutoHide(), QStringLiteral("气泡处于暂停态"));
    const int heldRemaining = bubble.remainingAutoHideMs();
    check(heldRemaining >= 0 && heldRemaining <= 60000, QStringLiteral("暂停保留剩余时长"));
    check(bubble.releaseAutoHide(), QStringLiteral("气泡自动隐藏可恢复"));
    bubble.dismiss();

    // ---- M2a：物理 / 移动纯函数 ----
    const QList<pet::physics::TrailSample> trail{
        {1.00, 0.0, 0.0}, {1.04, 44.0, 0.0}, {1.08, 88.0, 0.0}, {1.10, 110.0, 0.0}};
    const pet::physics::Velocity release =
        pet::physics::estimateReleaseVelocity(trail, 1.10, pet::physics::throwSpeedCap(QStringLiteral("standard")));
    check(release.vx > 500.0 && qAbs(release.vy) < 1.0,
          QStringLiteral("松手初速估算：向右甩出 vx=%1").arg(release.vx));
    check(pet::physics::estimateReleaseVelocity(trail, 1.50).speed() == 0.0,
          QStringLiteral("松手前停顿=原地放下"));
    pet::physics::ThrowState throwState{200.0, 100.0, 800.0, -300.0, false};
    const pet::physics::ThrowBounds bounds{0.0, 0.0, 1000.0, 500.0};
    for (int i = 0; i < 3000 && !pet::physics::isAtRest(throwState, bounds.bottom); ++i)
        throwState = pet::physics::throwStep(throwState, 1.0 / 60.0, bounds);
    check(pet::physics::isAtRest(throwState, bounds.bottom),
          QStringLiteral("抛掷在边界内弹跳后静止"));
    check(throwState.px >= -0.01 && throwState.px <= 1000.01 && throwState.py <= 500.01,
          QStringLiteral("抛掷位置不越出屏幕边界"));

    const pet::movement::QuantizedMove qm = pet::movement::quantizeMove(200.0, 86.4, 500.0, 5.0);
    check(qm.loops == 2 && qAbs(qm.distance - 172.8) < 0.01 && qAbs(qm.duration - 10.0) < 0.01,
          QStringLiteral("步幅量化：200px→2 圈 172.8px 10s"));
    const pet::movement::Reach reach = pet::movement::bodyReach(0.0, 799.0, 152.0, 156.0, 20.0);
    check(qAbs(reach.cx - 230.0) < 0.01 && qAbs(reach.leftBound - 98.0) < 0.01 &&
              qAbs(reach.rightBound - 701.0) < 0.01,
          QStringLiteral("身体可达界口径"));
    check(pet::movement::inwardFacing(230.0, 98.0, 701.0) == QStringLiteral("right"),
          QStringLiteral("偏左时朝内方向=右"));
    check(qAbs(pet::movement::moveProgressAtFrames(QVector<double>(), 24, 1, 12.0) - 0.5) < 1e-9 &&
              pet::movement::moveProgressAtFrames(QVector<double>(), 24, 1, 23.0) == 1.0,
          QStringLiteral("无曲线线性进度 + 末拍到位"));

    // ---- M2a：主窗自动自言自语排程 ----
    pet::Config talkCfg = pet::Config::defaults();
    talkCfg.selfTalkEnabled = true;
    pet::PetWindow schedulerWindow(paths.assetsDir);
    schedulerWindow.applyConfig(talkCfg);
    check(schedulerWindow.selfTalkScheduled(), QStringLiteral("自动自言自语已排程"));
    check(schedulerWindow.facingName() == QStringLiteral("left"), QStringLiteral("初始朝向 left"));
    talkCfg.selfTalkEnabled = false;
    schedulerWindow.applyConfig(talkCfg);
    check(!schedulerWindow.selfTalkScheduled(), QStringLiteral("关闭后不排程"));

    check(!pet::logFilePath().isEmpty(), QStringLiteral("日志文件已打开"));

    qInfo().noquote() << QStringLiteral("[self-test] %1").arg(ok ? QStringLiteral("OK") : QStringLiteral("FAILED"));
    return ok;
}

}  // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("PangBai-x"));
    QCoreApplication::setApplicationName(QStringLiteral("dsh-pet-cpp"));
    QCoreApplication::setApplicationVersion(QStringLiteral(PET_CPP_VERSION));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("鲸鱼娘桌宠 C++ 重构版（M1 动画与点击交互）"));
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption selfTestOpt(QStringLiteral("self-test"),
                                         QStringLiteral("启动自检后退出（离屏可跑）"));
    const QCommandLineOption assetsOpt(QStringLiteral("assets-dir"),
                                       QStringLiteral("指定素材目录（覆盖自动探测）"),
                                       QStringLiteral("dir"));
    const QCommandLineOption dataOpt(QStringLiteral("data-dir"),
                                     QStringLiteral("指定数据目录（与 Python 版隔离）"),
                                     QStringLiteral("dir"));
    parser.addOption(selfTestOpt);
    parser.addOption(assetsOpt);
    parser.addOption(dataOpt);
    parser.process(app);

    const pet::LaunchPaths paths{pet::resolveDataDir(parser.value(dataOpt)),
                                 pet::resolveAssetsDir(parser.value(assetsOpt))};
    QDir().mkpath(paths.dataDir);
    pet::installLogging(paths.dataDir);

    qInfo().noquote() << QStringLiteral("whale-pet-cpp %1 启动 | %2")
                             .arg(QStringLiteral(PET_CPP_VERSION), pet::platformDescription());
    qInfo().noquote() << "dataDir=" << paths.dataDir;
    qInfo().noquote() << "assetsDir=" << (paths.assetsDir.isEmpty() ? QStringLiteral("(未找到)") : paths.assetsDir);
    if (paths.assetsDir.isEmpty())
        qWarning() << "未找到素材目录：可用 --assets-dir 或环境变量 DSH_PET_CPP_ASSETS 指定";

    if (parser.isSet(selfTestOpt)) {
        const bool ok = runSelfTest(paths);
        pet::uninstallLogging();
        return ok ? 0 : 1;
    }

    // 单实例：与 Python 版不同数据目录，并存互不影响。
    QLockFile lock(QDir(paths.dataDir).filePath(QStringLiteral("instance.lock")));
    lock.setStaleLockTime(0);
    if (!lock.tryLock(200)) {
        qWarning() << "已有另一个实例在运行，退出";
        pet::uninstallLogging();
        return 0;
    }

    QApplication::setQuitOnLastWindowClosed(false);
    pet::AppController controller(paths);
    if (!controller.start()) {
        qCritical() << "启动失败";
        pet::uninstallLogging();
        return 1;
    }
    const int rc = app.exec();
    qInfo() << "事件循环结束，退出码" << rc;
    pet::uninstallLogging();
    return rc;
}
