// 首帧 LRU 缓存（R37）：移植旧版 first_frame_cache_max_mb / experimental_shared_decode
// / predictive_prewarm 的进程内共享解码口径。
#include "core/MediaCache.h"

#include "core/ClipPlayer.h"

#include <QHash>
#include <QList>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>

namespace pet::mediacache {

namespace {

struct Entry {
    QImage frame;
    media::ClipInfo info;
    qint64 bytes = 0;
};

QMutex g_mutex;
QHash<QString, Entry> g_cache;
QList<QString> g_lru;  // .front() = 最近使用
qint64 g_bytes = 0;
int g_maxMb = 8;
bool g_sharedDecode = true;

qint64 maxBytesLocked() {
    return static_cast<qint64>(g_maxMb) * 1024LL * 1024LL;
}

void evictLocked() {
    const qint64 budget = maxBytesLocked();
    while (g_bytes > budget && !g_lru.isEmpty()) {
        const QString key = g_lru.takeLast();
        auto it = g_cache.find(key);
        if (it != g_cache.end()) {
            g_bytes -= it->bytes;
            g_cache.erase(it);
        }
    }
}

}  // namespace

void configure(bool sharedDecode, int maxMb) {
    QMutexLocker locker(&g_mutex);
    g_sharedDecode = sharedDecode;
    g_maxMb = qBound(4, maxMb, 64);
    if (!g_sharedDecode) {
        g_cache.clear();
        g_lru.clear();
        g_bytes = 0;
    } else {
        evictLocked();
    }
}

bool sharedDecodeEnabled() {
    QMutexLocker locker(&g_mutex);
    return g_sharedDecode;
}

int maxMb() {
    QMutexLocker locker(&g_mutex);
    return g_maxMb;
}

int frameCount() {
    QMutexLocker locker(&g_mutex);
    return g_cache.size();
}

qint64 bytesUsed() {
    QMutexLocker locker(&g_mutex);
    return g_bytes;
}

void clear() {
    QMutexLocker locker(&g_mutex);
    g_cache.clear();
    g_lru.clear();
    g_bytes = 0;
}

QImage firstFrame(const QString &path, media::ClipInfo *info, QString *error) {
    {
        QMutexLocker locker(&g_mutex);
        if (g_sharedDecode) {
            auto it = g_cache.find(path);
            if (it != g_cache.end()) {
                g_lru.removeAll(path);
                g_lru.prepend(path);
                if (info != nullptr)
                    *info = it->info;
                return it->frame;
            }
        }
    }
    media::ClipInfo probed;
    QImage frame;
    if (!ClipPlayer::probe(path, &probed, &frame, error))
        return QImage();
    if (info != nullptr)
        *info = probed;
    {
        QMutexLocker locker(&g_mutex);
        if (g_sharedDecode && !frame.isNull() && frame.sizeInBytes() <= maxBytesLocked()) {
            Entry entry{frame, probed, frame.sizeInBytes()};
            g_lru.removeAll(path);
            g_lru.prepend(path);
            g_bytes -= g_cache.value(path).bytes;
            g_cache.insert(path, entry);
            g_bytes += entry.bytes;
            evictLocked();
        }
    }
    return frame;
}

void prewarm(const QStringList &paths) {
    for (const QString &path : paths) {
        if (path.isEmpty())
            continue;
        firstFrame(path);
    }
}

}  // namespace pet::mediacache
