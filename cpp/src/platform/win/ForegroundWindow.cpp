// 前台窗口信息 Windows 实现（M4-T12d，移植自旧 Python pet/vision.py 的
// foreground_window_info / get_system_idle_seconds）。
//
// - foregroundInfo：GetForegroundWindow + GetWindowTextW + 进程映像名
//   （QueryFullProcessImageNameW）+ DwmGetWindowAttribute(DWMWA_CLOAKED) 隐身窗
//   剔除 + GetWindowRect（物理像素）。UWP 全屏窗（ApplicationFrameWindow）标题
//   可能为空——标题只作白名单 title: 匹配与日志，不落陪伴记忆，与旧版一致。
// - systemIdleSeconds：GetLastInputInfo（自最后一次键鼠输入的毫秒数）。
#include "platform/ForegroundWindow.h"

#include <QFileInfo>
#include <QRect>
#include <QSet>
#include <QString>

#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>

namespace pet::ForegroundWindow {

namespace {

QString processNameForPid(DWORD pid) {
    if (pid == 0)
        return QString();
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (handle == nullptr)
        return QString();
    wchar_t path[MAX_PATH] = {0};
    DWORD size = MAX_PATH;
    QString name;
    if (QueryFullProcessImageNameW(handle, 0, path, &size))
        name = QFileInfo(QString::fromWCharArray(path)).fileName();
    CloseHandle(handle);
    return name;
}

/// 窗口是否"真全屏"（旧版 `_fg_fullscreen_probe` 判定链，逐条对齐）：
/// 1) 排除本进程 / 桌宠变体进程 / 覆盖层工具进程（pixpin、snipaste）/ shell 类 /
///    WS_EX_TOOLWINDOW 工具窗（截图覆盖层、输入法候选框、悬浮面板）；
/// 2) 几何判定：覆盖所在显示器完整矩形（含任务栏）且（无标题栏或置顶）；
/// 3) 兜底：SHQueryUserNotificationState 只认 D3D 全屏 / 演示模式（QUNS_BUSY
///    不收——Win11 下置顶的桌宠窗会让它自报 BUSY，旧版实机抓到 1Hz 自激频闪）。
bool fullscreenWindowHit(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId())
        return false;
    const QString lower = processNameForPid(pid).toLower();
    if (lower.startsWith(QStringLiteral("dsh-pet-")) ||
        lower.startsWith(QStringLiteral("whale-pet-")))
        return false;
    if (lower == QStringLiteral("pixpin.exe") || lower == QStringLiteral("snipaste.exe"))
        return false;

    wchar_t cls[256] = {0};
    GetClassNameW(hwnd, cls, 256);
    const QString className = QString::fromWCharArray(cls);
    static const QSet<QString> skipClasses = {
        QStringLiteral("Progman"), QStringLiteral("WorkerW"),
        QStringLiteral("Shell_TrayWnd"), QStringLiteral("Shell_SecondaryTrayWnd"),
        QStringLiteral("Windows.UI.Core.CoreWindow")};
    if (skipClasses.contains(className))
        return false;

    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0)
        return false;
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    const bool hasCaption = (style & WS_CAPTION) == WS_CAPTION;
    const bool topmost = (exStyle & WS_EX_TOPMOST) != 0;
    if (hasCaption && !topmost)
        return false;

    RECT rect{};
    if (!GetWindowRect(hwnd, &rect))
        return false;
    const HMONITOR monitor = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(monitor, &mi)) {
        const RECT &m = mi.rcMonitor;
        if (rect.left <= m.left && rect.top <= m.top && rect.right >= m.right &&
            rect.bottom >= m.bottom)
            return true;
    }

    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state)) &&
        (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE))
        return true;
    return false;
}

}  // namespace

bool foregroundFullscreen() {
    const HWND hwnd = GetForegroundWindow();
    if (hwnd == nullptr || !IsWindowVisible(hwnd) || IsIconic(hwnd))
        return false;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked)
        return false;
    return fullscreenWindowHit(hwnd);
}

std::optional<Info> foregroundInfo() {
    const HWND hwnd = GetForegroundWindow();
    if (hwnd == nullptr)
        return std::nullopt;
    // DWM 隐身窗（UWP 挂起 / 虚拟桌面切换中的窗口）不当作前台
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) &&
        cloaked)
        return std::nullopt;

    wchar_t title[512] = {0};
    GetWindowTextW(hwnd, title, 512);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    QString process;
    if (pid != 0) {
        HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (handle != nullptr) {
            wchar_t path[MAX_PATH] = {0};
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(handle, 0, path, &size))
                process = QFileInfo(QString::fromWCharArray(path)).fileName();
            CloseHandle(handle);
        }
    }
    if (process.isEmpty())
        return std::nullopt;

    RECT raw = {0};
    if (!GetWindowRect(hwnd, &raw))
        return std::nullopt;

    Info info;
    info.hwnd = reinterpret_cast<quintptr>(hwnd);
    info.process = process;
    info.title = QString::fromWCharArray(title).trimmed();
    info.rect = QRect(QPoint(raw.left, raw.top), QPoint(raw.right, raw.bottom));
    return info;
}

double systemIdleSeconds() {
    LASTINPUTINFO last = {};
    last.cbSize = sizeof(last);
    if (!GetLastInputInfo(&last))
        return -1.0;
    const DWORD elapsedMs = GetTickCount() - last.dwTime;
    return static_cast<double>(elapsedMs) / 1000.0;
}

}  // namespace pet::ForegroundWindow
