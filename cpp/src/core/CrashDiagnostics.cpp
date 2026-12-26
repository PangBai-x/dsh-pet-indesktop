// 崩溃取证（R37）：对齐旧版 pet/app.py::_setup_crash_diagnostics，
// 原生信号 / 未捕获 C++ 异常 / Windows SEH 异常时把现场写到 pet-crash-<pid>.log。
#include "core/CrashDiagnostics.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>

#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <ctime>

#ifdef Q_OS_WIN
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <execinfo.h>
#endif

namespace pet::crashdiag {

namespace {

constexpr int kMaxFrames = 24;
constexpr size_t kPathCap = 1024;
constexpr size_t kLastBufCap = 512;

char g_path[kPathCap] = {};
char g_lastBuf[kLastBufCap] = {};
std::atomic<int> g_reports{0};
std::atomic<int> g_refs{0};
volatile sig_atomic_t g_active = 0;

#ifdef Q_OS_WIN
using SignalHandler = void (*)(int);
SignalHandler g_prevSig[4] = {};
int g_sigIds[4] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL};
LPTOP_LEVEL_EXCEPTION_FILTER g_prevSeh = nullptr;
#else
using SignalHandler = void (*)(int);
SignalHandler g_prevSig[4] = {};
int g_sigIds[4] = {SIGSEGV, SIGABRT, SIGFPE, SIGILL};
#endif
std::terminate_handler g_prevTerminate = nullptr;

void writeAll(int fd, const char *data, size_t len) {
    size_t off = 0;
    while (off < len) {
#ifdef Q_OS_WIN
        const int n = _write(fd, data + off, static_cast<unsigned int>(len - off));
#else
        const ssize_t n = ::write(fd, data + off, len - off);
#endif
        if (n <= 0)
            return;
        off += static_cast<size_t>(n);
    }
}

void writeStr(int fd, const char *s) {
    writeAll(fd, s, std::strlen(s));
}

void writeHex(int fd, quint64 v) {
    static const char kHex[] = "0123456789abcdef";
    char buf[16];
    int len = 0;
    if (v == 0) {
        writeStr(fd, "0");
        return;
    }
    while (v > 0 && len < 16) {
        buf[len++] = kHex[v & 0xf];
        v >>= 4;
    }
    for (int i = len - 1; i >= 0; --i)
        writeAll(fd, &buf[i], 1);
}

void writeDec(int fd, quint64 v) {
    char buf[20];
    int len = 0;
    if (v == 0) {
        writeStr(fd, "0");
        return;
    }
    while (v > 0 && len < 20) {
        buf[len++] = static_cast<char>('0' + (v % 10));
        v /= 10;
    }
    for (int i = len - 1; i >= 0; --i)
        writeAll(fd, &buf[i], 1);
}

void writeCrashReport(const char *reason, quint64 address, void **frames, int frameCount) {
    if (!g_active || g_path[0] == '\0')
        return;
#ifdef Q_OS_WIN
    const int fd = _open(g_path, _O_WRONLY | _O_CREAT | _O_APPEND, _S_IWRITE | _S_IREAD);
#else
    const int fd = ::open(g_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
#endif
    if (fd < 0)
        return;
    writeStr(fd, "=== whale-pet-cpp crash report ===\n");
    writeStr(fd, "timestamp_epoch=");
    writeDec(fd, static_cast<quint64>(std::time(nullptr)));
    writeStr(fd, "\npid=");
#ifdef Q_OS_WIN
    writeDec(fd, static_cast<quint64>(GetCurrentProcessId()));
#else
    writeDec(fd, static_cast<quint64>(::getpid()));
#endif
    writeStr(fd, "\nreason=");
    writeStr(fd, reason);
    writeStr(fd, "\n");
    if (address != 0) {
        writeStr(fd, "address=0x");
        writeHex(fd, address);
        writeStr(fd, "\n");
    }
    for (int i = 0; i < frameCount; ++i) {
        writeStr(fd, "frame[");
        writeDec(fd, static_cast<quint64>(i));
        writeStr(fd, "]=0x");
        writeHex(fd, reinterpret_cast<quintptr>(frames[i]));
        writeStr(fd, "\n");
    }
#ifdef Q_OS_WIN
    _close(fd);
#else
    ::close(fd);
#endif
    g_reports.fetch_add(1);
    const size_t reasonLen = std::strlen(reason);
    const size_t copyLen = reasonLen < kLastBufCap - 1 ? reasonLen : kLastBufCap - 1;
    std::memcpy(g_lastBuf, reason, copyLen);
    g_lastBuf[copyLen] = '\0';
}

int captureFrames(void **frames) {
#ifdef Q_OS_WIN
    return static_cast<int>(CaptureStackBackTrace(0, kMaxFrames, frames, nullptr));
#else
    return ::backtrace(frames, kMaxFrames);
#endif
}

void appendText(char *buf, size_t cap, const char *text) {
    const size_t used = std::strlen(buf);
    if (used + 1 >= cap)
        return;
    std::strncpy(buf + used, text, cap - used - 1);
    buf[cap - 1] = '\0';
}

const char *signalName(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV (段错误)";
    case SIGABRT: return "SIGABRT (abort)";
    case SIGFPE: return "SIGFPE (浮点/除零)";
    case SIGILL: return "SIGILL (非法指令)";
    default: return "fatal signal";
    }
}

void onSignal(int sig) {
    void *frames[kMaxFrames];
    const int n = captureFrames(frames);
    writeCrashReport(signalName(sig), 0, frames, n);
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

void onTerminate() {
    char reason[256] = "std::terminate / 未捕获 C++ 异常";
    try {
        if (std::current_exception()) {
            std::rethrow_exception(std::current_exception());
        }
    } catch (const std::exception &e) {
        std::strncpy(reason, "std::terminate: ", sizeof(reason) - 1);
        reason[sizeof(reason) - 1] = '\0';
        appendText(reason, sizeof(reason), e.what());
    } catch (...) {
        appendText(reason, sizeof(reason), " (unknown exception)");
    }
    void *frames[kMaxFrames];
    const int n = captureFrames(frames);
    writeCrashReport(reason, 0, frames, n);
    std::abort();
}

#ifdef Q_OS_WIN
LONG WINAPI onSehException(EXCEPTION_POINTERS *info) {
    char reason[128] = "Windows SEH exception code=0x";
    if (info != nullptr && info->ExceptionRecord != nullptr) {
        const DWORD code = info->ExceptionRecord->ExceptionCode;
        static const char kHex[] = "0123456789abcdef";
        const size_t base = std::strlen(reason);
        size_t pos = base;
        for (int shift = 28; shift >= 0 && pos + 1 < sizeof(reason); shift -= 4)
            reason[pos++] = kHex[(code >> shift) & 0xf];
        reason[pos] = '\0';
    } else {
        appendText(reason, sizeof(reason), "00000000");
    }
    void *frames[kMaxFrames];
    const int n = captureFrames(frames);
    const quint64 addr = (info != nullptr && info->ExceptionRecord != nullptr)
                             ? reinterpret_cast<quintptr>(info->ExceptionRecord->ExceptionAddress)
                             : 0;
    writeCrashReport(reason, addr, frames, n);
    return EXCEPTION_CONTINUE_SEARCH;  // 交还 WER，不改变崩溃语义
}
#endif

void installHandlers(const QString &dataDir) {
    const QByteArray pathUtf8 = QDir(dataDir).filePath(
        QStringLiteral("pet-crash-%1.log").arg(QCoreApplication::applicationPid())).toUtf8();
    if (pathUtf8.isEmpty() || pathUtf8.size() >= static_cast<int>(kPathCap))
        return;
    std::memcpy(g_path, pathUtf8.constData(), static_cast<size_t>(pathUtf8.size()));
    g_path[pathUtf8.size()] = '\0';

    // 启动头行（与旧版一致），即使本次正常退出也留下"起来过"的痕迹。
    const int fd =
#ifdef Q_OS_WIN
        _open(g_path, _O_WRONLY | _O_CREAT | _O_APPEND, _S_IWRITE | _S_IREAD);
#else
        ::open(g_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
#endif
    if (fd >= 0) {
        writeStr(fd, "=== whale-pet-cpp crash diagnostics start ===\n");
#ifdef Q_OS_WIN
        _close(fd);
#else
        ::close(fd);
#endif
    }

    g_active = 1;
    g_prevTerminate = std::set_terminate(&onTerminate);
    for (int i = 0; i < 4; ++i)
        g_prevSig[i] = std::signal(g_sigIds[i], &onSignal);
#ifdef Q_OS_WIN
    g_prevSeh = SetUnhandledExceptionFilter(&onSehException);
#endif
}

void restoreHandlers() {
    g_active = 0;
    if (g_prevTerminate != nullptr) {
        std::set_terminate(g_prevTerminate);
        g_prevTerminate = nullptr;
    }
    for (int i = 0; i < 4; ++i) {
        if (g_prevSig[i] != nullptr && g_prevSig[i] != SIG_ERR)
            std::signal(g_sigIds[i], g_prevSig[i]);
        g_prevSig[i] = nullptr;
    }
#ifdef Q_OS_WIN
    if (g_prevSeh != nullptr) {
        SetUnhandledExceptionFilter(g_prevSeh);
        g_prevSeh = nullptr;
    }
#endif
    g_path[0] = '\0';
}

}  // namespace

Guard::Guard(const QString &dataDir) {
    if (g_refs.fetch_add(1) == 0) {
        installHandlers(dataDir);
        m_installed = g_active != 0;
        m_path = pet::crashdiag::crashLogPath();
    }
}

Guard::~Guard() {
    if (g_refs.fetch_sub(1) == 1)
        restoreHandlers();
}

QString crashLogPath() {
    return g_active ? QString::fromUtf8(g_path) : QString();
}

int reportCount() {
    return g_reports.load();
}

QString lastReport() {
    return QString::fromUtf8(g_lastBuf);
}

bool writeReport(const QString &reason, const QList<quintptr> &frames) {
    const QByteArray utf8 = reason.toUtf8();
    void *buf[kMaxFrames];
    const int count = qMin(frames.size(), kMaxFrames);
    for (int i = 0; i < count; ++i)
        buf[i] = reinterpret_cast<void *>(frames.at(i));
    writeCrashReport(utf8.constData(), 0, buf, count);
    return true;
}

}  // namespace pet::crashdiag
