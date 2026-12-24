// Linux 麦克风录音（M4-T64，替代原桩）：走系统 arecord（ALSA 命令行工具），
// 16k 单声道 s16le，stop() 时封成标准 WAV（44 字节头），无新增编译依赖；
// 参数与 WAV 封装由 core/PosixAudio 提供并在 Windows 侧单测。
#include "platform/AudioIn.h"

#include "core/PosixAudio.h"

#include <QProcess>
#include <QTimer>

namespace pet {

AudioIn::AudioIn(QObject *parent) : QObject(parent) {
    m_poll = new QTimer(this);
    m_poll->setInterval(25);
    connect(m_poll, &QTimer::timeout, this, [this]() {
        if (m_process == nullptr || !m_recording)
            return;
        const QByteArray chunk = m_process->readAllStandardOutput();
        if (!chunk.isEmpty())
            m_pcm.append(chunk);
    });
}

AudioIn::~AudioIn() {
    cancel();
    delete m_poll;
    m_poll = nullptr;
}

bool AudioIn::start(QString *error) {
    cancel();
    const QString cmd = posixaudio::findCommand({QStringLiteral("arecord")});
    if (cmd.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("未找到 arecord（ALSA 工具），无法录音");
        return false;
    }
    m_pcm.clear();
    m_process = new QProcess(this);
    m_process->start(cmd, posixaudio::arecordArgs(16000, 1), QIODevice::ReadOnly);
    if (!m_process->waitForStarted(2000)) {
        if (error != nullptr)
            *error = QStringLiteral("启动 arecord 失败：%1").arg(m_process->errorString());
        m_process->deleteLater();
        m_process = nullptr;
        return false;
    }
    m_recording = true;
    m_poll->start();
    return true;
}

QByteArray AudioIn::stop(QString *error) {
    Q_UNUSED(error);
    if (!m_recording)
        return {};
    m_poll->stop();
    if (m_process != nullptr) {
        m_pcm.append(m_process->readAllStandardOutput());
        m_process->terminate();
        if (!m_process->waitForFinished(1000))
            m_process->kill();
        m_pcm.append(m_process->readAllStandardOutput());
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_recording = false;
    const QByteArray wav = posixaudio::wrapWav(m_pcm, 16000, 1);
    m_pcm.clear();
    return wav;
}

void AudioIn::cancel() {
    m_poll->stop();
    if (m_process != nullptr) {
        m_process->kill();
        m_process->waitForFinished(1000);
        m_process->deleteLater();
        m_process = nullptr;
    }
    m_pcm.clear();
    m_recording = false;
}

}  // namespace pet
