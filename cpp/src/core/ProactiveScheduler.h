#pragma once

#include <QDateTime>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>

#include <functional>

#include "core/Chime.h"
#include "core/Config.h"
#include "core/Divination.h"
#include "core/DshClient.h"
#include "core/Festival.h"

namespace pet {

class VoiceChannel;

/// 主动播报与唤醒调度（M3c-1，T6）：语音报时 / 节日提醒 / 每日一签 / 主动唤醒取件。
///
/// - 报时与节日共用一条 20 秒 tick；槽位去重（同一分钟只播一次）；节日启动补提醒；
///   同一分钟报时与节日语音都到点时，报时让位给节日（与旧 Python `should_speak_at` 同口径）。
/// - 每日一签：确定性抽签（当天锁定、一轮 48 支不重复），先冒「抽签中...」，
///   等通道空闲再静 2.8 秒后揭签（气泡 + 按 `divination_speak` 播报）。
/// - 主动唤醒（R26）：轮询 `POST /pet/v1/proactive/claim`——插件说 `enabled=true` 时 5 秒一次，
///   否则 60 秒一次；失败指数退避（×2，封顶 ×20）。取到件后发 `proactiveItemsArrived`，
///   由控制器负责气泡与朗读（聊天窗不动，红线 6）。
/// - 播报走进程内唯一语音通道 `VoiceChannel`（结构上不叠音）；通道忙时只留最新一条待播
///   （后来的覆盖前面的），每 500ms 重试直到念出或超时被新请求替换。
class ProactiveScheduler : public QObject {
    Q_OBJECT

public:
    using BubbleFn = std::function<void(const QString &text, int durationMs)>;
    using BubbleTaggedFn =
        std::function<void(const QString &text, int durationMs, const QString &source)>;

    explicit ProactiveScheduler(QObject *parent = nullptr);

    void setConfig(const Config &cfg);
    const Config &config() const { return m_cfg; }
    void setVoiceChannel(VoiceChannel *voice);
    void setBubbleHandler(BubbleFn fn);
    /// 带来源标签的冒泡回调（M4-T77）：source ∈ 语音报时 / 节日提醒 / 每日一签，
    /// 气泡让路时据此发出对应的桌面通知；设置后覆盖旧的两参回调。
    void setTaggedBubbleHandler(BubbleTaggedFn fn);
    /// 免打扰门（M4-T18）：参数为本次普通提醒文案；返回 true 表示正处于免打扰
    /// （回调里已把文案转存暂存队列），调度器跳过冒泡与语音播报。未设置则不拦。
    void setQuietDeferHandler(std::function<bool(const QString &text)> fn);

    void start();
    void stop();
    bool isRunning() const { return m_running; }

    // 手动入口（托盘 / 右键菜单）：报时与节日无视总开关（用户主动发起即执行）。
    void sayChimeNow();
    void remindFestivalNow();
    /// 设置页「立即试听」（M4-T30）：用界面里当前（未保存）的节日配置演示一次，
    /// 不写调度状态、无视总开关（旧版 remind_now 口径）。
    void previewFestival(const Config &cfg);
    /// 设置页「立即试听」报时（M4-T47，对齐旧版 voice_chime_preview → say_now）：
    /// 按界面当前（未保存）配置演示一次报时+台词，不写调度状态、无视总开关。
    void previewChime(const Config &cfg);
    /// 最近一次播报请求的音量（测试观察 `chimeVolume` 是否真正传到播放链）。
    int lastSpeechVolume() const { return m_lastSpeechVolume; }
    void drawDivinationNow();
    /// 设置页「试听今天的签」（M4-T77）：按界面当前（未保存）配置重播今天那支签，
    /// 不改已抽签号/状态（已抽过就是当天重现）。
    void previewDivination(const Config &cfg);
    /// 点击桌宠：当天没看签时冒一行提示（一天只提示一次）；返回是否真的提示了。
    bool hintOnInteraction();

    // 主动唤醒取件。
    void setClaimEnabled(bool dshEnabled);
    bool claimEnabled() const { return m_claimDshEnabled; }
    void onProactiveClaim(bool ok, bool enabled, const QList<ProactiveItem> &items,
                          const QString &error);
    int claimIntervalMs() const;

    // 注入（测试）：时钟与各类时序。
    void setNowProvider(std::function<QDateTime()> fn);
    QDateTime now() const;
    void setTickIntervalMs(int ms);
    void setDivinationTiming(int gapMs, int pollMs, int maxWaitMs);
    void setClaimTiming(int fastMs, int slowMs);

    // 观察（测试/日志）。
    int chimeFires() const { return m_chimeFires; }
    int festivalFires() const { return m_festivalFires; }
    int divinationDraws() const { return m_divinationDraws; }
    bool divinationRevealing() const { return m_divRevealing; }
    const DivinationQuote *lastDivinationQuote() const { return m_divHasQuote ? &m_divQuote : nullptr; }

signals:
    void claimRequested();
    void speechQueued(const QString &text, const QString &logTag);
    void chimeSpoken(const QString &text);
    void festivalSpoken(const QString &text);
    /// 节日提醒要播匹配动画（M4-T30，旧键 festival_reminder_animation）：
    /// 控制器查当前角色素材池并按 festivalName/birthday 匹配播放；素材池没有则跳过。
    void festivalAnimationRequested(const QString &festivalName, bool birthday);
    void divinationDrawn(int quoteId);
    void proactiveItemsArrived(const QList<pet::ProactiveItem> &items);
    void divinationStateChanged(const QJsonObject &state);

private:
    void onTick();
    void tickChime(const QDateTime &now);
    void tickFestival(const QDateTime &now);
    void catchUpFestival();
    void rollFestivalDay(const QDate &day);
    void emitFestivalAnimation(const QDate &day, const FestivalConfig &cfg);
    void speak(const QString &text, const QString &logTag, int volume = -1);
    void flushPendingSpeech();
    void maybePrecacheChime(const QDateTime &when);
    void maybePrecacheDivination();
    void scheduleClaim(int delayMs);
    void startRevealWait();
    void pollRevealChannel();
    void revealDivination();
    DivinationState loadDivinationState() const;
    void saveDivinationState(const DivinationState &state);

    Config m_cfg;
    ChimeConfig m_chimeCfg;
    FestivalConfig m_festivalCfg;
    DivinationConfig m_divinationCfg;
    VoiceChannel *m_voice = nullptr;
    BubbleTaggedFn m_bubble;
    std::function<bool(const QString &)> m_quietDefer;
    std::function<QDateTime()> m_now;

    QTimer m_tickTimer;
    QTimer m_speechRetryTimer;
    QTimer m_claimTimer;
    QTimer m_revealPollTimer;
    QTimer m_revealGapTimer;

    bool m_running = false;
    QString m_chimeFiredSlot;
    QString m_festivalDay;
    QSet<QString> m_festivalFired;

    struct PendingSpeech {
        bool active = false;
        QString text;
        QString logTag;
        int volume = -1;
    };
    PendingSpeech m_pending;
    int m_lastSpeechVolume = -1;
    QString m_precacheChimeSlot;
    QString m_precacheDivDay;

    bool m_claimDshEnabled = false;
    bool m_claimPluginEnabled = false;
    int m_claimBackoff = 1;
    int m_claimFastMs = 5000;
    int m_claimSlowMs = 60000;

    int m_tickMs = 20000;

    // 每日一签
    bool m_divRevealing = false;
    bool m_divHasQuote = false;
    DivinationQuote m_divQuote;
    int m_divPolls = 0;
    QDateTime m_divDeadline;
    int m_generation = 0;
    int m_divGapMs = 2800;
    int m_divPollMs = 150;
    int m_divMaxWaitMs = 6000;

    int m_chimeFires = 0;
    int m_festivalFires = 0;
    int m_divinationDraws = 0;
};

}  // namespace pet
