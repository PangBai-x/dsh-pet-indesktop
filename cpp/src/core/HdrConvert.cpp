// HDR 抓帧纯逻辑（M4-T15，移植自旧 Python pet/screen_capture/hdr_capture.py）：
// FP16 scRGB → sRGB 8-bit 查表换算、逃生门环境变量、QScreen 物理矩形候选。
// 旧版为什么用表：逐像素 float32 + pow 在 2560×1440 上实测 318ms，建一张 64KB
// 表（~4ms）+ 一次 gather 后 41ms 且逐位一致；C++ 直接编译成原生循环，保留查表
// 形状是为了与旧版口径可对账（表口径有全部 65536 位模式的等价性测试守着）。
#include "core/HdrConvert.h"

#include <QColorSpace>
#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace pet::HdrConvert {

bool hdrCaptureDisabled() {
    const QString value = qEnvironmentVariable("DSH_PET_DISABLE_HDR_CAPTURE")
                              .trimmed()
                              .toLower();
    // 空值 / 0 / false / no / off 视为没开；其余任何非空值都算开（旧版口径）。
    return value != QString() && value != QStringLiteral("0")
           && value != QStringLiteral("false") && value != QStringLiteral("no")
           && value != QStringLiteral("off");
}

float halfToFloat(std::uint16_t bits) {
    const std::uint32_t sign = static_cast<std::uint32_t>(bits & 0x8000u) << 16;
    const std::uint32_t exp = (bits >> 10) & 0x1Fu;
    const std::uint32_t man = bits & 0x3FFu;
    std::uint32_t out;
    if (exp == 0) {
        if (man == 0) {
            out = sign;  // ±0
        } else {
            // subnormal：归一化到普通 float（旧版由 numpy 的 view+astype 完成）。
            std::uint32_t m = man;
            int e = -1;
            while ((m & 0x400u) == 0) {
                m <<= 1;
                ++e;
            }
            m &= 0x3FFu;
            out = sign | (static_cast<std::uint32_t>(127 - 15 - e) << 23) | (m << 13);
        }
    } else if (exp == 0x1F) {
        // Inf（man==0）或 NaN（man!=0，payload 原样搬进 float 尾数）。
        out = sign | 0x7F800000u | (man << 13);
    } else {
        out = sign | ((exp - 15 + 127) << 23) | (man << 13);
    }
    float result;
    static_assert(sizeof(result) == sizeof(out), "float 必须是 32 位 IEEE");
    std::memcpy(&result, &out, sizeof(result));
    return result;
}

QVector<std::uint8_t> buildSrgbLut(float sdrWhiteScale) {
    Q_ASSERT(std::isfinite(sdrWhiteScale) && sdrWhiteScale > 0.0f);
    QVector<std::uint8_t> table(65536);
    const float kSrgbBreak = 0.0031308f;  // 比较时提升 double，与旧版 numpy 同口径
    const float invGamma = static_cast<float>(1.0 / 2.4);
    for (int pattern = 0; pattern < 65536; ++pattern) {
        const float value = halfToFloat(static_cast<std::uint16_t>(pattern));
        float linear = 0.0f;
        if (!std::isnan(value)) {
            linear = value / sdrWhiteScale;
            if (std::isnan(linear))  // scale 合法时到不了这里，防守旧版 isnan 分支
                linear = 0.0f;
        }
        linear = std::clamp(linear, 0.0f, 1.0f);
        const float srgb = linear <= kSrgbBreak
                               ? 12.92f * linear
                               : 1.055f * std::pow(linear, invGamma) - 0.055f;
        int out = static_cast<int>(srgb * 255.0f + 0.5f);  // 四舍五入（旧版 +0.5 截断）
        out = std::clamp(out, 0, 255);
        table[pattern] = static_cast<std::uint8_t>(out);
    }
    return table;
}

QImage fp16ScrgbToSrgb8(const std::uint8_t *buffer, int width, int height,
                        int rowPitch, float sdrWhiteScale, QString *error) {
    auto fail = [error](const QString &message) {
        if (error != nullptr)
            *error = message;
        return QImage();
    };
    if (width <= 0 || height <= 0)
        return fail(QStringLiteral("尺寸必须为正：%1x%2").arg(width).arg(height));
    if (rowPitch < width * 8)
        return fail(QStringLiteral("行距 %1 装不下 %2 个 RGBA FP16 像素")
                        .arg(rowPitch)
                        .arg(width));
    if (!std::isfinite(sdrWhiteScale) || sdrWhiteScale <= 0.0f)
        return fail(QStringLiteral("SDR 白点系数必须为正的有限数：%1")
                        .arg(sdrWhiteScale));

    const QVector<std::uint8_t> lut = buildSrgbLut(sdrWhiteScale);
    QImage image(width, height, QImage::Format_RGB888);
    if (image.isNull())
        return fail(QStringLiteral("QImage 分配失败"));
    const int stride = image.bytesPerLine();
    for (int y = 0; y < height; ++y) {
        const std::uint8_t *src = buffer + static_cast<qsizetype>(rowPitch) * y;
        std::uint8_t *dst = image.bits() + static_cast<qsizetype>(stride) * y;
        for (int x = 0; x < width; ++x) {
            const std::uint8_t *pixel = src + static_cast<qsizetype>(x) * 8;
            // R16G16B16A16_FLOAT 小端：前三个 uint16 是 R/G/B（第四个 A 不用）。
            for (int c = 0; c < 3; ++c) {
                std::uint16_t bits = 0;
                std::memcpy(&bits, pixel + c * 2, sizeof(bits));
                dst[x * 3 + c] = lut[bits];
            }
        }
    }
    image.setColorSpace(QColorSpace(QColorSpace::SRgb));
    image.setDevicePixelRatio(1.0);
    return image;
}

PhysicalRectCandidate physicalRectCandidates(const QRect &logicalGeometry, qreal dpr) {
    const qreal safeDpr = dpr > 0.0 ? dpr : 1.0;
    const auto scaled = [&safeDpr](qreal v) {
        return static_cast<int>(std::lround(v * safeDpr));
    };
    PhysicalRectCandidate out;
    out.candidateA = QRect(scaled(logicalGeometry.x()), scaled(logicalGeometry.y()),
                           scaled(logicalGeometry.width()),
                           scaled(logicalGeometry.height()));
    out.candidateB = QRect(logicalGeometry.x(), logicalGeometry.y(),
                           scaled(logicalGeometry.width()),
                           scaled(logicalGeometry.height()));
    return out;
}

}  // namespace pet::HdrConvert
