#pragma once

#include <QTimer>

#include "core/VoicePlayer.h"

class QProcess;
class QTemporaryFile;

namespace pet {

/// Windows 语音播放后端（M3a）：winmm `waveOut` 异步直放一段 16-bit PCM。
///
/// 与 `platform/SoundPlayer`（点击音效）分设备句柄：朗读和点击音效可同时存在，
/// 各自独立；音量按样本缩放 0-100。播完以 25ms 轮询 `WHDR_DONE` 判完成并发
/// `finished()`（不用 waveOut 回调，避免回调线程跨线程风险）。
/// 非 Windows 平台为显式失败桩（`platform/linux|macos/AudioOut.cpp`，M4-T7）。
class AudioOut : public VoicePlayer {
    Q_OBJECT

public:
    explicit AudioOut(QObject *parent = nullptr);
    ~AudioOut() override;

    bool play(const PcmClip &clip, int volumePercent = 100, QString *error = nullptr) override;
    void stop() override;
    bool isPlaying() const override { return m_playing; }

private slots:
    void onPoll();

private:
    void releaseBuffer();
    void closeDevice();

#ifdef Q_OS_WIN
    void *m_device = nullptr;  // HWAVEOUT
    void *m_header = nullptr;  // WAVEHDR*
    char *m_buffer = nullptr;
    int m_deviceChannels = 0;
    int m_deviceRate = 0;
    bool m_prepared = false;
#elif defined(Q_OS_LINUX) || defined(Q_OS_MACOS)
    QProcess *m_process = nullptr;  // aplay / afplay 子进程
    QTemporaryFile *m_tempWav = nullptr;  // macOS afplay 临时 WAV
    QByteArray m_scaledPcm;
#endif
    bool m_playing = false;
    QTimer m_poll;
};

}  // namespace pet
