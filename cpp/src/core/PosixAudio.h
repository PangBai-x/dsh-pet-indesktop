#pragma once

#include <QByteArray>
#include <QStringList>

namespace pet::posixaudio {

/// Linux / macOS 命令行音频后端的纯逻辑 helper（M4-T64）。
/// 平台文件只负责拉起 QProcess 与轮询，WAV 封装/音量缩放/命令参数在这里统一实现
/// 并在 Windows 上可编译、可单测。

/// 标准 44 字节 RIFF/WAVE PCM 头（16-bit 小端）。
QByteArray wavHeader(qint64 pcmBytes, int sampleRate, int channels);

/// 解析标准 RIFF/WAVE 16-bit PCM，输出裸 s16le 与采样率/声道数。
bool parseWavPcm(const QByteArray &wav, QByteArray *pcm, int *sampleRate, int *channels);

/// 把裸 s16le PCM 包成完整 WAV 文件字节流。
QByteArray wrapWav(const QByteArray &pcm16, int sampleRate, int channels);

/// 按 0–100 音量逐样本缩放 16-bit 小端 PCM（原地等比，越界钳 0–100）。
QByteArray scaleVolume(const QByteArray &pcm16, int volumePercent);

/// Linux aplay 播放裸 PCM 参数（-q 静默，-f S16_LE -r <rate> -c <ch>）；
/// `stdin` 表示从标准输入读。
QStringList aplayPcmArgs(int sampleRate, int channels, bool fromStdin);

/// Linux aplay 播放 WAV 文件参数。
QStringList aplayWavArgs(const QString &absolutePath);

/// Linux arecord 录音参数（16k 单声道 s16le，stdout）。
QStringList arecordArgs(int sampleRate = 16000, int channels = 1);

/// macOS afplay 播放 WAV 文件参数。
QStringList afplayArgs(const QString &absolutePath);

/// 把命令行可执行名解析为候选路径（优先 PATH 查找；绝对路径直接用）。
QString findCommand(const QStringList &candidates);

/// macOS CoreAudio AudioQueue 输入格式（M4-T69，16k 单声道 s16le 小端packed）。
/// 字段与 AudioStreamBasicDescription 一一对应；纯结构供 Windows 侧单测。
struct MacAudioFormat {
    unsigned int formatId = 0x6C70636Du;   // 'lpcm'
    unsigned int formatFlags = 0x0Cu;      // kAudioFormatFlagIsSignedInteger | IsPacked
    double sampleRate = 16000.0;
    unsigned int channels = 1;
    unsigned int bitsPerChannel = 16;
    unsigned int bytesPerFrame = 2;
    unsigned int framesPerPacket = 1;
    unsigned int bytesPerPacket = 2;
};

MacAudioFormat macInputFormat(int sampleRate = 16000, int channels = 1);
bool isSupportedMacInputFormat(const MacAudioFormat &format);

}  // namespace pet::posixaudio
