#pragma once

#include <QElapsedTimer>
#include <QString>

#include <functional>

namespace pet::chatlink {

/// 对话窗 ↔ 桌宠联动（M4-T81）：旧版 `pet/chat/pet_link.py` 的状态泡，加上
/// `window_alerts` 的语音绑定气泡（4.4.69）。
///
/// 纯协调器——气泡 / 点击锁 / 桌面通知 /「这条回复会不会真的被念出来」全部由调用方
/// 注入，自己只管口径与时序，可以脱离窗口单测。时序：
///
/// - `replyStarted`：头顶冒「正在想怎么回答…」（2.2s）；
/// - `replyDelta`：流式期间把已出的字（截 60 字）冒成状态泡，按 `streamRefreshMs` 节流；
/// - `replyFinished`：回复**全文**上屏。会朗读的回复与语音绑定——暂停倒计时、锁住
///   点击互动，等**最后一句**念完（`speechSentenceFinished` 尾句对上）才收；
///   合成失败 / 被拒 / 用户停止（`speechSentenceDropped` / `speechStopped`）则解绑，
///   气泡按兜底时长自己收。聊天窗不在前台时另发桌面通知「对话完成」。
/// - `replyFailed`：错误状态泡（截 80 字）+ 桌面通知（认证失败 →「需要授权」）。
///
/// 一个头顶气泡位：新气泡上屏，旧绑定就等不到它的尾句了——每次上屏前先把旧绑定
/// 摘掉（放行点击），不留永远对不上的旧账。

/// 状态泡（思考 / 流式 / 出错）停留时长。
constexpr int kStatusBubbleMs = 2200;
/// 流式状态泡最多带多少字（旧版 ``text[:60]``）。
constexpr int kStreamBubbleChars = 60;
/// 错误状态泡最多带多少字（旧版 ``text[:80]``）。
constexpr int kErrorBubbleChars = 80;

QString thinkingText();
QString streamBubbleText(const QString &textSoFar);
QString errorBubbleText(const QString &message);
/// 语音绑定气泡的兜底时长：4s + 300ms/字，钳 8s–180s（旧版 `_speech_bubble_ms`）。
int speechBoundMs(const QString &text);
/// 普通回复气泡：4s + 150ms/字，钳 20s 以内，下限 ``floorMs``（文件解读 6s）。
int replyBubbleMs(const QString &text, int floorMs = 4000);
/// 认证 / 授权类失败（旧版 `_looks_like_authorization_error` 的关键字表）。
bool looksLikeAuthorizationError(const QString &text);

/// 桌面通知点击后做什么。
enum class NoticeAction {
    None,             ///< 不带动作
    FocusChat,        ///< 跳回对话窗
    OpenAuthSettings, ///< 打开设置检查连接口令
};

class ChatPetLink {
public:
    /// 气泡上屏：返回 false = 气泡位被占 / 桌宠不可用，没上屏。
    using BubbleFn = std::function<bool(const QString &text, bool hold, int durationMs)>;
    /// 绑定的气泡念完了：只有当前气泡仍是 ``boundText`` 才收（被新内容顶掉时不关别人的）。
    using DismissFn = std::function<void(const QString &boundText)>;
    /// 解绑时恢复气泡剩余倒计时（气泡按兜底时长自己收）。
    using ReleaseHoldFn = std::function<void()>;
    /// 点击互动锁：非空 = 锁住直到这条气泡结束；空串 = 解锁。
    using ClickLockFn = std::function<void(const QString &boundText)>;
    using NotifyFn = std::function<bool(const QString &title, const QString &message,
                                        NoticeAction action)>;
    /// 这条回复会不会真的被念出来（问在用的朗读器，不只看配置键）。
    using WillSpeakFn = std::function<bool(const QString &reply)>;
    /// 朗读器还有句子排队 / 通道还在出声。
    using PendingFn = std::function<bool()>;

    void setBubbleHandler(BubbleFn fn) { m_bubble = std::move(fn); }
    void setDismissHandler(DismissFn fn) { m_dismiss = std::move(fn); }
    void setReleaseHoldHandler(ReleaseHoldFn fn) { m_releaseHold = std::move(fn); }
    void setClickLockHandler(ClickLockFn fn) { m_clickLock = std::move(fn); }
    void setNotifyHandler(NotifyFn fn) { m_notify = std::move(fn); }
    void setWillSpeakHandler(WillSpeakFn fn) { m_willSpeak = std::move(fn); }
    void setSpeechPendingHandler(PendingFn fn) { m_speechPending = std::move(fn); }
    /// 流式状态泡的最小刷新间隔（默认 150ms）。
    void setStreamRefreshMs(int ms) { m_streamRefreshMs = qMax(0, ms); }

    /// 请求发出：思考状态泡。
    void replyStarted();
    /// 收到新字：流式状态泡（``textSoFar`` 是到目前位置为止的整段回复）。
    void replyDelta(const QString &textSoFar);
    /// 回复完成。``chatActive`` = 对话窗在前台（ true 时不发桌面通知）；
    /// ``prefix`` 非空 = 文件解读（「解读完成：」前缀、不通知、时长下限 6s）。
    void replyFinished(const QString &reply, bool chatActive, const QString &prefix = QString());
    /// 请求失败：错误状态泡 + 桌面通知。
    void replyFailed(const QString &message, bool chatActive);

    /// 音频通道回报一句念完：是绑定的最后一句 → 收气泡、解锁。
    void speechSentenceFinished(const QString &spoken);
    /// 一句没念出来（合成失败 / 插件拒念 / 跳过）：没有剩下的要念了才解绑。
    void speechSentenceDropped();
    /// 朗读被停掉（用户停止 / 开始录音 / 关掉「念出回复」）：立即解绑。
    void speechStopped();

    bool bound() const { return !m_boundText.isEmpty(); }
    QString boundText() const { return m_boundText; }

private:
    void abortBound();
    bool bindSpeechBound(const QString &text);

    BubbleFn m_bubble;
    DismissFn m_dismiss;
    ReleaseHoldFn m_releaseHold;
    ClickLockFn m_clickLock;
    NotifyFn m_notify;
    WillSpeakFn m_willSpeak;
    PendingFn m_speechPending;
    QString m_boundText;
    int m_streamRefreshMs = 150;
    bool m_streamShown = false;
    QElapsedTimer m_streamClock;
};

}  // namespace pet::chatlink
