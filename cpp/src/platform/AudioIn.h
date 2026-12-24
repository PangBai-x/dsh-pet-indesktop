#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QProcess;
class QTimer;

namespace pet {

/// 麦克风录音（M3b）：Windows winmm `waveIn` 采集 16k 单声道 16-bit PCM。
///
/// 与 `AudioOut` 同属平台层：核心只拿 `stop()` 返回的 WAV（标准 44 字节头），
/// 不直接依赖 winmm。非 Windows 平台为显式失败桩（`platform/linux|macos/AudioIn.cpp`，M4-T7）。
/// 上限 60 秒由调用方（AppController）定时取消并丢弃，与旧 Python 版口径一致。
class AudioIn : public QObject {
    Q_OBJECT

public:
    explicit AudioIn(QObject *parent = nullptr);
    ~AudioIn() override;

    bool isRecording() const { return m_recording; }
    /// 开始录音；失败返回 false 并把原因写进 error（设备占用/无麦克风等）。
    bool start(QString *error = nullptr);
    /// 结束录音并返回 WAV（16k 单声道 s16le，44 字节头）；未在录音返回空。
    QByteArray stop(QString *error = nullptr);
    /// 取消录音并丢弃已采集内容（幂等）。
    void cancel();

    /// 已采集的 PCM 字节数（测试/诊断）。
    int capturedBytes() const { return m_pcm.size(); }

private:
    struct Impl;
    Impl *m_impl = nullptr;
    QTimer *m_poll = nullptr;
#ifdef Q_OS_LINUX
    QProcess *m_process = nullptr;  // arecord 子进程
#endif
    QByteArray m_pcm;
    bool m_recording = false;
};

}  // namespace pet
