#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <optional>
#include <vector>

#include "core/AlertQueue.h"

namespace pet {

/// 手动免打扰（M4-T18，移植旧版 `pet/quiet_mode.py` + `window_alerts.py` 的免打扰门禁）：
///
/// - 状态是**进程级运行态、不落盘**（旧版 issue #208：免打扰是整个应用的意图，
///   关掉程序即结束；唯一持久配置是「默认档位分钟数」`quiet_minutes_default`）；
/// - 两种进入方式：手动四档（15/30/60/120 分钟，重选重新计时）与全屏等效
///   （`setFullscreen` 记标志，`suppressionActive(alsoOnFullscreen)` 读判据——
///   旧版 D88 起 `alsoOnFullscreen` 由 `auto_hide_fullscreen` 提供；C++ 目前尚未
///   移植全屏自动隐藏，全屏标志默认不会被置位，接口已留）；
/// - **抑制范围**（issue #208 规格，旧版 `quiet_blocked` 注释）：
///   * 被拦：普通提醒（报时、节日提醒、待办提醒、主动识屏答复气泡等）——被拦的
///     提醒文本进暂存队列（上限 20，溢出丢最旧，单条截断 60 字）；
///   * **不拦**：审批/提问/报错等状态类（`alertSurvivesSuppression`）、自言自语与
///     点击回应台词（它们走 `bubble_blocked`，免打扰期间照常冒）、联动状态气泡；
/// - **交付确认制汇报**：结束（到期/提前结束/退出全屏）后 `takeReport` 取**快照**
///   （不排空、幂等重试），汇报真交付出去了才 `ackReport` 排空，绝不先排空再丢。

constexpr int kQuietDefaultMinutes = 30;      // 旧版 DEFAULT_QUIET_MINUTES
constexpr int kQuietQueueLimit = 20;          // 旧版 QUIET_QUEUE_LIMIT
constexpr int kQuietTextLimit = 60;           // 旧版 QUIET_TEXT_LIMIT
constexpr int kQuietSummaryMs = 9000;         // 旧版 QUIET_SUMMARY_MS

/// 旧版 `QUIET_MINUTE_CHOICES`：15 / 30 / 60 / 120。
QVector<int> quietMinuteChoices();
/// 旧版 `normalize_quiet_minutes`：非法/非正/NaN 回落默认 30；合法值取最近档，
/// 平局取较小档。
int normalizeQuietMinutes(double value);
/// 剩余时间菜单文案：`12:34` / `1:02:03`（旧版 `format_remaining`）。
QString formatRemaining(double seconds);
/// 档位文案：`15 分钟` / `1 小时`（旧版 `quiet_duration_label`）。
QString quietDurationLabel(int minutes);
/// 汇报气泡文案（旧版 `report_quiet_summary` 文本部分）：1 条 / N 条 + 最近一条。
QString quietSummaryText(const QStringList &items);
/// 免打扰汇总提醒项（4.4.196，旧版 report_quiet_summary → show_alert）：lifecycle
/// 穿透类、priority=3、非 sticky、时长 kQuietSummaryMs——走提醒队列不绕过、不盖审批。
AlertItem quietSummaryAlertItem(const QString &text);
/// 状态类告警穿透判定（旧版 `alert_survives_suppression` 原样口径）。
bool alertSurvivesSuppression(const QString &alertType, bool sticky, bool hasButtons,
                              int priority);

/// 纯状态（时钟可注入秒数，便于无等待测试；不碰 Qt 控件）。
class QuietState {
public:
    using ClockFn = std::function<double()>;
    explicit QuietState(ClockFn clock = {});

    double start(int minutes);  // 返回本次时长秒数；重选 = 重新计时
    bool manualActive() const;  // 到点自我结束（mutable 清到期标记）
    int startedMinutes() const;
    double remainingSeconds() const;
    QString remainingLabel() const;
    void setFullscreen(bool on);
    bool fullscreen() const { return m_fullscreen; }
    bool suppressionActive(bool alsoOnFullscreen = true) const;

    std::optional<QStringList> takeReport(bool alsoOnFullscreen = true);
    void ackReport();
    bool reportPending() const { return m_awaitingAck; }

    bool endNow();              // 提前结束计时（不动队列）
    void remember(const QString &text);  // 存暂存队列（截 60 字、上限 20 丢最旧）
    int pendingCount() const { return int(m_queue.size()); }
    void reset();               // 测试收口（恢复未开启）

private:
    ClockFn m_clock;
    mutable std::optional<double> m_until;
    int m_minutes = 0;
    bool m_fullscreen = false;
    bool m_entered = false;      // 自上次结算以来进过免打扰（边沿锁存）
    bool m_awaitingAck = false;  // 已取快照、尚未确认交付
    std::vector<QString> m_queue;
};

/// Qt 包装：只在免打扰生效或汇报未确认期间跑 1Hz 轮询表（空闲零常驻定时器）。
/// 到期/退出全屏自动结算，投递回调返回 true 才确认排空。
class QuietService : public QObject {
    Q_OBJECT

public:
    /// `alsoOnFullscreen` 每次读判据（旧版 D88：读 `auto_hide_fullscreen`）。
    explicit QuietService(std::function<bool()> alsoOnFullscreen = {},
                          QuietState::ClockFn clock = {}, QObject *parent = nullptr);

    QuietState &state() { return m_state; }

    void startMinutes(int minutes);
    bool endNow();
    bool manualActive() const { return m_state.manualActive(); }
    bool blocked() const;  // suppressionActive(alsoOnFullscreen()) 简化入口
    void setFullscreen(bool on);
    void remember(const QString &text) { m_state.remember(text); m_stateChangedTouch(); }

    /// 汇报交付器：参数为完整汇报文本，返回是否确实交付出去了。默认空 = 未接。
    void setDeliverer(std::function<bool(const QString &)> deliverer);

public slots:
    void poll();

signals:
    void stateChanged();

private slots:
    void onStateEdge();

private:
    void syncTimer();

    QuietState m_state;
    std::function<bool()> m_alsoOnFullscreen;
    std::function<bool(const QString &)> m_deliverer;
    class QTimer *m_timer = nullptr;
    bool m_syncingTimer = false;

    void m_stateChangedTouch();
};

}  // namespace pet
