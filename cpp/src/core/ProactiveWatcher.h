#pragma once

#include <QImage>
#include <QObject>
#include <QRect>
#include <QString>
#include <QTimer>

#include <functional>

#include "core/ProactiveScreen.h"

namespace pet {

/// 主动识屏后台观察器（M4-T12d，移植自旧 Python pet/proactive/__init__.py 的
/// ProactiveScreenWatcher）。
///
/// 运行机制（旧版口径）：
/// - 单一 QTimer 8s 心跳；主线程执行 G0–G4 微秒级守卫判定（连接 / 桌宠窗口 /
///   白名单 / 停留时长 / 闲置）；G5 起交后台线程抓图 + dHash；
/// - 桌宠窗口状态（可见 / 交互中 / 鼠穿）与 DSH 连接状态经回调注入
///   （core 层不依赖 ui / DshClient 实例）；
/// - 频控门禁（每日上限 / 冷却 / 最小间隔 / 熔断 / dry-run）走 ProactiveLimiter，
///   dHash 变化阈值过滤无意义重复画面；
/// - 触发即发 lookTriggered（先兆 preCueRequested 先行），AppController 负责
///   OCR → DSH 视觉请求管线；请求完成回 finishRequest（成功记陪伴记忆 +
///   recordSuccess，失败 recordFailure 熔断计数）。
///
/// 平台边界：非 Windows 平台 foregroundInfo() 返回 nullopt，tick 自然短路
/// （旧版 sys.platform == 'win32' 的启动门不再需要——查询本身就进不去）。
class ProactiveWatcher : public QObject {
    Q_OBJECT

public:
    /// 宿主注入的守卫回调（每 tick 现场查询，不缓存）。
    struct Callbacks {
        std::function<bool()> petVisible;      ///< 桌宠窗口是否可见
        std::function<bool()> petInteracting;  ///< 桌宠是否交互中（拖拽/物理/点击特效）
        std::function<bool()> petMouseThrough; ///< 桌宠窗口是否鼠标穿透
        std::function<bool()> dshConnected;    ///< DSH 是否已连接（G0）
        /// G2.5 联动去重（M4-T40）：前台窗口是否属于「联动开启且正忙」的 Agent
        /// （旧版 `busy_agent_owns_process` 口径；空回调 = 不启用）。
        std::function<bool(const QString &processName, const QString &title)> agentOwnsProcess;
    };

    /// ``configDir`` = 频控状态与陪伴记忆的落盘目录（进程配置目录）。
    ProactiveWatcher(Callbacks callbacks, const QString &configDir,
                     QObject *parent = nullptr);
    ~ProactiveWatcher() override;

    /// 按最新有效配置决定定时器启停（白名单非空且 enabled 才跑）。
    void applyConfig(const proactive::EffectiveConfig &cfg);

    /// 窗口隐藏或活动暂停：停表 + 作废在飞任务（代次翻转）。
    void pause();

    /// 恢复：按最新配置重新评估启停。
    void resume(const proactive::EffectiveConfig &cfg);

    bool isRunning() const;

    /// 视觉请求完成回调（AppController 在 DSH 回复/失败处调用）：
    /// 复位在飞标志；成功 → recordSuccess + 陪伴记忆（只存进程名+活动分类）；
    /// 失败 → recordFailure（连续 3 次当日熔断）。
    void finishRequest(bool success, const QString &process, const QString &activity);

    /// 前置中止（DSH 未启用/忙、OCR 失败等尚未真正发请求的资源/配置状态）：
    /// 只复位在飞标志，不计熔断也不记成功（额度尚未消耗）。
    void abortRequest();

    proactive::ProactiveLimiter *limiter() { return &m_limiter; }
    proactive::ProactiveMemory *memory() { return &m_memory; }

    /// 收到触发时进程名/活动（供宿主回填 finishRequest 对账；测试用）。
    QString lastProcess() const { return m_lastProcess; }
    QString lastActivity() const { return m_lastActivity; }

signals:
    /// 触发先兆（「让我看看……」；pre_cue 开时；先兆刻意不被免打扰拦）。
    void preCueRequested();
    /// 条件全部满足：带抓图与元数据派发视觉请求（entry 固定 pet-screen）。
    void lookTriggered(const QImage &image, const QString &appInfo,
                       const QString &process, const QString &activity,
                       const QString &memoryContext);
    /// 未连接 DSH 的留痕（红线 7：不静默；同一轮未连接只发一次）。
    void dshMissingNotice();

private:
    void onTick();
    void onFrameReady(const QImage &image, const QString &appInfo, quintptr hwnd,
                      quint64 dhash, const QString &process, const QString &title,
                      int generation, bool capturedOk);
    void workerCapture(const QRect &rect, quintptr hwnd, const QString &process,
                       const QString &title, const QString &appInfo, int generation);

    Callbacks m_cb;
    QTimer *m_timer = nullptr;
    proactive::EffectiveConfig m_cfg;
    proactive::ProactiveLimiter m_limiter;
    proactive::ProactiveMemory m_memory;

    quintptr m_currentHwnd = 0;
    double m_enteredTs = 0.0;
    bool m_hasLastDhash = false;  // false = 尚无基线（dHash 可能合法为 0）
    quint64 m_lastDhash = 0;
    bool m_workerBusy = false;
    bool m_requestInFlight = false;  // 视觉请求进行中：同时只允许一条完整 pipeline
    int m_generation = 0;            // 代次令牌：pause/关闭时自增，使在飞任务失效
    bool m_dshMissingWarned = false; // 未连 DSH 的留痕只记一次，连上后复位
    QString m_lastProcess;
    QString m_lastActivity;
};

}  // namespace pet
