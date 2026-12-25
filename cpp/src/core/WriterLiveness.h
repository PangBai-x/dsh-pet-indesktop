#pragma once

#include <QList>
#include <QString>

#include <optional>

namespace pet::agentlink {

/// 从桥写者文件名 `dsh-<pid>.jsonl` 解析 PID；非法/旧式 `dsh.jsonl` 返回空。
std::optional<int> pidFromWriterFile(const QString &writerFileName);

/// 三态 PID 存活判定：true=存活，false=**确定**已死，nullopt=判定失败（权限拒绝/平台不支持）。
/// 调用方只认 false 才退役写者，绝不因「判不了」误撤活跃写者。
std::optional<bool> isPidAlive(int pid);

/// 非阻塞 TCP 探测一组回环端口（用于后台线程，不阻塞 GUI），返回已连通端口。
QList<int> probePorts(const QList<int> &ports, int timeoutMs = 100);

/// DSH 桌面端进程 `DeepSeek Harness.exe` 是否在跑（仅 Windows 支持，其余平台 false）。
/// 联动端口全 miss 时的 online 旁路（旧版 D58）。
bool desktopProcessRunning();

}  // namespace pet::agentlink
