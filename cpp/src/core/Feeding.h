#pragma once

#include <QString>
#include <QStringList>

class QJsonObject;

namespace pet::feeding {

/// 文件投喂（M4-T10-5，移植自旧 Python `pet/file_interpret/eater.py` 两条投喂链
/// 共用的纯函数段）。文件保持不动——投喂只是做个样子。
///
/// - 统计：`<dataDir>/file_eaten_stats.json`，同格式同路径（feed_count /
///   file_count / folder_count / item_count / total_bytes / history 上限 50）；
/// - 测量：带预算扫描（文件数上限 20000 + 墙钟 2 秒，逐目录查钟），触预算即停、
///   截断如实标记——大目录/网络盘不再冻住 GUI 线程；
/// - 吃动画：优先「吃Token / 大口吃零食 / 偷吃零食被抓住」→ 关键词（吃/eat/啃）
///   → 随机动作兜底；
/// - 气泡文案：`feedingBubbleText`（截断时按真实口径追加提示）。

inline constexpr int kStatsHistoryLimit = 50;
inline constexpr int kScanFileLimit = 20000;
inline constexpr qint64 kScanTimeBudgetMs = 2000;
inline const QString kEatingKeywords[] = {
    QStringLiteral("吃"), QStringLiteral("eat"), QStringLiteral("啃")};
inline const QString kPreferredEatAnimations[] = {QStringLiteral("吃Token"),
                                                  QStringLiteral("大口吃零食"),
                                                  QStringLiteral("偷吃零食被抓住")};

struct MeasureResult {
    int files = 0;      ///< 文件数
    int folders = 0;    ///< 文件夹数
    qint64 bytes = 0;   ///< 字节数
    bool truncated = false;  ///< 触预算截断
    int scanned = 0;    ///< 已统计的文件数（截断提示口径）
};

struct FeedStats {
    qint64 feedCount = 0;
    qint64 fileCount = 0;
    qint64 folderCount = 0;
    qint64 itemCount = 0;
    qint64 totalBytes = 0;
};

/// 批量测量（两条投喂链唯一入口）：文件数 / 文件夹数 / 字节数 / 是否截断 / 已统计文件数。
MeasureResult measurePaths(const QStringList &paths);

/// 从随机动作池名字里选吃相关动画；池为空返回空串。
QString pickEatingAnimation(const QStringList &actNames);

/// 字节人类可读（B / KB / MB / GB，同 Python format_bytes 口径）。
QString formatBytes(qint64 size);

/// 投喂气泡主文案（截断时按真实口径追加提示）。
QString feedingBubbleText(const MeasureResult &result, const FeedStats &stats);

/// 投喂气泡副标题（两条投喂链共用）。
QString feedingBubbleSubtitle();

/// 读统计（文件缺失/损坏返回默认值，显式日志口径由调用方处理）。
FeedStats loadStats(const QString &dataDir);

/// 记一笔投喂（累加 + history 追加一条并截到上限）并原子写盘。
void recordStats(const QString &dataDir, const MeasureResult &result);

}  // namespace pet::feeding
