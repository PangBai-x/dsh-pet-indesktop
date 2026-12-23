#pragma once

#include <QImage>
#include <QRect>
#include <QString>

namespace pet {

/// 主屏截图（M4-T7 平台层）：实现按平台放在 `platform/win|linux|macos/`，CMake
/// 只编译当前平台目录。Windows 当前走 Qt `grabWindow`（行为与 M3c-2 一致），
/// 后续可换 Win32 DXGI 提升帧率与多屏一致性；Linux/macOS 暂同为 Qt 实现。
/// 失败返回空 QImage 并把原因写进 `error`（红线 7：显式报错，不静默）。
namespace ScreenCapture {
QImage capturePrimaryScreen(QString *error = nullptr);

/// 抓取屏幕上 `rect`（物理像素，主动识屏的窗口矩形）区域的当前显示内容
/// （M4-T12d，旧版 vision.capture_window_rect 口径——抓屏幕区域而非窗口内容，
/// 被遮挡部分照实截入）。多屏时选与 rect 相交最大的屏。失败返回空 QImage。
QImage captureScreenRect(const QRect &rect, QString *error = nullptr);
}  // namespace ScreenCapture

}  // namespace pet

