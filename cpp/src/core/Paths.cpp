#include "core/Paths.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSysInfo>

namespace pet {

QString executableDir() {
    const QString dir = QCoreApplication::applicationDirPath();
    return QDir::cleanPath(dir.isEmpty() ? QDir::currentPath() : dir);
}

QString resolveDataDir(const QString &overrideDir) {
    if (!overrideDir.trimmed().isEmpty())
        return QDir::cleanPath(overrideDir.trimmed());

    const QString env = qEnvironmentVariable("DSH_PET_CPP_DATA_DIR").trimmed();
    if (!env.isEmpty())
        return QDir::cleanPath(env);

#ifdef Q_OS_WIN
    const QString appdata = qEnvironmentVariable("APPDATA").trimmed();
    if (!appdata.isEmpty())
        return QDir::cleanPath(QDir(appdata).filePath(QStringLiteral("dsh-pet-cpp")));
#endif
    const QString fallback = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (!fallback.isEmpty())
        return QDir::cleanPath(fallback);
    return QDir::cleanPath(QDir::home().filePath(QStringLiteral(".dsh-pet-cpp")));
}

static bool looksLikeAssetsDir(const QString &dir) {
    const QDir d(dir);
    return d.exists(QStringLiteral("characters/dafeiyu/videos/manifest.json")) ||
           d.exists(QStringLiteral("icon.ico"));
}

QString resolveAssetsDir(const QString &overrideDir) {
    if (!overrideDir.trimmed().isEmpty()) {
        const QString given = QDir::cleanPath(overrideDir.trimmed());
        return looksLikeAssetsDir(given) ? given : QString();
    }

    const QString env = qEnvironmentVariable("DSH_PET_CPP_ASSETS").trimmed();
    if (!env.isEmpty()) {
        const QString given = QDir::cleanPath(env);
        if (looksLikeAssetsDir(given))
            return given;
    }

    // 1) 可执行文件旁（打包形态：<安装目录>/assets）
    const QDir exeDir(executableDir());
    const QString besideExe = QDir::cleanPath(exeDir.filePath(QStringLiteral("assets")));
    if (looksLikeAssetsDir(besideExe))
        return besideExe;

    // 2) 从可执行文件目录向上找（源码形态：cpp/build/Release -> 仓根/assets）
    QDir probe = exeDir;
    for (int depth = 0; depth < 8; ++depth) {
        const QString candidate = QDir::cleanPath(probe.filePath(QStringLiteral("assets")));
        if (looksLikeAssetsDir(candidate))
            return candidate;
        if (!probe.cdUp())
            break;
    }
    return QString();
}

QString platformDescription() {
    return QStringLiteral("%1 %2 (%3) | Qt %4")
        .arg(QSysInfo::prettyProductName(),
             QSysInfo::currentCpuArchitecture(),
             QSysInfo::kernelVersion(),
             QStringLiteral(QT_VERSION_STR));
}

}  // namespace pet
