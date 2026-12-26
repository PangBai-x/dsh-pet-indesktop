#pragma once

#include <QFrame>
#include <QPointer>
#include <QRect>
#include <QString>

#include <functional>

#include "core/BubbleStyle.h"
#include "core/ChatBackground.h"
#include "ui/UiTheme.h"

class QLabel;
class QLineEdit;
class QPushButton;

namespace pet {

/// 快速对话气泡（M4-T25，移植自旧版 `pet/quick_chat.py` 的 QuickChatBubble）：
/// 点击桌宠头顶普通气泡弹出的头顶小输入框——「快速对话」标题 + 状态提示 +
/// 关闭；回复区（流式显示，超 150 字截断并提示「…（全文见聊天窗）」）与
/// 「去聊天窗」；底部输入框 + 发送（回车发送；生成中按钮变「停止」）。
///
/// 发送与流式回复走 AppController 的 DSH 管线（与完整对话窗共用会话），
/// 气泡自身只负责展示与交互：`sendRequested` 发给控制器，控制器判定可发送后
/// 回调 `beginReply` / `appendDelta` / `finishReply` / `showError`。
class QuickChatBubble : public QFrame {
    Q_OBJECT

public:
    /// 旧版 `_REPLY_PREVIEW_LIMIT`：气泡内回复展示上限（字）。
    static constexpr int kPreviewLimit = 150;
    static constexpr int kCardWidth = 360;

    explicit QuickChatBubble(const uitheme::Theme &theme, QWidget *parent = nullptr);

    /// 角色主题换肤（切换角色 / 保存设置后刷新 QSS）。
    void applyTheme(const uitheme::Theme &theme);
    /// 与桌宠气泡共用 self_talk_bubble_style 预设（旧版 quick_chat._preset 口径）。
    void setBubbleStyle(const QString &styleId);

    void setBackground(const chatbg::Background &background, int cardOpacity = 84);

    /// 摆到桌宠窗口矩形（全局坐标）正上方且水平居中；上方空间不足则落到下方；
    /// 夹回屏幕可用区域。显示并聚焦输入框。
    void showNear(const QRect &petGlobalRect);

    /// 直播捕获兼容（M4-T85，旧版 `quick_chat.set_capture_compat`，issue #62）：开启后
    /// 快速对话不再是独立的置顶 Tool 窗口，改为 ``host`` 的子控件——直播姬 / OBS 捕获
    /// 主窗时看得到也点得到。可用区随之从整块屏幕收窄为主窗矩形；主窗头顶放不下时向
    /// ``headroomRequester`` 申请透明余量（见下），气泡隐藏时收回。关闭后恢复独立窗口。
    void setCaptureCompat(bool on, QWidget *host = nullptr);
    bool captureCompat() const { return m_captureCompat; }

    /// 头顶余量申请出口（主窗的「向上长高、脚底不动」）：参数是要长出的像素，返回是否
    /// 真的改了尺寸；传 0 = 收回。子控件形态下快速对话要长在桌宠头顶上方，主窗不够高
    /// 就得先长。空 = 不申请（独立窗口形态用不着）。
    using HeadroomRequest = std::function<bool(int px)>;
    void setHeadroomRequester(HeadroomRequest requester) { m_headroom = std::move(requester); }

    /// 控制器判定可发送后调用：进入生成态（清空回复、提示「思考中…」、
    /// 清空并禁用输入，发送按钮变「停止」）。
    void beginReply(const QString &userText);
    /// 流式增量（累计全文；展示层超 150 字截断并附「…（全文见聊天窗）」）。
    void appendDelta(const QString &delta);
    /// 流中非正文事件（4.4.197，B10；旧版 quick_chat._activity）：本回合还没出字时，
    /// reasoning → 「深度思考中…」，其它（工具活动 status）→ 原文 trim 后最多 30 字。
    void showActivity(const QString &kind, const QString &text);
    /// 回合结束：completed 只清提示；其它原因提示「已停止」。恢复输入可用。
    void finishReply(const QString &reason);
    /// 请求失败 / 未启用 / 正忙：输出区显示「请求失败：…」，恢复输入可用。
    void showError(const QString &message);

    bool busy() const { return m_busy; }
    QString replyText() const { return m_replyFull; }
    QString displayText() const;
    QString hintText() const;
    QLineEdit *input() const { return m_input; }
    QPushButton *sendButton() const { return m_send; }
    QPushButton *openChatButton() const { return m_openChat; }
    QPushButton *closeButton() const { return m_close; }

signals:
    /// 回车 / 点「发送」且非生成态：携带 trim 后的文本（气泡不清空输入框，
    /// 由控制器在 beginReply 里清——校验失败时用户输入不丢）。
    void sendRequested(const QString &text);
    /// 生成中再点「发送/停止」：请求中止当前回合（控制器调 DSH cancelStream）。
    void stopRequested();
    /// 「去聊天窗」：打开完整对话窗。
    void openFullChatRequested();

protected:
    void paintEvent(QPaintEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void submit();
    void setBusy(bool busy);
    void renderReply();
    /// 按最近一次的桌宠矩形落位（独立形态按屏幕可用区；子控件形态按主窗矩形，
    /// 放不下先申请头顶余量）。
    void place();

    uitheme::Theme m_theme;
    QLabel *m_title = nullptr;
    QLabel *m_hint = nullptr;
    QPushButton *m_close = nullptr;
    QLabel *m_output = nullptr;
    QPushButton *m_openChat = nullptr;
    QPushButton *m_send = nullptr;
    QLineEdit *m_input = nullptr;
    QString m_replyFull;
    QString m_shownText;  ///< 展示区原文（M4-T31：展示区走 Markdown，displayText 仍返原文）
    bool m_busy = false;
    QString m_bubbleStyle = QStringLiteral("classic_top");
    bool m_captureCompat = false;     ///< 直播捕获兼容：是主窗的子控件而不是独立窗口
    QPointer<QWidget> m_captureHost;  ///< 子控件形态下的宿主（主窗；销毁后自动置空）
    HeadroomRequest m_headroom;       ///< 头顶余量申请出口（宿主注入）
    QRect m_lastPetRect;              ///< 最近一次 showNear 的桌宠矩形（切形态时重落位）
    chatbg::Background m_background;
    QPixmap m_bgSource;
    chatbg::PaintCache m_bgCache;
    int m_cardOpacity = 84;
};

}  // namespace pet
