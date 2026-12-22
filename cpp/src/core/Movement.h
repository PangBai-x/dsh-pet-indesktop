#pragma once

#include <functional>

#include <QString>
#include <QVector>

namespace pet::movement {

/// 移动驱动的纯逻辑（从旧 Python `pet/movement.py` 移植，口径一致）。
///
/// 朝向由「移动目标 + 屏幕位置」决定（与随机数无关）；位移按步态整圈量化，
/// 位置由解码帧号推进（移动速度恒等于动画步态速度，不打滑）。随机源可注入，
/// 单元测试用确定性实现钉死分支。

inline constexpr double kMarginPx = 20.0;        // 屏幕边缘安全边距
inline constexpr double kMinDistancePx = 60.0;   // 单次移动最少目标位移
inline constexpr double kMaxDistancePx = 240.0;  // 单次移动最多目标位移
inline constexpr double kDefaultStridePx = 120.0;// 素材步幅缺省（scale=1.0）
inline constexpr double kInwardBandRatio = 0.07; // 中线滞回带 = 可达界宽 × 7%

/// 待机后掷骰概率（累计阈值，与旧版 catalog 一致）：
/// <0.30 待机 / <0.40 转向 / <0.80 随机动作 / 其余移动。
inline constexpr double kProbIdle = 0.30;
inline constexpr double kProbTurn = 0.40;
inline constexpr double kProbAction = 0.80;

/// 身体框中心可达界：`cx` = 当前身体框中心，`leftBound`/`rightBound` = 允许落到的左右端点。
struct Reach {
    double cx = 0.0;
    double leftBound = 0.0;
    double rightBound = 0.0;
};

Reach bodyReach(double availLeft, double availRight, double bodyLeft, double bodyWidth,
                double margin = kMarginPx);

/// 按边缘可达性挑移动方向：-1 左 / +1 右 / 0 两侧都走不了。
/// 单侧可达直接选该侧（不掷骰）；两侧可达用 `rand01()` 二选一（返回 [0,1)）。
int chooseMoveDirection(double cx, double leftBound, double rightBound,
                        double minDistance = kMinDistancePx,
                        const std::function<double()> &rand01 = {});

/// 偏离中线超过滞回带时返回应朝的内侧方向（"left" / "right"），带内返回空串。
QString inwardFacing(double cx, double leftBound, double rightBound,
                     double ratio = kInwardBandRatio);

struct QuantizedMove {
    int loops = 1;
    double distance = 0.0;
    double duration = 0.0;
};

/// 把目标位移量化为整圈步态：`loops = max(1, round(distance/stride))`，越出可达空间
/// 时递减圈数（下限 1 圈），单圈仍越界时位移夹到 room。
QuantizedMove quantizeMove(double distancePx, double stridePx, double roomPx,
                           double loopDuration);

/// 由已播解码帧数算位移进度 0..1：有 curve（圈内逐帧累计进度）按曲线；
/// 无 curve 线性；末拍（framesElapsed ≥ total-1）强制 1.0。
double moveProgressAtFrames(const QVector<double> &curve, int framesPerLoop, int loops,
                            double framesElapsed);

/// 纵向漫游目标：屏内可用高度 ±25%（至少 ±40px）的随机偏移；`randInt(lo, hi)` 含端点。
int wanderTargetY(double startBodyTopY, double top, double bottom, double height,
                  double margin = kMarginPx,
                  const std::function<int(int, int)> &randInt = {});

}  // namespace pet::movement
