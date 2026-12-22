// Linux 麦克风录音桩（M4-T7）：winmm `waveIn` 属 Windows；Linux 待补
// ALSA/PulseAudio 实现（TODO M4 后续）。行为口径：显式失败 + 人话报错，绝不静默。
#include "platform/AudioIn.h"

namespace pet {

AudioIn::AudioIn(QObject *parent) : QObject(parent) {}

AudioIn::~AudioIn() {
    cancel();
    delete m_poll;
    m_poll = nullptr;
}

bool AudioIn::start(QString *error) {
    if (error != nullptr)
        *error = QStringLiteral("当前平台未实现麦克风录音（Linux 待补 ALSA/PulseAudio）");
    return false;
}

QByteArray AudioIn::stop(QString *error) {
    Q_UNUSED(error);
    return QByteArray();
}

void AudioIn::cancel() {}

}  // namespace pet
