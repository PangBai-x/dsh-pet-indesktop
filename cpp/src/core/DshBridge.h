#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <functional>

namespace pet::dshbridge {

/// 与旧版 `pet/agent_link/__init__.py` 对齐的常量。
constexpr const char *kPluginName = "@dsh-pet/bridge";
constexpr const char *kWebBundles[] = {"@deepseek-ai/dsh-base", "@deepseek-ai/dsh-web-app"};

struct Result {
    bool ok = false;
    QString message;
};

/// 进程执行器（测试可注入替身）；返回退出码，合并输出写入 output。
using Runner = std::function<int(const QString &program, const QStringList &args,
                                 const QString &workDir, QString *output)>;

/// ~/.dsh（可被 DSH_HOME 环境变量覆盖）。
QString dshHome();
/// `<dshHome>/profiles` 下含 package.json 的真实 profile 目录（含 desktop）。
QStringList realProfiles(const QString &dshHome);
/// 按 dsh initProfile 三件套补出默认 web profile（幂等，已有文件不动）。
bool ensureProfile(const QString &profileDir);

bool manifestHasPlugin(const QJsonObject &pkg);
/// 维护 dsh.profile.bundles 与插件安装状态一致；返回是否发生写入。
QJsonObject manifestSetBundle(const QJsonObject &pkg, bool present, bool *changed = nullptr);
/// 删除 dependencies 中的桥接插件与 bundles 登记；返回是否发生写入。
QJsonObject manifestRemovePlugin(const QJsonObject &pkg, bool *changed = nullptr);

/// 解析 pnpm 命令前缀（含 node / cmd / powershell 等必要前导参数）。
/// 优先级：config.pnpm_bin → DSH_PNPM_BIN → PATH 与常见安装根目录自动发现。
QStringList resolvePnpmCommand(const QString &configuredBin, QString *error = nullptr);

/// 一键安装内置桥接插件到所有真实 dsh profile；失败不回滚已成功项。
Result installBridge(const QString &pluginDir, const QString &dshHome,
                     const QString &pnpmBin = QString(), const Runner &runner = {});
/// 关闭联动时卸载桥接插件；无 pnpm 时备份 package.json 并纯 JSON 卸载。
Result uninstallBridge(const QString &dshHome, const QString &pnpmBin = QString(),
                       const Runner &runner = {}, bool pureJson = false);

/// 已装插件但 link 目标不是当前内置插件目录（或目标已失效 / 版本落后）的 profile 名。
QStringList staleLinks(const QString &pluginDir, const QString &dshHome);
/// 只刷新已装插件的陈旧 profile（绝不替用户新装），返回刷新成功的 profile 名。
QStringList refreshStaleLinks(const QString &pluginDir, const QString &dshHome,
                              const QString &pnpmBin = QString(), const Runner &runner = {});

/// 内置桥接插件目录（打包版在 deploy/integrations，源码运行在仓库 integrations）。
QString bundledPluginDir(const QString &deployDir);

/// 默认 QProcess 执行器（300s 超时）。
int runProcess(const QString &program, const QStringList &args,
               const QString &workDir, QString *output);

}  // namespace pet::dshbridge
