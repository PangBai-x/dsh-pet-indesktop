// 回收内存（M4-T19，移植自旧 Python pet/memory_trim.py 与
// context_menus/shared.py 的 trigger_memory_trim 气泡桥）。
#include "core/MemoryTrim.h"

#include "platform/MemoryTrim.h"

#include <QCoreApplication>
#include <QDebug>
#include <QThread>
#include <QtGlobal>

#include <cmath>
#include <exception>
#include <utility>

namespace pet {

bool memoryTrimSupported() {
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

double normalizeMinSizeMb(double value) {
    if (!std::isfinite(value))
        return kMemoryTrimDefaultMinSizeMb;
    return qBound(0.0, value, kMemoryTrimMinSizeMbMax);
}

bool isCriticalProcessName(const QString &name) {
    QString key = name.trimmed().toLower();
    if (key.endsWith(QLatin1String(".exe")))
        key.chop(4);
    static const QSet<QString> critical = {
        // 内核态伪进程：没有真实工作集，OpenProcess 无意义或直接失败
        QStringLiteral("system"),
        QStringLiteral("idle"),
        QStringLiteral("registry"),
        QStringLiteral("memory compression"),
        QStringLiteral("secure system"),
        // 会话/安全/登录/服务控制关键进程：抖动会波及全系统
        QStringLiteral("smss"),
        QStringLiteral("csrss"),
        QStringLiteral("wininit"),
        QStringLiteral("services"),
        QStringLiteral("lsass"),
        QStringLiteral("winlogon"),
        // 桌面合成器：抖它 = 整个桌面（含桌宠自己）重绘卡顿
        QStringLiteral("dwm"),
        // 字体宿主：清空后每个新字形都要重读字库
        QStringLiteral("fontdrvhost"),
        // Defender 引擎：清掉的工作集会被立刻重扫驻留
        QStringLiteral("msmpeng"),
        QStringLiteral("nissrv"),
    };
    return critical.contains(key);
}

QString trimReasonKey(TrimReason reason) {
    switch (reason) {
    case TrimReason::Ok:
        return QStringLiteral("ok");
    case TrimReason::Self:
        return QStringLiteral("self");
    case TrimReason::Foreground:
        return QStringLiteral("foreground");
    case TrimReason::OwnChild:
        return QStringLiteral("own-child");
    case TrimReason::SystemCritical:
        return QStringLiteral("system-critical");
    case TrimReason::TooSmall:
        return QStringLiteral("too-small");
    case TrimReason::OpenFailed:
        return QStringLiteral("open-failed");
    case TrimReason::QueryFailed:
        return QStringLiteral("query-failed");
    case TrimReason::NameFailed:
        return QStringLiteral("name-failed");
    case TrimReason::TrimFailed:
        return QStringLiteral("trim-failed");
    }
    return QString();
}

QString TrimReport::text() const {
    if (!supported)
        return QStringLiteral("回收内存只支持 Windows 系统");
    if (!error.isEmpty())
        return QStringLiteral("回收内存失败：%1").arg(error);
    return QStringLiteral("已回收：%1 个进程，跳过 %2，无权限 %3")
        .arg(trimmedCount())
        .arg(skippedCount())
        .arg(failedCount());
}

TrimDecision decideTarget(const ProcessInfo &entry, int ownPid,
                          std::optional<int> foregroundPid, double minSizeMb,
                          bool skipForeground) {
    auto skip = [&entry](TrimReason reason) {
        TrimDecision decision;
        decision.pid = entry.pid;
        decision.name = entry.name;
        decision.workingSetBytes = entry.workingSetBytes;
        decision.action = TrimAction::Skip;
        decision.reason = reason;
        return decision;
    };
    if (entry.pid == ownPid)
        return skip(TrimReason::Self);
    if (entry.pid <= 4)  // 0=Idle、4=System：内核伪进程，没有可回收的工作集
        return skip(TrimReason::SystemCritical);
    if (entry.isOwnChild)
        return skip(TrimReason::OwnChild);
    if (skipForeground && foregroundPid.has_value() && entry.pid == *foregroundPid)
        return skip(TrimReason::Foreground);
    if (isCriticalProcessName(entry.name))
        return skip(TrimReason::SystemCritical);
    if (entry.name.trimmed().isEmpty()) {
        // 名字读不出来：关键名单比对不了，读不出名字的多是受保护/系统进程 → 按关键保护。
        return skip(TrimReason::NameFailed);
    }
    if (double(entry.workingSetBytes) <
        normalizeMinSizeMb(minSizeMb) * 1024.0 * 1024.0)
        return skip(TrimReason::TooSmall);
    TrimDecision decision;
    decision.pid = entry.pid;
    decision.name = entry.name;
    decision.workingSetBytes = entry.workingSetBytes;
    decision.action = TrimAction::Trim;
    decision.reason = TrimReason::Ok;
    return decision;
}

namespace {

/// 句柄收尾守卫：成功打开后无论成功/失败/跳过（乃至替身抛异常）都关一次。
struct HandleGuard {
    TrimApi &api;
    quintptr handle;
    ~HandleGuard() {
        if (handle != 0)
            api.closeHandle(handle);
    }
};

TrimReport runTrim(TrimApi &api, int ownPid, std::optional<int> foreground,
                   double minSizeMb, bool skipForeground) {
    if (!api.supported()) {
        TrimReport report;
        report.supported = false;
        return report;
    }
    QSet<int> children;
    try {
        children = api.ownChildPids(ownPid);
    } catch (...) {
        children.clear();  // 快照失败只少一层额外保护
    }

    QList<TrimDecision> trimmed;
    QList<TrimDecision> skipped;
    QList<TrimDecision> failed;

    for (int pid : api.listPids()) {
        if (pid == ownPid) {
            // 自己：连 OpenProcess 都不做（比「打开后不调」更硬的保证）。
            TrimDecision decision;
            decision.pid = pid;
            decision.action = TrimAction::Skip;
            decision.reason = TrimReason::Self;
            skipped.append(decision);
            continue;
        }
        if (pid <= 4) {
            // 内核伪进程：工作集概念不成立，连打开都不做（否则会以「无权限」混进
            // 失败数，掩盖真正的权限问题）。
            TrimDecision decision;
            decision.pid = pid;
            decision.action = TrimAction::Skip;
            decision.reason = TrimReason::SystemCritical;
            skipped.append(decision);
            continue;
        }
        quintptr handle = 0;
        try {
            handle = api.openProcess(pid);
        } catch (...) {
            handle = 0;
        }
        if (handle == 0) {
            // 权限不足（受保护进程 / 其它会话 / 需要提权）：安静跳过，只计数。
            TrimDecision decision;
            decision.pid = pid;
            decision.action = TrimAction::Trim;
            decision.reason = TrimReason::OpenFailed;
            failed.append(decision);
            continue;
        }
        HandleGuard guard{api, handle};
        const QString name = api.imageName(handle);
        const qint64 size = api.workingSetBytes(handle);
        if (size < 0) {
            TrimDecision decision;
            decision.pid = pid;
            decision.name = name;
            decision.workingSetBytes = -1;
            decision.action = TrimAction::Trim;
            decision.reason = TrimReason::QueryFailed;
            failed.append(decision);
            continue;
        }
        ProcessInfo info;
        info.pid = pid;
        info.name = name;
        info.workingSetBytes = size;
        info.isOwnChild = children.contains(pid);
        TrimDecision decision =
            decideTarget(info, ownPid, foreground, minSizeMb, skipForeground);
        if (decision.action == TrimAction::Skip) {
            skipped.append(decision);
            continue;
        }
        bool ok = false;
        try {
            ok = api.emptyWorkingSet(handle);
        } catch (...) {
            ok = false;
        }
        if (ok) {
            trimmed.append(decision);
        } else {
            TrimDecision failedDecision = decision;
            failedDecision.reason = TrimReason::TrimFailed;
            failed.append(failedDecision);
        }
    }

    TrimReport report;
    report.trimmed = trimmed;
    report.skipped = skipped;
    report.failed = failed;
    return report;
}

}  // namespace

TrimReport trimWorkingSets(TrimApi &api, int ownPid, double minSizeMb,
                           bool skipForeground, bool queryForeground) {
    if (!api.supported()) {
        TrimReport report;
        report.supported = false;
        return report;
    }
    std::optional<int> foreground;
    if (queryForeground) {
        try {
            foreground = api.foregroundPid();
        } catch (...) {
            foreground.reset();  // 取前台失败按无前台处理
        }
    }
    return runTrim(api, ownPid, foreground, minSizeMb, skipForeground);
}

TrimReport trimWorkingSetsWithForeground(TrimApi &api, int ownPid,
                                         std::optional<int> foregroundPid,
                                         double minSizeMb, bool skipForeground) {
    return runTrim(api, ownPid, foregroundPid, minSizeMb, skipForeground);
}

MemoryTrimService::MemoryTrimService(QObject *parent) : QObject(parent) {}

MemoryTrimService::MemoryTrimService(ApiFactory factory, QObject *parent)
    : QObject(parent), m_factory(std::move(factory)) {}

MemoryTrimService::~MemoryTrimService() {
    const QList<QThread *> threads = m_threads;
    m_threads.clear();
    for (QThread *thread : threads) {
        if (thread != nullptr && thread->isRunning())
            thread->wait();
    }
}

void MemoryTrimService::trigger(double minSizeMb, bool skipForeground) {
    const ApiFactory factory = m_factory;
    const int ownPid = int(QCoreApplication::applicationPid());
    QThread *thread = QThread::create([this, factory, ownPid, minSizeMb,
                                       skipForeground]() {
        TrimReport report;
        try {
            std::unique_ptr<TrimApi> api =
                factory ? factory() : createPlatformTrimApi();
            if (!api || !api->supported()) {
                report.supported = false;
            } else {
                report = trimWorkingSets(*api, ownPid, minSizeMb, skipForeground);
            }
        } catch (const std::exception &exc) {
            report = TrimReport();
            report.error = QString::fromUtf8(exc.what());
        } catch (...) {
            report = TrimReport();
            report.error = QStringLiteral("未知错误");
        }
        const QString text = report.text();
        QMetaObject::invokeMethod(
            this,
            [this, text]() {
                emit reportReady(text);
                emit trimFinished();
            },
            Qt::QueuedConnection);
    });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this,
            [this, thread]() { m_threads.removeOne(thread); });
    m_threads.append(thread);
    thread->start();
}

}  // namespace pet
