#include "core/VoiceInput.h"

#include <QtEndian>

#include <algorithm>

namespace pet::voiceinput {

QByteArray pcmToWav(const QByteArray &pcm, int sampleRate, int channels, int bits) {
    const int byteRate = sampleRate * channels * (bits / 8);
    const int blockAlign = channels * (bits / 8);
    const quint32 dataSize = static_cast<quint32>(pcm.size());
    QByteArray wav;
    wav.reserve(44 + pcm.size());
    wav.append("RIFF", 4);
    uchar u32[4];
    qToLittleEndian<quint32>(36 + dataSize, u32);
    wav.append(reinterpret_cast<const char *>(u32), 4);
    wav.append("WAVE", 4);
    wav.append("fmt ", 4);
    qToLittleEndian<quint32>(16, u32);
    wav.append(reinterpret_cast<const char *>(u32), 4);
    uchar u16[2];
    qToLittleEndian<quint16>(1, u16);
    wav.append(reinterpret_cast<const char *>(u16), 2);
    qToLittleEndian<quint16>(static_cast<quint16>(channels), u16);
    wav.append(reinterpret_cast<const char *>(u16), 2);
    qToLittleEndian<quint32>(static_cast<quint32>(sampleRate), u32);
    wav.append(reinterpret_cast<const char *>(u32), 4);
    qToLittleEndian<quint32>(static_cast<quint32>(byteRate), u32);
    wav.append(reinterpret_cast<const char *>(u32), 4);
    qToLittleEndian<quint16>(static_cast<quint16>(blockAlign), u16);
    wav.append(reinterpret_cast<const char *>(u16), 2);
    qToLittleEndian<quint16>(static_cast<quint16>(bits), u16);
    wav.append(reinterpret_cast<const char *>(u16), 2);
    wav.append("data", 4);
    qToLittleEndian<quint32>(dataSize, u32);
    wav.append(reinterpret_cast<const char *>(u32), 4);
    wav.append(pcm);
    return wav;
}

bool wavHasSpeech(const QByteArray &wav) {
    if (wav.size() <= 44)
        return false;
    const QByteArray pcm = wav.mid(44);
    const int usable = pcm.size() - (pcm.size() % 2);
    if (usable < kMinSpeechPcmBytes)
        return false;
    const char *data = pcm.constData();
    int peak = 0;
    for (int i = 0; i < usable; i += 2) {
        const qint16 sample = qFromLittleEndian<qint16>(reinterpret_cast<const uchar *>(data + i));
        peak = std::max(peak, std::abs(static_cast<int>(sample)));
    }
    return peak >= kSilencePeakThreshold;
}

VoiceStateMachine::VoiceStateMachine(const QString &state) : m_state(state) {}

Decision VoiceStateMachine::toggleRecord() {
    if (m_state == kIdle) {
        m_state = kRecording;
        return {m_state, QStringLiteral("start"), QString()};
    }
    if (m_state == kRecording) {
        // 录音中再按 = 取消（直接丢弃），不再进待发送。
        m_state = kIdle;
        return {m_state, QStringLiteral("cancel"), QString()};
    }
    // pending（上一段待发）或 sending：开始新一轮录音，上一段丢弃。
    m_state = kRecording;
    return {m_state, QStringLiteral("start_overwrite"), QString()};
}

Decision VoiceStateMachine::send() {
    if (m_state == kPending) {
        m_state = kSending;
        return {m_state, QStringLiteral("send"), QString()};
    }
    if (m_state == kRecording)
        return {m_state, QStringLiteral("stop_send"), QString()};
    if (m_state == kSending)
        return {m_state, QString(), QStringLiteral("in_flight")};
    return {m_state, QString(), QStringLiteral("no_pending")};
}

Decision VoiceStateMachine::captureSend() {
    if (m_state == kPending) {
        m_state = kSending;
        return {m_state, QStringLiteral("capture_send"), QString()};
    }
    if (m_state == kRecording)
        return {m_state, QStringLiteral("stop_capture_send"), QString()};
    if (m_state == kSending)
        return {m_state, QString(), QStringLiteral("in_flight")};
    return {m_state, QString(), QStringLiteral("no_pending")};
}

Decision VoiceStateMachine::failSend() {
    if (m_state != kSending)
        return {m_state, QString(), QStringLiteral("not_sending")};
    m_state = kPending;
    return {m_state, QString(), QString()};
}

Decision VoiceStateMachine::succeedSend() {
    if (m_state != kSending)
        return {m_state, QString(), QStringLiteral("not_sending")};
    m_state = kIdle;
    return {m_state, QString(), QString()};
}

}  // namespace pet::voiceinput
