#include "core/AnimationThumbnail.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QWaitCondition>
#include <QtMath>

#include <algorithm>

#include "core/WebmClip.h"

namespace pet::animthumb {

namespace {
const QString &diskCacheDir() {
    static const QString dir = QDir(QStandardPaths::writableLocation(
                                        QStandardPaths::TempLocation))
                                   .filePath(QStringLiteral("dsh-pet-thumbs"));
    return dir;
}
}  // namespace

int representativeFrameIndex(int frameCount, double fraction) {
    const int count = qMax(1, frameCount);
    const double f = qBound(0.0, fraction, 1.0);
    return qBound(0, static_cast<int>((count - 1) * f), count - 1);
}

QImage toThumbnail(const QImage &frame) {
    if (frame.isNull() || qMax(frame.width(), frame.height()) <= kThumbnailMaxSide)
        return frame;
    return frame.scaled(kThumbnailMaxSide, kThumbnailMaxSide,
                        Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

Key makeKey(const QString &path) {
    Key key;
    if (path.trimmed().isEmpty())
        return key;
    const QFileInfo info(path);
    if (!info.isFile())
        return key;
    key.path = QDir::cleanPath(info.absoluteFilePath());
    key.mtimeMs = info.lastModified().toMSecsSinceEpoch();
    key.size = info.size();
    return key;
}

QString Key::digest() const {
    const QString raw = QStringLiteral("%1|%2|%3")
                            .arg(path).arg(mtimeMs).arg(size);
    return QString::fromLatin1(QCryptographicHash::hash(raw.toUtf8(),
                                                        QCryptographicHash::Sha1).toHex());
}

QImage decodeRepresentativeFrame(const QString &path, double fraction) {
    const QFileInfo info(path);
    if (!info.isFile())
        return QImage();
    if (info.suffix().compare(QLatin1String("webm"), Qt::CaseInsensitive) == 0) {
        media::WebmClip clip;
        QString error;
        if (!clip.open(path, &error))
            return QImage();
        const int frameCount =
            qMax(1, qRound(clip.info().fps * qMax(0.0, clip.info().durationSeconds)));
        const int target = representativeFrameIndex(frameCount, fraction);
        QImage frame;
        for (int i = 0; i <= target; ++i) {
            if (!clip.decodeNext(&frame))
                return QImage();
        }
        return frame;
    }
    QImageReader reader(path);
    const int count = qMax(1, reader.imageCount());
    const int target = representativeFrameIndex(count, fraction);
    if (target > 0 && !reader.jumpToImage(target)) {
        QImageReader fallback(path);
        QImage frame;
        for (int i = 0; i <= target; ++i) {
            frame = fallback.read();
            if (frame.isNull())
                return QImage();
        }
        return frame;
    }
    return reader.read();
}

ThumbnailCache::~ThumbnailCache() {
    for (QWaitCondition *cond : m_retiredConds)
        delete cond;
}

ThumbnailCache &ThumbnailCache::instance() {
    static ThumbnailCache cache;
    return cache;
}

QImage ThumbnailCache::diskImage(const Key &key) const {
    const QImage raw(QDir(diskCacheDir()).filePath(key.digest() + QStringLiteral(".png")));
    return toThumbnail(raw);
}

void ThumbnailCache::writeDisk(const Key &key, const QImage &image) {
    QMutexLocker lock(&m_diskMutex);
    QDir dir(diskCacheDir());
    if (!dir.exists() && !dir.mkpath(QStringLiteral(".")))
        return;
    const QString target = dir.filePath(key.digest() + QStringLiteral(".png"));
    const QString tmp = dir.filePath(QStringLiteral(".%1.%2.tmp")
                                         .arg(key.digest())
                                         .arg(QCoreApplication::applicationPid()));
    QFile file(tmp);
    if (!file.open(QIODevice::WriteOnly) || !image.save(&file, "PNG")) {
        file.remove();
        return;
    }
    file.close();
    QFile::remove(target);
    if (!QFile::rename(tmp, target))
        QFile::remove(tmp);
    trimDisk();
}

void ThumbnailCache::trimDisk() {
    QDir dir(diskCacheDir());
    const QStringList entries = dir.entryList({QStringLiteral("*.png")}, QDir::Files);
    if (entries.size() <= kDiskCacheLimit)
        return;
    QVector<QPair<qint64, QString>> files;
    files.reserve(entries.size());
    for (const QString &name : entries) {
        const QFileInfo info(dir.filePath(name));
        files.append({info.lastModified().toMSecsSinceEpoch(), info.absoluteFilePath()});
    }
    std::sort(files.begin(), files.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    const int drop = files.size() - kDiskCacheLimit;
    for (int i = 0; i < drop; ++i)
        QFile::remove(files.at(i).second);
}

void ThumbnailCache::clear() {
    {
        QMutexLocker lock(&m_mutex);
        m_memory.clear();
        m_order.clear();
        m_diskChecked.clear();
    }
    QMutexLocker lock(&m_diskMutex);
    QDir dir(diskCacheDir());
    for (const QString &name : dir.entryList({QStringLiteral("*.png")}, QDir::Files))
        QFile::remove(dir.filePath(name));
}

QImage ThumbnailCache::find(const QString &path) {
    const Key key = makeKey(path);
    if (!key.valid())
        return QImage();
    const QString digest = key.digest();
    QMutexLocker lock(&m_mutex);
    if (m_memory.contains(digest))
        return m_memory.value(digest);
    if (!m_diskChecked.contains(digest)) {
        m_diskChecked.insert(digest);
        const QImage disk = diskImage(key);
        if (!disk.isNull()) {
            if (m_memory.size() >= kMemoryCacheLimit && !m_order.isEmpty())
                m_memory.remove(m_order.takeFirst());
            m_memory.insert(digest, disk);
            m_order.append(digest);
            return disk;
        }
    }
    return QImage();
}

QImage ThumbnailCache::load(const QString &path) {
    const Key key = makeKey(path);
    if (!key.valid())
        return QImage();
    const QString digest = key.digest();
    QWaitCondition *cond = nullptr;
    {
        QMutexLocker lock(&m_mutex);
        if (m_memory.contains(digest))
            return m_memory.value(digest);
        if (!m_diskChecked.contains(digest)) {
            m_diskChecked.insert(digest);
            const QImage disk = diskImage(key);
            if (!disk.isNull()) {
                if (m_memory.size() >= kMemoryCacheLimit && !m_order.isEmpty())
                    m_memory.remove(m_order.takeFirst());
                m_memory.insert(digest, disk);
                m_order.append(digest);
                return disk;
            }
        }
        if (m_inflight.contains(digest)) {
            cond = m_inflight.value(digest);
            while (m_inflight.contains(digest))
                cond->wait(&m_mutex);
            return m_memory.value(digest, QImage());
        }
        cond = new QWaitCondition();
        m_inflight.insert(digest, cond);
    }
    QImage image;
    try {
        image = toThumbnail(decodeRepresentativeFrame(path));
    } catch (...) {
        image = QImage();
    }
    {
        QMutexLocker lock(&m_mutex);
        if (!image.isNull()) {
            if (m_memory.size() >= kMemoryCacheLimit && !m_order.isEmpty())
                m_memory.remove(m_order.takeFirst());
            m_memory.insert(digest, image);
            m_order.removeAll(digest);
            m_order.append(digest);
        }
        m_inflight.remove(digest);
        m_retiredConds.append(cond);
        cond->wakeAll();
    }
    if (!image.isNull())
        writeDisk(key, image);
    return image;
}

}  // namespace pet::animthumb
