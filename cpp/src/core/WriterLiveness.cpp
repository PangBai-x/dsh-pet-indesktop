#include "core/WriterLiveness.h"

#include <QRegularExpression>

#ifdef Q_OS_WIN
#  define NOMINMAX
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include <tlhelp32.h>
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  pragma comment(lib, "Ws2_32.lib")
#else
#  include <arpa/inet.h>
#  include <cerrno>
#  include <fcntl.h>
#  include <netinet/in.h>
#  include <signal.h>
#  include <sys/socket.h>
#  include <sys/select.h>
#  include <unistd.h>
#endif

namespace pet::agentlink {

std::optional<int> pidFromWriterFile(const QString &writerFileName)
{
    static const QRegularExpression re(QStringLiteral("^dsh-(\\d+)\\.jsonl$"));
    const QRegularExpressionMatch match = re.match(writerFileName);
    if (!match.hasMatch())
        return std::nullopt;
    bool ok = false;
    const int pid = match.captured(1).toInt(&ok);
    if (!ok || pid <= 0)
        return std::nullopt;
    return pid;
}

std::optional<bool> isPidAlive(int pid)
{
    if (pid <= 0)
        return std::nullopt;
#ifdef Q_OS_WIN
    HANDLE handle = ::OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                  static_cast<DWORD>(pid));
    if (handle == nullptr) {
        const DWORD err = ::GetLastError();
        if (err == ERROR_INVALID_PARAMETER)
            return false;  // 没有这个 pid：确定已死
        return std::nullopt;  // 拒绝访问或其它：判不了，不动
    }
    DWORD code = 0;
    const BOOL ok = ::GetExitCodeProcess(handle, &code);
    ::CloseHandle(handle);
    if (!ok)
        return std::nullopt;
    return code == STILL_ACTIVE;
#else
    if (::kill(static_cast<pid_t>(pid), 0) == 0)
        return true;
    const int err = errno;
    if (err == ESRCH)
        return false;
    if (err == EPERM)
        return std::nullopt;
    return std::nullopt;
#endif
}

QList<int> probePorts(const QList<int> &ports, int timeoutMs)
{
    QList<int> alive;
    if (ports.isEmpty() || timeoutMs <= 0)
        return alive;
#ifdef Q_OS_WIN
    WSADATA wsa;
    if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return alive;
    struct WsaGuard {
        ~WsaGuard() { ::WSACleanup(); }
    } wsaGuard;
#endif
    for (int port : ports) {
        if (port <= 0 || port > 65535)
            continue;
#ifdef Q_OS_WIN
        const SOCKET fd = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (fd == INVALID_SOCKET)
            continue;
        u_long nonBlocking = 1;
        ::ioctlsocket(fd, FIONBIO, &nonBlocking);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<ushort>(port));
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr));
        fd_set writeSet;
        FD_ZERO(&writeSet);
        FD_SET(fd, &writeSet);
        timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        const int rc = ::select(0, nullptr, &writeSet, nullptr, &tv);
        bool connected = (rc > 0 && FD_ISSET(fd, &writeSet));
        if (connected) {
            int soError = 0;
            int len = sizeof(soError);
            ::getsockopt(fd, SOL_SOCKET, SO_ERROR, reinterpret_cast<char *>(&soError), &len);
            connected = (soError == 0);
        }
        ::closesocket(fd);
        if (connected)
            alive.append(port);
#else
        const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0)
            continue;
        const int flags = ::fcntl(fd, F_GETFL, 0);
        if (flags >= 0)
            ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(static_cast<quint16>(port));
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        ::connect(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof(addr));
        fd_set writeSet;
        FD_ZERO(&writeSet);
        FD_SET(fd, &writeSet);
        timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
        const int rc = ::select(fd + 1, nullptr, &writeSet, nullptr, &tv);
        bool connected = (rc > 0 && FD_ISSET(fd, &writeSet));
        if (connected) {
            int soError = 0;
            socklen_t len = sizeof(soError);
            ::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soError, &len);
            connected = (soError == 0);
        }
        ::close(fd);
        if (connected)
            alive.append(port);
#endif
    }
    return alive;
}

bool desktopProcessRunning()
{
#ifdef Q_OS_WIN
    HANDLE snapshot = ::CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    if (::Process32FirstW(snapshot, &entry)) {
        do {
            const QString name = QString::fromWCharArray(entry.szExeFile);
            if (name.compare(QStringLiteral("DeepSeek Harness.exe"),
                             Qt::CaseInsensitive) == 0) {
                found = true;
                break;
            }
        } while (::Process32NextW(snapshot, &entry));
    }
    ::CloseHandle(snapshot);
    return found;
#else
    return false;
#endif
}

}  // namespace pet::agentlink
