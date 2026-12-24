#pragma once

#include <QString>
#include <QStringList>

#include <functional>

namespace pet::elevation {

/// 提权重启决策（纯读盘 + 环境，无副作用；测试友好）。
/// 对齐旧版 `pet/elevation.py::should_relaunch_elevated`：
/// - 非 Windows / argv 已带防环标记 / 当前已提权 → false；
/// - 读主配置文件 `run_elevated`（文件不存在 = 默认关 → false）。
bool shouldRelaunchElevated(const QString &configPath, const QStringList &argv,
                            bool admin, bool windows);

/// 分流入口：返回 nullptr = 照常启动；返回 0 = 提权实例已发起、本进程让位；
/// 返回 2 = 开关开但用户拒绝授权、取消本次启动（D57，不降级运行）。
/// `extraArgs` = 透传给提权子进程的命令行（不含防环标记，内部追加）。
/// 平台层函数注入便于单测；生产调用方传 `Elevation::isAdmin` / `Elevation::relaunchElevated`。
int maybeRelaunchElevated(const QString &configPath, const QStringList &argv,
                          bool windows,
                          const std::function<bool()> &isAdminFn,
                          const std::function<bool(const QStringList &)> &relaunchFn);

}  // namespace pet::elevation
