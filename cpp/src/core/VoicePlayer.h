#pragma once

#include <QObject>

#include "core/AudioClip.h"

namespace pet {

/// 语音播放后端接口（M3a）：真实实现 `platform/AudioOut`（winmm waveOut），
/// 单测可注入假播放器（不依赖真实音频设备）。
class VoicePlayer : public QObject {
    Q_OBJECT

public:
    explicit VoicePlayer(QObject *parent = nullptr) : QObject(parent) {}
    ~VoicePlayer() override = default;

    /// 开始播放整段 PCM（volumePercent 0-100）；失败写显式原因并返回 false。
    virtual bool play(const PcmClip &clip, int volumePercent = 100, QString *error = nullptr) = 0;
    virtual void stop() = 0;
    virtual bool isPlaying() const = 0;

signals:
    void finished();
};

}  // namespace pet
