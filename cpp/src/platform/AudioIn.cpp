#include "platform/AudioIn.h"

#include <QDebug>
#include <QTimer>

#include "core/VoiceInput.h"

#ifdef Q_OS_WIN
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace pet {

struct AudioIn::Impl {
#ifdef Q_OS_WIN
    static constexpr int kBuffers = 4;
    static constexpr int kBufferBytes = 3200;  // 100ms @16k mono s16
    HWAVEIN handle = nullptr;
    WAVEHDR headers[kBuffers]{};
    QByteArray buffers[kBuffers];
    bool consumed[kBuffers]{};
#endif
};

AudioIn::AudioIn(QObject *parent) : QObject(parent), m_impl(new Impl) {
    m_poll = new QTimer(this);
    m_poll->setInterval(30);
    connect(m_poll, &QTimer::timeout, this, [this]() {
#ifdef Q_OS_WIN
        if (!m_recording || m_impl->handle == nullptr)
            return;
        for (int i = 0; i < Impl::kBuffers; ++i) {
            WAVEHDR &hdr = m_impl->headers[i];
            if ((hdr.dwFlags & WHDR_DONE) == 0 || m_impl->consumed[i])
                continue;
            m_impl->consumed[i] = true;
            if (hdr.dwBytesRecorded > 0 && !m_impl->buffers[i].isEmpty())
                m_pcm.append(m_impl->buffers[i].constData(), int(hdr.dwBytesRecorded));
            if (m_recording && m_impl->handle != nullptr) {
                hdr.dwFlags &= ~WHDR_DONE;
                hdr.dwBytesRecorded = 0;
                if (waveInAddBuffer(m_impl->handle, &hdr, sizeof(WAVEHDR)) == MMSYSERR_NOERROR)
                    m_impl->consumed[i] = false;
            }
        }
#endif
    });
}

AudioIn::~AudioIn() {
    cancel();
    delete m_impl;
    m_impl = nullptr;
}

bool AudioIn::start(QString *error) {
#ifdef Q_OS_WIN
    if (m_recording)
        return false;
    m_pcm.clear();
    WAVEFORMATEX fmt{};
    fmt.wFormatTag = WAVE_FORMAT_PCM;
    fmt.nChannels = voiceinput::kChannels;
    fmt.nSamplesPerSec = voiceinput::kSampleRate;
    fmt.wBitsPerSample = voiceinput::kSampleBits;
    fmt.nBlockAlign = fmt.nChannels * fmt.wBitsPerSample / 8;
    fmt.nAvgBytesPerSec = fmt.nSamplesPerSec * fmt.nBlockAlign;
    HWAVEIN handle = nullptr;
    const MMRESULT openResult = waveInOpen(&handle, WAVE_MAPPER, &fmt, 0, 0, CALLBACK_NULL);
    if (openResult != MMSYSERR_NOERROR || handle == nullptr) {
        const QString reason = openResult == MMSYSERR_NODRIVER
            ? QStringLiteral("没有可用的麦克风设备")
            : openResult == MMSYSERR_ALLOCATED
                  ? QStringLiteral("录音设备被其他程序占用")
                  : QStringLiteral("无法打开录音设备（错误码 %1）").arg(int(openResult));
        if (error != nullptr)
            *error = reason;
        qWarning().noquote() << "语音输入：录音启动失败：" << reason;
        return false;
    }
    m_impl->handle = handle;
    for (int i = 0; i < Impl::kBuffers; ++i) {
        m_impl->buffers[i] = QByteArray(Impl::kBufferBytes, '\0');
        WAVEHDR &hdr = m_impl->headers[i];
        hdr = WAVEHDR{};
        hdr.lpData = m_impl->buffers[i].data();
        hdr.dwBufferLength = DWORD(Impl::kBufferBytes);
        m_impl->consumed[i] = false;
        if (waveInPrepareHeader(handle, &hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR ||
            waveInAddBuffer(handle, &hdr, sizeof(WAVEHDR)) != MMSYSERR_NOERROR) {
            QString reason = QStringLiteral("录音缓冲区准备失败");
            waveInReset(handle);
            waveInClose(handle);
            m_impl->handle = nullptr;
            if (error != nullptr)
                *error = reason;
            qWarning().noquote() << "语音输入：录音启动失败：" << reason;
            return false;
        }
    }
    if (waveInStart(handle) != MMSYSERR_NOERROR) {
        waveInReset(handle);
        for (int i = 0; i < Impl::kBuffers; ++i)
            waveInUnprepareHeader(handle, &m_impl->headers[i], sizeof(WAVEHDR));
        waveInClose(handle);
        m_impl->handle = nullptr;
        if (error != nullptr)
            *error = QStringLiteral("启动录音失败");
        return false;
    }
    m_recording = true;
    m_poll->start();
    return true;
#else
    if (error != nullptr)
        *error = QStringLiteral("当前平台暂不支持录音（M4 出包时补各平台实现）");
    return false;
#endif
}

QByteArray AudioIn::stop(QString *error) {
#ifdef Q_OS_WIN
    if (!m_recording)
        return QByteArray();
    m_recording = false;
    m_poll->stop();
    HWAVEIN handle = m_impl->handle;
    m_impl->handle = nullptr;
    if (handle != nullptr) {
        waveInReset(handle);  // 归还全部缓冲区（WHDR_DONE）
        for (int i = 0; i < Impl::kBuffers; ++i) {
            WAVEHDR &hdr = m_impl->headers[i];
            if (!m_impl->consumed[i] && hdr.dwBytesRecorded > 0 && !m_impl->buffers[i].isEmpty())
                m_pcm.append(m_impl->buffers[i].constData(), int(hdr.dwBytesRecorded));
            m_impl->consumed[i] = true;
            waveInUnprepareHeader(handle, &hdr, sizeof(WAVEHDR));
        }
        waveInClose(handle);
    }
    Q_UNUSED(error);
    return voiceinput::pcmToWav(m_pcm);
#else
    Q_UNUSED(error);
    return QByteArray();
#endif
}

void AudioIn::cancel() {
    if (!m_recording)
        return;
    m_recording = false;
    m_poll->stop();
#ifdef Q_OS_WIN
    HWAVEIN handle = m_impl->handle;
    m_impl->handle = nullptr;
    if (handle != nullptr) {
        waveInReset(handle);
        for (int i = 0; i < Impl::kBuffers; ++i)
            waveInUnprepareHeader(handle, &m_impl->headers[i], sizeof(WAVEHDR));
        waveInClose(handle);
    }
#endif
    m_pcm.clear();
}

}  // namespace pet
