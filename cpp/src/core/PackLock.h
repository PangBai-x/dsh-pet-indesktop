#pragma once

#include <QFile>
#include <QString>

namespace pet::packinst {

/// 目标目录互斥锁（旧版 `pack_download._TargetLock`）：OS 级文件锁（Windows LockFileEx /
/// POSIX flock，进程崩溃由内核自动释放；不是「锁文件存在即占用」那种会被崩溃留下的
/// 死锁），外加进程内持有表（同进程多线程 / 单测里也互斥）。
/// 同一版本目录同一时刻只允许一个下载 / 一个安装：`downloadPart` 持
/// `<分件名>.dl.lock`（等 0.1s），`installPart` 持 `.install.lock`（等 120s）。
/// `locked()` 为假时 `error()` 是可直接给人看的中文原因（含「另一个下载 / 安装」）。
class TargetLock {
public:
    TargetLock(const QString &targetDir, double timeoutSec, const QString &name,
               const QString &what);
    ~TargetLock();
    TargetLock(const TargetLock &) = delete;
    TargetLock &operator=(const TargetLock &) = delete;

    bool locked() const { return m_locked; }
    QString error() const { return m_error; }

private:
    bool tryOsLock();
    void unlock();

    QFile m_file;
    QString m_path;    ///< 绝对路径（进程内持有表键）
    QString m_what;    ///< 下载 / 安装（错误文案用）
    QString m_error;
    bool m_locked = false;
    bool m_inProcessHeld = false;
};

}  // namespace pet::packinst
