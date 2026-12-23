#pragma once

#include <QtGlobal>

namespace pet {

/// 把原生窗口从截屏/录屏中排除（M4-T27，旧版键 hide_from_capture /
/// `apply_capture_exclusion`）。Windows：SetWindowDisplayAffinity
/// （WDA_EXCLUDEFROMCAPTURE，旧系统退 WDA_MONITOR）；非 Windows 显式返回 false。
/// 捕获排除挂在 HWND 上，窗口原生句柄重建（置顶/穿透改 flag）后会丢——调用方
/// 需在 showEvent 重放。
bool setWindowCaptureExclusion(quintptr nativeHandle, bool excluded);

}  // namespace pet
