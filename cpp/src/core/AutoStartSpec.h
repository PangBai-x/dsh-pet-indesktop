#pragma once

#include <QString>
#include <QStringList>

namespace pet::autostart {

/// Linux / macOS 开机自启配置文件的可移植规格生成（M4-T64）。
/// 纯文本生成，不触碰系统；平台目录里的 AutoStart.cpp 负责落盘与 launchctl。

inline constexpr char kDesktopId[] = "whale-pet-cpp.desktop";
inline constexpr char kLaunchAgentLabel[] = "com.dsh-pet.whale-pet-cpp";
inline constexpr char kLaunchAgentId[] = "com.dsh-pet.whale-pet-cpp.plist";

/// 旧版/历史自启项文件名（cleanupStaleEntries 只清理指向失效路径的已知项）。
const QStringList &staleDesktopIds();
const QStringList &staleLaunchAgentIds();

/// XDG autostart 目录（$XDG_CONFIG_HOME/autostart 或 ~/.config/autostart）。
QString xdgAutostartDir();
/// macOS LaunchAgents 目录（~/Library/LaunchAgents）。
QString launchAgentsDir();

/// 生成 XDG .desktop 文件内容；execPath 为可执行文件绝对路径。
QString xdgDesktopContent(const QString &execPath);
/// 生成 macOS LaunchAgent plist 内容。
QString launchAgentPlist(const QString &execPath);

/// 解析 .desktop 的 Exec= 行（去除引号与 `%f/%F/%u` 占位符），取可执行路径。
QString desktopExecPath(const QString &desktopContent);
/// 判断 .desktop 是否被隐藏（Hidden=true 或 X-GNOME-Autostart-enabled=false）。
bool desktopHidden(const QString &desktopContent);
/// 解析 plist 中第一个 <string> 作为可执行路径。
QString launchAgentProgramPath(const QString &plistContent);

/// 命令行参数转义（shell 双引号包裹，内部 `\\`/`"`/`$`/`` ` `` 转义）。
QString quoteExecArg(const QString &arg);
/// XML 文本转义（plist 字符串用）。
QString escapeXml(const QString &text);

}  // namespace pet::autostart
