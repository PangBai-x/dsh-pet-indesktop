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
#include "core/Config.h"
#include "core/Logging.h"
#include "core/Paths.h"
#include "ui/PetWindow.h"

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
    store.config().windowPos = QPoint(123, 456);
    store.config().clickSoundVolume = 55;
    check(store.save(), QStringLiteral("ConfigStore.save() 成功"));
    pet::ConfigStore reloaded(testDataDir);
    check(reloaded.load(), QStringLiteral("ConfigStore.load() 回读成功"));
    check(reloaded.config().windowPos == QPoint(123, 456), QStringLiteral("窗口位置回读一致"));
    check(reloaded.config().clickSoundVolume == 55, QStringLiteral("音量回读一致"));

    pet::PetWindow window(paths.assetsDir);
    const Qt::WindowFlags flags = window.windowFlags();
    check(flags.testFlag(Qt::FramelessWindowHint), QStringLiteral("主窗无边框"));
    check(flags.testFlag(Qt::WindowStaysOnTopHint), QStringLiteral("主窗置顶"));
    check(flags.testFlag(Qt::Tool), QStringLiteral("主窗为工具窗（不进任务栏）"));
    check(flags.testFlag(Qt::WindowDoesNotAcceptFocus), QStringLiteral("主窗不抢前台焦点"));
    check(window.testAttribute(Qt::WA_TranslucentBackground), QStringLiteral("主窗透明背景"));
    check(!window.trayIcon().isNull(), QStringLiteral("托盘图标可用"));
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
    parser.setApplicationDescription(QStringLiteral("鲸鱼娘桌宠 C++ 重构版（M0 底座）"));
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
