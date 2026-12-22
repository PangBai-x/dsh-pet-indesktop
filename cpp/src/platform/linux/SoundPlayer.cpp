// Linux 音效播放桩（M4-T7）：winmm `waveOut` 属 Windows；Linux 待补
// ALSA/PulseAudio 实现（TODO M4 后续）。行为口径：显式失败（返回 false，
// 调用方只记日志不阻断交互），绝不静默。
#include "platform/SoundPlayer.h"

namespace pet {

bool SoundPlayer::playWav(const QString &absolutePath, int volumePercent) {
    Q_UNUSED(absolutePath);
    Q_UNUSED(volumePercent);
    return false;
}

void SoundPlayer::shutdown() {}

}  // namespace pet
