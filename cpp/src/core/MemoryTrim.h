#pragma once

#include <QList>
#include <QObject>
#include <QSet>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

class QThread;

namespace pet {

/// 回收其它进程的工作集（M4-T19，移植旧版 `pet/memory_trim.py`，issue #210 菜单
/// 动作「回收内存」，Windows 专属）。
///
/// `EmptyWorkingSet` 把某进程已不用的物理页交还系统（之后按需回读）。对**别的**
/// 进程做能立刻腾内存，代价是被清进程下次访问要付一次缺页——所以全部过滤逻辑
/// 只服务一句话：**绝不抖正在被人用的东西**。
///
/// 安全红线（本模块内部守住，不依赖调用方）：
/// 1. 自己（`ownPid`）永远不碰（连 `OpenProcess` 都不做）；
/// 2. 当前前台进程默认不碰（`skipForeground`，默认 true）；
/// 3. 自己的子进程不碰（解码子进程被抖 = 掉帧）；
/// 4. 系统关键进程不碰（`isCriticalProcessName`）；读不出映像名的按关键处理；
/// 5. 每个成功打开的句柄都在收尾关闭（成功/失败/跳过路径一致）；
/// 6. 权限不足安静跳过并计入失败数，不抛异常、不打断整轮。
///
/// 纯编排层零平台依赖：`trimWorkingSets(TrimApi&, ...)` 可由单测替身驱动；真机
/// 入口由 `platform/win/MemoryTrim.cpp` 提供 `createPlatformTrimApi()`，非 Windows
/// 返回 `supported()==false` 的桩（菜单整条不显示）。

constexpr double kMemoryTrimDefaultMinSizeMb = 50.0;
constexpr double kMemoryTrimMinSizeMbMax = 8192.0;

/// 平台分派（菜单可用性 / 编排水印共用同一判定）：Windows true，其它 false。
bool memoryTrimSupported();

/// 阈值归一化：脏配置（非数值/NaN/负数/超大）一律夹回 [0, 8192]；NaN 回落 50。
double normalizeMinSizeMb(double value);

/// 系统关键进程跳过名单（按可执行名比对：trim、casefold、去 `.exe`）。
/// 含内核伪进程 / 会话安全服务 / 桌面合成器 / 字体宿主 / Defender 引擎；
/// `svchost` 刻意不在名单里（清它只付一次缺页，跳过等于放弃可观回收量）。
bool isCriticalProcessName(const QString &name);

enum class TrimAction { Trim, Skip };
enum class TrimReason {
    Ok,
    Self,
    Foreground,
    OwnChild,
    SystemCritical,
    TooSmall,
    OpenFailed,
    QueryFailed,
    NameFailed,
    TrimFailed,
};

/// 旧版 reason 字符串（日志/测试对照用）：self / foreground / own-child /
/// system-critical / too-small / ok / open-failed / query-failed / name-failed /
/// trim-failed。
QString trimReasonKey(TrimReason reason);

struct ProcessInfo {
    int pid = 0;
    QString name;
    qint64 workingSetBytes = 0;
    bool isOwnChild = false;
};

struct TrimDecision {
    int pid = 0;
    QString name;
    qint64 workingSetBytes = 0;
    TrimAction action = TrimAction::Skip;
    TrimReason reason = TrimReason::Ok;
};

struct TrimReport {
    QList<TrimDecision> trimmed;
    QList<TrimDecision> skipped;
    QList<TrimDecision> failed;
    bool supported = true;
    QString error;

    int trimmedCount() const { return int(trimmed.size()); }
    int skippedCount() const { return int(skipped.size()); }
    int failedCount() const { return int(failed.size()); }
    /// 气泡文案（口径固定，逐字对齐旧版 TrimReport.text）。
    QString text() const;
};

/// 过滤真值表（顺序即优先级：安全类判定永远先于「够不够大」）：
/// 自己 → pid≤4 内核伪进程 → 自己的子进程 → 前台（按开关）→ 关键名单 →
/// 读不出名字 → 工作集小于阈值 → 可回收。名字为空归安全类（认不出按关键处理）。
TrimDecision decideTarget(const ProcessInfo &entry, int ownPid,
                          std::optional<int> foregroundPid, double minSizeMb,
                          bool skipForeground);

/// 平台进程操作薄封装（单测用替身实现；真机实现见 platform/win）。
struct TrimApi {
    virtual ~TrimApi() = default;
    virtual bool supported() const { return true; }
    virtual QList<int> listPids() = 0;
    /// 返回进程句柄；0 = 打开失败（权限不足等）。
    virtual quintptr openProcess(int pid) = 0;
    /// 关闭句柄（0 / 无效句柄静默跳过）。
    virtual void closeHandle(quintptr handle) = 0;
    /// 可执行文件名（basename，不含路径）；失败返回空串。
    virtual QString imageName(quintptr handle) = 0;
    /// 工作集字节数；读不到返回 -1（不是 0——0 会被当「小于阈值」掩盖失败）。
    virtual qint64 workingSetBytes(quintptr handle) = 0;
    virtual bool emptyWorkingSet(quintptr handle) = 0;
    /// 当前前台窗口归属 pid；无前台返回 nullopt。
    virtual std::optional<int> foregroundPid() = 0;
    /// 自己进程的全部后代 pid（供「不抖解码子进程」用）。
    virtual QSet<int> ownChildPids(int ownPid) = 0;
};

/// 枚举 → 过滤 → OpenProcess → EmptyWorkingSet → 统计（纯编排）。
/// `foregroundPid` 省略（nullopt 且 queryForeground=true）时向 api 查询当前前台。
TrimReport trimWorkingSets(TrimApi &api, int ownPid, double minSizeMb,
                           bool skipForeground, bool queryForeground = true);
/// 显式指定前台 pid 的版本（测试真值表/无前台用；仍从 api 取进程列表与子进程）。
TrimReport trimWorkingSetsWithForeground(TrimApi &api, int ownPid,
                                         std::optional<int> foregroundPid,
                                         double minSizeMb, bool skipForeground);

/// 后台回收服务：菜单点击路径立刻返回（枚举几百进程 + 逐个 OpenProcess 不能
/// 在 GUI 线程跑），worker 线程跑完经队列信号把结果送回 GUI 线程。
/// 异常一律转成 `error` 报告（漏出去就是「点了没反应」）。
class MemoryTrimService : public QObject {
    Q_OBJECT

public:
    using ApiFactory = std::function<std::unique_ptr<TrimApi>()>;

    explicit MemoryTrimService(QObject *parent = nullptr);
    MemoryTrimService(ApiFactory factory, QObject *parent = nullptr);
    ~MemoryTrimService() override;

    /// 启动一轮后台回收；完成后发 `reportReady(text)` 与 `trimFinished()`。
    void trigger(double minSizeMb, bool skipForeground);

signals:
    void reportReady(const QString &text);
    void trimFinished();

private:
    ApiFactory m_factory;
    QList<QThread *> m_threads;
};

}  // namespace pet
