#include "core/ProactiveScheduler.h"

#include <QDebug>

#include "core/VoiceChannel.h"

namespace pet {
namespace {

int bubbleMsForText(const QString &text) {
    return qMin(30000, 4000 + 90 * static_cast<int>(text.size()));
}

}  // namespace

ProactiveScheduler::ProactiveScheduler(QObject *parent) : QObject(parent) {
    m_now = []() { return QDateTime::currentDateTime(); };
    m_tickTimer.setSingleShot(false);
    connect(&m_tickTimer, &QTimer::timeout, this, &ProactiveScheduler::onTick);
    m_speechRetryTimer.setSingleShot(false);
    m_speechRetryTimer.setInterval(500);
    connect(&m_speechRetryTimer, &QTimer::timeout, this, &ProactiveScheduler::flushPendingSpeech);
    m_claimTimer.setSingleShot(true);
    connect(&m_claimTimer, &QTimer::timeout, this, [this]() {
        if (!m_claimDshEnabled)
            return;
        emit claimRequested();
    });
    m_revealPollTimer.setSingleShot(false);
    connect(&m_revealPollTimer, &QTimer::timeout, this, &ProactiveScheduler::pollRevealChannel);
    m_revealGapTimer.setSingleShot(true);
    connect(&m_revealGapTimer, &QTimer::timeout, this, &ProactiveScheduler::revealDivination);
}

void ProactiveScheduler::setConfig(const Config &cfg) {
    m_cfg = cfg;
    m_chimeCfg = chimeConfigFrom(cfg);
    m_festivalCfg = festivalConfigFrom(cfg);
    m_divinationCfg = divinationConfigFrom(cfg);
    if (m_running && m_festivalCfg.enabled)
        catchUpFestival();
}

void ProactiveScheduler::setVoiceChannel(VoiceChannel *voice) {
    m_voice = voice;
}

void ProactiveScheduler::setBubbleHandler(BubbleFn fn) {
    m_bubble = [fn = std::move(fn)](const QString &text, int durationMs, const QString &) {
        if (fn)
            fn(text, durationMs);
    };
}

void ProactiveScheduler::setTaggedBubbleHandler(BubbleTaggedFn fn) {
    m_bubble = std::move(fn);
}

void ProactiveScheduler::setQuietDeferHandler(std::function<bool(const QString &text)> fn) {
    m_quietDefer = std::move(fn);
}

void ProactiveScheduler::start() {
    if (m_running)
        return;
    m_running = true;
    catchUpFestival();
    maybePrecacheDivination();
    m_tickTimer.start(m_tickMs);
    if (m_claimDshEnabled)
        scheduleClaim(0);
}

void ProactiveScheduler::stop() {
    m_running = false;
    ++m_generation;
    m_divRevealing = false;
    m_pending.active = false;
    m_tickTimer.stop();
    m_speechRetryTimer.stop();
    m_claimTimer.stop();
    m_revealPollTimer.stop();
    m_revealGapTimer.stop();
}

void ProactiveScheduler::setNowProvider(std::function<QDateTime()> fn) {
    m_now = fn ? std::move(fn) : std::function<QDateTime()>([]() { return QDateTime::currentDateTime(); });
}

QDateTime ProactiveScheduler::now() const {
    return m_now ? m_now() : QDateTime::currentDateTime();
}

void ProactiveScheduler::setTickIntervalMs(int ms) {
    m_tickMs = qMax(10, ms);
    if (m_tickTimer.isActive())
        m_tickTimer.start(m_tickMs);
}

void ProactiveScheduler::setDivinationTiming(int gapMs, int pollMs, int maxWaitMs) {
    m_divGapMs = qMax(0, gapMs);
    m_divPollMs = qMax(1, pollMs);
    m_divMaxWaitMs = qMax(0, maxWaitMs);
}

void ProactiveScheduler::setClaimTiming(int fastMs, int slowMs) {
    m_claimFastMs = qMax(1, fastMs);
    m_claimSlowMs = qMax(1, slowMs);
}

void ProactiveScheduler::onTick() {
    const QDateTime when = now();
    tickChime(when);
    tickFestival(when);
    maybePrecacheDivination();
    flushPendingSpeech();
}

void ProactiveScheduler::tickChime(const QDateTime &when) {
    if (!m_chimeCfg.enabled)
        return;
    const QString slot = chimeSlot(when, m_chimeCfg);
    if (slot.isEmpty() || slot == m_chimeFiredSlot) {
        maybePrecacheChime(when);
        return;
    }
    // 同一分钟节日要语音播报时，报时让位（与旧 Python should_speak_at 同口径）。
    if (m_festivalCfg.enabled && m_festivalCfg.speak) {
        const QDateTime chimeTime =
            QDateTime::fromString(slot.left(16), QStringLiteral("yyyy-MM-ddTHH:mm"));
        if (chimeTime.isValid() && !festivalReminderSlot(chimeTime, m_festivalCfg).isEmpty())
            return;
    }
    m_chimeFiredSlot = slot;
    if (m_precacheChimeSlot == slot)
        m_precacheChimeSlot.clear();
    ++m_chimeFires;
    const QString sentence = buildChimeSentence(when, m_chimeCfg);
    const QString bubbleText = buildChimeBubbleSentence(when, m_chimeCfg);
    // 免打扰（M4-T18）：普通提醒压下并转存暂存，结束后统一汇报（槽位已盖，退出不补播）。
    if (m_quietDefer && m_quietDefer(bubbleText.isEmpty() ? sentence : bubbleText))
        return;
    if (m_chimeCfg.showBubble && m_bubble)
        m_bubble(bubbleText, 8000, QStringLiteral("语音报时"));
    speak(sentence, QStringLiteral("报时"));
    emit chimeSpoken(sentence);
}

void ProactiveScheduler::tickFestival(const QDateTime &when) {
    if (!m_festivalCfg.enabled)
        return;
    rollFestivalDay(when.date());
    const QString slot = festivalReminderSlot(when, m_festivalCfg);
    if (slot.isEmpty() || m_festivalFired.contains(slot))
        return;
    m_festivalFired.insert(slot);
    const int index = m_festivalFired.size() - 1;
    const QString text = buildFestivalText(when.date(), m_festivalCfg, index);
    if (text.isEmpty())
        return;
    ++m_festivalFires;
    if (m_quietDefer && m_quietDefer(text))
        return;
    if (m_bubble)
        m_bubble(text, 12000, QStringLiteral("节日提醒"));
    if (m_festivalCfg.speak)
        speak(text, QStringLiteral("节日提醒"));
    emit festivalSpoken(text);
    emitFestivalAnimation(when.date(), m_festivalCfg);
}

void ProactiveScheduler::catchUpFestival() {
    if (!m_festivalCfg.enabled)
        return;
    const QDateTime when = now();
    const QString slot = festivalStartupSlot(when, m_festivalCfg);
    if (slot.isEmpty() || m_festivalFired.contains(slot))
        return;
    rollFestivalDay(when.date());
    m_festivalFired.insert(slot);
    const QString text = buildFestivalText(when.date(), m_festivalCfg, 0);
    if (text.isEmpty())
        return;
    ++m_festivalFires;
    if (m_quietDefer && m_quietDefer(text))
        return;
    if (m_bubble)
        m_bubble(text, 12000, QStringLiteral("节日提醒"));
    if (m_festivalCfg.speak)
        speak(text, QStringLiteral("节日提醒"));
    emit festivalSpoken(text);
    emitFestivalAnimation(when.date(), m_festivalCfg);
    // 启动时刻恰好落在当天某个提醒分钟内：把本分钟的正式槽位一并盖戳，避免同分钟播两次。
    const QString due = festivalReminderSlot(when, m_festivalCfg);
    if (!due.isEmpty())
        m_festivalFired.insert(due);
}

void ProactiveScheduler::rollFestivalDay(const QDate &day) {
    const QString iso = day.toString(Qt::ISODate);
    if (m_festivalDay != iso) {
        m_festivalDay = iso;
        m_festivalFired.clear();
    }
}

void ProactiveScheduler::sayChimeNow() {
    const QDateTime when = now();
    const QString sentence = buildChimeSentence(when, m_chimeCfg);
    ++m_chimeFires;
    const QString bubbleText = buildChimeBubbleSentence(when, m_chimeCfg);
    if (m_quietDefer && m_quietDefer(bubbleText.isEmpty() ? sentence : bubbleText))
        return;
    if (m_chimeCfg.showBubble && m_bubble)
        m_bubble(bubbleText, 8000, QStringLiteral("语音报时"));
    speak(sentence, QStringLiteral("报时"));
    emit chimeSpoken(sentence);
}

void ProactiveScheduler::remindFestivalNow() {
    const QDateTime when = now();
    QString text = buildFestivalText(when.date(), m_festivalCfg, 0);
    if (text.isEmpty())
        text = noFestivalText();
    ++m_festivalFires;
    if (m_quietDefer && m_quietDefer(text))
        return;
    if (m_bubble)
        m_bubble(text, 12000, QStringLiteral("节日提醒"));
    if (m_festivalCfg.speak)
        speak(text, QStringLiteral("节日提醒"));
    emit festivalSpoken(text);
    emitFestivalAnimation(when.date(), m_festivalCfg);
}

void ProactiveScheduler::previewFestival(const Config &cfg) {
    const QDateTime when = now();
    const FestivalConfig festCfg = festivalConfigFrom(cfg);
    QString text = buildFestivalText(when.date(), festCfg, 0);
    if (text.isEmpty())
        text = noFestivalText();
    ++m_festivalFires;
    if (m_bubble)
        m_bubble(text, 12000, QStringLiteral("节日提醒"));
    if (festCfg.speak)
        speak(text, QStringLiteral("节日提醒"));
    emit festivalSpoken(text);
    emitFestivalAnimation(when.date(), festCfg);
}

void ProactiveScheduler::emitFestivalAnimation(const QDate &day, const FestivalConfig &cfg) {
    if (!cfg.animation)
        return;
    const QVector<const Festival *> hits = festivalsOn(day, cfg);
    if (hits.isEmpty())
        return;
    const Festival *first = hits.first();
    emit festivalAnimationRequested(first->name,
                                    first->id == QLatin1String("birthday"));
}

void ProactiveScheduler::previewChime(const Config &cfg) {
    const QDateTime when = now();
    const ChimeConfig chimeCfg = chimeConfigFrom(cfg);
    const QString sentence = buildChimeSentence(when, chimeCfg);
    const QString bubbleText = buildChimeBubbleSentence(when, chimeCfg);
    ++m_chimeFires;
    if (chimeCfg.showBubble && m_bubble)
        m_bubble(bubbleText, 12000, QStringLiteral("语音报时"));
    speak(sentence, QStringLiteral("报时"), chimeCfg.volume);
    emit chimeSpoken(sentence);
}

void ProactiveScheduler::speak(const QString &text, const QString &logTag, int volume) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return;
    // 报时/节日/抽签复用报时语音通道，音量统一取 `voice_chime_volume`（旧版口径），
    // 不动 VoiceChannel 默认音量（回复朗读仍用 chat_reply_voice_volume）。
    const int vol = volume >= 0 ? qBound(0, volume, 100)
                                : (m_chimeCfg.volume >= 0 ? m_chimeCfg.volume : 80);
    m_lastSpeechVolume = vol;
    if (m_voice == nullptr) {
        qWarning().noquote() << QStringLiteral("%1：语音通道不可用，本次只出文字").arg(logTag);
        return;
    }
    if (m_voice->isBusy()
        || !m_voice->speak(trimmed, QString(), QString(), logTag, vol)) {
        // 通道忙：只留最新一条待播（后来的覆盖前面的），每 500ms 重试。
        m_pending.active = true;
        m_pending.text = trimmed;
        m_pending.logTag = logTag;
        m_pending.volume = vol;
        m_speechRetryTimer.start();
        return;
    }
    emit speechQueued(trimmed, logTag);
}

void ProactiveScheduler::flushPendingSpeech() {
    if (!m_pending.active)
        return;
    if (m_voice == nullptr) {
        m_pending.active = false;
        m_speechRetryTimer.stop();
        return;
    }
    if (m_voice->isBusy())
        return;
    const PendingSpeech next = m_pending;
    m_pending.active = false;
    m_speechRetryTimer.stop();
    if (!m_voice->speak(next.text, QString(), QString(), next.logTag, next.volume)) {
        m_pending = next;
        m_speechRetryTimer.start();
        return;
    }
    emit speechQueued(next.text, next.logTag);
}

void ProactiveScheduler::maybePrecacheChime(const QDateTime &when) {
    if (m_voice == nullptr || !m_chimeCfg.enabled)
        return;
    const int nextSecs = nextChimeInSeconds(when, m_chimeCfg);
    if (nextSecs <= 0 || nextSecs > 60)
        return;
    const QDateTime nextAt = when.addSecs(nextSecs);
    const QString nextSlot = chimeSlot(nextAt, m_chimeCfg);
    if (nextSlot.isEmpty() || nextSlot == m_chimeFiredSlot ||
        nextSlot == m_precacheChimeSlot || m_voice->precacheBusy())
        return;
    const QString sentence = buildChimeSentence(nextAt, m_chimeCfg);
    if (m_voice->precache(sentence, QString(), QString())) {
        m_precacheChimeSlot = nextSlot;
        qInfo().noquote() << QStringLiteral("报时：预合成下一报时（%1 秒后）").arg(nextSecs);
    }
}

void ProactiveScheduler::maybePrecacheDivination() {
    if (m_voice == nullptr || !m_divinationCfg.enabled || !m_divinationCfg.speak)
        return;
    const QDate today = now().date();
    const QString iso = today.toString(Qt::ISODate);
    if (m_precacheDivDay == iso || m_voice->precacheBusy())
        return;
    const DivinationState state = loadDivinationState();
    const DivinationQuote *quote = nullptr;
    if (state.date == iso) {
        if (const DivinationQuote *kept = divinationQuoteById(state.quoteId))
            quote = kept;
    }
    if (quote == nullptr) {
        QSet<int> drawn;
        for (int id : state.drawn)
            drawn.insert(id);
        quote = &drawDivinationForDay(today, drawn);
    }
    // 两段都排进预合成队列（「抽签中...」+ 今日签文）；队列顺序合成并落本地缓存。
    if (m_voice->precache(divinationWaitingText(), QString(), QString()) &&
        m_voice->precache(divinationSpeechText(*quote), QString(), QString())) {
        m_precacheDivDay = iso;
        qInfo().noquote() << QStringLiteral("[抽签] 语音已预热（起手 + 今天的签文）");
    }
}

// ── 每日一签 ──────────────────────────────────────────────────────────────

DivinationState ProactiveScheduler::loadDivinationState() const {
    return cleanDivinationState(m_cfg.divinationState);
}

void ProactiveScheduler::saveDivinationState(const DivinationState &state) {
    m_cfg.divinationState = divinationStateToJson(state);
    emit divinationStateChanged(m_cfg.divinationState);
}

bool ProactiveScheduler::hintOnInteraction() {
    if (!m_divinationCfg.enabled || !m_divinationCfg.hint)
        return false;
    const QString today = now().date().toString(Qt::ISODate);
    DivinationState state = loadDivinationState();
    if (state.date == today && state.quoteId > 0)
        return false;
    if (state.hintDate == today)
        return false;
    const QString text = divinationHintText();
    // 免打扰（4.4.195，旧版 divination/service.py::_bubble → defer_quiet）：提示文案
    // 进暂存队列、不冒泡；hint_date 照旧落状态（一天仍只提示一次）。
    if (m_quietDefer && m_quietDefer(text)) {
        state.hintDate = today;
        saveDivinationState(state);
        return true;
    }
    if (m_bubble)
        m_bubble(text, bubbleMsForText(text), QStringLiteral("每日一签"));
    state.hintDate = today;
    saveDivinationState(state);
    return true;
}

void ProactiveScheduler::drawDivinationNow() {
    if (!m_divinationCfg.enabled || m_divRevealing)
        return;
    const QDateTime when = now();
    const QDate today = when.date();
    const QString todayIso = today.toString(Qt::ISODate);
    DivinationState state = loadDivinationState();
    const DivinationQuote *quote = nullptr;
    bool newly = false;
    if (state.date == todayIso && state.quoteId > 0)
        quote = divinationQuoteById(state.quoteId);
    if (quote == nullptr) {
        QSet<int> drawn;
        for (int id : state.drawn)
            drawn.insert(id);
        quote = &drawDivinationForDay(today, drawn);
        QList<int> drawnList = state.drawn;
        drawnList.append(quote->id);
        QSet<int> unique;
        for (int id : drawnList)
            unique.insert(id);
        if (unique.size() >= divinationQuotes().size())
            drawnList.clear();  // 一轮走满 48 支 → 开新一轮
        state.date = todayIso;
        state.quoteId = quote->id;
        state.drawn = drawnList;
        saveDivinationState(state);
        newly = true;
    }
    m_divQuote = *quote;
    m_divHasQuote = true;
    ++m_divinationDraws;
    ++m_generation;
    m_divRevealing = true;
    m_divPolls = 0;
    m_divDeadline = when.addMSecs(m_divMaxWaitMs);
    const QString waiting = divinationWaitingText();
    // 免打扰（4.4.195，旧版 _bubble / _speak respect_quiet）：气泡文案进暂存队列，
    // 语音一并静音（不额外暂存语音文案）；抽签状态照常推进、到点仍揭签。
    const bool quiet = m_quietDefer && m_quietDefer(waiting);
    if (!quiet) {
        if (m_bubble)
            m_bubble(waiting, bubbleMsForText(waiting), QStringLiteral("每日一签"));
        if (m_divinationCfg.speak)
            speak(waiting, QStringLiteral("抽签"));
    }
    qInfo().noquote() << QStringLiteral("[抽签] 签号 %1（%2）· %3").arg(m_divQuote.id).arg(
        newly ? QStringLiteral("新抽") : QStringLiteral("当天重现"), m_divQuote.title);
    startRevealWait();
}

void ProactiveScheduler::previewDivination(const Config &cfg) {
    m_divinationCfg = divinationConfigFrom(cfg);
    m_divinationCfg.enabled = true;  // 试听按钮即使在停用态也应走一遍
    drawDivinationNow();
}

void ProactiveScheduler::startRevealWait() {
    m_revealGapTimer.stop();
    pollRevealChannel();
}

void ProactiveScheduler::pollRevealChannel() {
    if (!m_divRevealing) {
        m_revealPollTimer.stop();
        return;
    }
    ++m_divPolls;
    const bool idle = (m_voice == nullptr) || !m_voice->isBusy();
    const bool timedOut = m_divPolls > 60 || now() >= m_divDeadline;
    if (idle || timedOut) {
        m_revealPollTimer.stop();
        m_revealGapTimer.start(m_divGapMs);
        return;
    }
    if (!m_revealPollTimer.isActive())
        m_revealPollTimer.start(m_divPollMs);
}

void ProactiveScheduler::revealDivination() {
    if (!m_divRevealing || !m_divHasQuote)
        return;
    m_divRevealing = false;
    const DivinationQuote quote = m_divQuote;
    const QString detail = divinationCardLines(quote).join(QStringLiteral("\n"));
    // 免打扰（4.4.195）：签文气泡进暂存队列、语音静音；divinationDrawn 照常发出。
    const bool quiet = m_quietDefer && m_quietDefer(detail);
    if (!quiet) {
        if (m_bubble)
            m_bubble(detail, bubbleMsForText(detail), QStringLiteral("每日一签"));
        if (m_divinationCfg.speak)
            speak(divinationSpeechText(quote), QStringLiteral("抽签"));
    }
    emit divinationDrawn(quote.id);
}

// ── 主动唤醒取件（R26）───────────────────────────────────────────────────

void ProactiveScheduler::setClaimEnabled(bool dshEnabled) {
    m_claimDshEnabled = dshEnabled;
    if (!dshEnabled) {
        m_claimTimer.stop();
        m_claimBackoff = 1;
        m_claimPluginEnabled = false;
        return;
    }
    if (m_running && !m_claimTimer.isActive())
        scheduleClaim(0);
}

void ProactiveScheduler::scheduleClaim(int delayMs) {
    if (!m_claimDshEnabled)
        return;
    m_claimTimer.start(qMax(0, delayMs));
}

int ProactiveScheduler::claimIntervalMs() const {
    const int base = m_claimPluginEnabled ? m_claimFastMs : m_claimSlowMs;
    return base * m_claimBackoff;
}

void ProactiveScheduler::onProactiveClaim(bool ok, bool enabled,
                                          const QList<ProactiveItem> &items,
                                          const QString &error) {
    if (!ok) {
        m_claimBackoff = qMin(m_claimBackoff * 2, 20);
        if (!error.isEmpty()) {
            qWarning().noquote() << QStringLiteral("主动唤醒取件失败（%1 秒后重试）：%2")
                                        .arg(claimIntervalMs() / 1000)
                                        .arg(error);
        }
        scheduleClaim(claimIntervalMs());
        return;
    }
    m_claimBackoff = 1;
    m_claimPluginEnabled = enabled;
    if (!items.isEmpty())
        emit proactiveItemsArrived(items);
    scheduleClaim(claimIntervalMs());
}

}  // namespace pet
