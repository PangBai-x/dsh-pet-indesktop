#pragma once

#include <QFrame>
#include <QImage>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>

#include "core/DshProtocol.h"
#include "core/ScreenAskSession.h"
#include "ui/UiTheme.h"

class QHBoxLayout;
class QLabel;
class QLineEdit;
class QMouseEvent;
class QPushButton;
class QScrollArea;
class QSizeGrip;
class QVBoxLayout;

namespace pet {

/// 截图问答浮窗（M4-T54，移植自旧版 `pet/screen_capture/ask_dialog.py`）：
/// 框选 → 图以缩略图 chip 躺在输入栏上方 → **用户自己打字点「发送」才出网**，
/// 可多轮追问。窗口本身就是确认面，打开时一个字节都不发。
///
/// 隐私：选区图只在内存编码成 JPEG（不落盘），唯一出口是宿主接入的 DSH 会话；
/// 首轮带图与 OCR 参考文字，后续纯文本（DSH 会话自带历史）。
/// 网络发送由宿主 AppController 处理，浮窗只发 `sendRequested` 信号。
class ScreenAskDialog : public QFrame {
    Q_OBJECT

public:
    explicit ScreenAskDialog(const uitheme::Theme &theme, QWidget *parent = nullptr);

    /// 开新会话：换缩略图、清消息、递增会话代号（旧会话迟到回复凭代号丢弃）。
    /// ``belowGlobal`` = 选区全局矩形，窗口摆在其正下方；返回是否成功（空图失败）。
    bool startWithImage(const QImage &image, const QString &contextText = QString(),
                        const QRect &belowGlobal = QRect());

    /// 发送输入框当前问题（空输入走默认问法）；发送中/无会话返回 false。
    bool sendCurrent();

    /// 宿主收到答复后回灌（代号不符丢弃）；追加一条 AI 消息并解除发送锁。
    void appendReply(const QString &text, int generation);
    /// 宿主报告失败；显示错误状态并解除发送锁。
    void setError(const QString &reason, int generation);
    /// 手工设置发送锁（宿主请求已受理时）。
    void setBusy(bool busy);

    int generation() const { return m_session.generation(); }
    bool isSending() const { return m_sending; }
    QString statusText() const;
    QString chipText() const;
    int messageCount() const;
    QLineEdit *input() const { return m_input; }

signals:
    /// 用户点「发送」：宿主负责把图与文字送入 DSH（entry = "pet-shot"）。
    void sendRequested(const QString &text,
                       const QList<dsh::ImageAttachment> &images, int generation);

protected:
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void buildUi();
    void appendBubble(const QString &text, const QString &role);
    void clearMessages();
    void setStatus(const QString &text);
    void showBelow(const QRect &anchorGlobal);
    void onSendRequested();

    uitheme::Theme m_theme;
    screenask::Session m_session;
    bool m_sending = false;
    bool m_userMoved = false;
    bool m_pendingBelow = false;
    QRect m_pendingAnchor;
    QPoint m_dragOffset;
    QPoint m_userPos;
    QSize m_userSize;

    QLabel *m_thumb = nullptr;
    QLabel *m_chipText = nullptr;
    QScrollArea *m_scroll = nullptr;
    QWidget *m_messagesHost = nullptr;
    QVBoxLayout *m_messages = nullptr;
    QLabel *m_statusLabel = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_sendButton = nullptr;
    QSizeGrip *m_grip = nullptr;
};

}  // namespace pet
