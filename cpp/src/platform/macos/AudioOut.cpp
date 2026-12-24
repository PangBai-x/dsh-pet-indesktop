// macOS 语音播放（M4-T64，替代原桩）：走系统 afplay + 临时 WAV 文件，
// 无新增编译依赖；WAV 封装/音量由 core/PosixAudio 提供并在 Windows 侧单测。
#include "platform/AudioOut.h"

#include "core/PosixAudio.h"

#include <QProcess>
#include <QTemporaryFile>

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
    const QString cmd = posixaudio::findCommand({QStringLiteral("afplay")});
    if (cmd.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("未找到 afplay，无法播放语音");
        return false;
    }
    m_tempWav = new QTemporaryFile(QStringLiteral("dsh-pet-voice-XXXXXX.wav"));
    if (!m_tempWav->open()) {
        if (error != nullptr)
            *error = QStringLiteral("无法创建临时 WAV 文件");
        stop();
        return false;
    }
    m_tempWav->write(posixaudio::wrapWav(
        posixaudio::scaleVolume(clip.pcm, volumePercent), clip.sampleRate, clip.channels));
    m_tempWav->close();
    m_process = new QProcess(this);
    m_process->start(cmd, posixaudio::afplayArgs(m_tempWav->fileName()));
    if (!m_process->waitForStarted(2000)) {
        if (error != nullptr)
            *error = QStringLiteral("启动 afplay 失败：%1").arg(m_process->errorString());
        stop();
        return false;
    }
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
    if (m_tempWav != nullptr) {
        delete m_tempWav;
        m_tempWav = nullptr;
    }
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
    delete m_tempWav;
    m_tempWav = nullptr;
    emit finished();
}

void AudioOut::releaseBuffer() {}

void AudioOut::closeDevice() {
    stop();
}

}  // namespace pet
