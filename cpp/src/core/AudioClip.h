#pragma once

#include <QByteArray>
#include <QString>

namespace pet {

/// 解码后的 PCM 音频（M3a）：16-bit 小端有符号、交错多声道，采样率与原文件一致。
struct PcmClip {
    QByteArray pcm;
    int sampleRate = 0;
    int channels = 0;

    int frameCount() const { return channels > 0 ? pcm.size() / (2 * channels) : 0; }
    int durationMs() const {
        return sampleRate > 0 ? static_cast<int>(static_cast<qint64>(frameCount()) * 1000 / sampleRate)
                              : 0;
    }
    bool isEmpty() const { return pcm.isEmpty() || sampleRate <= 0 || channels <= 0; }
};

/// 用 FFmpeg（已随包链接的 libavformat/libavcodec/libswresample，含 mp3 解码器）把
/// 音频文件（mp3 / wav 等）整段解码成 S16 PCM。TTS 一句 ≤80 字，整段解码只耗时
/// 几毫秒；超过 180 秒的音频拒绝解码（防止异常文件占满内存）。失败写显式原因。
bool decodeAudioFile(const QString &path, PcmClip *out, QString *error = nullptr);

}  // namespace pet
