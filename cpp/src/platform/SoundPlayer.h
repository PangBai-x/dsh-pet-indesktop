#pragma once

#include <QByteArray>
#include <QString>

namespace pet {

/// 平台音效播放（M2a：点击音效，支持 0–100 音量；M4-T26 增加 PCM 直放）。
///
/// Windows 走 winmm `waveOut` 异步直放 16-bit PCM（按样本缩放音量）；
/// 不引入 QtMultimedia（避免再带一套精简 FFmpeg 且与随包 FFmpeg 版本不同）。
/// 非 Windows 平台为显式失败桩（`platform/linux|macos/SoundPlayer.cpp`，M4-T7）；
/// 文件缺失 / 格式不支持返回 false，调用方只记日志不阻断交互。
class SoundPlayer {
public:
    /// 播放 `absolutePath`（16-bit PCM WAV，单/双声道）。
    /// `volumePercent` 0–100：0 静音（仍返回 true），100 原声；越界夹到 0–100。
    static bool playWav(const QString &absolutePath, int volumePercent = 100);

    /// 直接播放已解码的 16-bit 小端 PCM（单/双声道交错；M4-T26，mp3 等音效包解码后
    /// 走这里）。采样格式与正在播放的不同会自动重开输出设备。空数据/非法参数返回 false。
    static bool playPcm(const QByteArray &pcm16, int sampleRate, int channels,
                        int volumePercent = 100);

    /// 停止并释放 waveOut 设备（退出收口，幂等；析构也会调）。
    static void shutdown();
};

}  // namespace pet
