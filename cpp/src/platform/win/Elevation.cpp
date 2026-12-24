// 以管理员权限运行 Windows 实现（M4-T50，移植自旧 Python `pet/elevation.py`）。
// ShellExecuteW(NULL, "runas", exe, params, NULL, SW_SHOWNORMAL)：
// 返回值 > 32 表示已发起；用户拒绝 UAC 返回 5（ERROR_ACCESS_DENIED）。

#include "platform/Elevation.h"

#include <QCoreApplication>
#include <QStringList>
#include <windows.h>

namespace pet::Elevation {

bool isAdmin() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token))
        return false;
    TOKEN_ELEVATION elevation{};
    DWORD size = sizeof(elevation);
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);
    return ok != FALSE && elevation.TokenIsElevated != 0;
}

bool relaunchElevated(const QStringList &extraArgs) {
    const QString exe = QCoreApplication::applicationFilePath();
    QString params;
    for (const QString &arg : extraArgs) {
        if (arg.contains(QLatin1Char(' ')) || arg.contains(QLatin1Char('"'))) {
            params += QStringLiteral("\"%1\" ").arg(QString(arg).replace(QLatin1Char('"'), QStringLiteral("\\\"")));
        } else {
            params += arg + QLatin1Char(' ');
        }
    }
    params += kAttemptFlag;
    const std::wstring wExe = exe.toStdWString();
    const std::wstring wParams = params.trimmed().toStdWString();
    const HINSTANCE result =
        ShellExecuteW(nullptr, L"runas", wExe.c_str(), wParams.c_str(), nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

}  // namespace pet::Elevation
