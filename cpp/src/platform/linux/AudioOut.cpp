// Linux 语音播放桩（M4-T7）：winmm `waveOut` 属 Windows；Linux 待补
// ALSA/PulseAudio 实现（TODO M4 后续）。行为口径：显式失败 + 人话报错，绝不静默。
#include "platform/AudioOut.h"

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
    Q_UNUSED(clip);
    Q_UNUSED(volumePercent);
    if (error != nullptr)
        *error = QStringLiteral("当前平台未实现语音播放（Linux 待补 ALSA/PulseAudio）");
    return false;
}

void AudioOut::stop() {
    m_poll.stop();
    m_playing = false;
}

void AudioOut::onPoll() {}

void AudioOut::releaseBuffer() {}

void AudioOut::closeDevice() {}

}  // namespace pet
