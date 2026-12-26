#pragma once

#include <QDialog>
#include <QImage>
#include <QList>
#include <QMap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSet>
#include <QStringList>

#include "core/ChatBackground.h"
#include "core/DshProtocol.h"
#include "core/FileInterpret.h"
#include "ui/UiTheme.h"

class QComboBox;
class QDragEnterEvent;
class QDropEvent;
class QFrame;
class QHBoxLayout;
class QInputMethodEvent;
class QLabel;
class QListWidget;
class QMimeData;
class QMouseEvent;
class QPushButton;
class QScrollArea;
class QStackedWidget;
class QVBoxLayout;

namespace pet {

/// 聊天输入框（4.4.197，旧版 `pet/chat/widgets.py::AttachmentTextEdit`）：
/// - 多行编辑：Enter 发送、Shift+Enter 换行（发送判定在 ChatWindow::eventFilter）；
/// - 输入法组合中（preedit 非空）回车交给输入法上屏候选，不误发送；
/// - 鼠标左键点击显式定位 caret（4.4.69：无边框半透明窗 + 中文 IME 首击不定位）；
/// - 粘贴：剪贴板有图且文本为空/文件名占位才取图（Office 复制文字+位图时粘文字），
///   剪贴板本地文件 URL 走附件，不把路径粘进输入框；拖入内存图同路。
class ChatInputEdit : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit ChatInputEdit(QWidget *parent = nullptr);
    /// 旧版 `_looks_like_real_text`：剪贴板文本是真内容还是截图工具附带的文件名占位。
    static bool looksLikeRealText(const QString &text);
    bool imeComposing() const { return m_imeComposing; }

signals:
    void filesDropped(const QStringList &paths);
    void imagePasted(const QImage &image);

protected:
    void insertFromMimeData(const QMimeData *source) override;
    void mousePressEvent(QMouseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void inputMethodEvent(QInputMethodEvent *event) override;

private:
    bool m_imeComposing = false;
};

/// 侧栏投影行（M4-T39 / D103：DSH 会话总览按 (入口, 档) 一条真会话投影）。
struct ProjectedSession {
    QString entry;
    QString sessionId;
    QString title;     ///< DSH 会话标题（行 tooltip）
    QString slotName;  ///< 档名（侧栏分组头）
};

/// 对话窗（M2b）：展示 DSH 历史与流式回复、工具活动行、错误提示；
/// 输入框发送/停止由控制器转给 DshClient。
///
/// M2b-2：拖入图片文件 / 从剪贴板粘贴图片 → 作为待发送附件随下一条消息发出；
/// 4.4.194：图片 + 9 种文本文件混排作为当前会话的消息附件（文本读成代码块拼进
/// 请求上下文，不再转去独立的 pet-files 文件解读链路）。
///
/// M4-T11R：对齐重构前 chat 的左侧会话列表——按 DSH 入口分会话
/// （pet-ai「AI 对话」/ pet-files「文件识别」/ pet-screen「看看屏幕」/
/// pet-shot「截图提问」），各会话独立气泡区，左侧切换；控制器在发送/回复
/// 前后用 `switchSession(entry)` 把回合写进对应会话。
/// 4.4.95 对齐旧版 D103：侧栏 = DSH 里真实存在的会话投影（按档分组，每
/// (入口, 档) 一条会话；`setProjectedSessions` 由控制器拉总览后重建），不写死
/// 入口清单。M4-T39 对齐旧版 D103 修正：**可聊性不按入口区分**——点开哪条会话
/// 都能接着聊，消息发进那条会话本身（`activeEntry` + `activeSessionId`）。
/// 打开窗口 / 切会话自动滚到最新一条（旧版 rangeChanged 贴底跟随口径）。
/// 本窗只做界面：不联网、不持有配置；连接状态与结果由 AppController 驱动。
class ChatWindow : public QDialog {
    Q_OBJECT

public:
    explicit ChatWindow(const uitheme::Theme &theme, QWidget *parent = nullptr);

    /// 角色切换后刷新主题（保存设置时由控制器调用）。
    void applyTheme(const uitheme::Theme &theme);

    /// 对话窗口风格（M4-T44，旧版 `chat_ui_style`）："modern"=宽屏侧栏 /
    /// "classic"=紧凑手机式 + 顶部会话下拉（旧版 legacy_widgets.ChatWindow）。
    /// 两形态共用同一套会话投影/气泡/背景管线，只切窗口尺寸、侧栏显隐与会话选择器。
    void setUiStyle(const QString &style);
    QString uiStyle() const { return m_uiStyle; }

    /// 对话窗外观（M4-T32）：背景图/不透明度/填充/取景框 + 消息卡片不透明度。
    /// 由控制器按配置解析后下发；无图时保持纯色底座，有图时自绘整窗背景并叠加
    /// 半透明面板 QSS（深色主题自动换亮字）。
    void setBackground(const chatbg::Background &background, int cardOpacity = 84);

    /// 切换当前会话（未知入口先建占位视图并补进侧栏）；列表选中同步。
    void switchSession(const QString &entry);
    /// 切到指定会话（M4-T39：侧栏点开哪条/回合归属哪条）；找不到行回退按入口切。
    void switchToSession(const QString &entry, const QString &sessionId);
    /// 静默选中投影里的 (entry, sessionId) 行（会话解析完成后对齐当前绑定档）；
    /// 返回是否找到并选中。
    bool selectProjectedSession(const QString &entry, const QString &sessionId);
    /// 换档探测到新会话 id（可能还没进侧栏投影）：找不到行就补一行并静默切过去。
    bool forceSelectSession(const QString &entry, const QString &sessionId);
    /// 当前会话键（投影行 = sessionId，占位行 = entry）。
    QString activeSession() const { return m_activeKey; }
    QString activeEntry() const { return m_activeEntry; }
    QString activeSessionId() const { return m_activeSessionId; }

    /// 4.4.95：重建侧栏 = DSH 会话投影（入口显示顺序对齐旧版）；空列表 +
    /// `emptyHint` 显示空态（DSH 拉不到 / 没有会话时显式说明，不静默）。
    void setSessionEntries(const QStringList &entries,
                           const QString &emptyHint = QString());
    /// M4-T39：按 DSH 会话总览重建侧栏（按档分组：档名头 + 每 (入口, 档) 一条会话）。
    void setProjectedSessions(const QList<ProjectedSession> &sessions,
                              const QString &emptyHint = QString());
    /// M4-T67：本地置顶会话集合（按 sessionId）；刷新投影后仍置顶优先，并重刷行标签。
    void setPinnedSessions(const QSet<QString> &pins);
    /// 切换某行置顶态（越界 / 档名分组头 / 占位行忽略）；供右键菜单与测试调用。
    void togglePinForRow(int row);

    /// 头部连接信息：未启用显示提示；启用显示「入口 @ 地址」。
    void setConnectionState(bool enabled, const QString &baseUrl, const QString &entry);
    /// 会话元数据（来自 /pet/v1/sessions 响应）：档名 / 角色卡名 / 会话标题。
    void setSessionContext(const QString &slotName, const QString &cardName,
                           const QString &title);
    void clearSessionContext();

    // ---- 转写区 ----
    void clearTranscript();
    /// M4-T92：用户发出去的图片在气泡里回显缩略图（点击放大查看，旧版 4.4.69 口径）。
    void appendUserMessage(const QString &text, const QList<QImage> &images = QList<QImage>());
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
    /// 重试前移除上一次失败气泡（旧版 retry_last 的 _remove_bubble 口径）。
    void clearLastError();

    /// 状态栏提示（「正在回复…」/「空闲」/自定义）。
    void showStatus(const QString &message);
    void setBusy(bool busy);
    bool isBusy() const { return m_busy; }

    // 窗口行为（M4-T55，对齐旧版 chat_always_on_top / chat_follow_pet）。
    void setWindowPinned(bool on);
    bool windowPinned() const { return m_pinned; }
    void setFollowPet(bool on);
    bool followPet() const { return m_followPet; }
    void setPetGlobalPos(const QPoint &pos);
    /// 输入栏麦克风状态（录音中 / 识别中），按钮文案随之切换。
    void setRecording(bool recording, bool transcribing = false);

    // ---- 待发送附件（图片 + 文本，合计 ≤10；文本按代码块拼进请求）----
    bool addImageFile(const QString &path, QString *error = nullptr);
    bool addImageData(const QString &name, const QByteArray &bytes, QString *error = nullptr);
    bool addTextFile(const QString &path, QString *error = nullptr);
    void clearPendingAttachments();
    void clearPendingImages() { clearPendingAttachments(); }
    /// 逐项移除附件（4.4.197，旧版 AttachmentChip 移除按钮）：只动自己加的待发送项。
    void removePendingImage(int index);
    void removePendingTextFile(int index);
    int pendingAttachmentCount() const { return m_pendingImages.size() + m_pendingTextFiles.size(); }
    QList<dsh::ImageAttachment> pendingImages() const { return m_pendingImages; }
    QStringList pendingTextFiles() const { return m_pendingTextFiles; }
    QString pendingAttachmentPrompt() const;
    QString pendingAttachmentSummary() const;

    /// 处理本地路径（拖放 / 选择文件）：图片与文本 → 加入待发送附件；其余提示。
    void handlePaths(const QStringList &paths);

    void clearInput();
    void restoreInput(const QString &text);
    /// 旧版 insert_transcript：转写结果追加到草稿末尾（加分隔空格），不覆盖草稿。
    void insertTranscript(const QString &text);
    QString inputText() const;
    QString transcriptPlainText() const;
    QString connectionText() const;
    QString sessionContextText() const;
    bool sendEnabled() const;

    /// 最近一条助手回复正文（手动「朗读」按钮用；流式结束后为完整回复）。
    QString lastAssistantText() const { return m_lastAssistantText; }
    /// 朗读状态（按钮可用性由控制器经 speakingChanged / 朗读队列驱动）。
    void setReadingState(bool reading);
    /// D97：每条助手气泡的朗读按钮有没有语音能力；无朗读能力则不摆。
    void setSpeakAvailable(bool available);
    /// 高亮正在朗读的那条气泡（text 为空 = 复位所有按钮）。
    void setSpeakingBubbleText(const QString &text);
    bool readAloudEnabled() const;
    bool stopReadEnabled() const;

public slots:
    void submitInput();
    /// M4-T67：批量置顶当前多选的会话并退出批量模式。
    void pinSelectedSessions();

private slots:
    void onSessionContextMenu(const QPoint &pos);
    void setMultiSelectMode(bool on);

signals:
    /// `requestText` 非空时为发给 DSH 的完整请求（含文本附件代码块）；空则回退 `text`。
    void sendRequested(const QString &text, const QList<pet::dsh::ImageAttachment> &images,
                       const QString &requestText = QString());
    void stopRequested();
    void interpretFilesRequested(const QStringList &paths);
    void readAloudRequested();
    void stopReadRequested();
    /// D97：气泡级「朗读这条 / 再点停止」；控制器负责停旧念新并回写高亮。
    void bubbleSpeakToggled(const QString &text);
    void pinToggled(bool on);
    void followToggled(bool on);
    void micToggleRequested();
    void recordingCancelRequested();
    void retryRequested();
    /// 窗口激活变化（旧版 changeEvent ActivationChange → _check_slot_change）。
    void chatActivated();
    /// 窗口关闭/收起收口（旧版 done()：停录音、丢弃 wav、停朗读、取消生成）。
    void windowClosed();
    /// 4.4.95：侧栏选中变化（控制器据此钉会话并拉 DSH 历史；sessionId 空 = 占位行）。
    void sessionSelected(const QString &entry, const QString &sessionId);
    /// M4-T16 翻页：点击「加载更早的消息」（参数为会话键，控制器据此带 before 拉上一页）。
    void loadEarlierRequested(const QString &sessionKey, qint64 before);
    /// M4-T67：会话置顶 / 取消置顶（本地持久化，控制器据此刷新投影排序）。
    void sessionPinToggled(const QString &entry, const QString &sessionId, bool pinned);

protected:
    void showEvent(QShowEvent *event) override;
    void done(int r) override;
    void changeEvent(QEvent *event) override;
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
    SessionView &sessionView(const QString &key);
    /// 选中侧栏第 row 行并切视图/活跃键（档名分组头返回 false；notify=true 且选中
    /// 变化时发 sessionSelected）。
    bool activateRow(int row, bool notify);
    /// 消息区加一行 widget（空态提示随之隐藏，并滚到底部）。
    void addRow(SessionView &view, QWidget *row);
    /// 组一个气泡行 widget（不加进布局、不滚动；prepend 与 addRow 共用）。
    QWidget *makeBubbleRow(SessionView &view, const QString &metaText,
                           const QString &escapedBody, const QString &rawText,
                           const QString &transcriptRow, bool userSide,
                           const QList<QImage> &images = QList<QImage>());
    /// M4-T92：图片放大查看（滚动看大图；点击任意处 / Esc 关闭；关闭即销毁）。
    void openImageViewer(const QImage &image);
    /// 气泡动作行（一键复制原文 + 助手气泡的朗读这条；返回动作行供流式气泡先藏后显）。
    QWidget *makeBubbleActions(QWidget *parent, const QString &rawText, bool userSide);
    /// 气泡行：署名（可空）+ 圆角气泡文本；transcriptRow 存「署名：正文」行。
    void addBubble(SessionView &view, const QString &metaText, const QString &escapedBody,
                   const QString &rawText, const QString &transcriptRow, bool userSide,
                   const QList<QImage> &images = QList<QImage>());
    /// M4-T16：维护「加载更早的消息」行（hasMore 时插在行区顶部）。
    void applyPaging(SessionView &view, const QString &sessionKey);
    void appendNoticeWithColor(const QString &text, const QString &color);
    void updateAttachLabel();
    void updateReadButtons();
    void scrollToBottom(bool force = false);
    /// composer 可用性 = 不忙且有可聊会话（M4-T39：不按入口区分，投影里任一会话都可聊）。
    void updateComposerLock();

    bool m_speakAvailable = false;
    QString m_speakingBubbleText;
    QList<QPointer<QPushButton>> m_bubbleSpeakButtons;
    QWidget *m_streamingActions = nullptr;
    QPointer<QWidget> m_streamingRow;
    QPointer<QWidget> m_lastErrorRow;
    QPushButton *m_streamingActivityToggle = nullptr;  ///< 工具过程折叠开关（D97）
    QWidget *m_streamingActivityPanel = nullptr;
    QVBoxLayout *m_streamingActivityLayout = nullptr;
    int m_streamingActivityCount = 0;
    bool m_followOutput = true;  ///< 用户上翻后暂停贴底跟随（旧版 _stream_follow_output）

    QLabel *m_connLabel = nullptr;
    QPushButton *m_sidebarToggle = nullptr;
    QLabel *m_statusDot = nullptr;
    QLabel *m_titleLabel = nullptr;
    QLabel *m_sessionLabel = nullptr;
    QListWidget *m_sessionList = nullptr;
    QLabel *m_sessionEmpty = nullptr;
    QPushButton *m_batchManageButton = nullptr;
    QPushButton *m_batchPinButton = nullptr;
    QPushButton *m_batchExitButton = nullptr;
    QFrame *m_batchBar = nullptr;
    bool m_multiSelectMode = false;
    QSet<QString> m_pinnedSessions;
    void refreshPinnedLabels();
    QStackedWidget *m_sessionStack = nullptr;
    QString m_activeEntry;
    QString m_activeSessionId;  ///< 投影行的 DSH 会话 id（占位行为空）
    QString m_activeKey;        ///< 视图键：投影行 = sessionId，占位行 = entry
    QMap<QString, SessionView> m_views;
    QLabel *m_streamingMeta = nullptr;
    QLabel *m_streamingBubble = nullptr;
    QString m_streamingText;
    QFrame *m_attachStrip = nullptr;
    QHBoxLayout *m_attachLayout = nullptr;
    ChatInputEdit *m_input = nullptr;
    QPushButton *m_send = nullptr;
    QPushButton *m_stop = nullptr;
    QPushButton *m_pickImage = nullptr;
    QPushButton *m_readAloud = nullptr;
    QPushButton *m_stopRead = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_micButton = nullptr;
    QPushButton *m_voiceCancelButton = nullptr;
    QPushButton *m_retryButton = nullptr;
    QPushButton *m_pinButton = nullptr;
    QPushButton *m_followButton = nullptr;
    bool m_pinned = false;
    bool m_followPet = false;
    QPoint m_petGlobalPos;
    bool m_hasPetPos = false;
    void updateFollowPosition();

    QList<dsh::ImageAttachment> m_pendingImages;
    QStringList m_pendingTextFiles;
    QList<int> m_pendingTextSizes;
    int m_pendingTextChars = 0;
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

    // 对话窗口风格（M4-T44）：modern / classic。
    QString m_uiStyle = QStringLiteral("modern");
    QFrame *m_sidebar = nullptr;          ///< 左侧会话列表容器（classic 隐藏）
    QWidget *m_classicSessionRow = nullptr;  ///< classic 顶部会话选择行（含标签）
    QComboBox *m_sessionCombo = nullptr;  ///< classic 顶部会话下拉（与侧栏同源）
    void syncSessionCombo();
};

}  // namespace pet
