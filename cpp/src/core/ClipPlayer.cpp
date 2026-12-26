#include "core/ClipPlayer.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QTimer>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>

#include "core/FrameSeqClip.h"
#include "core/MediaCache.h"

namespace pet {

namespace {
constexpr int kMaxQueuedFrames = 6;

/// 统一解码后端（M4-T45：webm 文件 / 无损 webp 帧序列目录同接口）。
class ClipDecoder {
public:
    virtual ~ClipDecoder() = default;
    virtual bool open(const QString &path, QString *error) = 0;
    virtual void close() = 0;
    virtual bool decodeNext(QImage *out) = 0;
    virtual bool rewind() = 0;
    virtual const media::ClipInfo &info() const = 0;
};

class WebmDecoder : public ClipDecoder {
public:
    bool open(const QString &path, QString *error) override { return m_clip.open(path, error); }
    void close() override { m_clip.close(); }
    bool decodeNext(QImage *out) override { return m_clip.decodeNext(out); }
    bool rewind() override { return m_clip.rewind(); }
    const media::ClipInfo &info() const override { return m_clip.info(); }
private:
    media::WebmClip m_clip;
};

class FrameSeqDecoder : public ClipDecoder {
public:
    bool open(const QString &path, QString *error) override { return m_clip.open(path, error); }
    void close() override { m_clip.close(); }
    bool decodeNext(QImage *out) override { return m_clip.decodeNext(out); }
    bool rewind() override { return m_clip.rewind(); }
    const media::ClipInfo &info() const override { return m_clip.info(); }
private:
    media::FrameSeqClip m_clip;
};

std::unique_ptr<ClipDecoder> makeDecoder(const QString &path) {
    std::unique_ptr<ClipDecoder> decoder =
        QFileInfo(path).isDir() ? std::unique_ptr<ClipDecoder>(new FrameSeqDecoder())
                                : std::unique_ptr<ClipDecoder>(new WebmDecoder());
    return decoder;
}
}  // namespace

struct ClipPlayer::Shared {
    std::mutex mutex;
    std::condition_variable cv;
    std::deque<QImage> queue;
    bool abort = false;
    bool eof = false;
    bool failed = false;
    bool loop = false;
    int frameLimit = 0;
    QString error;
    QString path;
};

ClipPlayer::ClipPlayer(QObject *parent) : QObject(parent), m_timer(new QTimer(this)) {
    m_timer->setTimerType(Qt::PreciseTimer);
    connect(m_timer, &QTimer::timeout, this, &ClipPlayer::onTick);
}

ClipPlayer::~ClipPlayer() {
    stop();
}

bool ClipPlayer::isPlaying() const {
    return m_worker.joinable();
}

void ClipPlayer::finishWorker() {
    m_timer->stop();
    if (m_worker.joinable()) {
        if (m_state != nullptr) {
            {
                std::lock_guard<std::mutex> lock(m_state->mutex);
                m_state->abort = true;
            }
            m_state->cv.notify_all();
        }
        m_worker.join();
    }
    m_state.reset();
}

void ClipPlayer::stop() {
    finishWorker();
    m_path.clear();
}

bool ClipPlayer::probe(const QString &path, media::ClipInfo *info, QImage *firstFrame,
                       QString *error) {
    auto clip = makeDecoder(path);
    QString err;
    if (!clip->open(path, &err)) {
        if (error != nullptr)
            *error = err;
        return false;
    }
    if (info != nullptr)
        *info = clip->info();
    if (firstFrame != nullptr) {
        QImage frame;
        if (!clip->decodeNext(&frame)) {
            if (error != nullptr)
                *error = QStringLiteral("视频没有可解码的帧：%1").arg(path);
            return false;
        }
        if (info != nullptr)
            *info = clip->info();  // 首帧解码后 hasAlpha 才是权威值
        *firstFrame = frame;
    }
    return true;
}

bool ClipPlayer::playFile(const QString &path, bool loop, int frameLimit, QString *error) {
    stop();
    if (path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("片段路径为空");
        return false;
    }

    // 先在 GUI 线程同步取元信息；共享解码开启时顺便命中/填充首帧缓存并直接起播，
    // 关掉时只探容器（首帧解码留给 worker，minimal 档零额外主线程解码）。
    media::ClipInfo info;
    QString probeError;
    QImage cachedFirst;
    if (mediacache::sharedDecodeEnabled()) {
        cachedFirst = mediacache::firstFrame(path, &info, &probeError);
    } else if (!probe(path, &info, nullptr, &probeError)) {
        cachedFirst = QImage();
    }
    if (!probeError.isEmpty()) {
        if (error != nullptr)
            *error = probeError;
        return false;
    }

    m_path = path;
    m_info = info;
    m_loop = loop;
    m_fps = info.fps > 1.0 && info.fps < 240.0 ? info.fps : 24.0;

    auto state = std::make_shared<Shared>();
    state->path = path;
    state->loop = loop;
    state->frameLimit = frameLimit;
    const bool seeded = !cachedFirst.isNull();
    if (seeded)
        state->queue.push_back(cachedFirst);
    m_state = state;

    m_worker = std::thread([state, seeded]() {
        auto clip = makeDecoder(state->path);
        QString openError;
        bool opened = clip->open(state->path, &openError);
        if (!opened) {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->failed = true;
            state->error = openError;
            state->cv.notify_all();
            return;
        }
        int produced = seeded ? 1 : 0;
        if (seeded) {
            QImage skipped;
            if (!clip->decodeNext(&skipped)) {
                if (state->loop) {
                    if (!clip->rewind()) {
                        clip->close();
                        QString reopenError;
                        if (!clip->open(state->path, &reopenError)) {
                            std::lock_guard<std::mutex> lock(state->mutex);
                            state->failed = true;
                            state->error = reopenError;
                            state->cv.notify_all();
                            return;
                        }
                    }
                } else {
                    // 单帧素材：首帧已由缓存起播，worker 无需再产出。
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->eof = true;
                    state->cv.notify_all();
                    return;
                }
            }
        }
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                if (state->abort)
                    break;
            }
            QImage frame;
            if (!clip->decodeNext(&frame)) {
                bool aborted = false;
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    aborted = state->abort;
                }
                if (aborted)
                    break;
                if (state->loop) {
                    if (!clip->rewind()) {
                        // seek 失败就重开容器（极少数容器）：重新来一轮。
                        clip->close();
                        QString reopenError;
                        if (!clip->open(state->path, &reopenError)) {
                            std::lock_guard<std::mutex> lock(state->mutex);
                            state->failed = true;
                            state->error = reopenError;
                            state->cv.notify_all();
                            break;
                        }
                    }
                    continue;
                }
                {
                    std::lock_guard<std::mutex> lock(state->mutex);
                    state->eof = true;
                }
                state->cv.notify_all();
                break;
            }
            {
                std::unique_lock<std::mutex> lock(state->mutex);
                state->cv.wait(lock, [&state]() {
                    return state->abort || state->queue.size() < kMaxQueuedFrames;
                });
                if (state->abort)
                    break;
                state->queue.push_back(frame);
                ++produced;
                if (state->frameLimit > 0 && produced >= state->frameLimit)
                    state->eof = true;
            }
            state->cv.notify_all();
            if (state->frameLimit > 0 && produced >= state->frameLimit)
                break;
        }
    });

    m_timer->start(intervalMs());
    return true;
}

void ClipPlayer::setSpeed(double speed) {
    if (!qIsFinite(speed) || speed <= 0.0)
        speed = 1.0;
    m_speed = qBound(0.1, speed, 8.0);
    if (m_timer != nullptr && m_timer->isActive())
        m_timer->setInterval(intervalMs());
}

int ClipPlayer::intervalMs() const {
    // 帧间隔 = 素材基准间隔 / 播放速率；至少 1ms。
    const double effectiveFps = qMax(0.1, m_fps * qMax(0.1, m_speed));
    return qMax(1, static_cast<int>(1000.0 / effectiveFps + 0.5));
}

void ClipPlayer::onTick() {
    if (m_state == nullptr)
        return;
    auto state = m_state;
    QImage frame;
    bool hasFailed = false;
    bool finished = false;
    QString error;
    {
        std::lock_guard<std::mutex> lock(state->mutex);
        hasFailed = state->failed;
        error = state->error;
        if (!hasFailed) {
            if (!state->queue.empty()) {
                frame = state->queue.front();
                state->queue.pop_front();
            }
            finished = state->eof && state->queue.empty();
        }
    }
    state->cv.notify_all();

    if (!frame.isNull())
        emit frameReady(frame);
    if (hasFailed) {
        finishWorker();
        emit failed(error);
        return;
    }
    if (finished) {
        finishWorker();
        emit clipFinished();
    }
}

}  // namespace pet
