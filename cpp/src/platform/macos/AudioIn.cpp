// macOS 麦克风录音（M4-T69）：CoreAudio AudioQueue 输入，16k 单声道 s16le。
// 与 Windows winmm / Linux arecord 同口径：stop() 返回标准 44 字节头 WAV；
// 录音上限由 AppController 定时 cancel 并丢弃。权限/设备失败均显式报错。
#include "platform/AudioIn.h"

#include "core/PosixAudio.h"

#include <QDebug>
#include <QMutex>
#include <QMutexLocker>
#include <QTimer>

#ifdef Q_OS_APPLE
#include <AudioToolbox/AudioQueue.h>
#include <CoreAudio/CoreAudio.h>
#endif

namespace pet {

namespace {

#ifdef Q_OS_APPLE
constexpr int kBufferCount = 3;
constexpr UInt32 kBufferBytes = 3200;  // 100ms @16k mono s16
#endif

}  // namespace

struct AudioIn::Impl {
#ifdef Q_OS_APPLE
    AudioQueueRef queue = nullptr;
    AudioQueueBufferRef buffers[kBufferCount]{};
    QMutex mutex;
    QByteArray pcm;
#endif
};

#ifdef Q_OS_APPLE
namespace {

void audioQueueInput(void *inUserData, AudioQueueRef inAQ, AudioQueueBufferRef inBuffer,
                     const AudioTimeStamp *inStartTime, UInt32 inNumPackets,
                     const AudioStreamPacketDescription *inPacketDesc) {
    Q_UNUSED(inStartTime);
    Q_UNUSED(inNumPackets);
    Q_UNUSED(inPacketDesc);
    auto *impl = static_cast<AudioIn::Impl *>(inUserData);
    if (impl == nullptr || inBuffer == nullptr || impl->queue != inAQ)
        return;
    {
        QMutexLocker lock(&impl->mutex);
        if (inBuffer->mAudioDataByteSize > 0)
            impl->pcm.append(static_cast<const char *>(inBuffer->mAudioData),
                             int(inBuffer->mAudioDataByteSize));
    }
    // 立即把缓冲交回 AudioQueue，避免录音中断流。
    AudioQueueEnqueueBuffer(inAQ, inBuffer, 0, nullptr);
}

}  // namespace
#endif

AudioIn::AudioIn(QObject *parent) : QObject(parent), m_impl(new Impl) {
    m_poll = new QTimer(this);
    m_poll->setInterval(25);
    connect(m_poll, &QTimer::timeout, this, [this]() {
#ifdef Q_OS_APPLE
        if (!m_recording)
            return;
        QMutexLocker lock(&m_impl->mutex);
        if (!m_impl->pcm.isEmpty()) {
            m_pcm.append(m_impl->pcm);
            m_impl->pcm.clear();
        }
#endif
    });
}

AudioIn::~AudioIn() {
    cancel();
    delete m_poll;
    m_poll = nullptr;
    delete m_impl;
    m_impl = nullptr;
}

bool AudioIn::start(QString *error) {
    cancel();
#ifdef Q_OS_APPLE
    const posixaudio::MacAudioFormat fmt = posixaudio::macInputFormat(16000, 1);
    AudioStreamBasicDescription desc{};
    desc.mSampleRate = fmt.sampleRate;
    desc.mFormatID = AudioFormatID(fmt.formatId);
    desc.mFormatFlags = AudioFormatFlags(fmt.formatFlags);
    desc.mBytesPerPacket = fmt.bytesPerPacket;
    desc.mFramesPerPacket = fmt.framesPerPacket;
    desc.mBytesPerFrame = fmt.bytesPerFrame;
    desc.mChannelsPerFrame = fmt.channels;
    desc.mBitsPerChannel = fmt.bitsPerChannel;

    OSStatus status = AudioQueueNewInput(&desc, &audioQueueInput, m_impl, nullptr, nullptr, 0,
                                         &m_impl->queue);
    if (status != noErr || m_impl->queue == nullptr) {
        if (error != nullptr)
            *error = QStringLiteral("无法创建麦克风录音队列（错误码 %1）").arg(int(status));
        cancel();
        return false;
    }
    for (int i = 0; i < kBufferCount; ++i) {
        status = AudioQueueAllocateBuffer(m_impl->queue, kBufferBytes, &m_impl->buffers[i]);
        if (status != noErr) {
            if (error != nullptr)
                *error = QStringLiteral("分配麦克风缓冲区失败（错误码 %1）").arg(int(status));
            cancel();
            return false;
        }
    }
    status = AudioQueueStart(m_impl->queue, nullptr);
    if (status != noErr) {
        if (error != nullptr)
            *error = QStringLiteral("无法启动麦克风（请检查权限与设备，错误码 %1）").arg(int(status));
        cancel();
        return false;
    }
    for (int i = 0; i < kBufferCount; ++i)
        AudioQueueEnqueueBuffer(m_impl->queue, m_impl->buffers[i], 0, nullptr);
    m_pcm.clear();
    m_recording = true;
    m_poll->start();
    return true;
#else
    Q_UNUSED(error);
    return false;
#endif
}

QByteArray AudioIn::stop(QString *error) {
    Q_UNUSED(error);
    if (!m_recording)
        return {};
    m_poll->stop();
#ifdef Q_OS_APPLE
    if (m_impl->queue != nullptr) {
        AudioQueueStop(m_impl->queue, true);
        AudioQueueDispose(m_impl->queue, true);
        m_impl->queue = nullptr;
    }
    {
        QMutexLocker lock(&m_impl->mutex);
        m_pcm.append(m_impl->pcm);
        m_impl->pcm.clear();
    }
#endif
#ifdef Q_OS_APPLE
    for (int i = 0; i < kBufferCount; ++i)
        m_impl->buffers[i] = nullptr;
#endif
    m_recording = false;
    const QByteArray wav = posixaudio::wrapWav(m_pcm, 16000, 1);
    m_pcm.clear();
    return wav;
}

void AudioIn::cancel() {
    m_poll->stop();
#ifdef Q_OS_APPLE
    if (m_impl->queue != nullptr) {
        AudioQueueStop(m_impl->queue, true);
        AudioQueueDispose(m_impl->queue, true);
        m_impl->queue = nullptr;
    }
    for (int i = 0; i < kBufferCount; ++i)
        m_impl->buffers[i] = nullptr;
    {
        QMutexLocker lock(&m_impl->mutex);
        m_impl->pcm.clear();
    }
#endif
    m_pcm.clear();
    m_recording = false;
}

}  // namespace pet
