// macOS 开机自启（M4-T64，替代原桩）：LaunchAgents plist（~/Library/LaunchAgents/）
// + launchctl load/unload -w。规格由 core/AutoStartSpec 生成（Windows 侧可编译单测）。
#include "platform/AutoStart.h"

#include "core/AutoStartSpec.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>

namespace pet::AutoStart {
namespace {

QString agentPath() {
    return QDir(autostart::launchAgentsDir()).filePath(QLatin1String(autostart::kLaunchAgentId));
}

bool pathExists(const QString &path) {
    const QFileInfo info(path);
    return info.isFile() && info.exists();
}

int runLaunchctl(const QString &verb, const QString &path) {
    QProcess proc;
    proc.start(QStringLiteral("launchctl"), {verb, QStringLiteral("-w"), path});
    if (!proc.waitForFinished(5000)) {
        proc.kill();
        proc.waitForFinished(1000);
        return -1;
    }
    return proc.exitCode();
}

}  // namespace

bool isEnabled() {
    QFile file(agentPath());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QString content = QString::fromUtf8(file.readAll());
    const QString program = autostart::launchAgentProgramPath(content);
    return !program.isEmpty() && pathExists(program);
}

bool enable() {
    const QString exe = QCoreApplication::applicationFilePath();
    if (exe.isEmpty() || !pathExists(exe))
        return false;
    const QString dir = autostart::launchAgentsDir();
    if (!QDir().mkpath(dir))
        return false;
    const QString path = agentPath();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    out.write(autostart::launchAgentPlist(exe).toUtf8());
    if (!out.commit())
        return false;
    if (runLaunchctl(QStringLiteral("load"), path) != 0)
        return false;
    return isEnabled();
}

bool disable() {
    const QString path = agentPath();
    if (!QFileInfo::exists(path))
        return true;
    runLaunchctl(QStringLiteral("unload"), path);
    return QFile::remove(path);
}

int cleanupStaleEntries() {
    int removed = 0;
    const QDir dir(autostart::launchAgentsDir());
    for (const QString &id : autostart::staleLaunchAgentIds()) {
        const QString path = dir.filePath(id);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString content = QString::fromUtf8(file.readAll());
        file.close();
        const QString program = autostart::launchAgentProgramPath(content);
        if ((program.isEmpty() || !pathExists(program)) && QFile::remove(path))
            ++removed;
    }
    return removed;
}

}  // namespace pet::AutoStart
