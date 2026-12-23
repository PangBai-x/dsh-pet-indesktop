#pragma once

#include <QImage>
#include <QRect>
#include <QString>
#include <QVector>

#include <cstdint>

class QScreen;

namespace pet {

/// HDR 显示器抓帧的纯逻辑部分（M4-T15，移植自旧 Python
/// `pet/screen_capture/hdr_capture.py` 的 FP16 scRGB → sRGB 8-bit 换算与
/// 逃生门环境变量）。DXGI Desktop Duplication 会话与 DisplayConfig 判定在
/// `platform/win/HdrCapture.cpp`；本头文件全平台可用（转换是纯数学）。
namespace HdrConvert {

/// 逃生门：`DSH_PET_DISABLE_HDR_CAPTURE` 为真值（除 ""/0/false/no/off 外的
/// 任何非空值）时整条 HDR 通道不启用。每次调用都读环境变量（不缓存）。
bool hdrCaptureDisabled();

/// FP16 位模式 → float（IEEE 754 binary16，含 subnormal 归一；NaN 保留为 NaN）。
float halfToFloat(std::uint16_t bits);

/// 65536 项查表：FP16 全部位模式 → sRGB 8-bit。口径与旧版 `_srgb_lut` 一致：
/// 除以 `sdrWhiteScale`（SDR 白落回 1.0）、钳到 [0,1]、sRGB 编码、四舍五入量化；
/// NaN 与负数落 0，正无穷与超白点落 255。`scale` 必须为正的有限数。
QVector<std::uint8_t> buildSrgbLut(float sdrWhiteScale);

/// FP16 scRGB 帧 → sRGB 8-bit QImage（Format_RGB888、dpr=1.0、标 sRGB 色彩空间）。
/// `buffer` 按 `rowPitch` 行距排布的 R16G16B16A16_FLOAT 原始字节（行尾可能有
/// 填充，按行距切）。参数不合法返回空 QImage 并写 `error`（旧版抛 ValueError
/// 的场景在这里折成显式报错，红线 7）。
QImage fp16ScrgbToSrgb8(const std::uint8_t *buffer, int width, int height,
                        int rowPitch, float sdrWhiteScale, QString *error = nullptr);

/// QScreen 几何 → 物理像素候选矩形（旧版 `_gdi_name_for_screen` 的两条约定：
/// A=原点也乘 dpr；B=原点原生、只乘宽高）。混合 DPI 下单靠"中心点×dpr"会把
/// 副屏定位到另一块屏，所以两条各算一个候选，与真实显示器矩形（±2px）对得上
/// 哪个用哪个。返回固定两条，第一条为 A。
struct PhysicalRectCandidate {
    QRect candidateA;  // 原点也乘 dpr
    QRect candidateB;  // 原点原生、只乘宽高
};
PhysicalRectCandidate physicalRectCandidates(const QRect &logicalGeometry, qreal dpr);

}  // namespace HdrConvert
}  // namespace pet
