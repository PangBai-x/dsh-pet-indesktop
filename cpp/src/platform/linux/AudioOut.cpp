// Linux 语音播放（M4-T64，替代原桩）：走系统 aplay（ALSA 命令行工具），
// 无新增编译依赖；WAV/音量/参数由 core/PosixAudio 提供并在 Windows 侧单测。
#include "platform/AudioOut.h"

#include "core/PosixAudio.h"

#include <QProcess>

namespace pet {

AudioOut::AudioOut(QObject *parent) : VoicePlayer(parent) {
    m_poll.setInterval(25);
    connect(&m_poll, &QTimer::timeout, this, &AudioOut::onPoll);
}

AudioOut::~AudioOut() {
    stop();
    closeDevice();
}

bool AudioOut::play(const PcmClip &clip, int volumePercent, QString *error) {
    stop();
    if (clip.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("语音数据为空");
        return false;
    }
    const QString cmd = posixaudio::findCommand({QStringLiteral("aplay")});
    if (cmd.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("未找到 aplay（ALSA 工具），无法播放语音");
        return false;
    }
    m_scaledPcm = posixaudio::scaleVolume(clip.pcm, volumePercent);
    m_process = new QProcess(this);
    m_process->start(cmd, posixaudio::aplayPcmArgs(clip.sampleRate, clip.channels, true),
                     QIODevice::ReadWrite);
    if (!m_process->waitForStarted(2000)) {
        if (error != nullptr)
            *error = QStringLiteral("启动 aplay 失败：%1").arg(m_process->errorString());
        stop();
        return false;
    }
    m_process->write(m_scaledPcm);
    m_process->closeWriteChannel();
    m_playing = true;
    m_poll.start();
    return true;
}

void AudioOut::stop() {
    m_poll.stop();
    if (m_process != nullptr) {
        if (m_process->state() != QProcess::NotRunning) {
            m_process->terminate();
            if (!m_process->waitForFinished(500))
                m_process->kill();
        }
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_scaledPcm.clear();
    m_playing = false;
}

void AudioOut::onPoll() {
    if (!m_playing || m_process == nullptr)
        return;
    if (m_process->state() != QProcess::NotRunning)
        return;
    m_poll.stop();
    m_playing = false;
    m_process->deleteLater();
    m_process = nullptr;
    m_scaledPcm.clear();
    emit finished();
}

void AudioOut::releaseBuffer() {
    m_scaledPcm.clear();
}

void AudioOut::closeDevice() {
    stop();
}

}  // namespace pet
