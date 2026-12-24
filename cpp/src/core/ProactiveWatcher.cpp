#include "core/ProactiveWatcher.h"

#include <QDateTime>
#include <QDir>

#include <thread>

#include "platform/ForegroundWindow.h"
#include "platform/ScreenCapture.h"

namespace pet {

namespace {

constexpr int kTickMs = 8000;   // 8s 心跳（旧版口径）
constexpr int kMaxEdge = 768;   // 抓图降采样上界（审查 DS-M3：模型侧最长边 768 已够用）
constexpr int kCircuitBreakerFailures = 3;  // 连续失败熔断阈值

double nowSeconds() {
    return static_cast<double>(QDateTime::currentMSecsSinceEpoch()) / 1000.0;
}

QString buildAppInfo(const QString &process, const QString &title) {
    QStringList parts;
    if (!process.trimmed().isEmpty())
        parts.append(process.trimmed());
    if (!title.trimmed().isEmpty())
        parts.append(title.trimmed());
    return parts.join(QStringLiteral(" | "));
}

}  // namespace

ProactiveWatcher::ProactiveWatcher(Callbacks callbacks, const QString &configDir,
                                   QObject *parent)
    : QObject(parent),
      m_cb(std::move(callbacks)),
      m_timer(new QTimer(this)),
      m_limiter(QDir(configDir).filePath(QStringLiteral("proactive_screen_state.json"))),
      m_memory(QDir(configDir).filePath(QStringLiteral("proactive_screen_memory.json"))) {
    m_timer->setInterval(kTickMs);
    connect(m_timer, &QTimer::timeout, this, &ProactiveWatcher::onTick);
}

ProactiveWatcher::~ProactiveWatcher() {
    // 代次翻转：后台线程的迟到结果经 invokeMethod(this, …) 投递，receiver 已销毁
    // 时 Qt 直接丢弃该调用——不会析构后访问成员。停表 + 翻代次即可。
    m_generation += 1;
    m_timer->stop();
}

void ProactiveWatcher::applyConfig(const proactive::EffectiveConfig &cfg) {
    m_cfg = cfg;
    m_limiter.updateConfig(cfg);
    m_limiter.setDryRun(cfg.dryRun);
    // 白名单非空且 enabled 才跑（手册 §5.2 与验收 #3）；可见性由 onTick 的
    // G1 逐 tick 判定，不能以窗口可见性作启动条件（构造时窗口尚未显示，
    // showEvent 依赖会让首次启动后定时器永远不起）。
    const bool shouldRun = cfg.enabled && !cfg.whitelist.isEmpty();
    if (shouldRun) {
        if (!m_timer->isActive())
            m_timer->start();
    } else {
        m_generation += 1;  // 关闭 = 作废在飞任务
        m_timer->stop();
    }
}

void ProactiveWatcher::pause() {
    m_timer->stop();
    m_currentHwnd = 0;
    m_enteredTs = 0.0;
    m_generation += 1;  // 代次翻转：此后到达的帧一律丢弃
    // workerBusy 清掉是安全的（迟到帧被代次丢弃）；requestInFlight 不能清：
    // 网络请求仍在跑，清了会让恢复后重复发第二条。它的复位靠 finishRequest
    //（DSH 侧有超时兜底），迟到答复被代次检查丢弃，不会冒泡/计费/写记忆。
    m_workerBusy = false;
}

void ProactiveWatcher::resume(const proactive::EffectiveConfig &cfg) {
    applyConfig(cfg);
}

bool ProactiveWatcher::isRunning() const {
    return m_timer->isActive();
}

void ProactiveWatcher::onTick() {
    if (m_workerBusy || m_requestInFlight)
        return;

    if (!m_cfg.enabled || m_cfg.whitelist.isEmpty()) {
        m_timer->stop();
        return;
    }

    // G0 连接守卫（D124）：真实模式只走 DSH 视觉——没连 DSH 就不抓图、不占
    // 冷却；留痕同一轮只记一次（红线 7：不静默）。dry-run 不请求模型，不需要
    // 连接。
    if (!m_cfg.dryRun && m_cb.dshConnected && !m_cb.dshConnected()) {
        if (!m_dshMissingWarned) {
            m_dshMissingWarned = true;
            emit dshMissingNotice();
        }
        return;
    }

    // G1 桌宠守卫：隐藏 / 交互中不允许；鼠穿取决于开关
    const bool visible = m_cb.petVisible ? m_cb.petVisible() : true;
    const bool interacting = m_cb.petInteracting ? m_cb.petInteracting() : false;
    const bool mouseThrough = m_cb.petMouseThrough ? m_cb.petMouseThrough() : false;
    if (!proactive::shouldWatch(visible, interacting, mouseThrough,
                                m_cfg.allowWhenMouseThrough))
        return;

    // 前台窗口信息
    const std::optional<ForegroundWindow::Info> info = ForegroundWindow::foregroundInfo();
    if (!info.has_value()) {
        m_currentHwnd = 0;
        m_enteredTs = 0.0;
        m_hasLastDhash = false;
        return;
    }

    // G2 白名单匹配（无前缀规则仅匹配进程名；title: 前缀才碰标题）
    if (!proactive::matchProcessWhitelist(m_cfg.whitelist, info->process, info->title)) {
        m_currentHwnd = 0;
        m_enteredTs = 0.0;
        m_hasLastDhash = false;
        return;
    }

    // G2.5 联动去重（M4-T40，旧版 proactive/__init__.py 同口径）：该窗口所属 Agent
    // 联动开启且正忙时，联动气泡已在汇报，主动识屏跳过（否则 Agent 每动一下她就
    // 评一句，等于刷屏）。
    if (m_cb.agentOwnsProcess && m_cb.agentOwnsProcess(info->process, info->title))
        return;

    const double now = nowSeconds();
    // G3 停留时长统计：窗口切换即重新起算（本 tick 只记进入时刻）
    if (info->hwnd != m_currentHwnd) {
        m_currentHwnd = info->hwnd;
        m_enteredTs = now;
        m_hasLastDhash = false;
        return;
    }
    if (!proactive::dwellSatisfied(m_enteredTs, now, m_cfg.dwellSeconds))
        return;

    // G4 闲置判定（默认关闭，require_idle 开时生效）
    if (m_cfg.requireIdle) {
        const double idleSec = ForegroundWindow::systemIdleSeconds();
        if (!proactive::idleSatisfied(idleSec, m_cfg.minIdleSeconds))
            return;
    }

    // 快速前置频控检查（避开无意义抓图）
    const auto [ok, reason] = m_limiter.allow();
    if (!ok) {
        Q_UNUSED(reason);
        return;
    }

    // G1–G4 全部通过：派发后台线程执行 G5（截图 + TOCTOU 复核 + dHash）。
    // 值拷贝全部入线程，不引用 this 外的栈对象；线程内经 invokeMethod(this, …)
    // 回主线程（receiver 销毁时 Qt 丢弃调用，无悬空）。
    m_workerBusy = true;
    const ForegroundWindow::Info captured = *info;
    const int generation = m_generation;
    std::thread([this, captured, generation] {
        workerCapture(captured.rect, captured.hwnd, captured.process, captured.title,
                      buildAppInfo(captured.process, captured.title), generation);
    }).detach();
}

void ProactiveWatcher::workerCapture(const QRect &rect, quintptr hwnd,
                                     const QString &process, const QString &title,
                                     const QString &appInfo, int generation) {
    QImage result;
    quint64 dhash = 0;
    bool capturedOk = false;
    do {
        // TOCTOU 复核：派发到现在之间用户可能已切到非白名单窗口，抓图前必须
        // 重新确认前台 hwnd 仍是当时那个窗口，否则按旧矩形会截到别的应用
        // 内容（隐私红线）。
        const std::optional<ForegroundWindow::Info> before =
            ForegroundWindow::foregroundInfo();
        if (!before.has_value() || before->hwnd != hwnd)
            break;

        QString error;
        result = ScreenCapture::captureScreenRect(rect, &error);
        if (result.isNull())
            break;

        // 抓图后二次复核：抓取期间前台可能又切换了（内容已不属于白名单窗口）
        const std::optional<ForegroundWindow::Info> after =
            ForegroundWindow::foregroundInfo();
        if (!after.has_value() || after->hwnd != hwnd)
            break;

        // dHash 必须在降采样前算（保持既有阈值语义不变，旧版口径）
        dhash = proactive::imageDhash(result);
        const int maxSide = qMax(result.width(), result.height());
        if (maxSide > kMaxEdge) {
            const qreal scale = static_cast<qreal>(kMaxEdge) / maxSide;
            result = result.scaled(qMax(1, static_cast<int>(result.width() * scale)),
                                   qMax(1, static_cast<int>(result.height() * scale)),
                                   Qt::KeepAspectRatio, Qt::SmoothTransformation);
        }
        capturedOk = true;
    } while (false);

    // 回主线程（无论成败——workerBusy 的 finally 释放在 onFrameReady 里统一做）
    QMetaObject::invokeMethod(
        this,
        [this, result, appInfo, hwnd, dhash, process, title, generation, capturedOk] {
            onFrameReady(result, appInfo, hwnd, dhash, process, title, generation,
                         capturedOk);
        },
        Qt::QueuedConnection);
}

void ProactiveWatcher::onFrameReady(const QImage &image, const QString &appInfo,
                                    quintptr hwnd, quint64 dhash, const QString &process,
                                    const QString &title, int generation,
                                    bool capturedOk) {
    // workerBusy 的 finally 释放（无论帧是否被采用）
    m_workerBusy = false;
    Q_UNUSED(hwnd);

    // 代次复核：截图派发后用户可能已关闭功能或窗口被隐藏（pause 翻转代次），
    // 这类「迟到帧」一律丢弃，绝不再发请求。
    if (generation != m_generation)
        return;
    if (!m_cfg.enabled)
        return;
    if (!capturedOk || image.isNull())
        return;

    // dHash 变化判定：与上一次快照差异小于阈值 = 画面未发生显著变化
    if (m_hasLastDhash) {
        const int dist = proactive::hammingDistance(m_lastDhash, dhash);
        if (dist < m_cfg.changeThreshold)
            return;
    }

    // G0 连接守卫再判一次（截图派发到现在之间连接可能刚被关掉）：不占冷却、
    // 不冒先兆、不发请求（配置状态，不计熔断）。
    if (!m_cfg.dryRun && m_cb.dshConnected && !m_cb.dshConnected()) {
        if (!m_dshMissingWarned) {
            m_dshMissingWarned = true;
            emit dshMissingNotice();
        }
        return;
    }

    // G6 严格频控门禁二次确认（原子判定 + 盖章）
    const auto [ok, reason] = m_limiter.tryAcquire();
    if (!ok) {
        Q_UNUSED(reason);
        return;
    }
    m_hasLastDhash = true;
    m_lastDhash = dhash;

    const QString activity = proactive::classifyActivity(process, title);

    if (m_cfg.dryRun) {
        // 日志模式：只 logging，不请求模型（last_request 已在 tryAcquire 盖章）。
        // 只记进程名，标题不落日志。
        qInfo().noquote() << QStringLiteral(
                                 "主动识屏 [dry-run 模式]: 条件满足已触发! 前台: %1, dHash: %2")
                                 .arg(process, QString::number(dhash, 16));
        return;
    }

    // 真实模式：先兆提示 → 派发视觉请求（同上，盖章已完成）。
    // 先兆 → 模型答复整个窗口期内占用气泡位，自言自语让路（防连环顶掉）——
    // 气泡位占用由宿主在 preCueRequested 里处理（hold 30s）。
    m_requestInFlight = true;  // 请求完成前不再派新 pipeline
    m_lastProcess = process;
    m_lastActivity = activity;

    // 短期陪伴记忆（旧版 Phase 5）：上次活动与当前不同 → 一句话上下文
    QString memoryContext;
    const std::optional<proactive::MemoryEntry> last = m_memory.latestStrict();
    if (last.has_value())
        memoryContext =
            proactive::buildMemoryContext(last->activity, activity);

    if (m_cfg.preCue)
        emit preCueRequested();
    emit lookTriggered(image, appInfo, process, activity, memoryContext);
}

void ProactiveWatcher::abortRequest() {
    m_requestInFlight = false;
}

void ProactiveWatcher::finishRequest(bool success, const QString &process,
                                     const QString &activity) {
    m_requestInFlight = false;
    if (success) {
        m_limiter.recordSuccess();
        // 陪伴记忆只存 进程名+活动分类，不落窗口标题（可能含文档/网页敏感信息）
        if (!process.trimmed().isEmpty() || !activity.trimmed().isEmpty())
            m_memory.record(process, activity);
    } else {
        m_limiter.recordFailure();
    }
}

}  // namespace pet
