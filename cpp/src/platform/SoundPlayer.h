#pragma once

#include <QString>

namespace pet {

/// 平台音效播放（M2a：点击音效，支持 0–100 音量）。
///
/// Windows 走 winmm `waveOut` 异步直放 16-bit PCM WAV（按样本缩放音量）；
/// 不引入 QtMultimedia（避免再带一套精简 FFmpeg 且与随包 FFmpeg 版本不同）。
/// 非 Windows 平台为显式失败桩（`platform/linux|macos/SoundPlayer.cpp`，M4-T7）；
/// 文件缺失 / 格式不支持返回 false，调用方只记日志不阻断交互。
class SoundPlayer {
public:
    /// 播放 `absolutePath`（16-bit PCM WAV，单/双声道）。
    /// `volumePercent` 0–100：0 静音（仍返回 true），100 原声；越界夹到 0–100。
    static bool playWav(const QString &absolutePath, int volumePercent = 100);

    /// 停止并释放 waveOut 设备（退出收口，幂等；析构也会调）。
    static void shutdown();
};

}  // namespace pet
