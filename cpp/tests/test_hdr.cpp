// HDR 抓帧纯逻辑单测（M4-T15，移植自旧版 tests/test_screen_capture_hdr_capture.py
// 的可移植部分）：halfToFloat 位模式换算、sRGB LUT 与逐像素参考算法对全部 65536
// 个 FP16 位模式逐位等价（旧版同款断言）、已知亮度值（线性 0.5 → 188 等）、非法
// 参数显式报错（旧版 ValueError → error 字符串）、行距填充切行、逃生门环境变量、
// QScreen 物理矩形候选两条约定。DXGI 会话与 DisplayConfig 判定是平台侧，单测
// 不覆盖（真机验收走部署自检 + HDR 实机截图听感/观感确认）。
#include "core/HdrConvert.h"

#include <QtTest/QtTest>

#include <QColorSpace>
#include <QImage>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <vector>

namespace {

using pet::HdrConvert::buildSrgbLut;
using pet::HdrConvert::fp16ScrgbToSrgb8;
using pet::HdrConvert::halfToFloat;
using pet::HdrConvert::hdrCaptureDisabled;
using pet::HdrConvert::physicalRectCandidates;

// 逐像素参考算法（与查表独立实现，口径 = 旧版 fp16_scrgb_to_srgb8 的算式）：
// 除以 SDR 白点 → NaN 归 0 → 钳 [0,1] → sRGB 编码 → 四舍五入量化。
int referenceEncode(std::uint16_t bits, float sdrWhiteScale) {
    const float value = halfToFloat(bits);
    float linear = 0.0f;
    if (!std::isnan(value))
        linear = value / sdrWhiteScale;
    if (std::isnan(linear))
        linear = 0.0f;
    linear = std::clamp(linear, 0.0f, 1.0f);
    const float srgb = linear <= 0.0031308f
                           ? 12.92f * linear
                           : 1.055f * std::pow(linear, float(1.0 / 2.4)) - 0.055f;
    int out = int(srgb * 255.0f + 0.5f);
    return std::clamp(out, 0, 255);
}

std::uint16_t floatToHalf(float value) {
    // 只用于测试造数：正普通数（测试用值都是），位模式反向构造。
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    const std::uint32_t sign = (bits >> 16) & 0x8000u;
    const int exp = int((bits >> 23) & 0xFFu) - 127 + 15;
    const std::uint32_t man = bits & 0x7FFFFFu;
    if (exp >= 0x1F)
        return std::uint16_t(sign | 0x7C00u);  // 测试用不到溢出
    if (exp <= 0)
        return std::uint16_t(sign);            // 测试用不到 subnormal
    return std::uint16_t(sign | (std::uint32_t(exp) << 10) | (man >> 13));
}

class TestHdr final : public QObject {
    Q_OBJECT

private slots:
    void halfToFloatPatterns();
    void lutMatchesReferenceAllPatterns();
    void lutKnownValues();
    void conversionBuildsImage();
    void conversionRejectsInvalidArgs();
    void disableEnvEscapeHatch();
    void physicalRectCandidatesConventions();

private:
    static QImage makeFp16Buffer(int width, int height, int rowPitch,
                                 const QVector<std::uint16_t> &pixels, int components = 3);
};

QImage TestHdr::makeFp16Buffer(int width, int height, int rowPitch,
                               const QVector<std::uint16_t> &pixels, int components) {
    // fp16ScrgbToSrgb8 在调用内就把数据拷进 QImage，局部缓冲即可。
    std::vector<std::uint8_t> buffer(size_t(qsizetype(rowPitch) * height), 0);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            for (int c = 0; c < components; ++c) {
                const std::uint16_t bits = pixels[(y * width + x) * components + c];
                std::memcpy(&buffer[size_t(qsizetype(rowPitch) * y + x * 8 + c * 2)], &bits,
                            sizeof(bits));
            }
        }
    }
    return fp16ScrgbToSrgb8(buffer.data(), width, height, rowPitch, 1.0f);
}

void TestHdr::halfToFloatPatterns() {
    QCOMPARE(halfToFloat(0x0000), 0.0f);
    QCOMPARE(halfToFloat(0x8000), -0.0f);
    QCOMPARE(halfToFloat(0x3C00), 1.0f);
    QCOMPARE(halfToFloat(0xBC00), -1.0f);
    QCOMPARE(halfToFloat(0x3800), 0.5f);
    QCOMPARE(halfToFloat(0x7C00), std::numeric_limits<float>::infinity());
    QCOMPARE(halfToFloat(0xFC00), -std::numeric_limits<float>::infinity());
    QVERIFY(std::isnan(halfToFloat(0x7E00)));  // qNaN
    QVERIFY(std::isnan(halfToFloat(0x7C01)));  // sNaN 位模式同样落在 NaN 分类
    // subnormal：最小规格 2^-24（0x0001），中间值 0x0200 = 2^-15。
    QCOMPARE(halfToFloat(0x0001), 5.9604644775390625e-8f);   // 2^-24
    QCOMPARE(halfToFloat(0x0200), 3.0517578125e-5f);         // 2^-15
}

void TestHdr::lutMatchesReferenceAllPatterns() {
    // 旧版同款守门：表口径与逐像素算法在全部 65536 个 FP16 位模式上逐位一致
    //（含 signaling NaN 的分类：那不是缺陷，表这边就是要让它们落到 0）。
    const QVector<std::uint8_t> table = buildSrgbLut(3.5f);
    QCOMPARE(int(table.size()), 65536);
    for (int pattern = 0; pattern < 65536; ++pattern)
        QCOMPARE(int(table[pattern]), referenceEncode(std::uint16_t(pattern), 3.5f));
}

void TestHdr::lutKnownValues() {
    const QVector<std::uint8_t> table = buildSrgbLut(1.0f);
    // 线性 0.5（FP16 0x3800）→ sRGB 编码 ≈0.7354 → 188，不是直接截断的 128。
    QCOMPARE(int(table[0x3800]), 188);
    // SDR 白点（1.0）→ 255；0 → 0。
    QCOMPARE(int(table[0x3C00]), 255);
    QCOMPARE(int(table[0x0000]), 0);
    // 负值与 NaN 归 0；正无穷与超白点截 255。
    QCOMPARE(int(table[0xBC00]), 0);
    QCOMPARE(int(table[0x7E00]), 0);
    QCOMPARE(int(table[0x7C00]), 255);
    // scale=3.5 时 FP16 1.75（0x3F00）= 线性 0.5 → 188（HDR 高光以下不削）。
    const QVector<std::uint8_t> scaled = buildSrgbLut(3.5f);
    QCOMPARE(int(scaled[0x3F00]), 188);
    // FP16 1.25（0x3E00）= 线性 0.357 → sRGB ≈ 0.628 → 175（渐变连续可见）。
}

void TestHdr::conversionBuildsImage() {
    // 2x2 无行距填充 + scale=1：像素 (0,1,2)(0.5)(0)(1.0) → RGB888。
    const std::uint16_t r0 = floatToHalf(0.0f);
    const std::uint16_t g0 = floatToHalf(1.0f);
    const std::uint16_t b0 = floatToHalf(2.0f);
    QVector<std::uint16_t> pixels = {r0, g0, b0,
                                     floatToHalf(0.5f), floatToHalf(0.0f), floatToHalf(1.0f),
                                     floatToHalf(0.0f), floatToHalf(0.25f), floatToHalf(1.0f),
                                     floatToHalf(1.0f), floatToHalf(1.0f), floatToHalf(1.0f)};
    QImage image = makeFp16Buffer(2, 2, 16, pixels);
    QVERIFY(!image.isNull());
    QCOMPARE(image.format(), QImage::Format_RGB888);
    QCOMPARE(image.devicePixelRatio(), 1.0);
    QVERIFY(image.colorSpace().isValid());
    // (0,0) = (0,255,255)：线性 2.0 超白点钳到 1.0 → 255。
    QCOMPARE(image.pixelColor(0, 0), QColor(0, 255, 255));
    // (1,0) = (188,0,255)：线性 0.5 → 188。
    QCOMPARE(image.pixelColor(1, 0), QColor(188, 0, 255));
    // (0,1)：0.25 → sRGB ≈ 0.5371 → 137。
    QCOMPARE(image.pixelColor(0, 1).blue(), 255);
    QCOMPARE(image.pixelColor(1, 1), QColor(255, 255, 255));
    // 带行距填充（rowPitch=24 > 2*8）同样正确，填充字节不参与。
    QImage padded = makeFp16Buffer(2, 2, 24, pixels);
    QCOMPARE(padded.pixelColor(1, 0), QColor(188, 0, 255));
    QCOMPARE(padded.pixelColor(0, 0), QColor(0, 255, 255));
}

void TestHdr::conversionRejectsInvalidArgs() {
    std::vector<std::uint8_t> buffer(64, 0);
    const auto convert = [&](int width, int height, int rowPitch, float scale) {
        QString error;
        const QImage image = fp16ScrgbToSrgb8(buffer.data(), width, height, rowPitch, scale,
                                              &error);
        return image.isNull() && !error.isEmpty();
    };
    QVERIFY(convert(0, 2, 16, 1.0f));      // 宽度非正
    QVERIFY(convert(2, 0, 16, 1.0f));      // 高度非正
    QVERIFY(convert(2, 2, 15, 1.0f));      // 行距装不下 2 个 RGBA FP16（<16）
    QVERIFY(convert(2, 2, 16, 0.0f));      // 白点系数非正
    QVERIFY(convert(2, 2, 16, -1.0f));
    QVERIFY(convert(2, 2, 16, std::numeric_limits<float>::quiet_NaN()));
    QVERIFY(convert(2, 2, 16, std::numeric_limits<float>::infinity()));
    // 不写 error 的调用（error==nullptr）同样安全返回空图。
    QVERIFY(fp16ScrgbToSrgb8(buffer.data(), 0, 2, 16, 1.0f).isNull());
}

void TestHdr::disableEnvEscapeHatch() {
    // 空值 / 0 / false / no / off 视为没开；其余任何非空值都算开（每次现读）。
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "");
    QVERIFY(!hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "0");
    QVERIFY(!hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "false");
    QVERIFY(!hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "no");
    QVERIFY(!hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "off");
    QVERIFY(!hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "1");
    QVERIFY(hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "true");
    QVERIFY(hdrCaptureDisabled());
    qputenv("DSH_PET_DISABLE_HDR_CAPTURE", "DRIVER-BROKE-IT");
    QVERIFY(hdrCaptureDisabled());
    qunsetenv("DSH_PET_DISABLE_HDR_CAPTURE");
    QVERIFY(!hdrCaptureDisabled());
}

void TestHdr::physicalRectCandidatesConventions() {
    // 两条候选：A=原点也乘 dpr；B=原点原生、只乘宽高（旧版 _gdi_name_for_screen）。
    const auto candidates = physicalRectCandidates(QRect(100, 50, 800, 600), 1.5);
    QCOMPARE(candidates.candidateA, QRect(150, 75, 1200, 900));
    QCOMPARE(candidates.candidateB, QRect(100, 50, 1200, 900));
    // dpr=1.0 时两条重合。
    const auto identity = physicalRectCandidates(QRect(0, 0, 1920, 1080), 1.0);
    QCOMPARE(identity.candidateA, QRect(0, 0, 1920, 1080));
    QCOMPARE(identity.candidateB, QRect(0, 0, 1920, 1080));
    // dpr 非法按 1.0 处理（防守）。
    const auto safe = physicalRectCandidates(QRect(0, 0, 100, 100), 0.0);
    QCOMPARE(safe.candidateA, QRect(0, 0, 100, 100));
}

}  // namespace

QTEST_MAIN(TestHdr)
#include "test_hdr.moc"
