// Windows 回收内存平台实现（M4-T19，移植自旧 Python pet/memory_trim.py 的
// Win32ProcessApi：OpenProcess/psapi/toolhelp32/user32）。
#include "platform/MemoryTrim.h"

#ifdef Q_OS_WIN

#include <QHash>
#include <QString>

#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>

namespace pet {
namespace {

// EmptyWorkingSet 的最小必要权限：QUERY_LIMITED_INFORMATION（查询）+
// SET_QUOTA（改工作集）。刻意不用 PROCESS_ALL_ACCESS / QUERY_INFORMATION：
// 权限越大越容易在受保护进程上被拒绝。
constexpr DWORD kTrimAccess = PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SET_QUOTA;

bool invalidHandle(HANDLE handle) {
    return handle == nullptr || handle == INVALID_HANDLE_VALUE;
}

class Win32TrimApi : public TrimApi {
public:
    bool supported() const override { return true; }

    QList<int> listPids() override {
        DWORD pids[4096] = {0};
        DWORD needed = 0;
        if (!EnumProcesses(pids, sizeof(pids), &needed))
            return {};
        const DWORD count =
            std::min<DWORD>(needed / sizeof(DWORD), DWORD(sizeof(pids) / sizeof(DWORD)));
        QList<int> out;
        for (DWORD i = 0; i < count; ++i) {
            if (pids[i] != 0)
                out.append(int(pids[i]));
        }
        return out;
    }

    quintptr openProcess(int pid) override {
        HANDLE handle = OpenProcess(kTrimAccess, FALSE, DWORD(pid));
        if (invalidHandle(handle))
            return 0;
        return reinterpret_cast<quintptr>(handle);
    }

    void closeHandle(quintptr handle) override {
        if (handle == 0 || handle == quintptr(-1))
            return;
        CloseHandle(reinterpret_cast<HANDLE>(handle));
    }

    QString imageName(quintptr handle) override {
        wchar_t buffer[1024] = {0};
        DWORD size = DWORD(std::size(buffer));
        if (!QueryFullProcessImageNameW(reinterpret_cast<HANDLE>(handle), 0, buffer, &size))
            return {};
        const QString path = QString::fromWCharArray(buffer, int(size));
        const int slash = qMax(path.lastIndexOf(QLatin1Char('\\')),
                               path.lastIndexOf(QLatin1Char('/')));
        return slash >= 0 ? path.mid(slash + 1) : path;
    }

    qint64 workingSetBytes(quintptr handle) override {
        PROCESS_MEMORY_COUNTERS counters{};
        counters.cb = sizeof(counters);
        if (!GetProcessMemoryInfo(reinterpret_cast<HANDLE>(handle), &counters,
                                  sizeof(counters)))
            return -1;  // 读不到返回 -1（不是 0：0 会被当成「小于阈值」掩盖失败）
        return qint64(counters.WorkingSetSize);
    }

    bool emptyWorkingSet(quintptr handle) override {
        return EmptyWorkingSet(reinterpret_cast<HANDLE>(handle)) != FALSE;
    }

    std::optional<int> foregroundPid() override {
        const HWND hwnd = GetForegroundWindow();
        if (hwnd == nullptr)
            return std::nullopt;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid == 0)
            return std::nullopt;
        return int(pid);
    }

    QSet<int> ownChildPids(int ownPid) override {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (invalidHandle(snapshot))
            return {};
        QHash<int, int> parents;
        PROCESSENTRY32W entry{};
        entry.dwSize = sizeof(entry);
        BOOL ok = Process32FirstW(snapshot, &entry);
        while (ok) {
            parents.insert(int(entry.th32ProcessID), int(entry.th32ParentProcessID));
            ok = Process32NextW(snapshot, &entry);
        }
        CloseHandle(snapshot);
        // 沿父子关系 BFS 收全部后代（不含自己）。
        QSet<int> children;
        QList<int> frontier;
        frontier.append(ownPid);
        while (!frontier.isEmpty()) {
            const int current = frontier.takeLast();
            for (auto it = parents.constBegin(); it != parents.constEnd(); ++it) {
                if (it.value() == current && it.key() != ownPid &&
                    !children.contains(it.key())) {
                    children.insert(it.key());
                    frontier.append(it.key());
                }
            }
        }
        return children;
    }
};

}  // namespace

std::unique_ptr<TrimApi> createPlatformTrimApi() {
    return std::make_unique<Win32TrimApi>();
}

}  // namespace pet

#else

namespace pet {
std::unique_ptr<TrimApi> createPlatformTrimApi() {
    return nullptr;
}
}  // namespace pet

#endif
