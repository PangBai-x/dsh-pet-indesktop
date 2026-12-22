#pragma once

#include <QByteArray>
#include <QString>

namespace pet::voiceinput {

// 录音参数（D17）：仅麦克风，16k 单声道 16bit PCM，wav 直进无需压码。
constexpr int kSampleRate = 16000;
constexpr int kChannels = 1;
constexpr int kSampleBits = 16;
constexpr double kMaxRecordSeconds = 60.0;

/// 判定「录到声音」的门槛（用户实测：没说话直接发送时 STT 会把静音幻觉成一句「你好」）：
/// PCM 至少 100ms，且峰值达到阈值（s16 满幅 32768，200 ≈ -44 dBFS）。
constexpr int kMinSpeechPcmBytes = kSampleRate * (kSampleBits / 8) / 10;
constexpr int kSilencePeakThreshold = 200;

/// 裸 PCM（s16le）→ 标准 44 字节头 WAV（插件 `parseWavHeader` 校验用）。
QByteArray pcmToWav(const QByteArray &pcm, int sampleRate = kSampleRate,
                    int channels = kChannels, int bits = kSampleBits);

/// 录音 wav 里是否真的录到了声音；空录音/纯静音 → false。
bool wavHasSpeech(const QByteArray &wav);

struct Decision {
    QString state;
    QString effect;
    QString error;
};

/// 录音/发送生命周期状态机（纯逻辑，零 Qt；移植旧 Python `VoiceStateMachine`）。
///
/// idle → (toggle) → recording → (toggle) → idle（取消并丢弃）
/// recording → (send/capture_send) → 控制器先停录音收 wav → sending
/// recording → 到上限 → idle（整段取消丢弃，不进 pending）
/// pending（仅发送失败保留）→ (send/capture_send) → sending
/// pending → (toggle) → recording（重新录，上一段丢弃）
/// sending → 成功 → idle；失败 → pending（音频保留，可重试）
class VoiceStateMachine {
public:
    static constexpr const char *kIdle = "idle";
    static constexpr const char *kRecording = "recording";
    static constexpr const char *kPending = "pending";
    static constexpr const char *kSending = "sending";

    explicit VoiceStateMachine(const QString &state = QStringLiteral("idle"));
    QString state() const { return m_state; }
    void reset(const QString &state) { m_state = state; }
    void forceSending() { m_state = QStringLiteral("sending"); }

    Decision toggleRecord();
    Decision send();
    Decision captureSend();
    Decision failSend();
    Decision succeedSend();

private:
    QString m_state;
};

}  // namespace pet::voiceinput
