#include <QtTest>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "core/Config.h"
#include "core/Paths.h"
#include "ui/PetWindow.h"

class TestCore : public QObject {
    Q_OBJECT

private slots:
    void configDefaultsWhenMissing();
    void configRoundTrip();
    void configCorruptFallsBackToDefaults();
    void configPartialAndDirtyFields();
    void assetsDirResolvesFromRepo();
    void windowFlagsAndTrayIcon();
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
    QCOMPARE(window.size(), QSize(280, 320));
}

QTEST_MAIN(TestCore)
#include "test_core.moc"
