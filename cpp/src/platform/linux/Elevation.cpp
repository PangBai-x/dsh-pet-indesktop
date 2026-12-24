// 非 Windows 以管理员权限运行桩（M4-T50）：提权分流仅 Windows 生效，
// 非 Windows 恒不提权、不重启（与旧 Python elevation.py 口径一致）。

#include "platform/Elevation.h"

namespace pet::Elevation {

bool isAdmin() { return false; }
bool relaunchElevated(const QStringList &) { return false; }

}  // namespace pet::Elevation
