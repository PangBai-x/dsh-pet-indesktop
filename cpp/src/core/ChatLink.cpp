#include "core/ChatLink.h"

#include "core/SpeechText.h"

#include <utility>

namespace pet::chatlink {

namespace {

/// 一句「念出来的话」的尾巴：去所有空白，再去掉句末标点（旧版 `_speech_tail`）。
QString speechTail(const QString &text) {
    QString value = text;
    value.removeIf([](QChar ch) { return ch.isSpace(); });
    while (!value.isEmpty() && QString(QStringLiteral("。！？!?.,，、…")).contains(value.back()))
        value.chop(1);
    return value;
}

/// 绑定气泡「最后会念出的那句」的尾巴：气泡里是原文（可能带 markdown / 括号舞台指示），
/// 音频通道回报的是 `cleanForSpeech` / `splitSentences` 之后的句子——先按朗读口径
/// 清洗再取尾，带「（尾巴摇）」尾随动作的回复才对得上（旧版 `_speech_bound_tail`）。
QString boundTail(const QString &bound) {
    return speechTail(speech::tailSentence(bound));
}

}  // namespace

QString thinkingText() {
    return QStringLiteral("正在想怎么回答…");
}

QString streamBubbleText(const QString &textSoFar) {
    return textSoFar.trimmed().left(kStreamBubbleChars);
}

QString errorBubbleText(const QString &message) {
    return message.trimmed().left(kErrorBubbleChars);
}

int speechBoundMs(const QString &text) {
    return qBound(8000, qRound((4.0 + text.size() * 0.30) * 1000.0), 180000);
}

int replyBubbleMs(const QString &text, int floorMs) {
    return qMax(floorMs, qMin(20000, 4000 + text.size() * 150));
}

bool looksLikeAuthorizationError(const QString &text) {
    const QString lowered = text.toLower();
    static const QStringList tokens = {
        QStringLiteral("401"),         QStringLiteral("403"),
        QStringLiteral("unauthorized"), QStringLiteral("authentication"),
        QStringLiteral("api key"),     QStringLiteral("认证失败"),
        QStringLiteral("未授权"),       QStringLiteral("授权")};
    for (const QString &token : tokens) {
        if (lowered.contains(token))
            return true;
    }
    return false;
}

void ChatPetLink::replyStarted() {
    m_streamShown = false;
    abortBound();
    if (m_bubble)
        m_bubble(thinkingText(), false, kStatusBubbleMs);
}

void ChatPetLink::replyDelta(const QString &textSoFar) {
    const QString text = textSoFar.trimmed();
    if (text.isEmpty() || !m_bubble)
        return;
    if (m_streamShown && m_streamClock.isValid() && m_streamClock.elapsed() < m_streamRefreshMs)
        return;
    abortBound();  // 状态泡上屏就顶掉了绑定气泡
    if (m_bubble(streamBubbleText(text), false, kStatusBubbleMs)) {
        m_streamShown = true;
        m_streamClock.start();
    }
}

void ChatPetLink::replyFinished(const QString &reply, bool chatActive, const QString &prefix) {
    m_streamShown = false;
    abortBound();
    QString text = reply.trimmed();
    if (!text.isEmpty()) {
        if (!prefix.isEmpty())
            text = prefix + text;
        // 会朗读的回复与语音绑定（4.4.69）：气泡上屏失败（提醒占着气泡位）就不绑。
        const bool bound = m_willSpeak && m_willSpeak(reply) && bindSpeechBound(text);
        if (!bound && m_bubble)
            m_bubble(text, false, replyBubbleMs(text, prefix.isEmpty() ? 4000 : 6000));
    }
    if (!chatActive && prefix.isEmpty() && m_notify) {
        m_notify(QStringLiteral("对话完成"), QStringLiteral("AI 已回复完成，点击查看。"),
                 NoticeAction::FocusChat);
    }
}

void ChatPetLink::replyFailed(const QString &message, bool chatActive) {
    m_streamShown = false;
    abortBound();
    if (m_bubble)
        m_bubble(errorBubbleText(message), false, kStatusBubbleMs);
    if (chatActive || !m_notify)
        return;
    if (looksLikeAuthorizationError(message)) {
        m_notify(QStringLiteral("需要授权"),
                 QStringLiteral("连接返回认证失败，点击打开设置检查连接口令。"),
                 NoticeAction::OpenAuthSettings);
    } else {
        m_notify(QStringLiteral("生成失败"),
                 QStringLiteral("对话生成失败：%1").arg(message.left(100)), NoticeAction::None);
    }
}

void ChatPetLink::speechSentenceFinished(const QString &spoken) {
    const QString spokenTail = speechTail(spoken);
    if (m_boundText.isEmpty() || spokenTail.isEmpty())
        return;
    if (!boundTail(m_boundText).endsWith(spokenTail))
        return;  // 不是这条的最后一句
    const QString bound = std::exchange(m_boundText, QString());
    if (m_clickLock)
        m_clickLock(QString());
    if (m_dismiss)
        m_dismiss(bound);
}

void ChatPetLink::speechSentenceDropped() {
    if (m_boundText.isEmpty())
        return;
    // 后面还有句子要念：等下去；没剩了（最后一句没念出来）才解绑。
    if (m_speechPending && m_speechPending())
        return;
    abortBound();
}

void ChatPetLink::speechStopped() {
    abortBound();
}

void ChatPetLink::abortBound() {
    if (m_boundText.isEmpty())
        return;
    m_boundText.clear();
    if (m_clickLock)
        m_clickLock(QString());
    // 不收气泡：回复已经上屏，用户还在读——只是不再等那个不会来的「念完了」。
    if (m_releaseHold)
        m_releaseHold();
}

bool ChatPetLink::bindSpeechBound(const QString &text) {
    if (!m_bubble || !m_bubble(text, true, speechBoundMs(text)))
        return false;
    m_boundText = text;
    if (m_clickLock)
        m_clickLock(text);
    return true;
}

}  // namespace pet::chatlink
