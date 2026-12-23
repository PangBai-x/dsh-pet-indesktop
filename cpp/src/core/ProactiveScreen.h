#pragma once

#include <QDateTime>
#include <QImage>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace pet {
namespace proactive {

// ── 常量（旧版 proactive_limiter.py 逐项对齐）─────────────────────────────

/// 预设三档（手册 §2）：quiet / balanced / active。
struct PresetTriple {
    int dwellSeconds;
    double cooldownMinutes;
    int dailyCap;
};

PresetTriple presetDefaults(const QString &preset);  ///< 非法预设 → balanced

/// 默认配置值（effectiveProactiveConfig 的基底）。
constexpr bool kDefaultEnabled = false;
constexpr bool kDefaultDryRun = false;
constexpr const char *kDefaultPreset = "balanced";
constexpr bool kDefaultAllowMouseThrough = true;
constexpr bool kDefaultRequireIdle = false;
constexpr int kDefaultMinIdleSeconds = 30;
constexpr int kDefaultMinRequestIntervalSeconds = 60;
constexpr int kDefaultChangeThreshold = 8;
constexpr bool kDefaultPreCue = true;

// ── 有效配置（旧版 effective_proactive_config）────────────────────────────

/// 主动识屏的有效运行时配置（clamp 后）。
struct EffectiveConfig {
    bool enabled = false;
    bool dryRun = false;
    QString preset = QStringLiteral("balanced");
    bool allowWhenMouseThrough = true;
    QStringList whitelist;
    int dwellSeconds = 45;                 ///< 停留门限（15–600）
    bool requireIdle = false;
    int minIdleSeconds = 30;               ///< 闲置门限（0–3600；requireIdle=false 时生效值 0）
    double cooldownMinutes = 5.0;          ///< 冷却（0.5–120.0，允许 0.5 分钟粒度）
    int dailyCap = 15;                     ///< 每日上限（1–9999）
    int minRequestIntervalSeconds = 60;    ///< 最小请求间隔（30–3600）
    int changeThreshold = 8;               ///< dHash 差异阈值（0–32）
    bool preCue = true;                    ///< 触发前的「让我看看……」先兆
};

/// 从原始配置 JSON（旧版 proactive_screen 嵌套 dict 的展平键集合）计算有效配置。
EffectiveConfig effectiveProactiveConfig(const QJsonObject &raw);

// ── 纯逻辑（旧版 proactive/__init__.py 逐项对齐）─────────────────────────

/// 匹配前台窗口是否在白名单中。
///
/// - rules 空 → false；大小写不敏感；`*` `?` `[seq]` 通配（fnmatch 语义）；
/// - 无前缀规则**仅匹配进程名**（隐私边界：标题可能含文档名等敏感信息，
///   想按标题匹配必须显式写 `title:` 前缀）；
/// - `title:` 前缀规则仅匹配窗口标题（不含前缀本身）；
/// - 空 rule / 空进程名 / 空标题忽略；任一规则命中即 true。
bool matchProcessWhitelist(const QStringList &rules, const QString &processName,
                           const QString &windowTitle);

/// 计算 64 位 dHash（差异哈希）：灰度 → 9×8（NEAREST）→ 逐行左>右比较。
quint64 imageDhash(const QImage &image);

/// 两个哈希的 Hamming 距离（0–64）。
int hammingDistance(quint64 a, quint64 b);

/// 本地关键词活动分类（零网络、零模型调用）。
QString classifyActivity(const QString &process, const QString &title);

/// 上次活动与当前不同 → 一句话上下文；相同/无上次 → 空。
QString buildMemoryContext(const QString &lastActivity, const QString &currentActivity);

/// 同步进 AI 对话会话的用户侧标记（不含窗口标题，隐私约定与陪伴记忆一致）。
QString buildSyncMarker(const QString &processName, const QString &currentActivity);

/// 在目标窗口的连续停留是否达标（enteredTs <= 0 视为未进入）。
bool dwellSatisfied(double enteredTs, double now, double dwellSeconds);

/// 系统键鼠闲置秒数是否达到门限。
bool idleSatisfied(double lastInputSeconds, double minIdleSeconds);

/// 桌宠窗口状态是否允许识屏观察：隐藏/交互中不允许；鼠穿取决于开关。
bool shouldWatch(bool visible, bool interacting, bool mouseThrough,
                 bool allowWhenMouseThrough);

// ── 频控与熔断（旧版 ProactiveLimiter）────────────────────────────────────

/// 频控状态文件（proactive_screen_state.json / dryrun 独立文件）的字段契约。
struct LimiterState {
    QString date;               ///< 状态所属日（ISO yyyy-MM-dd）
    int count = 0;              ///< 当日已消耗的真实请求次数
    double lastTrigger = 0.0;   ///< 上次成功触发（epoch 秒）
    double lastRequest = 0.0;   ///< 上次请求尝试（epoch 秒）
    int consecutiveFailures = 0;
    QString pausedUntilDate;    ///< 当日熔断标记（= 当日日期表示熔断）
};

/// 主动识屏频控与熔断门禁。
///
/// - 状态文件跨实例共享（daily_cap / 最小间隔 / 冷却为全局上限）；
/// - dry_run 用独立文件，绝不污染真实额度与熔断状态；
/// - 可注入时钟与日期（单测）；
/// - QSaveFile 原子落盘，损坏/字段类型非法一律回退默认（「半个文件可信」比
///   整个不可信更危险，旧版缺陷 17 口径）；跨天自动重置 count 与熔断；
/// - 与旧版的差异：C++ 版是单进程（没有独立设置页进程），不加跨进程锁文件；
///   状态读改写只在调用方串行化（GUI 线程）的前提下安全——本类非线程安全。
class ProactiveLimiter {
public:
    using ClockFn = std::function<double()>;          ///< epoch 秒
    using TodayFn = std::function<QString()>;         ///< ISO 日期

    /// ``dryRun`` = true 时实际读写 `<name 去扩展名>_dryrun_state.json`（旧版口径）。
    explicit ProactiveLimiter(const QString &statePath, ClockFn clock = {},
                              TodayFn today = {});

    void updateConfig(const EffectiveConfig &cfg) { m_cfg = cfg; }
    const EffectiveConfig &config() const { return m_cfg; }
    bool dryRun() const { return m_dryRun; }
    void setDryRun(bool dryRun);
    QString statePath() const;

    /// 判定是否放行（跨天重置 → 熔断 → daily_cap → 最小间隔 → 冷却）。
    /// reason ∈ ok / paused_by_circuit_breaker / daily_cap_reached /
    /// min_request_interval_cooldown / cooldown_active。
    std::pair<bool, QString> allow() const;

    /// 原子版 allow + 盖章 last_request（判定与盖章一步完成）。
    std::pair<bool, QString> tryAcquire();

    /// 记录一次请求尝试（更新 last_request）。
    void recordAttempt();

    /// 真实请求前消耗一次预算：超额返回 false（fail-closed；落盘失败也返回
    /// false——额度记不上账还放行 = 当日上限形同虚设）。
    bool consumeBudget();

    /// 成功：更新 last_trigger/last_request、清零失败计数（预算已在
    /// consumeBudget 计费，这里不重复累加）。
    void recordSuccess();

    /// 失败：失败计数 +1；连续 3 次触发当日熔断。返回是否熔断。
    bool recordFailure();

    LimiterState loadState() const;  ///< 读状态（跨天重置；测试/诊断用）

private:
    LimiterState coerceState(const QJsonObject &raw) const;
    bool saveState(const LimiterState &state) const;

    QString m_rawPath;
    bool m_dryRun = false;
    EffectiveConfig m_cfg;
    ClockFn m_clock;
    TodayFn m_today;
};

// ── 短期陪伴记忆（旧版 ProactiveMemory）───────────────────────────────────

/// 一条陪伴记忆（只存元数据：时间戳 + 进程名 + 活动分类；绝不落截图/标题）。
struct MemoryEntry {
    double ts = 0.0;
    QString process;
    QString activity;
};

/// 主动识屏短期陪伴记忆（proactive_screen_memory.json）。
///
/// - 最多 20 条，新记录置头部，尾部截断；
/// - QSaveFile 原子落盘，损坏回退空列表；
/// - 「读失败」与「没有条目」严格区分（latestStrict 返回 std::nullopt 表示
///   读不到）：读改写链拿不到当前条目就放弃本次修改，绝不照写覆盖旧记忆；
/// - C++ 版 record/latest/clear 只在 GUI 线程调用（单进程），内部加轻量互斥
///   保底；旧版的三层锁（跨进程 QLockFile / 宽锁 / 窄锁）随独立设置页进程
///   一起不再需要。
class ProactiveMemory {
public:
    using ClockFn = std::function<double()>;

    static constexpr int kMaxEntries = 20;

    explicit ProactiveMemory(const QString &path, ClockFn clock = {},
                             int maxEntries = kMaxEntries);

    /// 读当前列表（降级口径：读失败按空列表返回，纯展示用）。
    QList<MemoryEntry> load() const;

    /// 最近一条；std::nullopt = 读不到（与「没有记忆」区分）。
    std::optional<MemoryEntry> latestStrict() const;

    /// 记录一条（读失败则放弃本次修改——把「读不到」当「没有」写下去会
    /// 整体覆写旧记忆）。返回是否真的落盘。
    bool record(const QString &process, const QString &activity);

    /// 清空（删除文件）。文件本来不存在 = 目标状态达成 → true。
    bool clear();

    QString path() const { return m_path; }

private:
    QString m_path;
    ClockFn m_clock;
    int m_maxEntries;
};

}  // namespace proactive
}  // namespace pet
