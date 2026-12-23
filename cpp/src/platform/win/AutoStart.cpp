// 开机自启 Windows 实现（M4-T10-1，移植自旧 Python `pet/autostart.py`）。
//
// HKCU Run 注册表键（QSettings NativeFormat，无需管理员）。值名
// `whale-pet-cpp` 按变体隔离：每个变体只管理自己的值，避免「关无 Chat 版
// 把 Chat 版也关了」。命令按 C++ 运行形态：`cmd /c start "" /D "<exe目录>" "<exe>"`，
// 先切工作目录再启动（HKCU Run 默认工作目录可能是 System32 等不可写目录）。

#include "platform/AutoStart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSettings>
#include <QStringList>

namespace pet::AutoStart {
namespace {

const wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
const QString kRunKeyQt = QStringLiteral(
    "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
// 当前 C++ 变体自己的值名（与旧 Python 变体互不覆盖）。
const QString kValueName = QStringLiteral("whale-pet-cpp");
// 历史/各变体可能写入过的值名；仅用于启动时清理「指向已不存在路径」的失效项，
// 不影响其他仍有效的变体自启（含上游 dsh-pet-standalone* 与 fork whale-pet-*）。
const QStringList kKnownValueNames = {
    QStringLiteral("dsh-pet-standalone"),
    QStringLiteral("dsh-pet-standalone-webm"),
    QStringLiteral("dsh-pet-standalone-webm-chat"),
    QStringLiteral("dsh-pet-standalone-gif"),
    QStringLiteral("dsh-pet-standalone-gif-chat"),
    QStringLiteral("whale-pet-standalone"),
    QStringLiteral("whale-pet-standalone-webm"),
    QStringLiteral("whale-pet-standalone-webm-chat"),
    QStringLiteral("whale-pet-standalone-gif"),
    QStringLiteral("whale-pet-standalone-gif-chat"),
    QStringLiteral("whale-pet-cpp"),
};

/// 自启命令：先切到 exe 所在目录再启动 exe（单实例由 QLockFile 兜底）。
QString winCommand() {
    const QString exe = QCoreApplication::applicationFilePath();
    const QString dir = QFileInfo(exe).absolutePath();
    return QStringLiteral("cmd /c start \"\" /D \"%1\" \"%2\"").arg(dir, exe);
}

/// 判断命令引用的路径是否仍然存在。命令格式形如
/// `cmd /c start "" /D "C:\path\to\dir" "C:\path\to\app.exe"`：
/// 只要任一被引用的非空路径已不存在，就视为失效自启项。
bool commandTargetExists(const QString &command) {
    if (command.trimmed().isEmpty())
        return false;
    QRegularExpression quoted(QStringLiteral("\"([^\"]*)\""));
    QStringList paths;
    auto it = quoted.globalMatch(command);
    while (it.hasNext()) {
        const QString item = it.next().captured(1);
        if (!item.trimmed().isEmpty())
            paths << item;
    }
    if (paths.isEmpty())
        return true;
    for (const QString &p : paths) {
        if (!QFileInfo::exists(p))
            return false;
    }
    return true;
}

QSettings runKeySettings() { return QSettings(kRunKeyQt, QSettings::NativeFormat); }

}  // namespace

bool isEnabled() {
    QSettings settings = runKeySettings();
    return settings.contains(kValueName) &&
           !settings.value(kValueName).toString().trimmed().isEmpty();
}

bool enable() {
    QSettings settings = runKeySettings();
    settings.setValue(kValueName, winCommand());
    settings.sync();
    if (settings.status() != QSettings::NoError)
        return false;
    // 回读验证，防止写入被安全软件/策略静默拦截
    QSettings verify = runKeySettings();
    const QString value = verify.value(kValueName).toString();
    return !value.trimmed().isEmpty();
}

bool disable() {
    QSettings settings = runKeySettings();
    settings.remove(kValueName);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

int cleanupStaleEntries() {
    int removed = 0;
    QSettings settings = runKeySettings();
    for (const QString &name : kKnownValueNames) {
        if (!settings.contains(name))
            continue;
        const QString command = settings.value(name).toString();
        if (commandTargetExists(command))
            continue;
        settings.remove(name);
        ++removed;
    }
    settings.sync();
    return removed;
}

}  // namespace pet::AutoStart
