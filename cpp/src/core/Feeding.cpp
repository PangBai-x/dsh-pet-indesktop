// 文件投喂（M4-T10-5，移植自旧 Python `pet/file_interpret/eater.py` 纯函数段）。
// 口径：统计 JSON 同格式同路径（file_eaten_stats.json）、扫描预算（20000 文件 +
// 2s 墙钟，逐目录查钟，触预算即停）、吃动画选择（优先 → 关键词 → 随机兜底）、
// 气泡文案与字节格式化（B/KB/MB/GB）与 Python 版逐字一致。

#include "core/Feeding.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRandomGenerator>
#include <QSaveFile>

namespace pet::feeding {
namespace {

const QString kStatsFileName = QStringLiteral("file_eaten_stats.json");

void measurePath(const QString &path, ScanBudget &budget, MeasureResult &out) {
    if (budget.truncated)
        return;
    const QFileInfo info(path);
    if (!info.exists())
        return;
    if (info.isFile()) {
        if (!budget.account())
            return;
        ++out.files;
        out.bytes += info.size();
        return;
    }
    if (!info.isDir())
        return;
    ++out.folders;
    if (!budget.accountDir())
        return;
    QDir dir(path);
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : entries) {
        measurePath(entry.absoluteFilePath(), budget, out);
        if (budget.truncated)
            return;
    }
}

QJsonObject statsToJson(const FeedStats &stats, const QJsonArray &history) {
    QJsonObject obj;
    obj.insert(QStringLiteral("feed_count"), static_cast<double>(stats.feedCount));
    obj.insert(QStringLiteral("file_count"), static_cast<double>(stats.fileCount));
    obj.insert(QStringLiteral("folder_count"), static_cast<double>(stats.folderCount));
    obj.insert(QStringLiteral("item_count"), static_cast<double>(stats.itemCount));
    obj.insert(QStringLiteral("total_bytes"), static_cast<double>(stats.totalBytes));
    obj.insert(QStringLiteral("history"), history);
    return obj;
}

}  // namespace

ScanBudget::ScanBudget(int limit, qint64 budgetMs)
    : fileLimit(qMax(0, limit)), timeBudgetMs(qMax<qint64>(0, budgetMs)) {
    clock.start();
}

bool ScanBudget::account() {
    if (truncated)
        return false;
    if (files >= fileLimit) {
        truncated = true;
        return false;
    }
    if (clock.elapsed() >= timeBudgetMs) {
        truncated = true;
        return false;
    }
    ++files;
    return true;
}

bool ScanBudget::accountDir() {
    if (truncated)
        return false;
    if (clock.elapsed() >= timeBudgetMs) {
        truncated = true;
        return false;
    }
    return true;
}

MeasureResult measurePaths(const QStringList &paths) {
    MeasureResult out;
    ScanBudget budget;
    for (const QString &raw : paths) {
        measurePath(raw, budget, out);
        if (budget.truncated)
            break;
    }
    out.truncated = budget.truncated;
    out.scanned = budget.files;
    return out;
}

QString pickEatingAnimation(const QStringList &actNames) {
    if (actNames.isEmpty())
        return {};
    for (const QString &preferred : kPreferredEatAnimations) {
        if (actNames.contains(preferred))
            return preferred;
    }
    QStringList candidates;
    for (const QString &name : actNames) {
        for (const QString &keyword : kEatingKeywords) {
            if (name.contains(keyword)) {
                candidates.append(name);
                break;
            }
        }
    }
    if (!candidates.isEmpty())
        return candidates.at(QRandomGenerator::global()->bounded(candidates.size()));
    return actNames.at(QRandomGenerator::global()->bounded(actNames.size()));
}

QString formatBytes(qint64 size) {
    const double value = static_cast<double>(qMax<qint64>(0, size));
    if (value < 1024.0)
        return QStringLiteral("%1 B").arg(qRound64(value));
    if (value < 1024.0 * 1024.0)
        return QStringLiteral("%1 KB").arg(value / 1024.0, 0, 'f', 1);
    if (value < 1024.0 * 1024.0 * 1024.0)
        return QStringLiteral("%1 MB").arg(value / (1024.0 * 1024.0), 0, 'f', 1);
    return QStringLiteral("%1 GB").arg(value / (1024.0 * 1024.0 * 1024.0), 0, 'f', 1);
}

QString feedingBubbleText(const MeasureResult &result, const FeedStats &stats) {
    QString batch;
    if (result.files && result.folders)
        batch = QStringLiteral("%1 个文件、%2 个文件夹").arg(result.files).arg(result.folders);
    else if (result.files)
        batch = QStringLiteral("%1 个文件").arg(result.files);
    else if (result.folders)
        batch = QStringLiteral("%1 个文件夹").arg(result.folders);
    else
        batch = QStringLiteral("空气");
    QString text =
        QStringLiteral("啊呜～吃掉 %1（%2），累计吃掉 %3 个文件、%4 个文件夹，共 %5！")
            .arg(batch, formatBytes(result.bytes))
            .arg(stats.fileCount)
            .arg(stats.folderCount)
            .arg(formatBytes(stats.totalBytes));
    if (result.truncated)
        text += QStringLiteral("（目录过大，只统计了前 %1 项）").arg(result.scanned);
    return text;
}

QString feedingBubbleSubtitle() {
    return QStringLiteral("放心，只是做个样子，文件没有删除或移动哦");
}

FeedStats loadStats(const QString &dataDir) {
    FeedStats stats;
    QFile file(QDir(dataDir).filePath(kStatsFileName));
    if (!file.exists())
        return stats;
    if (!file.open(QIODevice::ReadOnly))
        return stats;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return stats;
    const QJsonObject obj = doc.object();
    stats.feedCount = static_cast<qint64>(obj.value(QStringLiteral("feed_count")).toDouble());
    stats.fileCount = static_cast<qint64>(obj.value(QStringLiteral("file_count")).toDouble());
    stats.folderCount = static_cast<qint64>(obj.value(QStringLiteral("folder_count")).toDouble());
    stats.itemCount = static_cast<qint64>(obj.value(QStringLiteral("item_count")).toDouble());
    stats.totalBytes = static_cast<qint64>(obj.value(QStringLiteral("total_bytes")).toDouble());
    return stats;
}

void recordStats(const QString &dataDir, const MeasureResult &result) {
    // 读旧值（含 history）→ 累加 → history 追加 → 截到上限 → 原子写盘。
    const QString filePath = QDir(dataDir).filePath(kStatsFileName);
    QJsonArray history;
    FeedStats stats;
    QFile file(filePath);
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
        stats.feedCount = static_cast<qint64>(obj.value(QStringLiteral("feed_count")).toDouble());
        stats.fileCount = static_cast<qint64>(obj.value(QStringLiteral("file_count")).toDouble());
        stats.folderCount =
            static_cast<qint64>(obj.value(QStringLiteral("folder_count")).toDouble());
        stats.itemCount = static_cast<qint64>(obj.value(QStringLiteral("item_count")).toDouble());
        stats.totalBytes =
            static_cast<qint64>(obj.value(QStringLiteral("total_bytes")).toDouble());
        history = obj.value(QStringLiteral("history")).toArray();
    }
    const int files = qMax(0, result.files);
    const int folders = qMax(0, result.folders);
    const qint64 bytes = qMax<qint64>(0, result.bytes);
    stats.feedCount += 1;
    stats.fileCount += files;
    stats.folderCount += folders;
    stats.itemCount += files + folders;
    stats.totalBytes += bytes;
    QJsonObject entry;
    entry.insert(QStringLiteral("time"),
                 QDateTime::currentDateTime().toString(Qt::ISODate));
    entry.insert(QStringLiteral("files"), files);
    entry.insert(QStringLiteral("folders"), folders);
    entry.insert(QStringLiteral("bytes"), static_cast<double>(bytes));
    history.append(entry);
    while (history.size() > kStatsHistoryLimit)
        history.removeFirst();

    QDir().mkpath(dataDir);
    QSaveFile out(filePath);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(statsToJson(stats, history)).toJson(QJsonDocument::Compact));
    out.commit();
}

}  // namespace pet::feeding
