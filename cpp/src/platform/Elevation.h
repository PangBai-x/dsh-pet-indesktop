#pragma once

#include <QStringList>

/// 以管理员权限运行（M4-T50，移植自旧 Python `pet/elevation.py`，D56/D57）。
///
/// 诚实口径：提权 ≠ 防误杀；管理员权限只改变进程安全上下文，被 360/反作弊
/// 误报时真正有效的是加信任区 + 提交申诉。设置行不承诺「提权就不会被杀」。
///
/// 平台实现：Windows 用 `ShellExecuteW(NULL, "runas", ...)`；非 Windows 为桩。
/// 防环标记走 argv（`--dsh-pet-elevation-attempted`），因 runas 子进程不继承
/// 调用方环境变量；标记语义 = 「本进程已尝试过一次提权」。
namespace pet::Elevation {

/// 防环守卫 argv 标记（对齐旧版 ELEVATION_ATTEMPT_FLAG）。
inline const QString kAttemptFlag = QStringLiteral("--dsh-pet-elevation-attempted");

/// 当前进程是否以管理员令牌运行（非 Windows / 探测异常一律 false）。
bool isAdmin();

/// 以管理员权限重启当前进程（阻塞式发起；成功返回 true，调用方应立即退出）。
/// 用户拒绝 UAC / 系统拒绝返回 false（D57：调用方取消本次启动，不降级运行）。
bool relaunchElevated(const QStringList &extraArgs);

}  // namespace pet::Elevation
