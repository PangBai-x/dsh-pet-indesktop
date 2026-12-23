#pragma once

#include <QImage>
#include <QString>

class QScreen;

namespace pet {

/// HDR 整屏抓帧（M4-T15，移植自旧 Python `pet/screen_capture/hdr_capture.py` +
/// `pixels.py::_grab_hdr_screen` 的调用口径）：HDR 显示器上 `grabWindow`（GDI
/// BitBLT）拿到的是按 SDR 参考折叠过的 8-bit 图（高光削掉、发白雾），本通道用
/// DXGI Desktop Duplication 直接读合成器的 FP16 scRGB 桌面，按本机 SDR 白点归一
/// → 钳制 → sRGB 编码（换算在 `core/HdrConvert`）。
///
/// `grabScreenSdr` 一次调用包完整判据（与旧版 pixels 层同口径）：逃生门环境变量
/// `DSH_PET_DISABLE_HDR_CAPTURE` → 该屏 HDR 未启用（DisplayConfig advancedColor）
/// → DXGI 输出非 HDR10/PQ 或旋转过 → 复制会话失败/超时/帧格式不符 → 全部返回
/// 空 QImage（不写 error——「这次不走 HDR」是预期内的回退，不是故障），调用方
/// 落回 `grabWindow`。真失败的告警日志写进 qWarning。
///
/// 非 Windows 平台：返回空 QImage（HDR 通道仅 Windows）。
namespace HdrCapture {

/// 抓 `screen` 所在显示器整帧并转成 sRGB 8-bit QImage（裸设备像素，dpr=1.0）。
/// `screen` 为空时按主屏（桌面原点）定位——与旧版 `grab_hdr_sdr(None)` 同义。
/// 只在「该屏 HDR 已启用 + 输出是 HDR10/PQ + 未旋转」时才真正抓；其余情况一律
/// 返回空 QImage，由调用方走 GDI 兜底。
QImage grabScreenSdr(const QScreen *screen, QString *error = nullptr);

}  // namespace HdrCapture
}  // namespace pet
