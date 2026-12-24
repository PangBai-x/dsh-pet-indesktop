// macOS 麦克风录音桩（M4-T7 / M4-T64）：macOS 无与 arecord 对等的系统自带
// 命令行录音工具，仍需 CoreAudio/AVFoundation 实现；显式失败 + 人话报错，绝不静默。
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
        *error = QStringLiteral("当前平台未实现麦克风录音（macOS 待补 CoreAudio）");
    return false;
}

QByteArray AudioIn::stop(QString *error) {
    Q_UNUSED(error);
    return QByteArray();
}

void AudioIn::cancel() {}

}  // namespace pet
