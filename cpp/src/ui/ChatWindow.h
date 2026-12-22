#pragma once

#include <QDialog>
#include <QList>

#include "core/DshProtocol.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTextBrowser;

namespace pet {

/// 对话窗（M2b）：展示 DSH 历史与流式回复、工具活动行、错误提示；
/// 输入框发送/停止由控制器转给 DshClient。
///
/// 本窗只做界面：不联网、不持有配置；连接状态与结果由 AppController 驱动。
class ChatWindow : public QDialog {
    Q_OBJECT

public:
    explicit ChatWindow(QWidget *parent = nullptr);

    /// 标题栏连接信息：未启用显示提示；启用显示「入口 @ 地址」。
    void setConnectionState(bool enabled, const QString &baseUrl, const QString &entry);
    /// 会话元数据（来自 /pet/v1/sessions 响应）：档名 / 角色卡名 / 会话标题。
    void setSessionContext(const QString &slotName, const QString &cardName,
                           const QString &title);
    void clearSessionContext();

    // ---- 转写区 ----
    void clearTranscript();
    void appendUserMessage(const QString &text);
    void appendAssistantMessage(const QString &text);
    void appendHistory(const QList<dsh::HistoryRow> &rows);
    void beginAssistantReply();
    void appendAssistantDelta(const QString &text);
    void appendActivity(const QString &label);
    void finishAssistantReply(const QString &reason);
    void appendNotice(const QString &text);
    void showError(const QString &message);

    /// 状态栏提示（「正在回复…」/「空闲」/自定义）。
    void showStatus(const QString &message);
    void setBusy(bool busy);
    bool isBusy() const { return m_busy; }

    void clearInput();
    void restoreInput(const QString &text);
    QString inputText() const;
    QString transcriptPlainText() const;
    QString connectionText() const;
    QString sessionContextText() const;
    bool sendEnabled() const;

public slots:
    void submitInput();

signals:
    void sendRequested(const QString &text);
    void stopRequested();

protected:
    void showEvent(QShowEvent *event) override;

private:
    void appendBlock(const QString &html);
    void appendNoticeWithColor(const QString &text, const QString &color);

    QLabel *m_connLabel = nullptr;
    QLabel *m_sessionLabel = nullptr;
    QTextBrowser *m_view = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_send = nullptr;
    QPushButton *m_stop = nullptr;
    QLabel *m_status = nullptr;

    bool m_busy = false;
    bool m_replyOpen = false;
    bool m_hasContent = false;
};

}  // namespace pet
