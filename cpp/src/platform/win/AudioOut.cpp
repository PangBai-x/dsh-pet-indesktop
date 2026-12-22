#include "platform/AudioOut.h"

#include <QDebug>
#include <QtEndian>

#include <cstring>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <mmsystem.h>
#endif

namespace pet {

namespace {

#ifdef Q_OS_WIN
/// 按音量缩放 16-bit 样本（0 = 静音，100 = 原声）。
QByteArray scalePcm16(const QByteArray &pcm, int volumePercent) {
    const int volume = qBound(0, volumePercent, 100);
    if (volume == 100)
        return pcm;
    QByteArray out = pcm;
    const int samples = pcm.size() / 2;
    auto *dst = reinterpret_cast<uchar *>(out.data());
    for (int i = 0; i < samples; ++i) {
        const int s = qFromLittleEndian<qint16>(dst + i * 2);
        const int scaled = qBound(-32768, s * volume / 100, 32767);
        qToLittleEndian<qint16>(static_cast<qint16>(scaled), dst + i * 2);
    }
    return out;
}
#endif

}  // namespace

AudioOut::AudioOut(QObject *parent) : VoicePlayer(parent) {
    m_poll.setInterval(25);
    connect(&m_poll, &QTimer::timeout, this, &AudioOut::onPoll);
#ifdef Q_OS_WIN
    m_header = new WAVEHDR{};
#endif
}

AudioOut::~AudioOut() {
    stop();
    closeDevice();
#ifdef Q_OS_WIN
    delete static_cast<WAVEHDR *>(m_header);
    m_header = nullptr;
#endif
}

bool AudioOut::play(const PcmClip &clip, int volumePercent, QString *error) {
    if (clip.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("空音频");
        return false;
    }
#ifdef Q_OS_WIN
    if (m_device != nullptr && (m_deviceChannels != clip.channels || m_deviceRate != clip.sampleRate)) {
        stop();
        closeDevice();
    }
    if (m_device == nullptr) {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = static_cast<WORD>(clip.channels);
        format.nSamplesPerSec = static_cast<DWORD>(clip.sampleRate);
        format.wBitsPerSample = 16;
        format.nBlockAlign = static_cast<WORD>(clip.channels * 2);
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
        format.cbSize = 0;
        HWAVEOUT device = nullptr;
        const MMRESULT openResult =
            ::waveOutOpen(&device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
        if (openResult != MMSYSERR_NOERROR) {
            if (error != nullptr)
                *error = QStringLiteral("语音设备打开失败（waveOutOpen=%1）").arg(openResult);
            return false;
        }
        m_device = static_cast<void *>(device);
        m_deviceChannels = clip.channels;
        m_deviceRate = clip.sampleRate;
    }

    auto *device = static_cast<HWAVEOUT>(m_device);
    auto *header = static_cast<WAVEHDR *>(m_header);
    // 顶掉上一段：reset 后再 unprepare / 释放旧缓冲，避免驱动仍引用已释放内存。
    ::waveOutReset(device);
    releaseBuffer();
    *header = WAVEHDR{};

    const QByteArray scaled = scalePcm16(clip.pcm, volumePercent);
    m_buffer = new char[static_cast<size_t>(scaled.size())];
    memcpy(m_buffer, scaled.constData(), static_cast<size_t>(scaled.size()));
    header->lpData = m_buffer;
    header->dwBufferLength = static_cast<DWORD>(scaled.size());
    header->dwFlags = 0;

    MMRESULT result = ::waveOutPrepareHeader(device, header, sizeof(WAVEHDR));
    if (result != MMSYSERR_NOERROR) {
        releaseBuffer();
        if (error != nullptr)
            *error = QStringLiteral("语音缓冲准备失败（waveOutPrepareHeader=%1）").arg(result);
        return false;
    }
    m_prepared = true;
    result = ::waveOutWrite(device, header, sizeof(WAVEHDR));
    if (result != MMSYSERR_NOERROR) {
        releaseBuffer();
        if (error != nullptr)
            *error = QStringLiteral("语音播放失败（waveOutWrite=%1）").arg(result);
        return false;
    }
    m_playing = true;
    m_poll.start();
    return true;
#else
    Q_UNUSED(volumePercent);
    if (error != nullptr)
        *error = QStringLiteral("当前平台未实现语音播放");
    return false;
#endif
}

void AudioOut::stop() {
    m_poll.stop();
#ifdef Q_OS_WIN
    if (m_device != nullptr) {
        ::waveOutReset(static_cast<HWAVEOUT>(m_device));
        releaseBuffer();
    }
#endif
    m_playing = false;
}

void AudioOut::onPoll() {
#ifdef Q_OS_WIN
    if (!m_playing || m_header == nullptr)
        return;
    const auto *header = static_cast<const WAVEHDR *>(m_header);
    if ((header->dwFlags & WHDR_DONE) == 0)
        return;
    m_poll.stop();
    m_playing = false;
    releaseBuffer();
    emit finished();
#endif
}

void AudioOut::releaseBuffer() {
#ifdef Q_OS_WIN
    if (m_device != nullptr && m_header != nullptr) {
        auto *header = static_cast<WAVEHDR *>(m_header);
        if (m_prepared) {
            ::waveOutUnprepareHeader(static_cast<HWAVEOUT>(m_device), header, sizeof(WAVEHDR));
            m_prepared = false;
        }
        *header = WAVEHDR{};
    }
    delete[] m_buffer;
    m_buffer = nullptr;
#endif
}

void AudioOut::closeDevice() {
#ifdef Q_OS_WIN
    if (m_device != nullptr) {
        ::waveOutReset(static_cast<HWAVEOUT>(m_device));
        releaseBuffer();
        ::waveOutClose(static_cast<HWAVEOUT>(m_device));
        m_device = nullptr;
        m_deviceChannels = 0;
        m_deviceRate = 0;
    }
#endif
}

}  // namespace pet
