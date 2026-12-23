#include "core/OcrService.h"

#include "core/Paths.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPolygonF>
#include <QThreadPool>
#include <QTransform>
#include <QtMath>

#include <onnxruntime_cxx_api.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace pet {

// ── 模型事实（对齐旧 Python `pet/screen_capture/ocr_models.py`）──────────────

namespace {

constexpr const char *kDetFile = "PP-OCRv6_det_small.onnx";
constexpr const char *kClsFile = "ch_ppocr_mobile_v2.0_cls_mobile.onnx";
constexpr const char *kRecFile = "PP-OCRv6_rec_small.onnx";
constexpr const char *kModelDirEnv = "DSH_PET_OCR_MODEL_DIR";
constexpr const char *kModelRelDir = "resources/rapidocr_models";

// 识别管线参数（与 rapidocr 0.x 默认配置 config.yaml 逐项对齐）。
constexpr int kGlobalMinSide = 30;
constexpr int kGlobalMaxSide = 2000;
constexpr double kWidthHeightRatio = 8.0;
constexpr double kMinHeight = 30.0;
constexpr double kTextScore = 0.5;

constexpr int kDetLimitSideLen = 736;
constexpr float kDetThresh = 0.3f;
constexpr float kDetBoxThresh = 0.5f;
constexpr int kDetMaxCandidates = 1000;
constexpr double kDetUnclipRatio = 1.6;

constexpr int kClsHeight = 48;
constexpr int kClsWidth = 192;
constexpr float kClsThresh = 0.9f;

constexpr int kRecHeight = 48;
constexpr int kRecMaxWidth = 320;

constexpr int kMinCpuThreads = 1;
constexpr int kMaxCpuThreads = 2;

// ── 图像（BGR 连续内存，与 cv2.imdecode(IMREAD_COLOR) 同口径）───────────────

struct BgrImage {
    int w = 0;
    int h = 0;
    std::vector<uint8_t> data;  // 3 字节/像素：B,G,R

    bool empty() const { return w <= 0 || h <= 0 || data.empty(); }
    const uint8_t *px(int x, int y) const { return &data[(size_t(y) * w + x) * 3]; }
    uint8_t *px(int x, int y) { return &data[(size_t(y) * w + x) * 3]; }
};

BgrImage toBgr(const QImage &source) {
    const QImage rgb = source.format() == QImage::Format_RGB888
                           ? source
                           : source.convertToFormat(QImage::Format_RGB888);
    BgrImage out;
    if (rgb.isNull() || rgb.width() <= 0 || rgb.height() <= 0)
        return out;
    out.w = rgb.width();
    out.h = rgb.height();
    out.data.resize(size_t(out.w) * out.h * 3);
    for (int y = 0; y < out.h; ++y) {
        const uchar *line = rgb.constScanLine(y);
        uint8_t *dst = out.px(0, y);
        for (int x = 0; x < out.w; ++x) {
            dst[x * 3 + 0] = line[x * 3 + 2];
            dst[x * 3 + 1] = line[x * 3 + 1];
            dst[x * 3 + 2] = line[x * 3 + 0];
        }
    }
    return out;
}

uint8_t clampU8(double v) {
    if (v <= 0.0)
        return 0;
    if (v >= 255.0)
        return 255;
    return static_cast<uint8_t>(std::lround(v));
}

/// 双线性缩放（cv2.resize INTER_LINEAR 的等价实现：像素中心对齐 + 边界钳制）。
BgrImage resizeBilinear(const BgrImage &src, int dstW, int dstH) {
    BgrImage dst;
    if (src.empty() || dstW <= 0 || dstH <= 0)
        return dst;
    dst.w = dstW;
    dst.h = dstH;
    dst.data.resize(size_t(dstW) * dstH * 3);
    const double sx = double(src.w) / dstW;
    const double sy = double(src.h) / dstH;
    for (int y = 0; y < dstH; ++y) {
        double fy = (y + 0.5) * sy - 0.5;
        if (fy < 0.0)
            fy = 0.0;
        if (fy > src.h - 1)
            fy = src.h - 1;
        int y0 = int(std::floor(fy));
        int y1 = std::min(y0 + 1, src.h - 1);
        const double wy = fy - y0;
        for (int x = 0; x < dstW; ++x) {
            double fx = (x + 0.5) * sx - 0.5;
            if (fx < 0.0)
                fx = 0.0;
            if (fx > src.w - 1)
                fx = src.w - 1;
            int x0 = int(std::floor(fx));
            int x1 = std::min(x0 + 1, src.w - 1);
            const double wx = fx - x0;
            const uint8_t *p00 = src.px(x0, y0);
            const uint8_t *p01 = src.px(x1, y0);
            const uint8_t *p10 = src.px(x0, y1);
            const uint8_t *p11 = src.px(x1, y1);
            uint8_t *out = dst.px(x, y);
            for (int c = 0; c < 3; ++c) {
                const double top = (1 - wx) * p00[c] + wx * p01[c];
                const double bot = (1 - wx) * p10[c] + wx * p11[c];
                out[c] = clampU8((1 - wy) * top + wy * bot);
            }
        }
    }
    return dst;
}

/// 双线性采样一个点（边界复制，等价 cv2.BORDER_REPLICATE）。
void sampleBilinear(const BgrImage &img, double fx, double fy, uint8_t *out) {
    if (fx < 0.0)
        fx = 0.0;
    if (fy < 0.0)
        fy = 0.0;
    if (fx > img.w - 1)
        fx = img.w - 1;
    if (fy > img.h - 1)
        fy = img.h - 1;
    const int x0 = int(std::floor(fx));
    const int y0 = int(std::floor(fy));
    const int x1 = std::min(x0 + 1, img.w - 1);
    const int y1 = std::min(y0 + 1, img.h - 1);
    const double wx = fx - x0;
    const double wy = fy - y0;
    const uint8_t *p00 = img.px(x0, y0);
    const uint8_t *p01 = img.px(x1, y0);
    const uint8_t *p10 = img.px(x0, y1);
    const uint8_t *p11 = img.px(x1, y1);
    for (int c = 0; c < 3; ++c) {
        const double top = (1 - wx) * p00[c] + wx * p01[c];
        const double bot = (1 - wx) * p10[c] + wx * p11[c];
        out[c] = clampU8((1 - wy) * top + wy * bot);
    }
}

BgrImage rotate180(const BgrImage &src) {
    BgrImage dst;
    if (src.empty())
        return dst;
    dst.w = src.w;
    dst.h = src.h;
    dst.data.resize(src.data.size());
    for (int y = 0; y < src.h; ++y) {
        for (int x = 0; x < src.w; ++x) {
            const uint8_t *s = src.px(x, y);
            uint8_t *d = dst.px(src.w - 1 - x, src.h - 1 - y);
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
    }
    return dst;
}

/// np.rot90（逆时针 90°）：new[y'][x'] = old[x'][oldW - 1 - y']。
BgrImage rotate90Ccw(const BgrImage &src) {
    BgrImage dst;
    if (src.empty())
        return dst;
    dst.w = src.h;
    dst.h = src.w;
    dst.data.resize(src.data.size());
    for (int y = 0; y < dst.h; ++y) {          // y in [0, oldW)
        for (int x = 0; x < dst.w; ++x) {      // x in [0, oldH)
            const uint8_t *s = src.px(x, src.w - 1 - y);
            uint8_t *d = dst.px(x, y);
            d[0] = s[0];
            d[1] = s[1];
            d[2] = s[2];
        }
    }
    return dst;
}

// ── 几何工具 ──────────────────────────────────────────────────────────────

struct Pt {
    double x = 0.0;
    double y = 0.0;
};

double distPt(const Pt &a, const Pt &b) {
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return std::sqrt(dx * dx + dy * dy);
}

/// 凸包（Andrew monotone chain，逆时针）。
std::vector<Pt> convexHull(std::vector<Pt> pts) {
    if (pts.size() <= 1)
        return pts;
    std::sort(pts.begin(), pts.end(), [](const Pt &a, const Pt &b) {
        return a.x < b.x || (a.x == b.x && a.y < b.y);
    });
    std::vector<Pt> lower, upper;
    auto cross = [](const Pt &o, const Pt &a, const Pt &b) {
        return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
    };
    for (const Pt &p : pts) {
        while (lower.size() >= 2 && cross(lower[lower.size() - 2], lower.back(), p) <= 0)
            lower.pop_back();
        lower.push_back(p);
    }
    for (size_t i = pts.size(); i-- > 0;) {
        const Pt &p = pts[i];
        while (upper.size() >= 2 && cross(upper[upper.size() - 2], upper.back(), p) <= 0)
            upper.pop_back();
        upper.push_back(p);
    }
    lower.pop_back();
    upper.pop_back();
    lower.insert(lower.end(), upper.begin(), upper.end());
    return lower;
}

struct RotRect {
    double cx = 0.0;
    double cy = 0.0;
    double w = 0.0;
    double h = 0.0;
    double ux = 1.0;  // 宽方向单位向量
    double uy = 0.0;
};

/// 最小外接矩形（旋转卡壳：对凸包每条边作为候选方向）。
RotRect minAreaRect(const std::vector<Pt> &hull) {
    RotRect best;
    if (hull.empty())
        return best;
    if (hull.size() == 1) {
        best.cx = hull[0].x;
        best.cy = hull[0].y;
        return best;
    }
    double bestArea = std::numeric_limits<double>::max();
    for (size_t i = 0; i < hull.size(); ++i) {
        const Pt &a = hull[i];
        const Pt &b = hull[(i + 1) % hull.size()];
        double dx = b.x - a.x;
        double dy = b.y - a.y;
        const double len = std::sqrt(dx * dx + dy * dy);
        if (len <= 1e-12)
            continue;
        dx /= len;
        dy /= len;
        double minU = std::numeric_limits<double>::max();
        double maxU = std::numeric_limits<double>::lowest();
        double minV = std::numeric_limits<double>::max();
        double maxV = std::numeric_limits<double>::lowest();
        for (const Pt &p : hull) {
            const double u = p.x * dx + p.y * dy;
            const double v = -p.x * dy + p.y * dx;
            minU = std::min(minU, u);
            maxU = std::max(maxU, u);
            minV = std::min(minV, v);
            maxV = std::max(maxV, v);
        }
        const double w = maxU - minU;
        const double h = maxV - minV;
        const double area = w * h;
        if (area < bestArea) {
            bestArea = area;
            const double cu = (minU + maxU) * 0.5;
            const double cv = (minV + maxV) * 0.5;
            best.cx = cu * dx - cv * dy;
            best.cy = cu * dy + cv * dx;
            best.w = w;
            best.h = h;
            best.ux = dx;
            best.uy = dy;
        }
    }
    return best;
}

QVector<Pt> rectCorners(const RotRect &r) {
    const double hw = r.w * 0.5;
    const double hh = r.h * 0.5;
    const double vx = -r.uy;
    const double vy = r.ux;
    return {Pt{r.cx - r.ux * hw - vx * hh, r.cy - r.uy * hw - vy * hh},
            Pt{r.cx + r.ux * hw - vx * hh, r.cy + r.uy * hw - vy * hh},
            Pt{r.cx + r.ux * hw + vx * hh, r.cy + r.uy * hw + vy * hh},
            Pt{r.cx - r.ux * hw + vx * hh, r.cy - r.uy * hw + vy * hh}};
}

/// 顺时针排点（左上 → 右上 → 右下 → 左下），对齐 rapidocr `order_points_clockwise`。
QVector<Pt> orderPointsClockwise(QVector<Pt> pts) {
    if (pts.size() != 4)
        return pts;
    std::sort(pts.begin(), pts.end(), [](const Pt &a, const Pt &b) { return a.x < b.x; });
    QVector<Pt> left{pts[0], pts[1]};
    QVector<Pt> right{pts[2], pts[3]};
    std::sort(left.begin(), left.end(), [](const Pt &a, const Pt &b) { return a.y < b.y; });
    std::sort(right.begin(), right.end(), [](const Pt &a, const Pt &b) { return a.y < b.y; });
    return {left[0], right[0], right[1], left[1]};
}

double polygonArea(const QVector<Pt> &poly) {
    double area = 0.0;
    for (int i = 0; i < poly.size(); ++i) {
        const Pt &a = poly[i];
        const Pt &b = poly[(i + 1) % poly.size()];
        area += a.x * b.y - b.x * a.y;
    }
    return std::abs(area) * 0.5;
}

double polygonLength(const QVector<Pt> &poly) {
    double len = 0.0;
    for (int i = 0; i < poly.size(); ++i)
        len += distPt(poly[i], poly[(i + 1) % poly.size()]);
    return len;
}

bool pointInPolygon(const QVector<Pt> &poly, double x, double y) {
    bool inside = false;
    const int n = poly.size();
    for (int i = 0, j = n - 1; i < n; j = i++) {
        const Pt &a = poly[i];
        const Pt &b = poly[j];
        const bool crosses = ((a.y > y) != (b.y > y)) &&
                             (x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x);
        if (crosses)
            inside = !inside;
    }
    return inside;
}

/// 多边形掩码均值（rapidocr `box_score_fast`）。
float boxScoreFast(const std::vector<float> &pred, int pw, int ph, const QVector<Pt> &box) {
    double minX = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double minY = std::numeric_limits<double>::max();
    double maxY = std::numeric_limits<double>::lowest();
    for (const Pt &p : box) {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    int xmin = std::clamp(int(std::floor(minX)), 0, pw - 1);
    int xmax = std::clamp(int(std::ceil(maxX)), 0, pw - 1);
    int ymin = std::clamp(int(std::floor(minY)), 0, ph - 1);
    int ymax = std::clamp(int(std::ceil(maxY)), 0, ph - 1);
    if (xmax < xmin || ymax < ymin)
        return 0.0f;
    double sum = 0.0;
    int count = 0;
    for (int y = ymin; y <= ymax; ++y) {
        for (int x = xmin; x <= xmax; ++x) {
            if (!pointInPolygon(box, x + 0.5, y + 0.5))
                continue;
            sum += pred[size_t(y) * pw + x];
            ++count;
        }
    }
    return count > 0 ? float(sum / count) : 0.0f;
}

// ── 预处理 / 后处理 ────────────────────────────────────────────────────────

void resizeWithinBounds(BgrImage &img, double *ratioH, double *ratioW) {
    *ratioH = 1.0;
    *ratioW = 1.0;
    if (img.empty())
        return;
    const int h = img.h;
    const int w = img.w;
    const int maxSide = std::max(h, w);
    if (maxSide > kGlobalMaxSide) {
        const double ratio = double(kGlobalMaxSide) / maxSide;
        int resizeH = int(h * ratio);
        int resizeW = int(w * ratio);
        resizeH = int(std::round(resizeH / 32.0) * 32);
        resizeW = int(std::round(resizeW / 32.0) * 32);
        if (resizeH > 0 && resizeW > 0) {
            img = resizeBilinear(img, resizeW, resizeH);
            *ratioH = double(h) / img.h;
            *ratioW = double(w) / img.w;
        }
    }
    const int minSide = std::min(img.h, img.w);
    if (minSide < kGlobalMinSide) {
        const double ratio = double(kGlobalMinSide) / minSide;
        int resizeH = int(img.h * ratio);
        int resizeW = int(img.w * ratio);
        resizeH = int(std::round(resizeH / 32.0) * 32);
        resizeW = int(std::round(resizeW / 32.0) * 32);
        if (resizeH > 0 && resizeW > 0) {
            const int oldH = img.h;
            const int oldW = img.w;
            img = resizeBilinear(img, resizeW, resizeH);
            *ratioH = double(oldH) / img.h;
            *ratioW = double(oldW) / img.w;
        }
    }
}

/// 竖向上/下补黑边（rapidocr `apply_vertical_padding`），返回补的顶边高度。
int applyVerticalPadding(BgrImage &img) {
    if (img.empty())
        return 0;
    const int h = img.h;
    const int w = img.w;
    const bool useLimitRatio = (double(w) / h) > kWidthHeightRatio;
    if (h > kMinHeight && !useLimitRatio)
        return 0;
    const int newH = std::max(int(w / kWidthHeightRatio), int(kMinHeight)) * 2;
    const int paddingH = int(std::abs(newH - h) / 2.0);
    if (paddingH <= 0)
        return 0;
    BgrImage padded;
    padded.w = w;
    padded.h = h + paddingH * 2;
    padded.data.assign(size_t(padded.w) * padded.h * 3, 0);
    for (int y = 0; y < h; ++y) {
        std::memcpy(padded.px(0, y + paddingH), img.px(0, y), size_t(w) * 3);
    }
    img = std::move(padded);
    return paddingH;
}

/// 检测模型输入：缩到 min 边 736 的 32 倍数，归一化 (v/255 - 0.5)/0.5 → NCHW。
std::vector<float> detPreprocess(const BgrImage &img, int *inW, int *inH) {
    int h = img.h;
    int w = img.w;
    double ratio = 1.0;
    if (std::min(h, w) < kDetLimitSideLen)
        ratio = double(kDetLimitSideLen) / std::min(h, w);
    int resizeH = int(std::round(int(h * ratio) / 32.0) * 32);
    int resizeW = int(std::round(int(w * ratio) / 32.0) * 32);
    resizeH = std::max(32, resizeH);
    resizeW = std::max(32, resizeW);
    const BgrImage resized = resizeBilinear(img, resizeW, resizeH);
    *inW = resizeW;
    *inH = resizeH;
    const size_t plane = size_t(resizeW) * resizeH;
    std::vector<float> tensor(plane * 3);
    for (int y = 0; y < resizeH; ++y) {
        for (int x = 0; x < resizeW; ++x) {
            const uint8_t *p = resized.px(x, y);
            const size_t idx = size_t(y) * resizeW + x;
            tensor[0 * plane + idx] = float((p[0] / 255.0 - 0.5) / 0.5);
            tensor[1 * plane + idx] = float((p[1] / 255.0 - 0.5) / 0.5);
            tensor[2 * plane + idx] = float((p[2] / 255.0 - 0.5) / 0.5);
        }
    }
    return tensor;
}

struct DetBox {
    QVector<Pt> pts;  // 顺时针四点，det 输入图（预处理+补边后）坐标
    float score = 0.0f;
};

/// DB 后处理：阈值 → 2×2 膨胀 → 连通域 → 最小外接矩形 → 得分 → 外扩 → 缩放/过滤。
std::vector<DetBox> dbPostprocess(const std::vector<float> &pred, int pw, int ph, int destW,
                                  int destH) {
    std::vector<DetBox> result;
    if (pw <= 0 || ph <= 0 || pred.size() < size_t(pw) * ph)
        return result;

    // 1) 二值化 + 2×2 膨胀（anchor=(1,1)：src(x-1..x, y-1..y) 取最大）。
    std::vector<uint8_t> mask(size_t(pw) * ph, 0);
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < pw; ++x)
            mask[size_t(y) * pw + x] = pred[size_t(y) * pw + x] > kDetThresh ? 1 : 0;
    }
    std::vector<uint8_t> dil(size_t(pw) * ph, 0);
    for (int y = 0; y < ph; ++y) {
        for (int x = 0; x < pw; ++x) {
            uint8_t v = mask[size_t(y) * pw + x];
            if (!v && x > 0)
                v = mask[size_t(y) * pw + x - 1];
            if (!v && y > 0)
                v = mask[size_t(y - 1) * pw + x];
            if (!v && x > 0 && y > 0)
                v = mask[size_t(y - 1) * pw + x - 1];
            dil[size_t(y) * pw + x] = v;
        }
    }

    // 2) 连通域（8 邻接）。
    std::vector<uint8_t> visited(size_t(pw) * ph, 0);
    std::vector<Pt> stack;
    std::vector<Pt> points;
    int components = 0;
    for (int sy = 0; sy < ph; ++sy) {
        for (int sx = 0; sx < pw; ++sx) {
            const size_t startIdx = size_t(sy) * pw + sx;
            if (!dil[startIdx] || visited[startIdx])
                continue;
            if (components >= kDetMaxCandidates)
                break;
            ++components;
            points.clear();
            stack.clear();
            visited[startIdx] = 1;
            stack.push_back(Pt{double(sx), double(sy)});
            while (!stack.empty()) {
                const Pt p = stack.back();
                stack.pop_back();
                points.push_back(p);
                const int px = int(p.x);
                const int py = int(p.y);
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0)
                            continue;
                        const int nx = px + dx;
                        const int ny = py + dy;
                        if (nx < 0 || ny < 0 || nx >= pw || ny >= ph)
                            continue;
                        const size_t ni = size_t(ny) * pw + nx;
                        if (!dil[ni] || visited[ni])
                            continue;
                        visited[ni] = 1;
                        stack.push_back(Pt{double(nx), double(ny)});
                    }
                }
            }
            if (points.size() < 3)
                continue;

            const std::vector<Pt> hull = convexHull(points);
            const RotRect rect = minAreaRect(hull);
            const double sside = std::min(rect.w, rect.h);
            if (sside < 3.0)
                continue;

            const QVector<Pt> box = orderPointsClockwise(rectCorners(rect));
            const float score = boxScoreFast(pred, pw, ph, box);
            if (score < kDetBoxThresh)
                continue;

            // 3) 外扩：distance = area * unclip_ratio / perimeter（矩形外扩等价于宽高各 +2d）。
            const double area = polygonArea(box);
            const double perimeter = polygonLength(box);
            if (perimeter <= 1e-9)
                continue;
            const double distance = area * kDetUnclipRatio / perimeter;
            RotRect expanded = rect;
            expanded.w += distance * 2.0;
            expanded.h += distance * 2.0;
            if (std::min(expanded.w, expanded.h) < 5.0)
                continue;

            QVector<Pt> out = orderPointsClockwise(rectCorners(expanded));
            // 4) 缩放到目标图坐标并裁剪。
            for (Pt &p : out) {
                p.x = std::round(p.x / double(pw) * destW);
                p.y = std::round(p.y / double(ph) * destH);
                p.x = std::clamp(p.x, 0.0, double(destW));
                p.y = std::clamp(p.y, 0.0, double(destH));
            }
            // filter_det_res：顺时针 + 裁剪到 [0, size-1] + 边长 > 3。
            out = orderPointsClockwise(out);
            for (Pt &p : out) {
                p.x = std::clamp(p.x, 0.0, double(destW - 1));
                p.y = std::clamp(p.y, 0.0, double(destH - 1));
            }
            const int rectWidth = int(distPt(out[0], out[1]));
            const int rectHeight = int(distPt(out[0], out[3]));
            if (rectWidth <= 3 || rectHeight <= 3)
                continue;

            DetBox detBox;
            detBox.pts = out;
            detBox.score = score;
            result.push_back(detBox);
        }
    }

    // 5) sorted_boxes：按左上角 y 稳定排序；相邻 y 差 ≥ 10 分行；行内按 x 排序。
    std::stable_sort(result.begin(), result.end(), [](const DetBox &a, const DetBox &b) {
        return a.pts[0].y < b.pts[0].y;
    });
    std::vector<int> lineIds(result.size(), 0);
    for (size_t i = 1; i < result.size(); ++i) {
        const double dy = result[i].pts[0].y - result[i - 1].pts[0].y;
        lineIds[i] = lineIds[i - 1] + (dy >= 10.0 ? 1 : 0);
    }
    std::vector<size_t> order(result.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (lineIds[a] != lineIds[b])
            return lineIds[a] < lineIds[b];
        return result[a].pts[0].x < result[b].pts[0].x;
    });
    std::vector<DetBox> sorted;
    sorted.reserve(result.size());
    for (size_t i : order)
        sorted.push_back(result[i]);
    return sorted;
}

/// 透视裁剪（四点 → 矩形，双线性 + 边界复制）；竖长条（h/w ≥ 1.5）转 90°。
BgrImage cropTextRegion(const BgrImage &img, const QVector<Pt> &pts) {
    const int cropW = int(std::max(distPt(pts[0], pts[1]), distPt(pts[2], pts[3])));
    const int cropH = int(std::max(distPt(pts[0], pts[3]), distPt(pts[1], pts[2])));
    if (cropW <= 0 || cropH <= 0)
        return BgrImage();
    QPolygonF src;
    for (const Pt &p : pts)
        src << QPointF(p.x, p.y);
    QPolygonF dst;
    dst << QPointF(0, 0) << QPointF(cropW, 0) << QPointF(cropW, cropH) << QPointF(0, cropH);
    QTransform toDst;
    if (!QTransform::quadToQuad(src, dst, toDst))
        return BgrImage();
    const QTransform toSrc = toDst.inverted();
    BgrImage crop;
    crop.w = cropW;
    crop.h = cropH;
    crop.data.resize(size_t(cropW) * cropH * 3);
    for (int y = 0; y < cropH; ++y) {
        for (int x = 0; x < cropW; ++x) {
            const QPointF sp = toSrc.map(QPointF(x, y));
            sampleBilinear(img, sp.x(), sp.y(), crop.px(x, y));
        }
    }
    if (double(cropH) / cropW >= 1.5)
        return rotate90Ccw(crop);
    return crop;
}

/// 分类/识别共用的单图归一化：BGR 双线性缩放到高 48，宽 `resizedW`，右侧补零。
std::vector<float> recClsTensor(const BgrImage &img, int resizedW, int dstW, int dstH) {
    const BgrImage resized = resizeBilinear(img, resizedW, dstH);
    const size_t plane = size_t(dstW) * dstH;
    std::vector<float> tensor(plane * 3, 0.0f);
    for (int y = 0; y < dstH; ++y) {
        for (int x = 0; x < resizedW; ++x) {
            const uint8_t *p = resized.px(x, y);
            const size_t idx = size_t(y) * dstW + x;
            tensor[0 * plane + idx] = float((p[0] / 255.0 - 0.5) / 0.5);
            tensor[1 * plane + idx] = float((p[1] / 255.0 - 0.5) / 0.5);
            tensor[2 * plane + idx] = float((p[2] / 255.0 - 0.5) / 0.5);
        }
    }
    return tensor;
}

QString describeException(const char *what) {
    QString detail = QString::fromUtf8(what != nullptr ? what : "").trimmed();
    if (detail.isEmpty())
        detail = QStringLiteral("未知错误");
    // ONNXRuntime 的报错可能带换行与很长的上下文；人话只留首行并截断。
    const int nl = detail.indexOf(QLatin1Char('\n'));
    if (nl >= 0)
        detail = detail.left(nl).trimmed();
    if (detail.size() > 200)
        detail = detail.left(200) + QStringLiteral("…");
    return detail;
}

// ── ONNXRuntime 引擎（一次识别一个实例，识别完即析构）─────────────────────

class OcrEngine {
public:
    bool load(const QString &dir, int cpuThreads, QString *error) {
        const int threads = std::clamp(cpuThreads, kMinCpuThreads, kMaxCpuThreads);
        try {
            m_env = std::make_unique<Ort::Env>(ORT_LOGGING_LEVEL_FATAL, "whale-pet-ocr");
            m_options = std::make_unique<Ort::SessionOptions>();
            m_options->SetIntraOpNumThreads(threads);
            m_options->SetInterOpNumThreads(1);
            m_options->SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
            m_options->DisableCpuMemArena();
            // 日志级别在 Ort::Env 上设为 FATAL（上面构造），这里不再重复设置。
            // 关自旋（不同 ORT 版本接受度不同：失败就沿用默认值）。
            for (const char *key : {"session.intra_op.allow_spinning",
                                    "session.inter_op.allow_spinning"}) {
                try {
                    m_options->AddConfigEntry(key, "0");
                } catch (const std::exception &) {
                }
            }
            QString failedFile;
            if (!loadSession(dir, QString::fromLatin1(kDetFile), &m_det, &m_detIn, &m_detOut,
                             &failedFile, error))
                return false;
            if (!loadSession(dir, QString::fromLatin1(kClsFile), &m_cls, &m_clsIn, &m_clsOut,
                             &failedFile, error))
                return false;
            if (!loadSession(dir, QString::fromLatin1(kRecFile), &m_rec, &m_recIn, &m_recOut,
                             &failedFile, error))
                return false;
        } catch (const std::exception &e) {
            *error = QStringLiteral("本地 OCR 引擎初始化失败：%1")
                         .arg(describeException(e.what()));
            return false;
        }
        if (!loadCharacterTable(error))
            return false;
        return true;
    }

    int characterCount() const { return int(m_chars.size()); }

    OcrResult recognize(const QImage &qimage) {
        OcrResult result;
        BgrImage ori = toBgr(qimage);
        if (ori.empty()) {
            result.error = QStringLiteral("图像转换失败：无法把截图转成 8-bit RGB");
            return result;
        }

        // 1) 全局预处理（限最大/最小边）+ 竖向补边。
        BgrImage img = ori;
        double ratioH = 1.0;
        double ratioW = 1.0;
        resizeWithinBounds(img, &ratioH, &ratioW);
        const int padTop = applyVerticalPadding(img);
        if (img.empty()) {
            result.error = QStringLiteral("本地 OCR 识别失败：图像预处理后为空");
            return result;
        }

        // 2) 检测。
        int detW = 0;
        int detH = 0;
        std::vector<float> detTensor = detPreprocess(img, &detW, &detH);
        std::vector<int64_t> detShape{1, 3, detH, detW};
        std::vector<int64_t> outShape;
        std::vector<float> detOut = run(m_det.get(), m_detIn, m_detOut, detTensor, detShape,
                                        &outShape);
        if (outShape.size() != 4 || outShape[2] <= 0 || outShape[3] <= 0) {
            result.error = QStringLiteral("本地 OCR 识别失败：检测模型输出形状异常");
            return result;
        }
        const int predH = int(outShape[2]);
        const int predW = int(outShape[3]);
        std::vector<DetBox> boxes = dbPostprocess(detOut, predW, predH, img.w, img.h);

        // 3) 映射回原图坐标（先减补边，再乘比例，裁剪到原图尺寸）。
        for (DetBox &b : boxes) {
            for (Pt &p : b.pts) {
                p.x = std::clamp(p.x * ratioW, 0.0, double(ori.w));
                p.y = std::clamp((p.y - padTop) * ratioH, 0.0, double(ori.h));
            }
        }

        // 4) 逐块：透视裁剪 → 方向分类（>0.9 判 180° 则翻转）→ 识别 → CTC 解码。
        QList<OcrTextBlock> blocks;
        for (const DetBox &b : boxes) {
            BgrImage crop = cropTextRegion(ori, b.pts);
            if (crop.empty())
                continue;
            if (crop.h > 0 && crop.w > 0) {
                const double whRatio = double(crop.w) / crop.h;
                const int clsW = int(std::ceil(kClsHeight * whRatio));
                const int resizedW = std::min(clsW, kClsWidth);
                if (resizedW > 0) {
                    std::vector<float> clsTensor = recClsTensor(crop, resizedW, kClsWidth, kClsHeight);
                    std::vector<int64_t> clsShape{1, 3, kClsHeight, kClsWidth};
                    std::vector<int64_t> clsOutShape;
                    std::vector<float> clsOut = run(m_cls.get(), m_clsIn, m_clsOut, clsTensor,
                                                    clsShape, &clsOutShape);
                    if (clsOut.size() >= 2) {
                        const int idx = clsOut[1] > clsOut[0] ? 1 : 0;
                        const float prob = idx == 1 ? clsOut[1] : clsOut[0];
                        if (idx == 1 && prob > kClsThresh)
                            crop = rotate180(crop);
                    }
                }
            }

            const double ratio = double(crop.w) / crop.h;
            const double maxWhRatio = std::max(double(kRecMaxWidth) / kRecHeight, ratio);
            const int imgW = std::max(1, int(kRecHeight * maxWhRatio));
            const int resizedW = std::clamp(int(std::ceil(kRecHeight * ratio)), 1, imgW);
            std::vector<float> recTensor = recClsTensor(crop, resizedW, imgW, kRecHeight);
            std::vector<int64_t> recShape{1, 3, kRecHeight, imgW};
            std::vector<int64_t> recOutShape;
            std::vector<float> recOut = run(m_rec.get(), m_recIn, m_recOut, recTensor, recShape,
                                            &recOutShape);
            if (recOutShape.size() != 3) {
                result.error = QStringLiteral("本地 OCR 识别失败：识别模型输出形状异常");
                return result;
            }
            const int steps = int(recOutShape[1]);
            const int classes = int(recOutShape[2]);
            if (classes != int(m_chars.size())) {
                result.error = QStringLiteral("本地 OCR 识别失败：字符表大小（%1）与模型输出（%2）不一致")
                                   .arg(m_chars.size())
                                   .arg(classes);
                return result;
            }
            QString text;
            double probSum = 0.0;
            int tokenCount = 0;
            int prev = -1;
            for (int t = 0; t < steps; ++t) {
                const float *row = &recOut[size_t(t) * classes];
                int best = 0;
                float bestProb = row[0];
                for (int c = 1; c < classes; ++c) {
                    if (row[c] > bestProb) {
                        bestProb = row[c];
                        best = c;
                    }
                }
                if (best != 0 && best != prev) {
                    text += QString::fromStdString(m_chars[size_t(best)]);
                    probSum += bestProb;
                    ++tokenCount;
                }
                prev = best;
            }
            const double score = tokenCount > 0 ? probSum / tokenCount : 0.0;
            if (text.trimmed().isEmpty())
                continue;
            if (score < kTextScore)
                continue;

            OcrTextBlock block;
            block.text = text;
            block.score = std::round(score * 100000.0) / 100000.0;
            for (const Pt &p : b.pts)
                block.box.append(QPointF(p.x, p.y));
            blocks.append(block);
        }

        result.ok = true;
        result.blocks = blocks;
        result.text = ocr::renderText(ocr::readingLines(blocks));
        return result;
    }

private:
    bool loadSession(const QString &dir, const QString &file, std::unique_ptr<Ort::Session> *out,
                     std::string *inName, std::string *outName, QString *failedFile,
                     QString *error) {
        const QString path = QDir(dir).filePath(file);
        try {
#ifdef _WIN32
            const std::wstring wpath = path.toStdWString();
            auto session = std::make_unique<Ort::Session>(*m_env, wpath.c_str(), *m_options);
#else
            const QByteArray upath = QFile::encodeName(path);
            auto session = std::make_unique<Ort::Session>(*m_env, upath.constData(), *m_options);
#endif
            Ort::AllocatorWithDefaultOptions alloc;
            auto in = session->GetInputNameAllocated(0, alloc);
            auto o = session->GetOutputNameAllocated(0, alloc);
            *inName = in.get();
            *outName = o.get();
            *out = std::move(session);
            return true;
        } catch (const std::exception &e) {
            *failedFile = file;
            *error = QStringLiteral("本地 OCR 模型加载失败（%1）：%2")
                         .arg(file, describeException(e.what()));
            return false;
        }
    }

    bool loadCharacterTable(QString *error) {
        m_chars.clear();
        try {
            Ort::AllocatorWithDefaultOptions alloc;
            auto meta = m_rec->GetModelMetadata();
            auto ptr = meta.LookupCustomMetadataMapAllocated("character", alloc);
            if (!ptr || ptr.get() == nullptr || *ptr.get() == '\0') {
                *error = QStringLiteral(
                    "本地 OCR 识别模型缺少字符表（character 元数据）——模型文件可能损坏，请重新安装");
                return false;
            }
            const std::string raw(ptr.get());
            // 表结构对齐 rapidocr `CTCLabelDecode.get_character`：
            // [0] = blank（占位，解码时跳过），中间 = 元数据逐行字符，末尾 = 空格。
            m_chars.emplace_back();  // blank 占位
            size_t start = 0;
            while (start <= raw.size()) {
                const size_t pos = raw.find('\n', start);
                if (pos == std::string::npos) {
                    m_chars.push_back(raw.substr(start));
                    break;
                }
                m_chars.push_back(raw.substr(start, pos - start));
                start = pos + 1;
            }
            m_chars.emplace_back(" ");
            if (m_chars.size() < 3) {
                *error = QStringLiteral(
                    "本地 OCR 识别模型字符表为空——模型文件可能损坏，请重新安装");
                return false;
            }
            return true;
        } catch (const std::exception &e) {
            *error = QStringLiteral("本地 OCR 识别模型读取字符表失败：%1")
                         .arg(describeException(e.what()));
            return false;
        }
    }

    std::vector<float> run(Ort::Session *session, const std::string &inName,
                           const std::string &outName, const std::vector<float> &input,
                           const std::vector<int64_t> &shape,
                           std::vector<int64_t> *outShape) {
        Ort::MemoryInfo memInfo =
            Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        Ort::Value tensor = Ort::Value::CreateTensor<float>(
            memInfo, const_cast<float *>(input.data()), input.size(), shape.data(), shape.size());
        const char *inputNames[] = {inName.c_str()};
        const char *outputNames[] = {outName.c_str()};
        std::vector<Ort::Value> outputs =
            session->Run(Ort::RunOptions{nullptr}, inputNames, &tensor, 1, outputNames, 1);
        if (outputs.empty() || !outputs[0].IsTensor())
            throw std::runtime_error("模型没有返回张量");
        const auto info = outputs[0].GetTensorTypeAndShapeInfo();
        *outShape = info.GetShape();
        const size_t count = info.GetElementCount();
        const float *data = outputs[0].GetTensorMutableData<float>();
        return std::vector<float>(data, data + count);
    }

    std::unique_ptr<Ort::Env> m_env;
    std::unique_ptr<Ort::SessionOptions> m_options;
    std::unique_ptr<Ort::Session> m_det;
    std::unique_ptr<Ort::Session> m_cls;
    std::unique_ptr<Ort::Session> m_rec;
    std::string m_detIn;
    std::string m_detOut;
    std::string m_clsIn;
    std::string m_clsOut;
    std::string m_recIn;
    std::string m_recOut;
    std::vector<std::string> m_chars;
};

}  // namespace

// ── OcrTextBlock 方法（pet 命名空间）──────────────────────────────────────

QRectF OcrTextBlock::bounds() const {
    if (box.isEmpty())
        return QRectF(0, 0, 0, 0);
    double minX = box[0].x();
    double maxX = box[0].x();
    double minY = box[0].y();
    double maxY = box[0].y();
    for (const QPointF &p : box) {
        minX = std::min(minX, p.x());
        maxX = std::max(maxX, p.x());
        minY = std::min(minY, p.y());
        maxY = std::max(maxY, p.y());
    }
    return QRectF(minX, minY, maxX - minX, maxY - minY);
}

QPointF OcrTextBlock::center() const {
    const QRectF b = bounds();
    return QPointF(b.left() + b.width() / 2.0, b.top() + b.height() / 2.0);
}

// ── 纯逻辑（ocr 命名空间）─────────────────────────────────────────────────

namespace ocr {

QString modelDirEnvVar() {
    return QString::fromLatin1(kModelDirEnv);
}

QStringList modelFiles() {
    return {QString::fromLatin1(kDetFile), QString::fromLatin1(kClsFile),
            QString::fromLatin1(kRecFile)};
}

QString modelProblem(const QString &directory) {
    const QDir dir(directory);
    QStringList missing;
    for (const QString &name : modelFiles()) {
        if (!QFileInfo(dir.filePath(name)).isFile())
            missing.append(name);
    }
    if (missing.isEmpty())
        return QString();
    return QStringLiteral(
               "缺少本地 OCR 模型文件 %1（找过的目录：%2）——模型随安装包分发，缺失说明安装不完整，请重新安装")
        .arg(missing.join(QStringLiteral(", ")), QDir::cleanPath(directory));
}

QString resolveModelDir(const QString &explicitDir) {
    if (!explicitDir.trimmed().isEmpty())
        return QDir::cleanPath(explicitDir.trimmed());
    const QString env = qEnvironmentVariable(kModelDirEnv).trimmed();
    if (!env.isEmpty())
        return QDir::cleanPath(env);

    const QDir exeDir(executableDir());
    const QString besideExe =
        QDir::cleanPath(exeDir.filePath(QString::fromLatin1(kModelRelDir)));
    if (modelProblem(besideExe).isEmpty())
        return besideExe;

    QDir probe = exeDir;
    for (int depth = 0; depth < 8; ++depth) {
        const QString candidate =
            QDir::cleanPath(probe.filePath(QString::fromLatin1(kModelRelDir)));
        if (modelProblem(candidate).isEmpty())
            return candidate;
        if (!probe.cdUp())
            break;
    }
    const QString inCwd =
        QDir::cleanPath(QDir::current().filePath(QString::fromLatin1(kModelRelDir)));
    if (modelProblem(inCwd).isEmpty())
        return inCwd;
    return besideExe;
}

QList<QList<OcrTextBlock>> readingLines(const QList<OcrTextBlock> &blocks) {
    QList<OcrTextBlock> ordered = blocks;
    std::stable_sort(ordered.begin(), ordered.end(), [](const OcrTextBlock &a, const OcrTextBlock &b) {
        return a.bounds().top() < b.bounds().top();
    });
    if (ordered.isEmpty())
        return {};

    QList<QList<OcrTextBlock>> lines;
    QList<QPair<double, double>> spans;
    for (const OcrTextBlock &block : ordered) {
        const QRectF b = block.bounds();
        const double top = b.top();
        const double height = b.height();
        const double bottom = top + height;
        if (!lines.isEmpty()) {
            const double lineTop = spans.last().first;
            const double lineBottom = spans.last().second;
            const double overlap = std::min(lineBottom, bottom) - std::max(lineTop, top);
            if (overlap > 0.0 && overlap > 0.5 * std::min(lineBottom - lineTop, height)) {
                lines.last().append(block);
                spans.last().first = std::min(lineTop, top);
                spans.last().second = std::max(lineBottom, bottom);
                continue;
            }
        }
        lines.append({block});
        spans.append({top, bottom});
    }

    QList<int> indices;
    for (int i = 0; i < lines.size(); ++i)
        indices.append(i);
    std::stable_sort(indices.begin(), indices.end(), [&](int a, int b) {
        if (spans[a].first != spans[b].first)
            return spans[a].first < spans[b].first;
        double minXA = std::numeric_limits<double>::max();
        double minXB = std::numeric_limits<double>::max();
        for (const OcrTextBlock &blk : lines[a])
            minXA = std::min(minXA, blk.bounds().left());
        for (const OcrTextBlock &blk : lines[b])
            minXB = std::min(minXB, blk.bounds().left());
        return minXA < minXB;
    });
    QList<QList<OcrTextBlock>> out;
    out.reserve(indices.size());
    for (int idx : indices) {
        QList<OcrTextBlock> line = lines[idx];
        std::stable_sort(line.begin(), line.end(), [](const OcrTextBlock &a, const OcrTextBlock &b) {
            return a.bounds().left() < b.bounds().left();
        });
        out.append(line);
    }
    return out;
}

QList<OcrTextBlock> readingOrder(const QList<OcrTextBlock> &blocks) {
    QList<OcrTextBlock> flat;
    for (const QList<OcrTextBlock> &line : readingLines(blocks))
        flat.append(line);
    return flat;
}

bool isCjk(QChar ch) {
    const ushort u = ch.unicode();
    return (u >= 0x4e00 && u <= 0x9fff) || (u >= 0x3400 && u <= 0x4dbf) ||
           (u >= 0xf900 && u <= 0xfaff) || (u >= 0x3000 && u <= 0x303f) ||
           (u >= 0xff00 && u <= 0xffef);
}

QString joinInline(const QList<OcrTextBlock> &blocks) {
    QString text;
    for (const OcrTextBlock &block : blocks) {
        const QString piece = block.text.trimmed();
        if (piece.isEmpty())
            continue;
        if (!text.isEmpty() && !(isCjk(text.at(text.size() - 1)) && isCjk(piece.at(0))))
            text += QLatin1Char(' ');
        text += piece;
    }
    return text;
}

QString renderText(const QList<QList<OcrTextBlock>> &lines) {
    QStringList rendered;
    for (const QList<OcrTextBlock> &line : lines) {
        const QString chunk = joinInline(line);
        if (!chunk.isEmpty())
            rendered.append(chunk);
    }
    return rendered.join(QLatin1Char('\n'));
}

namespace {

QString ocrNote(const QString &ocrText) {
    const QString trimmed = ocrText.trimmed();
    if (trimmed.isEmpty())
        return QString();
    return QStringLiteral(
               "\n（以下是从这张截图里用本地 OCR 识别出的文字，仅供参考，请以画面为主：\n%1）")
        .arg(trimmed);
}

QString identityHint(const QString &petName) {
    const QString namePart =
        petName.trimmed().isEmpty() ? QString() : QStringLiteral("「%1」").arg(petName.trimmed());
    return QStringLiteral(
               "\n（身份提示：画面边缘或角落里如果有一个动漫风格的桌面宠物形象，那就是你自己%1"
               "——你在主人桌面上的化身。请以第一人称自然看待它（比如\"我在你桌面上呢\"），"
               "不要说成陌生软件或与己无关的角色。）")
        .arg(namePart);
}

QString appNote(const QString &appInfo) {
    const QString trimmed = appInfo.trimmed();
    return trimmed.isEmpty() ? QStringLiteral("（拿不到前台窗口信息）") : trimmed;
}

}  // namespace

QString buildLookUserText(const QString &appInfo, const QString &petName,
                          const QString &ocrText, const QString &memoryContext) {
    QString text = QStringLiteral(
                       "（参考元数据：主人当前前台应用为 %1）\n"
                       "这是主人当前的屏幕截图。用你的人设口吻回应一两句就好"
                       "（关心、吐槽、好奇都可以）。请主要根据画面里正在发生的事情来回应；"
                       "窗口标题只是参考信息，不要逐字念出，更不要只围绕标题发挥；"
                       "也不要把画面内容逐条罗列出来。")
                       .arg(appNote(appInfo));
    text += ocrNote(ocrText);
    // 陪伴记忆（旧版 build_look_user_text 的 memory_context 位）
    const QString memory = memoryContext.trimmed();
    if (!memory.isEmpty())
        text += QStringLiteral("\n（陪伴记忆：%1）").arg(memory);
    text += identityHint(petName);
    return text;
}

QString buildScreenCaptureUserText(const QString &appInfo, const QString &ocrText,
                                   const QString &petName) {
    QString text = QStringLiteral(
                       "（参考元数据：主人当前前台应用为 %1）\n"
                       "这是主人截取的屏幕截图，主人想让你看看这张图并回答问题。"
                       "请先简洁说明画面里主要是什么，再回答主人可能关心的问题。")
                       .arg(appNote(appInfo));
    text += ocrNote(ocrText);
    text += identityHint(petName);
    return text;
}

QString truncateForBubble(const QString &text, int limit) {
    QString oneLine = text.simplified();
    if (oneLine.size() <= limit)
        return oneLine;
    return oneLine.left(limit) + QStringLiteral("…");
}

}  // namespace ocr

// ── OcrService ────────────────────────────────────────────────────────────

OcrService::OcrService(QObject *parent) : QObject(parent) {
    m_pool = new QThreadPool(this);
    m_pool->setMaxThreadCount(1);
    qRegisterMetaType<pet::OcrResult>("pet::OcrResult");
    qRegisterMetaType<pet::OcrTextBlock>("pet::OcrTextBlock");
}

OcrService::~OcrService() {
    shutdown();
}

bool OcrService::probe(const QString &modelDir, int *characterCount, QString *error) {
    const QString dir = modelDir.isEmpty() ? ocr::resolveModelDir() : modelDir;
    const QString problem = ocr::modelProblem(dir);
    if (!problem.isEmpty()) {
        if (error != nullptr)
            *error = problem;
        return false;
    }
    try {
        OcrEngine engine;
        QString loadError;
        if (!engine.load(dir, 2, &loadError)) {
            if (error != nullptr)
                *error = loadError;
            return false;
        }
        if (characterCount != nullptr)
            *characterCount = engine.characterCount();
        return true;
    } catch (const std::exception &e) {
        if (error != nullptr)
            *error = QStringLiteral("本地 OCR 模型加载失败：%1").arg(describeException(e.what()));
        return false;
    } catch (...) {
        if (error != nullptr)
            *error = QStringLiteral("本地 OCR 模型加载失败：未知错误");
        return false;
    }
}

OcrResult OcrService::recognize(const QImage &image, int cpuThreads) {
    OcrResult result;
    if (image.isNull() || image.width() <= 0 || image.height() <= 0) {
        result.error = QStringLiteral("待识别的图像为空（宽高为 0 或图像无效）");
        return result;
    }
    const QString dir = ocr::resolveModelDir();
    const QString problem = ocr::modelProblem(dir);
    if (!problem.isEmpty()) {
        result.error = problem;
        return result;
    }
    try {
        OcrEngine engine;
        QString error;
        if (!engine.load(dir, cpuThreads, &error)) {
            result.error = error;
            return result;
        }
        m_characterCount.store(engine.characterCount());
        result = engine.recognize(image);
        if (result.error.isEmpty() && !result.ok)
            result.error = QStringLiteral("本地 OCR 识别失败");
        return result;
    } catch (const std::exception &e) {
        result.ok = false;
        result.error = QStringLiteral("本地 OCR 识别失败：%1")
                           .arg(describeException(e.what()));
        return result;
    } catch (...) {
        result.ok = false;
        result.error = QStringLiteral("本地 OCR 识别失败：未知错误");
        return result;
    }
}

bool OcrService::recognizeAsync(const QImage &image) {
    if (image.isNull() || image.width() <= 0 || image.height() <= 0)
        return false;
    if (m_shuttingDown.load())
        return false;
    if (m_busy.exchange(true))
        return false;
    const QImage copy = image.copy();
    m_pool->start([this, copy]() {
        OcrResult r = recognize(copy);
        if (m_shuttingDown.load())
            return;
        QMetaObject::invokeMethod(
            this,
            [this, r]() {
                m_busy.store(false);
                emit recognized(r);
            },
            Qt::QueuedConnection);
    });
    return true;
}

void OcrService::release() {
    // 当前实现每次识别结束即释放引擎（Engine 是 recognize() 内局部对象），这里保留
    // 旧接口语义：无引擎可丢时是零成本 no-op。
}

void OcrService::shutdown(int timeoutMs) {
    m_shuttingDown.store(true);
    if (m_pool != nullptr)
        m_pool->waitForDone(timeoutMs);
}

}  // namespace pet
