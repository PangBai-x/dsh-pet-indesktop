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

// ---- 依赖规格体检与修正（M4-T90，旧版 `_missing_dependency_specs` / `_dependency_spec_hint`
// / `_repair_missing_dependency_specs` / `_run_pnpm_repairing_specs`）----
// profile 的 package.json 里可能有指向本地磁盘的依赖（`link:` / `file:` / 裸路径），路径里
// 往往嵌着会变的东西：打包构建目录名、文件名里的版本号。目录改名或版本升级后 spec 指向
// 不存在的路径，pnpm 就一直装不上，而报错只说 pnpm 失败。

/// 体检：指向不存在路径的本地依赖，一行一条、按依赖名排序（「名字 指向不存在的路径：spec」，
/// 找得到替代路径的带上「疑似应改为 …」）。版本区间 / registry / git 等远端规格不算。没有问题返回空表。
QStringList missingDependencySpecs(const QString &profileDir, const QJsonObject &pkg);
/// 把体检结果压成一句可拼进报错的提示（以「；」开头；最多 limit 条，其余并成「另有 N 条」）。
QString dependencySpecHint(const QString &profileDir, const QJsonObject &pkg, int limit = 2);
/// 安装失败后的恢复动作：把**能找到替代路径**的坏依赖改写掉，返回「name: old → new」。
/// 找不到唯一候选的一律不动（宁可不修，不可乱改）；改前备份 package.json、只留最近 5 份；
/// 备份或写入失败返回空表（原文件不动）。lockfile 不在这里碰，由重跑的 pnpm 自己重生成。
QStringList repairMissingDependencySpecs(const QString &profileDir, const QJsonObject &pkg);

/// 跑一次 pnpm 的结果（见 `runPnpmRepairingSpecs`）。
struct PnpmRun {
    int exitCode = -1;
    QString output;
    QStringList repaired;  ///< 失败后修正了哪些依赖路径（「name: old → new」），没修正为空
};
/// 跑一次 pnpm；失败且存在可修正的坏依赖路径时，修正后重试一次。只在安装 / 刷新 link 的
/// 恢复动作里用——用户此刻的意图就是「装上」，坏 spec 是拦路石。
PnpmRun runPnpmRepairingSpecs(const Runner &runner, const QString &program,
                              const QStringList &args, const QString &profileDir);

/// 默认 QProcess 执行器（300s 超时）。
int runProcess(const QString &program, const QStringList &args,
               const QString &workDir, QString *output);

}  // namespace pet::dshbridge
