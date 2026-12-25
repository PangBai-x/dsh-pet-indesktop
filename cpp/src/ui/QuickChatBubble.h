#pragma once

#include <QFrame>
#include <QRect>
#include <QString>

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

    void setBackground(const chatbg::Background &background, int cardOpacity = 84);

    /// 摆到桌宠窗口矩形（全局坐标）正上方且水平居中；上方空间不足则落到下方；
    /// 夹回屏幕可用区域。显示并聚焦输入框。
    void showNear(const QRect &petGlobalRect);

    /// 控制器判定可发送后调用：进入生成态（清空回复、提示「思考中…」、
    /// 清空并禁用输入，发送按钮变「停止」）。
    void beginReply(const QString &userText);
    /// 流式增量（累计全文；展示层超 150 字截断并附「…（全文见聊天窗）」）。
    void appendDelta(const QString &delta);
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
    void closeEvent(QCloseEvent *event) override;
    bool event(QEvent *event) override;

private:
    void submit();
    void setBusy(bool busy);
    void renderReply();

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
    chatbg::Background m_background;
    QPixmap m_bgSource;
    chatbg::PaintCache m_bgCache;
    int m_cardOpacity = 84;
};

}  // namespace pet
