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
#include <QString>

#include <windows.h>
#include <dwmapi.h>

namespace pet::ForegroundWindow {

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
