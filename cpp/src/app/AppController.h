#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QObject>

#include <functional>
#include <memory>
#include <QImage>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <QPoint>

#include "core/AgentActivity.h"
#include "core/AgentCompletionGuard.h"
#include "core/AlertQueue.h"
#include "core/ChatLink.h"
#include "core/Config.h"
#include "core/DshBridge.h"
#include "core/DshClient.h"
#include "core/DshProtocol.h"
#include "core/FullscreenPolicy.h"
#include "core/SessionGuard.h"
#include "core/ModelAccessTracker.h"
#include "core/ConfigWatcher.h"
#include "core/WindowPlacement.h"
#include "core/OcrService.h"
#include "core/Paths.h"
#include "core/PersonaPhrases.h"
#include "core/ProactiveWatcher.h"
#include "core/VoiceInput.h"
#include "core/TodoReminder.h"
#include "core/WeatherService.h"
#include "ui/SelectionOverlay.h"
#include "ui/TranslatePanel.h"
#include "ui/UiTheme.h"

class QAction;
class QSystemTrayIcon;
class QTimer;

namespace pet {

struct DshConnection;
class AudioIn;
class ChatWindow;
class DshClient;
class EdgeTts;
class FunImageWindows;
class LiveRelay;
class NotificationPopup;
class PetWindow;
class QuickChatBubble;
class QuietService;
class MemoryTrimService;
class ReleaseOnCloseHost;
class SelectionOverlay;class ProactiveScheduler;
class RawInputHotkeys;
class ReplySpeechReader;
class SettingsDialog;
class NetworkInfoDialog;
class ScreenAskDialog;
class TranslateService;
class WindowHider;
class Updater;
namespace agentlink {
class AgentEventMonitor;
}
class VoiceChannel;
class VoicePlayer;
class WeatherCityDialog;
class TodoPanelDialog;

struct ReleaseInfo;

/// 应用控制器：配置读写 + 主窗 + 托盘 + 设置页 + 对话窗 + DSH 客户端 + 位置/朝向保存。
class AppController : public QObject {
    Q_OBJECT

public:
    explicit AppController(LaunchPaths paths, QObject *parent = nullptr);
    ~AppController() override;

    /// 加载配置、建窗、装托盘并显示主窗；致命失败返回 false（原因已写日志）。
    bool start();

    bool trayAvailable() const;
    /// 托盘按 `chat.enabled` 收敛 AI 对话 / 快速对话 / 打开 DSH 界面（no-chat 只留网页版入口）。
    /// 纯函数形式便于单测，成员接线在 `syncTrayChatActions()`。
    static void applyTrayChatVisibility(bool chatEnabled, QAction *chatAct,
                                        QAction *quickChatAct, QAction *openDshAct,
                                        QAction *deepseekWebAct);
    PetWindow *window() const { return m_window; }
    DshClient *dshClient() const { return m_dsh; }
    ChatWindow *chatWindow() const { return m_chat; }
    VoiceChannel *voiceChannel() const { return m_voice; }
    EdgeTts *edgeTts() const { return m_edgeTts; }
    ProactiveScheduler *proactiveScheduler() const { return m_proactive; }

private:
    void setupTray();
    void toggleWindow();
    void spawnPet();
    void closePet();
    void syncPetTrayActions();
    void syncTrayChatActions();
    bool showCorruptConfigRecovery(const QString &error);
    void savePosition(const QPoint &pos);
    void saveFacing(const QString &facing);
    void openSettings();
    void openChat();
    // 快速对话气泡（M4-T25，旧版 quick_chat.py）：点普通气泡弹出，发送走 DSH 管线。
    void openQuickChat();
    void onQuickChatSend(const QString &text);
    void showChatWindow(bool syncHistory);
    // 对话窗关闭即销毁（M4-T89，旧版 lifecycle.release_window_when_idle + open_chat 按需重建）。
    /// 要用对话窗：没有就建（建完接线 + 套上当前状态），有就原样返回。
    ChatWindow *ensureChatWindow();
    /// 所有「窗 ↔ 控制器」接线集中在这里，只在建窗之后调用（建窗之前接 = 接到空指针）。
    void wireChatWindow(ChatWindow *window);
    /// 把当前配置与控制器手里的账（钉选 / 会话投影）套到窗上。
    void applyChatWindowState();
    /// 侧栏投影：钉选 + 上次拉到的 DSH 会话清单（清单是控制器的账，不随窗走）。
    void applyPetSessions();
    /// 对话窗忙碌态；回合结束时顺带问一句「关过窗的现在能销毁了吗」。
    void setChatBusy(bool busy);
    /// 对话窗此刻在前台吗（没有窗 = 不在前台：通知 / 气泡口径照常走）。
    bool chatIsActiveWindow() const;
    /// 对话窗 ↔ 桌宠联动（M4-T81）：把气泡 / 点击锁 / 桌面通知 / 朗读器接到 `m_chatLink`。
    void setupChatPetLink();
    void onChatSend(const QString &text, const QList<dsh::ImageAttachment> &images,
                    bool fromQuickChat = false, const QString &requestText = QString(),
                    bool fromRetry = false);
    /// 换档确认完成 / 无需确认后真正写入对话窗并发给 DSH（fromRetry 不重复追加用户气泡）。
    void sendChatMessageNow(const QString &text, const QList<dsh::ImageAttachment> &images,
                            bool fromQuickChat, const QString &requestText, bool fromRetry);
    /// D97：停止气泡级朗读并复位按钮高亮。
    void stopBubbleSpeak();
    void onChatReadAloud();
    void onChatStopRead();
    void updateReadingState();
    void onInterpretFiles(const QStringList &paths);
    void onFilesDropped(const QStringList &paths);
    /// 拖文件投喂后的询问气泡（M4-T43，旧版 FileInterpretController.offer）。
    void offerFileInterpret(const QStringList &paths);
    /// 真正发起解读请求 + 启动进度心跳（询问确认/对话窗拖文件共用）。
    void startFileInterpret(const QStringList &paths);
    void stopFileInterpretHeartbeat();
    void refreshChatConnection();
    void applySettings(const Config &cfg);
    /// M4-T91：设置窗的保存回调（旧版 `_write_config` + `settings_close_flow` 口径）。
    /// 落盘成功才应用；失败时运行期配置保持旧值并返回 false，由设置窗弹
    /// 「继续编辑 / 放弃未保存的改动并关闭」。
    bool applySettingsFromDialog(const Config &cfg);
    /// `fromDialog` = true 时落盘失败不弹框、回滚内存配置并返回 false（见上）。
    bool applySettingsInternal(const Config &cfg, bool fromDialog);
    /// 右键/托盘开关写回配置并全链回放（落盘 + applySettings）。
    void applySettingsFromToggle(const Config &next);
    DshConnection dshConnection() const;
    // 右键菜单直连开关/入口（M4-T11R，键名沿用旧 config 平铺键）。
    void onConfigToggled(const QString &key, bool value);
    void onCharacterSwitch(const QString &characterId);
    /// 右键「重命名当前角色…」（M4-T51）：写 character_aliases 并即时生效。
    void renameCurrentCharacter();

    // 全局热键（M3b）：Raw Input 主通道 + 旧通道回退；动作先分派接口。
    void applyHotkeys();
    void onHotkeyActivated(const QString &action);
    // 语音输入（M3b）：录音 → /pet/v1/stt → 发消息（可附截图）→ 朗读回答。
    void onRecordToggle();
    void onRecordLimit();
    void startRecording();
    void cancelRecording();
    void onVoiceSend(bool capture);
    void startVoiceTranscribe();
    void onTranscribed(const QString &text);
    void onTranscriptionFailed(const QString &message);
    void sendVoiceMessage(const QString &text, const QList<dsh::ImageAttachment> &images);
    void dispatchScreenshotOnly();
    QByteArray captureScreenshotJpeg(QString *error);
    QImage captureAllScreens(QString *error);
    QImage capturePrimaryScreen(QString *error);
    void showBubble(const QString &text, bool hold = false);
    bool showBubbleFor(const QString &text, int durationMs);
    /// 气泡让路/桌宠隐藏时改道桌面通知（M4-T77，对齐旧版交付确认制）。
    bool showBubbleOrNotify(const QString &text, int durationMs,
                            const QString &notifyTitle,
                            const QString &notifyMessage = QString(),
                            const std::function<void()> &onClick = {});
    void releaseBubbleHold();
    // 识屏（M3c-2 / M4-T97）：看看屏幕（pet-screen）/ 主动识屏（proactive）=
    // 全显示器虚拟画布 → 768px JPEG q70 → 纯视觉直发 DSH（不跑本地 OCR）→
    // 气泡回复 + 投喂朗读。框选「提取文字 / 翻译」仍走本地 OCR（与识屏互不占用）。
    void lookAtScreen();
    void screenCaptureAsk();
    void startVisionAsk(const QString &kind);
    // 截图提问框选（M4-T17，对齐旧版 overlay.py + actions.py 的交互层）：
    // 冻结帧 → 框选覆盖层 → 动作条（提取文字/问问肥鱼/复制图像/取消）。
    // M4-T83：抓屏前先藏自家顶层窗口（旧版 WindowHider），等一帧再抓；收口时逐位还原。
    void startScreenshotSelection();
    void showSelectionOverlay();
    void restoreCaptureWindows();
    void onSelectionAction(SelectionOverlay::Action action, const QRect &selection);
    TranslatePanel *ensureOcrPanel();
    TranslatePanel *ensureTranslatePanel();
    void showOcrResultDialog(const QString &text);
    /// M4-T79：框选「提取文字」点下即弹出加载动画占位卡（等本地 OCR 完成/失败收口）。
    void showOcrLoading();
    // 截图翻译（M4-T20，旧版「翻译」动作）：框选 → OCR 原文 → 官方翻译 API（按
    // 供应商顺序降级）→ 结果面板（原文/译文/语言行重翻）；未配服务显式提示。
    bool translationConfigured() const;
    void startTranslateFromSource(const QString &source);
    void onTranslateFinished(bool ok, const QString &translated, const QString &error);
    void retranslate(const QString &target);
    void startVisionPipeline(const QString &kind, const QImage &screen,
                             const QString &memoryContext, const QString &process,
                             const QString &activity);
    /// 纯视觉请求（编码/额度/DSH 守卫齐备后发 DSH，不再等本地 OCR）。
    void sendVisionRequest();
    void onOcrRecognized(const pet::OcrResult &result);
    // 主动识屏（M4-T12d）：观察器触发后的视觉请求入口与留痕。
    void onProactiveLook(const QImage &image, const QString &appInfo,
                         const QString &process, const QString &activity,
                         const QString &memoryContext);
    void onProactiveDshMissing();
    QString foregroundAppInfo() const;
    QString characterDisplayName() const;
    // 天气（M4-T12b）：查看天气 / 天气城市管理（添加城市走源 A 检索 + 选择）。
    void showWeatherNow();
    void onWeatherCityCommand(const QString &command, const QString &name);
    void onWeatherCitySearchReady(bool ok, const QList<weather::CityCandidate> &candidates,
                                  const QString &error);
    // 待办提醒（M4-T12c）：30s tick 推进触发 + 面板保存入口。
    void onTodoTick();
    void openTodoPanel();
    // 手动免打扰（M4-T18）：右键子菜单选档开始 / 提前结束（进程级运行态，不落盘）。
    void onQuietStart(int minutes);
    void onQuietEnd();
    // 主动播报与唤醒（M3c-1）：主动唤醒取件呈现（气泡 + 按「念出回复」投喂朗读）。
    void onProactiveItems(const QList<pet::ProactiveItem> &items);
    // 桌面通知（M4-T10-2）：右下角自绘气泡（自启失效清理 / 更新提示等）。
    bool systemNotify(const QString &title, const QString &message,
                      const std::function<void()> &onClick = {},
                      int durationMs = 5000);
    // 全屏行为（M4-T27，旧版 window_screen.on_fullscreen_changed / overlay_peripherals）：
    // 1Hz 探测前台全屏 → 自动隐藏 / 全屏穿透（隐藏优先）；同时把全屏态喂给免打扰。
    void onFullscreenTick();
    void applyFullscreenConfig();
    /// 对话窗 / 快速气泡背景（M4-T32）：按配置解析后统一下发。
    void applyChatAppearance();
    /// 台词语音预缓存（M4-T33）：启动/保存设置后把全局台词 + 点击绑定台词后台合成到
    /// EdgeTts 本地缓存；单飞队列，逐句检查开关与缓存命中。
    void startSelfTalkPrecache(const QString &reason = QString());
    void pumpSelfTalkPrecache();
    void applyFullscreenBehavior();
    /// 当前角色主题（M4-T11）：主窗素材库已加载时用 manifest 主题色，
    /// 否则按 config 角色 id 映射（大肥鱼蓝白 / 小克橙白）。
    uitheme::Theme currentTheme() const;
    // 趣图彩蛋（M4-T10-3）：「来点趣图」→ 厉害了我的鲸弹窗（配置目录回退内置池）。
    void openFunImages();
    // Agent 联动（M4-T22）：本地事件（DSH 桥 / 自定义 Agent）→ 统一状态 → 气泡（台词模式）。
    void onAgentStateChanged(const QString &agentKey, const QString &agentName,
                             const QString &state, const QString &tool,
                             const QString &eventName, const QString &owner = {});
    void onAgentCompletionTick();
    void onAgentUserMessage(const QString &agentKey, const QString &sessionId,
                            const QString &text);
    void onDshOnlineChanged(bool online);
    void probeDshOnline();
    /// 统一提醒队列（M4-T75，旧版 window_alerts.show_alert / resolve_alert）。
    /// 返回是否确实入队（4.4.196：免打扰暂存/队列满拒收返回 false，交付确认制据此重试）。
    bool showAlert(const AlertItem &item);
    void resolveAlert(const QString &id);
    void pumpAlerts();
    /// 设置页抑制解除后的恢复（4.4.196，旧版 window_alerts.restore_after_suppression）：
    /// 穿透类重挂、被隐藏的普通限时提醒结束并推进下一条、无 current 则推进队列。
    void restoreAfterSuppression();
    void onAlertButtonClicked(int index);
    void resolveInteractionAlerts(const QString &source, const QString &sessionId,
                                  const QString &kindPrefix);
    void applyAgentLinkConfig();
    /// 开启联动但本机缺对应 Agent/事件文件时提示（旧版 _warn_if_agent_absent）。
    void warnMissingAgents(const QJsonObject &agentLink);
    /// 主动识屏观察器配置回放（M4-T38：模块未激活时只暂停，不启动心跳）。
    void applyProactiveScreenConfig(const Config &cfg);
    /// 更新页状态回推（M4-T41）：把待安装版本/检查中/下载中同步给已打开的设置窗。
    void syncUpdatePageFromPendingRelease();
    /// 打开截图问答浮窗（M4-T54）：图进输入栏上方，用户打字点「发送」才出网。
    void openScreenAsk(const QImage &image, const QString &contextText,
                       const QRect &anchorGlobal);
    /// 对话窗输入栏麦克风切换（M4-T55）：录音→STT→转写进输入框（不自动发送）。
    void onChatMicToggle();
    /// Agent 模型访问失败追踪与提醒（M4-T60）。
    void onAgentRecordObserved(const QString &source, const QJsonObject &record,
                               const QString &owner = {});
    /// DSH 桥接插件开关（M4-T57）：授权后后台安装/卸载，结果回 GUI 线程落盘。
    void onDshBridgeToggle(bool on);
    void applyDshBridgeResult(bool enabling, const dshbridge::Result &result);
    void rollbackDshBridgeConfig(bool wanted);

    QStringList m_selfTalkPrecacheQueue;
    LaunchPaths m_paths;
    QStringList m_legacyCharacterRoots;  ///< 旧版数据目录的角色根（M4-T93；启动时发现）
    ConfigStore m_config;
    PetWindow *m_window = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    QAction *m_spawnPetAct = nullptr;   ///< 托盘「生成 / 恢复桌宠」
    QAction *m_closePetAct = nullptr;   ///< 托盘「关闭这只桌宠」
    QAction *m_chatAct = nullptr;       ///< 托盘「AI 对话」（chat.enabled 门控）
    QAction *m_quickChatAct = nullptr;  ///< 托盘「快速对话（气泡）」（chat.enabled 门控）
    QAction *m_openDshAct = nullptr;    ///< 托盘「打开 DSH 界面」（chat.enabled 门控）
    QAction *m_deepseekWebAct = nullptr;  ///< 托盘「打开网页版 DeepSeek」（no-chat 兜底）
    bool m_petSpawned = true;           ///< 单宠活跃态（M4-T72）
    SettingsDialog *m_settings = nullptr;
    bool m_resetPlacementPending = false;  ///< 重置设置后本次应用不要回写当前窗口位置/朝向
    QPointer<NetworkInfoDialog> m_networkInfoDialog;  ///< 网络信息弹窗（M4-T37，非模态单例）
    QPointer<ScreenAskDialog> m_screenAsk;  ///< 截图问答浮窗（M4-T54，复用窗）
    QString m_lastChatText;  ///< 对话窗最近一次发送（「重试」按钮用）
    QList<dsh::ImageAttachment> m_lastChatImages;
    QString m_lastChatRequestText;  ///< 最近一次发送的 DSH 请求正文（含文本附件代码块）
    bool m_chatMicDictation = false;  ///< 当前录音来自对话窗麦克风（转写只填输入框）
    bool m_pendingVoiceDictation = false;  ///< 异步转写期间保持「来自对话窗麦克风」归属
    bool m_chatSlotCheckPending = false;   ///< 发送前换档探测中（旧版 _slot_check_send_pending）
    QString m_pendingChatText;
    QString m_pendingChatRequestText;
    QString m_pendingChatEntry;
    QList<dsh::ImageAttachment> m_pendingChatImages;
    bool m_pendingChatFromRetry = false;
    QString m_chatConnectionKey;  ///< 上次对话窗看到的 DSH 连接签名（变更时重新同步视图）
    QString m_resyncChatEntry;
    bool m_resyncChatAfterResolve = false;
    bool m_screenAskReply = false;  ///< 当前 DSH 流属于截图问答窗
    int m_screenAskGeneration = 0;  ///< 问答窗会话代号（换图/旧回复丢弃）
    DshClient *m_dsh = nullptr;
    /// 对话窗视图（M4-T89 起关闭即销毁、要用时按需重建；QPointer：窗没了自动变空，
    /// 用它之前判空，要写东西进窗的流程先 ensureChatWindow()）。
    QPointer<ChatWindow> m_chat;
    /// 对话窗的生老病死：空闲即销毁 / 在飞回合挂起 / 重开撤回。
    std::unique_ptr<ReleaseOnCloseHost> m_chatHost;
    QPointer<QuickChatBubble> m_quickChat;  ///< 快速对话气泡（M4-T25，懒建常驻）
    VoicePlayer *m_player = nullptr;
    VoiceChannel *m_voice = nullptr;
    EdgeTts *m_edgeTts = nullptr;
    bool m_edgePreviewTemporary = false;  ///< 报时试听后临时 edge 音色，播完恢复已保存配置
    ProactiveScheduler *m_proactive = nullptr;
    QuietService *m_quiet = nullptr;  ///< 手动免打扰（M4-T18，进程级运行态）
    MemoryTrimService *m_memTrim = nullptr;  ///< 回收内存（M4-T19，仅 Windows）
    agentlink::AgentEventMonitor *m_agentMonitor = nullptr;  ///< Agent 联动事件监视（M4-T22）
    persona::PhrasePicker m_personaPicker;                   ///< 台词选择器（M4-T22）
    QHash<QString, QString> m_agentLastState;                ///< 各 Agent 上次呈现状态（去重）
    agentlink::CompletionGuard m_completionGuard;            ///< 完成确认 800ms/5s/身份去重
    QTimer m_completionTimer;                                 ///< 100ms 完成确认轮询
    QTimer m_dshProbeTimer;                                   ///< DSH 在线端口探测节拍
    AlertQueue m_alertQueue;                                  ///< 优先级常驻提醒队列
    QString m_activeAlertId;                                  ///< 当前展示提醒 id
    QTimer m_alertDismissTimer;                               ///< 非 sticky 限时提醒的自动收起
    QHash<QString, qint64> m_modelAccessFirstMs;              ///< model_access 提醒 id → 首次触发 ms（30s 硬上限）
    QHash<QString, QString> m_modelAccessKeys;                ///< model_access 提醒 id → Tracker 告警键
    agentlink::ActivityThrottle m_activityThrottle;           ///< 过程汇报三重限流
    QHash<QString, qint64> m_llmErrorLastMs;                  ///< llm_error 按 session 冷却
    QHash<QString, qint64> m_unknownBridgeLastMs;             ///< 未知桥事件提醒冷却
    std::function<void(bool, const QString &, const QString &)> m_voiceFallbackDone;
    ReplySpeechReader *m_replyReader = nullptr;
    RawInputHotkeys *m_hotkeys = nullptr;
    AudioIn *m_audioIn = nullptr;
    QTimer *m_recordTimer = nullptr;
    voiceinput::VoiceStateMachine m_voiceState;
    bool m_recording = false;
    QByteArray m_pendingVoiceWav;
    bool m_pendingCapture = false;
    qint64 m_recordArmAtMs = 0;
    /// 当前轮回复的流式正文（tokenReceived 累积）与归属（M3a 自动朗读用）。
    QString m_replyText;
    QString m_replyEntry;
    QString m_replySessionId;  ///< M4-T39：当前轮回复所属 DSH 会话 id（侧栏点哪条进哪条）
    /// 当前轮回复来自语音输入（M3b）：完成时强制朗读（不受自动朗读开关限制）。
    bool m_replyFromVoice = false;
    /// 当前轮回复来自识屏请求（气泡 + 朗读；回合记录写进 pet-screen/pet-shot 会话）。
    bool m_replyFromVision = false;
    /// 当前轮回复来自快捷对话气泡（M4-T77）：与主聊天窗视图完全隔离，不串流不强切会话。
    bool m_replyFromQuickChat = false;
    QString m_bubbleSpeakText;      ///< D97：当前正在朗读的气泡原文（空 = 未在气泡朗读）
    QTimer m_bubbleSpeakWatch;      ///< 400ms 双拍空闲检测，念完自动复位 🔊 图标
    int m_bubbleSpeakIdleTicks = 0;
    QTimer m_clickSpeechWatch;      ///< 80ms 点击台词语音门禁轮询（4.4.195，旧版 _schedule_click_poll）
    /// 对话窗 ↔ 桌宠联动（M4-T81）：思考 / 流式 / 回复上屏 / 语音绑定 / 桌面通知的口径与时序。
    chatlink::ChatPetLink m_chatLink;
    /// 4.4.95：进行中的历史拉取目标入口（返回时与会话比对，用户切走了就丢弃）。
    QString m_pendingHistoryEntry;
    /// M4-T39：进行中的历史拉取会话键（投影行 = sessionId，占位行 = entry）。
    QString m_pendingHistoryKey;
    /// 文件解读询问（M4-T43；M4-T94 起走统一提醒队列 `file_interpret:confirm`）与心跳进度。
    QStringList m_pendingInterpretPaths;
    QTimer *m_fileInterpretHeartbeat = nullptr;
    QElapsedTimer m_fileInterpretElapsed;
    QString m_fileInterpretTitle;
    int m_fileInterpretChars = 0;
    bool m_fileInterpretActive = false;
    /// 最近一次 DSH 会话总览（钉会话时补标题/档名；M4-T39）。
    QList<PetSessionRow> m_petSessions;
    QSet<QString> m_sessionPins;  ///< M4-T67：本地会话置顶（按 DSH sessionId）
    QSet<QString> m_announcedVoiceNotes;  ///< 4.4.194：同一条降级说明每进程只冒一次
    OcrService *m_ocr = nullptr;
    WeatherService *m_weather = nullptr;
    QPointer<WeatherCityDialog> m_weatherCityDialog;  ///< 添加城市对话框（异步检索结果路由）
    int m_weatherCitySearchEpoch = 0;                 ///< 当前检索的查询版本（旧版 search_epoch）
    QList<todo::TodoItem> m_todoItems;
    QPointer<TodoPanelDialog> m_todoPanel;  ///< 待办面板（4.4.197：非模态单例）
    QTimer *m_todoTimer = nullptr;
    bool m_visionBusy = false;
    QString m_visionKind;   ///< "look"（看看屏幕）/ "shot"（截图提问）/ "proactive"（主动识屏）
    QString m_visionEntry;  ///< "pet-screen" / "pet-shot"
    QByteArray m_visionJpeg;
    QString m_visionMemoryContext;  ///< 主动识屏：陪伴记忆上下文（进 prompt）
    QString m_visionProcess;        ///< 主动识屏：前台进程名（成功后写陪伴记忆）
    QString m_visionActivity;       ///< 主动识屏：活动分类（成功后写陪伴记忆）
    ProactiveWatcher *m_screenWatcher = nullptr;
    bool m_screenWatcherPausedForCapture = false;  ///< 截图框选期间暂停过主动识屏
    qint64 m_lastLookAtMs = 0;
    // 趣图彩蛋（M4-T10-3）：趣图窗管理器（由本对象持有、deleteLater 生命周期）。
    FunImageWindows *m_funWindows = nullptr;
    // live 桌宠半表达侧（M4-T10-6）：三窗轮询 + 仲裁 + 呈现（气泡 + 朗读投喂）。
    LiveRelay *m_liveRelay = nullptr;
    // 自动更新（M4-T10-8）：托盘手动检查 + 启动延迟自动检查（开关开时）。
    Updater *m_updater = nullptr;
    ReleaseInfo *m_pendingRelease = nullptr;
    // 桌面通知（M4-T10-2）：存活通知列表（右下角向上堆叠，随关闭摘除）。
    QList<QPointer<NotificationPopup>> m_toasts;
    // 全屏行为（M4-T27）：策略状态机 + 1Hz 探测表 + 是否曾因全屏隐藏过主窗。
    FullscreenPolicy m_fsPolicy;
    session::SessionWatcher *m_sessionWatcher = nullptr;
    modelaccess::Tracker m_modelAccessTracker;
    ConfigWatcher *m_configWatcher = nullptr;  ///< 外部 config.json 热重载（M4-T62）
    QString m_awaitingScreenName;  ///< 目标屏暂不在线，等待 screenAdded 后恢复  ///< 限流/超时连续失败追踪  ///< 关机/锁屏/挂起探测（M4-T59）
    QTimer *m_fsTimer = nullptr;
    bool m_fsHiddenApplied = false;
    // 截图提问框选（M4-T17）：覆盖层与冻结帧（QPointer 随 WA_DeleteOnClose 失效）。
    QPointer<SelectionOverlay> m_selectionOverlay;
    /// M4-T83：本轮采集藏起来的窗口账本；非空 = 正在采集（含等帧），不重复隐藏、不叠第二层覆盖层。
    std::unique_ptr<WindowHider> m_captureHider;
    QImage m_overlayFrame;
    bool m_overlayOcrPending = false;  ///< 框选「提取文字」的本地 OCR 回传路由
    // 截图翻译（M4-T20）：翻译服务 + 结果面板 + OCR 回传路由 + 缓存原文（重翻用）
    TranslateService *m_translate = nullptr;
    QPointer<TranslatePanel> m_translatePanel;
    bool m_translateOcrPending = false;
    QString m_translateSource;
    QRect m_translateAnchor;  ///< 翻译卡片的选区全局矩形（面板摆在其正下方）
    QImage m_translateCrop;   ///< 翻译卡片绑定的选区图（M4-T77：按卡片快照，不随新框选串图）
    QRect m_overlayAnchor;    ///< 提取文字卡片的选区全局矩形
    QImage m_overlayCrop;     ///< 提取文字卡片绑定的选区图
    QPointer<TranslatePanel> m_ocrPanel;  ///< 非模态「截图提取文字」浮层（M4-T78）
    int m_screenResultRound = 0;  ///< 截图结果浮层轮次身份（M4-T79：加载动画每轮抽一次图标）
};

}  // namespace pet
