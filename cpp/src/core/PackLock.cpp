#include "core/PackLock.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QThread>

#ifdef Q_OS_WIN
#include <io.h>
#include <windows.h>
#else
#include <sys/file.h>
#endif

namespace pet::packinst {

namespace {

QMutex &heldMutex() {
    static QMutex mutex;
    return mutex;
}

QSet<QString> &heldPaths() {
    static QSet<QString> paths;
    return paths;
}

QString lockKey(const QString &path) {
    QString key = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    key = key.toLower();  // Windows 路径大小写不敏感
#endif
    return key;
}

}  // namespace

TargetLock::TargetLock(const QString &targetDir, double timeoutSec, const QString &name,
                       const QString &what)
    : m_what(what) {
    QDir().mkpath(targetDir);
    m_path = lockKey(QDir(targetDir).filePath(name));
    // 锁文件不存在时先建出来（QFile::ReadWrite 不建新文件）。
    if (!QFile::exists(m_path)) {
        QFile create(m_path);
        if (create.open(QIODevice::WriteOnly))
            create.close();
    }
    m_file.setFileName(m_path);
    if (!m_file.open(QIODevice::ReadWrite)) {
        m_error = QStringLiteral("打不开锁文件：%1").arg(m_path);
        return;
    }
    QElapsedTimer timer;
    timer.start();
    const qint64 limitMs = static_cast<qint64>(timeoutSec * 1000.0);
    while (true) {
        {
            QMutexLocker locker(&heldMutex());
            if (!heldPaths().contains(m_path)) {
                if (tryOsLock()) {
                    heldPaths().insert(m_path);
                    m_inProcessHeld = true;
                    m_locked = true;
                    return;
                }
            }
        }
        if (timer.elapsed() >= limitMs) {
            m_error = QStringLiteral("另一个%1正在进行（锁 %2），请稍后重试").arg(m_what, m_path);
            return;
        }
        QThread::msleep(50);
    }
}

TargetLock::~TargetLock() {
    unlock();
}

bool TargetLock::tryOsLock() {
#ifdef Q_OS_WIN
    // QFile::handle() 在 Windows 上是 CRT 文件描述符（int），要转成 OS HANDLE。
    const int fd = m_file.handle();
    if (fd < 0)
        return false;
    const HANDLE h = reinterpret_cast<HANDLE>(_get_osfhandle(fd));
    if (h == nullptr || h == INVALID_HANDLE_VALUE)
        return false;
    OVERLAPPED ov{};
    return LockFileEx(h, LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &ov) != 0;
#else
    const int fd = static_cast<int>(m_file.handle());
    return fd >= 0 && flock(fd, LOCK_EX | LOCK_NB) == 0;
#endif
}

void TargetLock::unlock() {
    if (m_locked) {
#ifdef Q_OS_WIN
        const int fd = m_file.handle();
        const HANDLE h = fd >= 0 ? reinterpret_cast<HANDLE>(_get_osfhandle(fd)) : nullptr;
        if (h != nullptr && h != INVALID_HANDLE_VALUE) {
            OVERLAPPED ov{};
            UnlockFileEx(h, 0, 1, 0, &ov);
        }
#else
        const int fd = static_cast<int>(m_file.handle());
        if (fd >= 0)
            flock(fd, LOCK_UN);
#endif
        m_locked = false;
    }
    if (m_inProcessHeld) {
        QMutexLocker locker(&heldMutex());
        heldPaths().remove(m_path);
        m_inProcessHeld = false;
    }
    if (m_file.isOpen())
        m_file.close();
}

}  // namespace pet::packinst
