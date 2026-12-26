#pragma once

#include <QImage>
#include <QList>
#include <QPair>
#include <QRect>
#include <QString>

namespace pet {

/// 主屏截图（M4-T7 平台层）：实现按平台放在 `platform/win|linux|macos/`，CMake
/// 只编译当前平台目录。Windows 当前走 Qt `grabWindow`（行为与 M3c-2 一致），
/// 后续可换 Win32 DXGI 提升帧率与多屏一致性；Linux/macOS 暂同为 Qt 实现。
/// 失败返回空 QImage 并把原因写进 `error`（红线 7：显式报错，不静默）。
namespace ScreenCapture {
QImage capturePrimaryScreen(QString *error = nullptr);

/// 截取整个虚拟桌面（所有显示器按物理坐标拼到同一张画布，旧版
/// `vision.capture_screen_bytes` 的 `ImageGrab.grab(all_screens=True)` 口径）。
/// 单屏时直接委托 `capturePrimaryScreen`（保留 Windows HDR 通道）；多屏时逐屏
/// 抓取后按物理几何拼到虚拟桌面画布（屏间空隙留黑），全灭返回空图并写 error。
QImage captureAllScreens(QString *error = nullptr);

QImage captureScreenRect(const QRect &rect, QString *error = nullptr);
}  // namespace ScreenCapture

/// 把多块（物理像素几何, 截图）拼到同一张虚拟桌面画布（屏间空隙留黑）。
/// 拆成纯函数便于单测多屏布局；几何全部为空 / 尺寸越界返回空图并写 error。
QImage composeVirtualDesktop(const QList<QPair<QRect, QImage>> &screens,
                             QString *error = nullptr);

}  // namespace pet

