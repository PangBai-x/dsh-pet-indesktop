#pragma once

/// 开机自启管理（M4-T10-1，移植自旧 Python `pet/autostart.py`）。
///
/// 设计原则：**系统自启配置是唯一真相**。设置页勾选状态直接查系统，
/// 不与 config.json 冗余存储，避免两处状态不同步。
///
/// - Windows：HKCU `Software\Microsoft\Windows\CurrentVersion\Run`（无需管理员），
///   值名 `whale-pet-cpp` 按变体隔离，不与旧 Python 变体（dsh-pet-standalone* /
///   whale-pet-standalone*）互覆盖；命令 `cmd /c start "" /D "<exe目录>" "<exe>"`，
///   先切工作目录再启动（HKCU Run 默认工作目录可能是 System32 等不可写目录）。
/// - 非 Windows 平台：显式失败桩（`platform/linux|macos/`，T9-3 前置补真实实现）。
///
/// `cleanupStaleEntries()` 在启动时清理指向已不存在路径的失效自启项：
/// 用户「更新后直接删除旧目录但忘了关自启」时，Run 键残留的命令会让每次
/// 开机弹终端报「找不到文件夹」。只删路径已失效的已知项，不影响其他变体。
namespace pet::AutoStart {

/// 当前变体是否已注册开机自启（只查当前变体自己的注册表值）。
bool isEnabled();

/// 开启自启；写入后回读验证（防止被安全软件/策略静默拦截），失败返回 false。
bool enable();

/// 关闭自启；返回是否已清除。
bool disable();

/// 清理指向已不存在路径的失效自启项（含历史/各变体值名）；返回清理条数。
int cleanupStaleEntries();

}  // namespace pet::AutoStart
