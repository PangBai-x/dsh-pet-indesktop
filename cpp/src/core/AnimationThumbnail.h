#pragma once

#include <QSet>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QString>
#include <QVector>
#include <QWaitCondition>

namespace pet::animthumb {

/// 代表帧位置（旧版 animation_thumbnail.REPRESENTATIVE_FRACTION = 0.62）：
/// 取中后段而非几乎相同的开场帧，避免缩略图看起来都一个样。
constexpr double kRepresentativeFraction = 0.62;
constexpr int kThumbnailMaxSide = 128;
constexpr int kMemoryCacheLimit = 128;
constexpr int kDiskCacheLimit = 256;
constexpr int kMaxConcurrentDecodes = 2;

/// 代表帧序号（0 基，clamp 到 [0, count-1]）。
int representativeFrameIndex(int frameCount,
                             double fraction = kRepresentativeFraction);

/// 把任意来源的代表帧收进 128px 缩略图（保持比例、平滑缩放；已 ≤128 原样返回）。
QImage toThumbnail(const QImage &frame);

/// 缩略图缓存键 = (绝对路径, mtime 毫秒, 字节数)，素材被覆盖后不会命中旧图。
struct Key {
    QString path;
    qint64 mtimeMs = 0;
    qint64 size = 0;
    bool valid() const { return !path.isEmpty(); }
    /// 磁盘缓存文件名用的 sha1 摘要（含路径与文件版本）。
    QString digest() const;
};
Key makeKey(const QString &path);

/// 同步解码一个动画的代表帧（webm 走 media::WebmClip 保留 alpha；gif 走
/// QImageReader；其它格式回退 QImageReader）。失败返回空 QImage。
/// 应由工作线程调用：FFmpeg 上下文只能在创建它的线程里使用。
QImage decodeRepresentativeFrame(const QString &path,
                                 double fraction = kRepresentativeFraction);

/// 线程安全缩略图缓存：内存 LRU 128 + 磁盘 LRU 256（<temp>/dsh-pet-thumbs）。
/// 同键并发只解码一次；磁盘命中回填内存；返回 QImage 均为 128px 缩略图。
class ThumbnailCache {
public:
    static ThumbnailCache &instance();

    /// 仅查内存/磁盘缓存，不解码；未命中返回空图（GUI 线程可直接调用）。
    QImage find(const QString &path);
    /// 查缓存，未命中则同步解码并写入内存/磁盘缓存（应在工作线程调用）。
    QImage load(const QString &path);
    /// 清空内存缓存并删除磁盘缓存文件（角色包更新/测试用）。
    void clear();

private:
    ThumbnailCache() = default;
    ~ThumbnailCache();
    QImage diskImage(const Key &key) const;
    void writeDisk(const Key &key, const QImage &image);
    void trimDisk();

    mutable QMutex m_mutex;
    QMutex m_diskMutex;
    QHash<QString, QImage> m_memory;  ///< digest → 128px 缩略图
    QVector<QString> m_order;         ///< 内存 LRU 顺序（老 → 新）
    QSet<QString> m_diskChecked;      ///< 查过磁盘的 digest（避免重复 stat）
    QHash<QString, QWaitCondition *> m_inflight;  ///< digest → 同键解码等待条件
    QVector<QWaitCondition *> m_retiredConds;  ///< 已唤醒但仍可能有等待者的条件，析构时统一释放
};

}  // namespace pet::animthumb
