#include "core/VoiceChannel.h"

#include <QDebug>
#include <QTimer>
#include <utility>

#include "core/AudioClip.h"
#include "core/VoicePlayer.h"

namespace pet {

namespace {
constexpr int kSynthWatchdogMs = 45000;
constexpr int kFallbackWatchdogMs = 60000;
constexpr int kPlaybackGraceMs = 8000;
}  // namespace

VoiceChannel::VoiceChannel(const QString &cacheDir, VoicePlayer *player, QObject *parent)
    : QObject(parent), m_cacheDir(cacheDir), m_player(player) {
    m_tts = new DshTts(this);
    m_watchdog = new QTimer(this);
    m_watchdog->setSingleShot(true);
    connect(m_watchdog, &QTimer::timeout, this, &VoiceChannel::onWatchdog);
    connect(m_tts, &DshTts::finished, this, &VoiceChannel::onTtsFinished);
    if (m_player != nullptr)
        connect(m_player, &VoicePlayer::finished, this, &VoiceChannel::onPlayerFinished);
    m_precacheTts = new DshTts(this);
    connect(m_precacheTts, &DshTts::finished, this, &VoiceChannel::onPrecacheFinished);
}

VoiceChannel::~VoiceChannel() {
    // player is owned by the caller (AppController creates AudioOut / tests inject a fake).
    m_player = nullptr;
}

void VoiceChannel::setConnection(const DshConnection &conn) {
    if (m_state == State::Synthesizing)
        stop();
    const DshConnection old = m_tts->connection();
    if (old.baseUrl != conn.baseUrl || old.token != conn.token ||
        old.enabled != conn.enabled) {
        m_precacheTts->cancel();
        m_precacheQueue.clear();
        m_precacheRunning = false;
    }
    m_tts->setConnection(conn);
    m_precacheTts->setConnection(conn);
}

void VoiceChannel::setSuppressed(bool suppressed) {
    if (m_suppressed == suppressed)
        return;
    m_suppressed = suppressed;
    if (suppressed) {
        stop();
        m_precacheTts->cancel();
        m_precacheQueue.clear();
        m_precacheRunning = false;
    }
}

bool VoiceChannel::precache(const QString &text, const QString &sessionId,
                            const QString &entry) {
    if (m_suppressed || !m_precacheTts->enabled())
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QString normalizedEntry = dsh::normalizeEntry(
        entry.trimmed().isEmpty() ? m_tts->connection().entry : entry);
    m_precacheQueue.append(PrecacheItem{trimmed, TtsScope{sessionId.trimmed(), normalizedEntry}});
    if (m_precacheRunning)
        return true;
    const PrecacheItem item = m_precacheQueue.takeFirst();
    m_precacheText = item.text;
    if (!m_precacheTts->synthesize(item.text, item.scope, m_cacheDir)) {
        emit precacheFinished(false, item.text);
        return false;
    }
    m_precacheRunning = true;
    return true;
}

void VoiceChannel::onPrecacheFinished(const TtsOutcome &outcome) {
    m_precacheRunning = false;
    const QString text = m_precacheText;
    m_precacheText.clear();
    const bool ok = outcome.kind == TtsOutcome::Kind::Audio;
    if (ok)
        qInfo().noquote() << QStringLiteral("语音预合成完成：%1").arg(text.left(40));
    emit precacheFinished(ok, text);
    if (!m_suppressed && !m_precacheQueue.isEmpty()) {
        const PrecacheItem item = m_precacheQueue.takeFirst();
        m_precacheText = item.text;
        if (m_precacheTts->synthesize(item.text, item.scope, m_cacheDir)) {
            m_precacheRunning = true;
        } else {
            emit precacheFinished(false, item.text);
        }
    }
}

void VoiceChannel::setFallbackSynth(FallbackFn fn) {
    m_fallback = std::move(fn);
}

void VoiceChannel::setVolume(int percent) {
    m_volume = qBound(0, percent, 100);
}

bool VoiceChannel::speak(const QString &text, const QString &sessionId, const QString &entry,
                         const QString &logTag, int volumePercent) {
    if (m_state != State::Idle || m_player == nullptr)
        return false;
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    if (m_suppressed)
        return true;  // 录音压制：接单但不合成/不播放（旧版 pause_for_recording 静默）

    m_onceVolume = (volumePercent >= 0 && volumePercent <= 100) ? volumePercent : -1;
    m_text = trimmed;
    m_sessionId = sessionId.trimmed();
    m_entry = entry.trimmed();
    m_logTag = logTag.trimmed().isEmpty() ? QStringLiteral("朗读") : logTag.trimmed();
    m_fallbackTried = false;
    m_triedDsh = false;
    m_fallbackCategory.clear();
    m_state = State::Synthesizing;
    emit speechStarted(m_text);
    qInfo().noquote() << QStringLiteral("%1开始：%2").arg(m_logTag, m_text);

    if (!m_tts->enabled()) {
        handleFailure(dshNotEnabledMessage());
        return true;
    }
    m_triedDsh = true;
    if (!m_tts->synthesize(m_text, TtsScope{m_sessionId, m_entry}, m_cacheDir))
        handleFailure(QStringLiteral("DSH 语音合成客户端忙"));
    else
        m_watchdog->start(kSynthWatchdogMs);
    return true;
}

void VoiceChannel::onTtsFinished(const TtsOutcome &outcome) {
    if (m_state != State::Synthesizing)
        return;
    switch (outcome.kind) {
    case TtsOutcome::Kind::Audio:
        if (m_watchdog->isActive())
            m_watchdog->stop();
        startPlayback(outcome.audioPath);
        return;
    case TtsOutcome::Kind::NothingToSpeak: {
        const QString text = m_text;
        m_watchdog->stop();
        setIdle();
        qInfo().noquote() << QStringLiteral("%1跳过（没有可念的话）：%2").arg(m_logTag, outcome.message);
        emit speechSkipped(text, outcome.message);
        return;
    }
    case TtsOutcome::Kind::Refused: {
        const QString text = m_text;
        m_watchdog->stop();
        setIdle();
        qInfo().noquote() << QStringLiteral("%1被插件档设置拒绝：%2").arg(m_logTag, outcome.message);
        emit speechRefused(text, outcome.message);
        return;
    }
    case TtsOutcome::Kind::Failed:
        m_fallbackCategory = outcome.category;
        handleFailure(outcome.message.isEmpty() ? QStringLiteral("DSH 语音合成失败") : outcome.message);
        return;
    }
}

void VoiceChannel::startPlayback(const QString &audioPath) {
    PcmClip clip;
    QString error;
    if (!decodeAudioFile(audioPath, &clip, &error)) {
        handleFailure(QStringLiteral("语音解码失败：%1").arg(error));
        return;
    }
    if (m_player == nullptr) {
        handleFailure(QStringLiteral("没有可用的语音播放后端"));
        return;
    }
    const QString text = m_text;
    m_state = State::Playing;
    m_watchdog->start(clip.durationMs() + kPlaybackGraceMs);
    const int volume = m_onceVolume >= 0 ? m_onceVolume : m_volume;
    m_onceVolume = -1;
    if (!m_player->play(clip, volume, &error)) {
        m_watchdog->stop();
        setIdle();
        qWarning().noquote() << QStringLiteral("%1播放失败：%2").arg(m_logTag, error);
        emit speechFailed(text, QStringLiteral("语音播放失败：%1").arg(error));
        return;
    }
    emit speakingChanged(true);
}

void VoiceChannel::onPlayerFinished() {
    if (m_state != State::Playing)
        return;
    m_watchdog->stop();
    const QString text = m_text;
    const QString tag = m_logTag;
    setIdle();
    qInfo().noquote() << QStringLiteral("%1念完：%2").arg(tag, text);
    emit speechFinished(text);
}

void VoiceChannel::handleFailure(const QString &message) {
    if (m_fallback && !m_fallbackTried) {
        m_fallbackTried = true;
        const QString text = m_text;
        const QString category = m_triedDsh ? m_fallbackCategory : QString();
        m_watchdog->start(kFallbackWatchdogMs);
        qWarning().noquote() << QStringLiteral("%1 DSH 语音不可用（%2），改用本地兜底").arg(m_logTag, message);
        m_fallback(text, [this, text, message, category](bool ok, const QString &audioPath, const QString &error) {
            if (m_state != State::Synthesizing || m_text != text)
                return;  // 已取消或被新请求作废
            if (ok && !audioPath.isEmpty()) {
                if (m_watchdog->isActive())
                    m_watchdog->stop();
                if (!category.isEmpty())
                    emit speechFallbackNotice(category);
                startPlayback(audioPath);
                return;
            }
            m_watchdog->stop();
            const QString detail = error.isEmpty() ? QStringLiteral("本地兜底也没合成出音频") : error;
            const QString shown = QStringLiteral("%1（%2）").arg(message, detail);
            setIdle();
            qWarning().noquote() << QStringLiteral("%1失败：%2").arg(m_logTag, shown);
            emit speechFailed(text, shown);
        });
        return;
    }
    m_watchdog->stop();
    const QString text = m_text;
    const QString tag = m_logTag;
    setIdle();
    qWarning().noquote() << QStringLiteral("%1失败：%2").arg(tag, message);
    emit speechFailed(text, message);
}

void VoiceChannel::onWatchdog() {
    if (m_state == State::Synthesizing) {
        m_tts->cancel();
        const QString text = m_text;
        const QString tag = m_logTag;
        const bool fallback = m_fallback && m_fallbackTried;
        setIdle();
        const QString message =
            fallback ? QStringLiteral("本地兜底合成超时") : QStringLiteral("语音合成超时");
        qWarning().noquote() << QStringLiteral("%1失败：%2").arg(tag, message);
        emit speechFailed(text, message);
        return;
    }
    if (m_state == State::Playing) {
        if (m_player != nullptr)
            m_player->stop();
        const QString text = m_text;
        const QString tag = m_logTag;
        setIdle();
        qWarning().noquote() << QStringLiteral("%1失败：语音播放超时").arg(tag);
        emit speechFailed(text, QStringLiteral("语音播放超时"));
    }
}

void VoiceChannel::stop() {
    if (m_state == State::Idle)
        return;
    m_tts->cancel();
    if (m_player != nullptr)
        m_player->stop();
    m_fallbackTried = false;
    setIdle();
}

void VoiceChannel::setIdle() {
    const bool wasSpeaking = m_state == State::Playing;
    m_onceVolume = -1;
    m_state = State::Idle;
    m_watchdog->stop();
    m_text.clear();
    m_sessionId.clear();
    m_entry.clear();
    if (wasSpeaking)
        emit speakingChanged(false);
}

}  // namespace pet
