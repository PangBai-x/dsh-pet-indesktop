#pragma once

#include <QList>
#include <QString>

#include <cstdint>

namespace pet::crashdiag {

/// 崩溃取证（移植旧版 `pet/app.py::_setup_crash_diagnostics`，R37）：
/// 启动后在 `<dataDir>/pet-crash-<pid>.log` 留一份原生崩溃现场——致命信号 /
/// 未捕获 C++ 异常 / Windows SEH 异常的类型、地址与栈帧；写盘只用 async-signal-safe
/// 的裸 fd 写入，写完后恢复默认处理让 WER / 原信号继续，不改变退出语义。
/// 任何一步失败静默降级，绝不影响启动。
class Guard {
public:
    explicit Guard(const QString &dataDir);
    ~Guard();
    Guard(const Guard &) = delete;
    Guard &operator=(const Guard &) = delete;

    bool installed() const { return m_installed; }
    QString crashLogPath() const { return m_path; }

private:
    bool m_installed = false;
    QString m_path;
};

/// 当前进程的崩溃日志路径（未安装时为空）。
QString crashLogPath();
/// 已写入的崩溃报告次数（测试用）。
int reportCount();
/// 最近一次报告摘要（测试用）。
QString lastReport();
/// 显式写一份报告（测试/诊断用；与信号处理共用同一落盘格式）。
bool writeReport(const QString &reason, const QList<quintptr> &frames = {});

}  // namespace pet::crashdiag
