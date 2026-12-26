#pragma once

#include <functional>

#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include "core/Config.h"
#include "core/DshClient.h"
#include "core/DshTts.h"

class QTimer;

namespace pet {

class VoicePlayer;

/// 语音通道（M3a）：进程内唯一的朗读出口——一次只念一句（合成 → 解码 → 播放）。
///
/// - `speak(text, sessionId, entry, logTag)`：空闲则接收并开始合成（返回 true）；
///   忙时返回 false（不排队——由调用方按自己的节奏重试，例如回复朗读器 250ms 泵）；
/// - 结论三分（红线 7）：
///   * 插件明确拒绝（403 tts-disabled）→ `speechRefused`（只出文字，不退兜底）；
///   * 整句都是括号动作（422 tts-nothing-to-speak）→ `speechSkipped`（不算失败）；
///   * 其余失败（连不上 / 超时 / 502 / 音频不可播 / 解码失败）→ 有兜底钩子则退兜底
///     （M3b 本地 edge 接入点），没有兜底则 `speechFailed` 显式报错；
///   * 正常念完 → `speechFinished(text)`（整句念完，不是每句中间）。
/// - 看门狗：合成 45 秒 / 播放（时长 + 8 秒）超时强制收口并报错，绝不永久判忙。
/// - `stop()`：取消在飞合成、停止播放，不发 finished（用户主动停止）。
class VoiceChannel : public QObject {
    Q_OBJECT

public:
    /// 兜底合成钩子（M3b 本地 edge）：失败时调用；回调 `done(ok, audioPath, error)`。
    using FallbackFn = std::function<void(
        const QString &text,
        std::function<void(bool ok, const QString &audioPath, const QString &error)> done)>;

    explicit VoiceChannel(const QString &cacheDir, VoicePlayer *player = nullptr,
                          QObject *parent = nullptr);
    ~VoiceChannel() override;

    void setConnection(const DshConnection &conn);
    void setFallbackSynth(FallbackFn fn);
    bool hasFallbackSynth() const { return static_cast<bool>(m_fallback); }
    /// 语音音量（0-100，默认 100；设置页「语音（TTS）」区可调）。
    void setVolume(int percent);
    int volume() const { return m_volume; }

    bool isBusy() const { return m_state != State::Idle; }
    bool isSpeaking() const { return m_state == State::Playing; }
    QString currentText() const { return m_text; }
    QString cacheDir() const { return m_cacheDir; }
    DshTts *tts() const { return m_tts; }

    /// 念一句（已剥括号 / 已切好的单句）。忙 / 空文本返回 false。
    /// `volumePercent` >= 0 时本次播放用它（0–100，不改 `m_volume` 默认音量，
    /// 供报时/节日/抽签按 `voice_chime_volume` 播报而不影响回复朗读）。
    bool speak(const QString &text, const QString &sessionId = QString(),
               const QString &entry = QString(), const QString &logTag = QString(),
               int volumePercent = -1);

    /// 录音期间全局压制播报（旧版 pause_for_recording）：停当前播放、丢弃待播预合成，
    /// 期间 speak() 接单但不发任何声音；解除后恢复。避免扬声器漏进麦克风。
    void setSuppressed(bool suppressed);
    bool suppressed() const { return m_suppressed; }

    /// 预合成（旧版 chime/divination precache）：只把音频落进本地缓存，不播放；
    /// 两条会排队顺序合成。DSH 语音不可用 / 录音压制中返回 false。
    bool precache(const QString &text, const QString &sessionId = QString(),
                  const QString &entry = QString());
    bool precacheBusy() const { return m_precacheRunning || !m_precacheQueue.isEmpty(); }

    /// 停止当前朗读（取消合成、停播放），不发 finished。
    void stop();

signals:
    void speakingChanged(bool speaking);
    void speechStarted(const QString &text);
    void speechFinished(const QString &text);
    void speechFailed(const QString &text, const QString &message);
    void speechRefused(const QString &text, const QString &message);
    void speechSkipped(const QString &text, const QString &reason);
    /// DSH 链尝试过但没成功、本地兜底最终出声（4.4.69 / 红线 7）：
    /// `category` 是给用户看的一句人话原因；未连接 DSH 的纯本地模式不发。
    void speechFallbackNotice(const QString &category);
    /// 单条预合成结束（ok=拿到可播放音频并已写缓存）。
    void precacheFinished(bool ok, const QString &text);

private slots:
    void onTtsFinished(const pet::TtsOutcome &outcome);
    void onPlayerFinished();
    void onWatchdog();
    void onPrecacheFinished(const pet::TtsOutcome &outcome);

private:
    enum class State { Idle, Synthesizing, Playing };

    void startPlayback(const QString &audioPath);
    void handleFailure(const QString &message);
    void succeedPlayback();
    void setIdle();

    QString m_cacheDir;
    VoicePlayer *m_player = nullptr;
    DshTts *m_tts = nullptr;
    QTimer *m_watchdog = nullptr;
    FallbackFn m_fallback;
    int m_volume = 100;
    int m_onceVolume = -1;  ///< 本次播放音量覆盖（-1 = 用 m_volume）；startPlayback/setIdle 复位
    State m_state = State::Idle;
    QString m_text;
    QString m_sessionId;
    QString m_entry;
    QString m_logTag;
    struct PrecacheItem {
        QString text;
        TtsScope scope;
    };
    DshTts *m_precacheTts = nullptr;
    QList<PrecacheItem> m_precacheQueue;
    bool m_precacheRunning = false;
    QString m_precacheText;
    bool m_suppressed = false;
    bool m_fallbackTried = false;
    bool m_triedDsh = false;
    QString m_fallbackCategory;
};

}  // namespace pet
