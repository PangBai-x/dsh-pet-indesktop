// Linux 开机自启（M4-T64，替代原桩）：XDG autostart .desktop（~/.config/autostart/）。
// 规格由 core/AutoStartSpec 生成（Windows 侧可编译单测），本文件只做落盘与失效清理。
#include "platform/AutoStart.h"

#include "core/AutoStartSpec.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QSaveFile>

namespace pet::AutoStart {
namespace {

QString desktopPath() {
    return QDir(autostart::xdgAutostartDir()).filePath(QLatin1String(autostart::kDesktopId));
}

bool pathExists(const QString &path) {
    const QFileInfo info(path);
    return info.isFile() && info.exists();
}

}  // namespace

bool isEnabled() {
    QFile file(desktopPath());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QString content = QString::fromUtf8(file.readAll());
    const QString exec = autostart::desktopExecPath(content);
    return !autostart::desktopHidden(content) && !exec.isEmpty() && pathExists(exec);
}

bool enable() {
    const QString exe = QCoreApplication::applicationFilePath();
    if (exe.isEmpty() || !pathExists(exe))
        return false;
    const QString dir = autostart::xdgAutostartDir();
    if (!QDir().mkpath(dir))
        return false;
    const QString path = desktopPath();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    out.write(autostart::xdgDesktopContent(exe).toUtf8());
    if (!out.commit())
        return false;
    QFile::setPermissions(path,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                          QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                          QFileDevice::ExeGroup | QFileDevice::ReadOther |
                          QFileDevice::ExeOther);
    return isEnabled();
}

bool disable() {
    const QString path = desktopPath();
    if (!QFileInfo::exists(path))
        return true;
    return QFile::remove(path);
}

int cleanupStaleEntries() {
    int removed = 0;
    const QDir dir(autostart::xdgAutostartDir());
    for (const QString &id : autostart::staleDesktopIds()) {
        const QString path = dir.filePath(id);
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString content = QString::fromUtf8(file.readAll());
        file.close();
        const QString exec = autostart::desktopExecPath(content);
        if ((exec.isEmpty() || !pathExists(exec)) && QFile::remove(path))
            ++removed;
    }
    return removed;
}

}  // namespace pet::AutoStart
