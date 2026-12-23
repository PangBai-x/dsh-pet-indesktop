#pragma once

#include <QDialog>
#include <QList>
#include <QMap>

#include "core/ChatBackground.h"
#include "core/DshProtocol.h"
#include "ui/UiTheme.h"

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace pet {

/// 对话窗（M2b）：展示 DSH 历史与流式回复、工具活动行、错误提示；
/// 输入框发送/停止由控制器转给 DshClient。
///
/// M2b-2：拖入图片文件 / 从剪贴板粘贴图片 → 作为待发送附件随下一条消息发出；
/// 拖入文本文件 → 通过 `interpretFilesRequested` 交给控制器走 pet-files 文件解读。
///
/// M4-T11R：对齐重构前 chat 的左侧会话列表——按 DSH 入口分会话
/// （pet-ai「AI 对话」/ pet-files「文件识别」/ pet-screen「看看屏幕」/
/// pet-shot「截图提问」），各会话独立气泡区，左侧切换；控制器在发送/回复
/// 前后用 `switchSession(entry)` 把回合写进对应会话。
/// 4.4.95 对齐旧版 D103：侧栏 = DSH 里真实存在的会话投影（`setSessionEntries`
/// 由控制器拉总览后重建），不写死入口清单；只有 pet-ai 可以继续聊，
/// 其余入口只读（旧版 `_DSH_CHAT_ENTRY` 口径）。打开窗口 / 切会话自动滚到
/// 最新一条（旧版 rangeChanged 贴底跟随口径）。
/// 本窗只做界面：不联网、不持有配置；连接状态与结果由 AppController 驱动。
class ChatWindow : public QDialog {
    Q_OBJECT

public:
    explicit ChatWindow(const uitheme::Theme &theme, QWidget *parent = nullptr);

    /// 角色切换后刷新主题（保存设置时由控制器调用）。
    void applyTheme(const uitheme::Theme &theme);

    /// 对话窗外观（M4-T32）：背景图/不透明度/填充/取景框 + 消息卡片不透明度。
    /// 由控制器按配置解析后下发；无图时保持纯色底座，有图时自绘整窗背景并叠加
    /// 半透明面板 QSS（深色主题自动换亮字）。
    void setBackground(const chatbg::Background &background, int cardOpacity = 84);

    /// 切换当前会话（未知入口先建视图并补进侧栏）；列表选中同步。
    void switchSession(const QString &entry);
    QString activeSession() const { return m_activeEntry; }

    /// 4.4.95：重建侧栏 = DSH 会话投影（入口显示顺序对齐旧版）；空列表 +
    /// `emptyHint` 显示空态（DSH 拉不到 / 没有会话时显式说明，不静默）。
    void setSessionEntries(const QStringList &entries,
                           const QString &emptyHint = QString());

    /// 头部连接信息：未启用显示提示；启用显示「入口 @ 地址」。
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
    /// M4-T16 翻页：最新一页历史（替换视图）+ 分页元数据——hasMore 时顶部出现
    /// 「加载更早的消息」行，点击发 `loadEarlierRequested`。
    void setHistoryPage(const QList<dsh::HistoryRow> &rows, bool hasMore, qint64 nextBefore);
    /// M4-T16 翻页：只更新当前会话的分页状态（行已由 appendHistory 填充）。
    void setHistoryPaging(bool hasMore, qint64 nextBefore);
    /// M4-T16 翻页：更早一页历史插入 `entry` 会话顶部（视口锚定，不跳顶/贴底）。
    void prependHistory(const QString &entry, const QList<dsh::HistoryRow> &rows,
                        bool hasMore, qint64 nextBefore);
    /// M4-T16 离线兜底：历史拉取失败时，当前会话有内容则保留缓存对话 + 显式
    /// 提示（设计稿 §6「DSH 掉线时展示上次对话」），空会话才报错。
    void showOfflineFallback(const QString &message);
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

    // ---- 待发送图片附件（最多 5 张、单张 ≤10 MiB）----
    bool addImageFile(const QString &path, QString *error = nullptr);
    bool addImageData(const QString &name, const QByteArray &bytes, QString *error = nullptr);
    void clearPendingImages();
    QList<dsh::ImageAttachment> pendingImages() const { return m_pendingImages; }

    /// 处理本地路径（拖放 / 选择文件）：文本 → 请求解读；图片 → 加入待发送；其余提示。
    void handlePaths(const QStringList &paths);

    void clearInput();
    void restoreInput(const QString &text);
    QString inputText() const;
    QString transcriptPlainText() const;
    QString connectionText() const;
    QString sessionContextText() const;
    bool sendEnabled() const;

    /// 最近一条助手回复正文（手动「朗读」按钮用；流式结束后为完整回复）。
    QString lastAssistantText() const { return m_lastAssistantText; }
    /// 朗读状态（按钮可用性由控制器经 speakingChanged / 朗读队列驱动）。
    void setReadingState(bool reading);
    bool readAloudEnabled() const;
    bool stopReadEnabled() const;

public slots:
    void submitInput();

signals:
    void sendRequested(const QString &text, const QList<pet::dsh::ImageAttachment> &images);
    void stopRequested();
    void interpretFilesRequested(const QStringList &paths);
    void readAloudRequested();
    void stopReadRequested();
    /// 4.4.95：侧栏选中变化（控制器据此拉该入口的 DSH 历史）。
    void sessionSelected(const QString &entry);
    /// M4-T16 翻页：点击「加载更早的消息」（控制器据此带 before 游标拉上一页）。
    void loadEarlierRequested(const QString &entry, qint64 before);

protected:
    void showEvent(QShowEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// 会话视图：气泡宿主 + 行布局 + 空态标签。
    struct SessionView {
        QWidget *host = nullptr;
        QVBoxLayout *layout = nullptr;
        QLabel *empty = nullptr;
        QWidget *scrollHost = nullptr;
        // M4-T16 翻页状态：顶部「加载更早」行与游标（clearTranscript 随行清理）。
        QPushButton *loadEarlier = nullptr;
        bool hasMore = false;
        qint64 nextBefore = 0;
    };
    SessionView &sessionView(const QString &entry);
    /// 消息区加一行 widget（空态提示随之隐藏，并滚到底部）。
    void addRow(SessionView &view, QWidget *row);
    /// 组一个气泡行 widget（不加进布局、不滚动；prepend 与 addRow 共用）。
    QWidget *makeBubbleRow(SessionView &view, const QString &metaText,
                           const QString &escapedBody, const QString &transcriptRow,
                           bool userSide);
    /// 气泡行：署名（可空）+ 圆角气泡文本；transcriptRow 存「署名：正文」行。
    void addBubble(SessionView &view, const QString &metaText, const QString &escapedBody,
                   const QString &transcriptRow, bool userSide);
    /// M4-T16：维护「加载更早的消息」行（hasMore 时插在行区顶部）。
    void applyPaging(SessionView &view, const QString &entry);
    void appendNoticeWithColor(const QString &text, const QString &color);
    void updateAttachLabel();
    void updateReadButtons();
    void scrollToBottom();
    /// composer 可用性 = 不忙且当前会话是 pet-ai（4.4.95：其余入口只读）。
    void updateComposerLock();

    QLabel *m_connLabel = nullptr;
    QLabel *m_statusDot = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_sessionLabel = nullptr;
    QListWidget *m_sessionList = nullptr;
    QLabel *m_sessionEmpty = nullptr;
    QStackedWidget *m_sessionStack = nullptr;
    QString m_activeEntry;
    QMap<QString, SessionView> m_views;
    QLabel *m_streamingMeta = nullptr;
    QLabel *m_streamingBubble = nullptr;
    QString m_streamingText;
    QLabel *m_attachLabel = nullptr;
    QLineEdit *m_input = nullptr;
    QPushButton *m_send = nullptr;
    QPushButton *m_stop = nullptr;
    QPushButton *m_pickImage = nullptr;
    QPushButton *m_readAloud = nullptr;
    QPushButton *m_stopRead = nullptr;
    QLabel *m_status = nullptr;

    QList<dsh::ImageAttachment> m_pendingImages;
    QString m_lastAssistantText;
    uitheme::Theme m_theme;
    bool m_busy = false;
    bool m_reading = false;
    // 对话窗背景（M4-T32）：解析后的背景规格 + 源图 + 缩放缓存 + 卡片不透明度。
    void applyStyle();
    chatbg::Background m_background;
    QPixmap m_bgSource;
    chatbg::PaintCache m_bgCache;
    int m_cardOpacity = 84;
};

}  // namespace pet
