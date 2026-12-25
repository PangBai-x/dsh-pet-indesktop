#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QProcess>
#include <QTest>

#include "core/UninstallCleanup.h"

using namespace pet::uninstall;

class TestUninstallCleanup : public QObject {
    Q_OBJECT
private slots:
    void credentialRefsCollectsDynamicProviders();
    void otherInstanceUsesAgentScansSiblings();
    void removeTreeHandlesReadOnlyAndRejectsSymlink();
    void keepModeOnlyRemovesGlobalIntegrations();
    void purgeModeRemovesEverything();
    void protectedAgentSkipsBridgeEvents();
    void failedStepMakesResultNotOk();
    void resultRecordWrittenToExpectedPath();
};

static void writeJsonFile(const QString &path, const QJsonObject &obj) {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QJsonDocument(obj).toJson()) > 0);
}

static void makeFile(const QString &path, const QByteArray &data = "x") {
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(data) > 0);
}

void TestUninstallCleanup::credentialRefsCollectsDynamicProviders() {
    QJsonObject config;
    QJsonArray providers;
    providers.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("baidu")}});
    providers.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("aliyun-2")}});
    providers.append(QJsonObject{{QStringLiteral("id"), QStringLiteral("baidu")}});
    config.insert(QStringLiteral("translation"),
                  QJsonObject{{QStringLiteral("providers"), providers}});
    const QStringList refs = credentialRefs(config);
    QCOMPARE(refs.size(), 4);
    QVERIFY(refs.contains(QStringLiteral("dsh/token")));
    QVERIFY(refs.contains(QStringLiteral("translate.baidu.secret")));
    QVERIFY(refs.contains(QStringLiteral("translate.aliyun.secret")));
    QVERIFY(refs.contains(QStringLiteral("translate.aliyun-2.secret")));
}

void TestUninstallCleanup::otherInstanceUsesAgentScansSiblings() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString ownDir = QDir(root.path()).filePath(QStringLiteral("dsh-pet-cpp"));
    const QString otherDir = QDir(root.path()).filePath(QStringLiteral("dsh-pet-standalone"));
    QVERIFY(QDir().mkpath(ownDir));
    QVERIFY(QDir().mkpath(otherDir));
    writeJsonFile(QDir(ownDir).filePath(QStringLiteral("cpp-config.json")),
                  QJsonObject{{QStringLiteral("agent_link"),
                               QJsonObject{{QStringLiteral("dsh"), true},
                                           {QStringLiteral("claude"), true}}}});
    QVERIFY(!otherInstanceUsesAgent(ownDir, QStringLiteral("dsh")));
    QVERIFY(!otherInstanceUsesAgent(ownDir, QStringLiteral("claude")));

    writeJsonFile(QDir(otherDir).filePath(QStringLiteral("config.json")),
                  QJsonObject{{QStringLiteral("agent_link"),
                               QJsonObject{{QStringLiteral("dsh"), true}}}});
    QVERIFY(otherInstanceUsesAgent(ownDir, QStringLiteral("dsh")));
    QVERIFY(!otherInstanceUsesAgent(ownDir, QStringLiteral("claude")));

    writeJsonFile(QDir(root.path()).filePath(QStringLiteral("config.json")),
                  QJsonObject{{QStringLiteral("agent_link"),
                               QJsonObject{{QStringLiteral("claude"), true}}}});
    QVERIFY(otherInstanceUsesAgent(ownDir, QStringLiteral("claude")));
}

void TestUninstallCleanup::removeTreeHandlesReadOnlyAndRejectsSymlink() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString target = QDir(root.path()).filePath(QStringLiteral("tree"));
    QVERIFY(QDir().mkpath(QDir(target).filePath(QStringLiteral("sub"))));
    const QString file = QDir(target).filePath(QStringLiteral("sub/ro.txt"));
    makeFile(file, "keep");
    QVERIFY(QFile::setPermissions(file, QFile::ReadOwner));

    QVERIFY(removeTree(target, [](const QString &) { return true; }));
    QVERIFY(!QFileInfo::exists(target));

    // 真实符号链接 / NTFS junction 一律拒绝删除，且不跟随删除目标内容。
    const QString outside = QDir(root.path()).filePath(QStringLiteral("outside"));
    const QString link = QDir(root.path()).filePath(QStringLiteral("link"));
    QVERIFY(QDir().mkpath(outside));
    makeFile(QDir(outside).filePath(QStringLiteral("secret.txt")));
#ifdef Q_OS_WIN
    QProcess mklink;
    mklink.start(QStringLiteral("cmd"),
                 {QStringLiteral("/C"), QStringLiteral("mklink"), QStringLiteral("/J"),
                  QDir::toNativeSeparators(link), QDir::toNativeSeparators(outside)});
    QVERIFY(mklink.waitForFinished());
    QCOMPARE(mklink.exitCode(), 0);
#else
    QVERIFY(QFile::link(outside, link));
#endif
    QVERIFY(!removeTree(link, {}));
    QVERIFY(QFileInfo::exists(link));
    QVERIFY(QFileInfo::exists(QDir(outside).filePath(QStringLiteral("secret.txt"))));
}

void TestUninstallCleanup::keepModeOnlyRemovesGlobalIntegrations() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString dataDir = QDir(root.path()).filePath(QStringLiteral("dsh-pet-cpp"));
    QVERIFY(QDir().mkpath(dataDir));
    makeFile(QDir(dataDir).filePath(QStringLiteral("cpp-config.json")), "{}");

    int autostartCalls = 0, claudeCalls = 0, bridgeCalls = 0, secretCalls = 0, treeCalls = 0;
    Options opts;
    opts.dataDir = dataDir;
    opts.tempDir = QDir(root.path()).filePath(QStringLiteral("temp"));
    opts.disableAutoStart = [&]() { ++autostartCalls; return true; };
    opts.uninstallClaudeHooks = [&]() { ++claudeCalls; return true; };
    opts.uninstallDshBridge = [&]() { ++bridgeCalls; return true; };
    opts.otherInstanceUsesAgent = [](const QString &) { return false; };
    opts.removeSecret = [&](const QString &) { ++secretCalls; return true; };
    opts.removeTree = [&](const QString &) { ++treeCalls; return true; };

    const Result result = run(opts);
    QVERIFY(result.ok());
    QCOMPARE(autostartCalls, 1);
    QCOMPARE(claudeCalls, 1);
    QCOMPARE(bridgeCalls, 1);
    QCOMPARE(secretCalls, 0);
    QCOMPARE(treeCalls, 0);
    QCOMPARE(result.steps.size(), 3U);
    QVERIFY(QFileInfo::exists(QDir(dataDir).filePath(QStringLiteral("cpp-config.json"))));
    QVERIFY(result.lines.contains(QStringLiteral("  结论：全部完成")));
}

void TestUninstallCleanup::purgeModeRemovesEverything() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString dataDir = QDir(root.path()).filePath(QStringLiteral("dsh-pet-cpp"));
    const QString tempDir = QDir(root.path()).filePath(QStringLiteral("temp"));
    QVERIFY(QDir().mkpath(dataDir));
    QVERIFY(QDir().mkpath(QDir(tempDir).filePath(QStringLiteral("dsh-pet-thumbs"))));
    QVERIFY(QDir().mkpath(QDir(tempDir).filePath(QStringLiteral("dsh-pet"))));
    QVERIFY(QDir().mkpath(QDir(tempDir).filePath(QStringLiteral("dsh-pet-updates"))));
    makeFile(QDir(tempDir).filePath(QStringLiteral("dsh-pet-thumbs/a.png")));
    QVERIFY(QDir().mkpath(QDir(root.path()).filePath(QStringLiteral("dsh-pet-bridge"))));
    makeFile(QDir(root.path()).filePath(QStringLiteral("dsh-pet-bridge/events.jsonl")));
    writeJsonFile(QDir(dataDir).filePath(QStringLiteral("cpp-config.json")),
                  QJsonObject{{QStringLiteral("translation"),
                               QJsonObject{{QStringLiteral("providers"),
                                            QJsonArray{QJsonObject{
                                                {QStringLiteral("id"), QStringLiteral("my-baidu")}}}}}}});

    QStringList removedSecrets;
    Options opts;
    opts.dataDir = dataDir;
    opts.tempDir = tempDir;
    opts.purge = true;
    opts.disableAutoStart = []() { return true; };
    opts.uninstallClaudeHooks = []() { return true; };
    opts.uninstallDshBridge = []() { return true; };
    opts.otherInstanceUsesAgent = [](const QString &) { return false; };
    opts.removeSecret = [&](const QString &ref) {
        removedSecrets.append(ref);
        return true;
    };

    const Result result = run(opts);
    QVERIFY(result.ok());
    QCOMPARE(result.steps.size(), 7U);
    QVERIFY(removedSecrets.contains(QStringLiteral("dsh/token")));
    QVERIFY(removedSecrets.contains(QStringLiteral("translate.my-baidu.secret")));
    QVERIFY(!QFileInfo::exists(QDir(tempDir).filePath(QStringLiteral("dsh-pet-thumbs"))));
    QVERIFY(!QFileInfo::exists(QDir(tempDir).filePath(QStringLiteral("dsh-pet"))));
    QVERIFY(!QFileInfo::exists(QDir(tempDir).filePath(QStringLiteral("dsh-pet-updates"))));
    QVERIFY(!QFileInfo::exists(QDir(root.path()).filePath(QStringLiteral("dsh-pet-bridge"))));
    QVERIFY(!QFileInfo::exists(dataDir));
    const QString logPath = defaultLogPath(dataDir, tempDir, true);
    QVERIFY(writeResultRecord(logPath, result, true));
    QFile log(logPath);
    QVERIFY(log.open(QIODevice::ReadOnly));
    QVERIFY(log.readAll().contains("config_dir = ok"));
}

void TestUninstallCleanup::protectedAgentSkipsBridgeEvents() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString dataDir = QDir(root.path()).filePath(QStringLiteral("dsh-pet-cpp"));
    QVERIFY(QDir().mkpath(dataDir));
    QVERIFY(QDir().mkpath(QDir(root.path()).filePath(QStringLiteral("dsh-pet-bridge"))));

    int claudeCalls = 0, bridgeCalls = 0;
    Options opts;
    opts.dataDir = dataDir;
    opts.tempDir = QDir(root.path()).filePath(QStringLiteral("temp"));
    opts.purge = true;
    opts.disableAutoStart = []() { return true; };
    opts.uninstallClaudeHooks = [&]() { ++claudeCalls; return true; };
    opts.uninstallDshBridge = [&]() { ++bridgeCalls; return true; };
    opts.otherInstanceUsesAgent = [](const QString &) { return true; };
    opts.removeSecret = [](const QString &) { return true; };
    opts.removeTree = [&](const QString &path) {
        return path == dataDir ? removeTree(path, {}) : false;
    };

    const Result result = run(opts);
    QVERIFY(result.ok());
    QCOMPARE(claudeCalls, 0);
    QCOMPARE(bridgeCalls, 0);
    QCOMPARE(result.steps.at(QStringLiteral("claude_hooks")), StepState::Skipped);
    QCOMPARE(result.steps.at(QStringLiteral("dsh_bridge")), StepState::Skipped);
    QCOMPARE(result.steps.at(QStringLiteral("bridge_events")), StepState::Skipped);
    QCOMPARE(result.steps.at(QStringLiteral("config_dir")), StepState::Ok);
    QVERIFY(QFileInfo::exists(QDir(root.path()).filePath(QStringLiteral("dsh-pet-bridge"))));
}

void TestUninstallCleanup::failedStepMakesResultNotOk() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString dataDir = QDir(root.path()).filePath(QStringLiteral("custom-dir"));
    QVERIFY(QDir().mkpath(dataDir));

    Options opts;
    opts.dataDir = dataDir;
    opts.tempDir = QDir(root.path()).filePath(QStringLiteral("temp"));
    opts.purge = true;
    opts.disableAutoStart = []() { return false; };
    opts.uninstallClaudeHooks = []() { return true; };
    opts.uninstallDshBridge = []() { return true; };
    opts.otherInstanceUsesAgent = [](const QString &) { return false; };
    opts.removeSecret = [](const QString &) { return true; };
    opts.removeTree = [](const QString &path) { return removeTree(path, {}); };

    const Result result = run(opts);
    QVERIFY(!result.ok());
    QCOMPARE(result.steps.at(QStringLiteral("autostart")), StepState::Failed);
    QCOMPARE(result.steps.at(QStringLiteral("config_dir")), StepState::Failed);
    QVERIFY(QFileInfo::exists(dataDir));  // 默认守卫拒绝删非 dsh-pet-cpp 目录
}

void TestUninstallCleanup::resultRecordWrittenToExpectedPath() {
    QTemporaryDir root;
    QVERIFY(root.isValid());
    const QString dataDir = QDir(root.path()).filePath(QStringLiteral("dsh-pet-cpp"));
    QVERIFY(QDir().mkpath(dataDir));
    Result result;
    result.steps[QStringLiteral("autostart")] = StepState::Ok;
    result.lines.append(QStringLiteral("  autostart = ok"));

    const QString keepLog = defaultLogPath(dataDir, QDir::tempPath(), false);
    QCOMPARE(keepLog, QDir(dataDir).filePath(QStringLiteral("uninstall-cleanup.log")));
    QVERIFY(writeResultRecord(keepLog, result, false));

    const QString purgeLog = defaultLogPath(dataDir, root.path(), true);
    QCOMPARE(purgeLog, QDir(root.path()).filePath(QStringLiteral("whale-pet-uninstall-cleanup.log")));
    QVERIFY(writeResultRecord(purgeLog, result, true));
}

QTEST_MAIN(TestUninstallCleanup)
#include "test_uninstall.moc"
