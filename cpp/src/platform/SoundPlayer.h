#pragma once

#include <QString>

namespace pet {

/// 平台音效播放（M1：点击音效）。Windows 走 winmm ``PlaySoundW`` 异步播放
/// 标准 WAV（素材 ``assets/sounds/click.wav``）；其它平台或文件缺失返回
/// false，调用方只记日志不阻断交互。
///
/// 说明：音量（``click_sound_volume``）在 M1 暂不生效——PlaySound 没有
/// 单次播放音量接口；完整音量/多音效池在 M3 音频引擎统一接管。
class SoundPlayer {
public:
    static bool playWav(const QString &absolutePath);
};

}  // namespace pet
