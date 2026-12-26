#include "core/ReplySpeechReader.h"

#include "core/SpeechText.h"

#include <algorithm>

namespace pet {

namespace {
constexpr int kPumpIntervalMs = 250;
constexpr int kMaxSentenceChars = 80;
}  // namespace

ReplySpeechReader::ReplySpeechReader(QObject *parent) : QObject(parent) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(kPumpIntervalMs);
    connect(&m_timer, &QTimer::timeout, this, [this]() {
        m_pumpScheduled = false;
        pump();
    });
}

bool ReplySpeechReader::enabled() const {
    if (!m_enabled)
        return false;
    return m_enabled();
}

void ReplySpeechReader::feed(const QString &text, const QString &sessionId,
                            const QString &entry, const QString &source, int priority) {
    if (!enabled())
        return;
    m_manual = false;
    const QStringList sentences = speech::splitSentences(text, kMaxSentenceChars);
    if (sentences.isEmpty())
        return;
    const QString sourceKey = source.trimmed();
    const int effectivePriority = priority >= 0 ? priority : (sourceKey.isEmpty() ? 0 : 2);
    // 只替换同源未播句；跨源按优先级稳定排序（同级保持先到先念），正在播的不打断。
    QList<QueuedSentence> kept;
    for (const QueuedSentence &item : m_queue) {
        if (item.source != sourceKey)
            kept.append(item);
    }
    for (const QString &sentence : sentences)
        kept.append(QueuedSentence{sentence, sessionId, entry, sourceKey, effectivePriority});
    std::stable_sort(kept.begin(), kept.end(),
                     [](const QueuedSentence &a, const QueuedSentence &b) {
                         return a.priority < b.priority;
                     });
    m_queue = kept;
    emit fed(static_cast<int>(sentences.size()));
    pump();
}

bool ReplySpeechReader::speakNow(const QString &text, const QString &sessionId,
                                 const QString &entry) {
    const QStringList sentences = speech::splitSentences(text, kMaxSentenceChars);
    if (sentences.isEmpty())
        return false;
    m_queue.clear();
    for (const QString &sentence : sentences)
        m_queue.append(QueuedSentence{sentence, sessionId, entry,
                                      QStringLiteral("manual"), 0});
    m_manual = true;
    emit fed(static_cast<int>(sentences.size()));
    pump();
    return true;
}

void ReplySpeechReader::pump() {
    m_pumpScheduled = false;
    if (m_timer.isActive())
        m_timer.stop();
    if (!enabled() && !m_manual) {
        m_queue.clear();
        return;
    }
    if (m_queue.isEmpty()) {
        m_manual = false;
        return;
    }
    if (m_channelIdle && !m_channelIdle()) {
        schedulePump();
        return;
    }
    if (!m_speak) {
        m_queue.clear();
        return;
    }
    const QueuedSentence sentence = m_queue.takeFirst();
    m_speak(sentence.text, sentence.sessionId, sentence.entry);
    if (!m_queue.isEmpty())
        schedulePump();
}

void ReplySpeechReader::stop() {
    m_pumpScheduled = false;
    m_manual = false;
    if (m_timer.isActive())
        m_timer.stop();
    m_queue.clear();
}

void ReplySpeechReader::schedulePump() {
    if (m_pumpScheduled)
        return;
    m_pumpScheduled = true;
    m_timer.start();
}

}  // namespace pet
