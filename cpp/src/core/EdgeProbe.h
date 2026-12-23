#pragma once

#include <QRect>
#include <QRectF>
#include <QString>

namespace pet {
namespace edgeprobe {

/// 边缘探头（M4-T28，移植旧 Python `pet/sprite_edge_probe.py` 的状态机与几何）：
/// 桌宠静止贴到屏幕左/右缘后自动以 45° 探头姿态窥视（露出约 55% 投影宽度），
/// 点击真实角色拉直（露出 82%）约 5 秒后自动退回；拖拽/抛掷取消会话（抛掷取消
/// 后 5 秒内不再吸附）。全部常量为旧版同名取值。
constexpr double kProbeAngle = 45.0;
constexpr double kPeekExposure = 0.55;
constexpr double kEngageExposure = 0.82;
constexpr int kEnterMs = 300;
constexpr int kStraightenMs = 250;
constexpr int kReturnMs = 300;
constexpr double kIdleSeconds = 5.0;
constexpr double kReentrySeconds = 5.0;
constexpr double kRestSeconds = 0.35;
constexpr int kTolerancePx = 1;

enum class Mode { Off, Entering, Peeking, Straightening, Straightened, Returning };

/// 把 region 四角绕 pivotRect 中心旋转 angleDeg（度，Qt 顺时针为正）后的轴对齐
/// 外接矩形（旧 `window_effects.rotated_region_bounds` 同式；角点用像素外缘坐标）。
QRectF rotatedBounds(const QRectF &region, const QRectF &pivotRect, double angleDeg);

/// 身体框（屏幕坐标）是否贴 bounds 左/右缘（±kTolerancePx 容差）：返回
/// "left" / "right" / 空串（不贴边）。
QString edgeSideAtRest(const QRect &bodyGlobal, const QRect &bounds);

/// 探头目标窗口 x（旧 `probe_target_x`）：projected 是当前姿态下身体投影 bbox
/// （与 bounds 同一坐标系），把 projected 推到屏幕缘外使露出的比例 = exposure。
/// left：保留从中心往右的 exposure（贴左缘）；right 反之（贴右缘）。
double probeTargetX(const QString &side, double exposure, const QRectF &projected,
                    const QRect &bounds);

/// 单实例边缘探头状态机（时间基是注入的单调秒数，不是 tick 计数）：
///   OFF → Entering → PEEKING → (点击) Straightening → Straightened ─(5s)→ Returning → PEEKING
/// 贴边判定由调用方算好 `side` 传入（空 = 不贴边）；`atRest` = 桌宠静止
/// （非拖拽/移动/动作）；`thrown` = 抛掷态（兜底打断会话并 arm 重进倒计时）。
class EdgeProbeState {
public:
    explicit EdgeProbeState(bool enabled = false);

    void setEnabled(bool on);
    bool enabled() const { return m_enabled; }

    /// 立即取消会话并清姿态（不计重进倒计时；功能关闭/隐藏/缩放收口用）。
    void reset();

    /// 每 tick 推进（调用方 ~30Hz）。返回姿态/模式是否变化（决定要不要重绘/移窗）。
    bool tick(double now, const QString &side, bool atRest, bool thrown);

    /// 拖拽开始：取消会话并作废预进入累计/重进倒计时（旧 `on_sprite_drag_started`）。
    /// 返回是否清掉过状态（姿态是否需要恢复）。
    bool onDragStarted();

    /// 抛掷开始：取消会话并 arm 重进倒计时（旧 cancel reason="throw"）。
    /// 返回是否取消了进行中的会话（调用方据此恢复窗口姿态）。
    bool onThrow(double now);

    /// 点击真实角色：PEEKING/RETURNING → 拉直；STRAIGHTENED → 重置 5 秒倒计时；
    /// 任意进行中的会话都返回 true（点击被探头消费，抑制点击回应/音效）。
    bool onClicked(double now);

    Mode mode() const { return m_mode; }
    QString side() const { return m_side; }
    double angle() const { return m_angle; }
    double exposure() const { return m_exposure; }
    bool active() const { return m_mode != Mode::Off; }
    double reentryRemaining() const { return m_reentry; }

private:
    bool enter(double now, const QString &side);
    void startStraighten(double now);
    void beginReturn(double now);
    void clearPose(bool armReentry, double now);
    void tickTransition(double now);

    bool m_enabled = false;
    Mode m_mode = Mode::Off;
    QString m_side;
    double m_angle = 0.0;
    double m_exposure = 1.0;
    // 过渡（tween）
    double m_transitionStart = 0.0;
    int m_transitionMs = 0;
    double m_fromAngle = 0.0;
    double m_toAngle = 0.0;
    double m_fromExposure = 1.0;
    double m_toExposure = 1.0;
    // 计时（秒）
    double m_lastTick = 0.0;
    double m_idleRemaining = 0.0;
    double m_restSeconds = 0.0;
    bool m_restTracking = false;
    double m_reentry = 0.0;
};

}  // namespace edgeprobe
}  // namespace pet
