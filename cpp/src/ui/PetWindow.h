#pragma once

#include <QElapsedTimer>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QPixmap>
#include <QPoint>
#include <QPointF>
#include <QVector>
#include <QWidget>

#include "core/CharacterLibrary.h"
#include "core/Config.h"
#include "core/EdgeProbe.h"
#include "core/Physics.h"
#include "ui/UiTheme.h"

class QMouseEvent;
class QPaintEvent;
class QTimer;

namespace pet {

class ClipPlayer;
class QuietService;
class SpeechBubble;

/// 桌宠主窗（M2a）：
/// 无边框 / 透明背景 / 置顶 / 不进任务栏 / 不抢前台焦点；显示角色 webm 动画
/// （保留 alpha，按 640×360 画布 × 0.72 缩放绘制；`facing=right` 水平镜像）。
///
/// 交互：
/// - 左键按在角色不透明像素上才开始拖动/点击（透明区不响应）；
/// - 位移超过阈值 = 拖动：播拖拽悬空动画（循环），松开回待机并落盘位置；
///   开启 `drag_physics` 时窗口弹簧跟随鼠标、松手按轨迹速度甩出（重力/弹跳/摩擦）；
/// - 未拖动 = 点击：随机播一条点击回应（一次性）+ 点击音效（按 `click_sound_volume`）；
///   若开启 `click_show_self_talk` 再弹气泡。一次点击回应未结束（动画没播完或
///   气泡还在屏上）时再次点击直接忽略（点击互动门禁）。
/// - 待机行为链（每播完一圈待机动画掷骰，与旧 Python 版同概率）：
///   30% 待机 / 10% 转向（播完翻转朝向）/ 40% 随机动作 / 20% 自动走动
///   （按屏幕可达空间量化步幅、由解码帧驱动位置；`no_move` 时不走）。
///   待机/转向按中线滞回带纠正朝向（朝向只跟随移动与转向，不由随机数翻转）。
/// - 自动自言自语：`self_talk_enabled` 时按 [min,max] 随机间隔弹一条随机台词
///   气泡，显示后下次间隔追加气泡时长。
/// - 右键菜单：设置… / 隐藏到托盘 / 回到右下角 / 退出。
class PetWindow : public QWidget {
    Q_OBJECT

public:
    enum class Mode { Idle, Click, Drag, Turn, Move, Action, Thrown };

    explicit PetWindow(QString assetsDir, QWidget *parent = nullptr,
                       const QString &userDataDir = QString(),
                       const QStringList &legacyRoots = QStringList());
    ~PetWindow() override;

    /// 收口：停动画解码线程、收起气泡、停全部定时器（退出/关闭时调用，幂等）。
    void shutdown();

    /// 应用配置（角色/音效/点击自言自语/自动自言自语节奏/行为开关）。
    void applyConfig(const Config &cfg);

    /// 菜单项的运行时置灰原因（M4-T66，对齐旧版 registry.MenuActionSpec.enabled）：
    /// 返回空串 = 可用；非空 = 保留菜单位置但置灰，并把该文案设为 tooltip。
    static QString runtimeDisabledReason(const QString &actionId, const Config &cfg);

    /// 语音播放期间压低声效（duck）：点击音效音量降到 30%，语音念完恢复。
    void setAudioDuck(bool duck);
    /// 直播捕获兼容（M4-T63，旧版 `stream_capture_mode`）：切普通顶层窗 + 可见标题，
    /// 让 OBS/直播姬可枚举桌宠窗口；代价是任务栏出现图标。
    /// M4-T85：同时把头顶气泡改成主窗子控件（随主窗一起被拍到），关闭时收回头顶余量。
    void setStreamCaptureMode(bool on);
    bool streamCaptureMode() const { return m_streamCaptureMode; }
    /// 头顶余量（M4-T85，旧版 `set_capture_headroom`）：直播捕获兼容下气泡是主窗的子控件，
    /// 快速对话要长在桌宠头顶上方，主窗就得向上多出 ``px`` 的透明空间。保持角色脚底不动
    /// （窗口上沿上移、高度增加），帧内容仍贴窗口底部。返回是否改了尺寸；探头姿态期间不收。
    bool setCaptureHeadroom(int px);
    int captureHeadroom() const { return m_captureHeadroom; }
    /// 帧内容（角色画布）的全局矩形，与头顶余量无关——气泡锚点 / 位置落盘都用它。
    QRect contentRect() const;
    QPoint framePos() const { return contentRect().topLeft(); }
    /// 锁屏/挂起降档（M4-T59）：停播放节拍与后台计时，解锁/恢复再唤醒。
    void setSuspended(bool suspended);
    /// Agent 联动动作链（M4-T75，旧版 request_link_anim / request_link_idle）。
    void setLinkBusy(bool busy);
    void requestLinkAnim(const QString &name);
    void requestLinkIdle();
    void playLinkFailAnim();
    /// 提醒气泡按钮（M4-T75，旧版 window_alerts.buttons）。
    void setAlertButtons(const QStringList &labels);
    /// 当前是否有提醒在展示（4.4.196，旧版 `_alert_current is not None` /
    /// `_sticky_bubble_active`）：自动自言自语必须让路，不能覆盖审批/提问气泡。
    void setAlertActive(bool active);
    bool alertActive() const { return m_alertActive; }
    bool isBubbleHeld() const;
    bool isSuspended() const { return m_suspended; }
    /// 点击互动锁（M4-T81，旧版 begin_click_interaction(speech_pending=True)）：语音绑定
    /// 气泡还挂着 ``bubbleText`` 且处于暂停态时，点桌宠不产生新回应、自言自语让路。
    /// 锁跟着气泡内容走——气泡被新内容顶掉 / 收起 / 恢复倒计时即自动解锁。
    void lockClickInteraction(const QString &bubbleText) { m_clickLockText = bubbleText; }
    void clearClickInteractionLock() { m_clickLockText.clear(); }
    bool clickInteractionLocked() const;
    /// 点击自言自语语音门禁（4.4.195，旧版 begin_click_interaction(speech_pending=True)）：
    /// 点击台词开始朗读时暂停气泡自动隐藏并挡住新的点击互动，直到语音结束/失败或
    /// 600s 兜底上限（endClickSelfTalkSpeech）；不朗读时仍由点击回应门禁守到气泡消失。
    void beginClickSelfTalkSpeech(const QString &text);
    void endClickSelfTalkSpeech(const QString &text = QString());
    bool clickSpeechPending() const { return m_clickSpeechPending; }

    /// 全屏时整窗鼠标穿透（M4-T27，旧版 fullscreen_passthrough）：可见但点不到；
    /// 关闭即恢复。隐藏优先由控制器的 FullscreenPolicy 决定，这里只落窗口态。
    void setFullscreenPassthrough(bool on);
    bool fullscreenPassthrough() const { return m_fsPassthrough; }
    /// 用户手动鼠标穿透（M4-T42，旧版 `mouse_through`）：与全屏穿透叠加生效
    /// （effective = user || fullscreenPassthrough）；开启后从托盘菜单取消勾选恢复。
    void setMouseThrough(bool on);
    bool mouseThrough() const { return m_userMouseThrough; }
    bool effectiveMouseThrough() const { return m_userMouseThrough || m_fsPassthrough; }
    /// 边缘探头（M4-T28）：当前是否处于探头会话 / 状态机模式。
    bool edgeProbeActive() const { return m_edgeProbe.active(); }
    edgeprobe::Mode edgeProbeMode() const { return m_edgeProbe.mode(); }

    /// 在头顶气泡显示一条提示（语音输入/热键反馈用）；`hold=true` 暂停自动隐藏
    /// （录音/识别期间常驻，调用 `releaseBubbleHold()` 或新内容替换收尾）。
    /// `sticky=true`（常驻提醒）强制单页；长文默认分页（M4-T80）。
    /// `subtitle`（M4-T94）：正文下方小字说明行（提醒队列 subtitle 口径）。
    /// `accent`（4.4.194，D67/D69）：#RRGGBB 分源配色，染徽标与气泡边框。
    bool showBubbleNotice(const QString &text, bool hold = false, int durationMs = 0,
                          bool sticky = false, const QString &subtitle = QString(),
                          const QString &accent = QString());
    /// 设置窗口打开期间暂停普通气泡并立即隐藏当前气泡（旧版
    /// `window_alerts.set_bubble_suppressed`）；点击回应是唯一例外（4.4.73）。
    void setBubbleSuppressed(bool suppressed);
    bool bubbleSuppressed() const { return m_bubbleSuppressed; }
    /// 释放 `showBubbleNotice(..., hold=true)` 的暂停，让剩余倒计时走完。
    void releaseBubbleHold();

    /// 恢复窗口位置：合法（落在某个屏幕可见区域内）就照记录恢复，否则回默认右下角。
    void restorePosition(const QPoint &saved);
    /// 回到主屏右下角（保留边距）。
    void resetToDefaultCorner();
    /// 托盘/窗口图标（assets/icon.ico；缺失时走回退图标）。
    QIcon trayIcon() const;
    QPoint suggestedPosition() const { return m_suggestedPos; }
    QString assetsDir() const { return m_assetsDir; }
    QString userDataDir() const { return m_userDataDir; }
    const CharacterLibrary &library() const { return m_library; }
    /// 当前角色主题（M4-T11：右键菜单/对话窗/设置窗配色自适应——大肥鱼蓝白、小克橙白）。
    uitheme::Theme theme() const;
    bool animationReady() const { return !m_frame.isNull(); }
    /// 当前帧是否做了水平镜像（朝右 ∧ 片段未登记 `text_clips.json` 的 no_mirror）。
    /// 绘制与命中判定共用这一个判据（M4-T82）。
    bool frameMirrored() const;

    /// 点击互动门禁是否生效（点击回应动画未播完 / 气泡还在屏上 / 点击台词语音未读完）。
    bool clickGateActive() const { return m_clickReactionActive || m_clickSpeechPending; }
    /// 触发一次点击回应（门禁生效/无点击素材时返回 false）。
    bool triggerClickReaction();
    /// 窗口底边是否贴屏幕可用区底部（drop_gravity 贴地不触发下落）。
    bool isAtGround() const;

    /// 自动行为入口（待机掷骰内部调用；也供测试/后续菜单直接触发）。
    bool beginTurn();
    bool beginRandomAction();
    /// 右键「播放动画」分类子菜单（M4-T29，旧版 build_animation_categories）：
    /// 按素材名播放指定动画（待机/转向/移动/点击回应/随机动作全池查找）。
    bool playAnimationByName(const QString &name);
    /// 节日动画（M4-T30，旧键 festival_reminder_animation）：在当前角色随机动作池里
    /// 按节日名/生日关键词匹配素材并播放；没有匹配素材返回 false（调用方静默跳过）。
    bool playFestivalAnimation(const QString &festivalName, bool birthday = false);
    /// 文件投喂吃动画（M4-T10-5）：优先吃相关名（吃Token 等）→ 关键词 → 随机兜底。
    bool playEatingAnimation();
    /// 计划一次走动；`clipName` 空 = 从 move/ 池随机。空间不足/无素材/物理中返回 false。
    bool beginMove(const QString &clipName = QString());

    Mode mode() const { return m_mode; }
    /// 当前朝向："left"（原图）或 "right"（水平镜像）。
    QString facingName() const { return m_facing; }
    /// 当前显示大小倍率 / 窗口像素尺寸（M4-T23，旧版 scale 口径）。
    double petScale() const { return m_scale; }
    /// 闲置省电降帧是否生效（M4-T49，测试观察用）。
    bool lowFpsActive() const { return m_lowFpsActive; }
    /// 动画间隔氛围步是否进行中（M4-T49，测试观察用）。
    bool animationGapActive() const { return m_gapStartedAt >= 0.0; }
    int displayWidth() const;
    int displayHeight() const;
    /// 应用显示大小（旧版 change_scale 口径：脚底不动=底边中心锚定）。
    void setPetScale(double scale);
    /// 弹弓瞄准会话是否进行中（测试/菜单观察用）。
    bool slingshotAiming() const { return m_slingAiming; }
    /// 自动自言自语是否已排程（定时器在跑）。
    bool selfTalkScheduled() const;

    /// 当前头顶气泡控件（首次访问时创建）。
    SpeechBubble *bubble();
    /// 头顶气泡尾巴尖的桌面坐标（文件解读询问气泡对齐用，M4-T43）。
    QPoint bubbleAnchor() const { return bubbleAnchorGlobal(); }

    /// 免打扰运行态来源（M4-T18，进程级，不随窗口拥有）：右键「免打扰」子菜单
    /// 现场读取进行中档位/剩余时间；空 = 未接（菜单仍显示四档，提前结束置灰）。
    void setQuietService(QuietService *service) { m_quiet = service; }

signals:
    /// 拖动结束 / 移动到位 / 抛掷落地 /「回到右下角」后位置有变，由控制器落盘。
    /// 给的是帧内容（角色画布）的左上角，与头顶余量无关（M4-T85）。
    void positionCommitted(QPoint pos);
    /// 直播捕获兼容开关变化（M4-T85）：控制器据此同步快速对话气泡的形态。
    void streamCaptureModeChanged(bool on);
    /// 朝向翻转（转向播完或走动改变朝向），由控制器落盘。
    void facingChanged(const QString &facing);
    void hideRequested();
    void quitRequested();
    void settingsRequested();
    /// 主窗移动（M4-T55：对话窗「跟随桌宠」据此同步位置）。
    void moved(const QPoint &globalPos);
    void alertButtonClicked(int index);
    void bubbleHidden();
    /// 右键菜单「网络信息」入口（M4-T37）。
    void networkInfoRequested();
    void chatRequested();
    /// 右键菜单「来点趣图」（M4-T10-3，「厉害了我的鲸」彩蛋窗）。
    void funImagesRequested();
    /// 右键菜单「看看屏幕 / 截图提问」（M3c-2）。
    void lookScreenRequested();
    void screenCaptureRequested();
    /// 右键菜单「报时一下 / 今日节日 / 抽支签」（M3c-1）。
    void chimeNowRequested();
    void festivalNowRequested();
    void divinationDrawRequested();
    /// 右键菜单「查看天气 / 天气城市」（M4-T12b）：command ∈ select/remove/add。
    void weatherNowRequested();
    void weatherCityRequested(const QString &command, const QString &name);
    /// 右键菜单「待办提醒」（M4-T12c）。
    void todoPanelRequested();
    /// 右键「免打扰」子菜单（M4-T18）：选档开始（分钟，15/30/60/120）/ 提前结束。
    void quietModeStartRequested(int minutes);
    void quietModeEndRequested();
    /// 右键菜单「回收内存」（M4-T19，仅 Windows）。
    void memoryTrimRequested();
    /// 右键「桌宠控制/功能」里的开关切换（M4-T11R 对齐旧版菜单：键名沿用
    /// 旧 config 平铺键，控制器改配置落盘并回放）。
    void configToggled(const QString &key, bool value);
    /// 右键「切换角色」子菜单选中（旧版同款入口）。
    void characterSwitchRequested(const QString &characterId);
    /// 右键「重命名当前角色…」（M4-T51）：控制器弹输入对话框并写 character_aliases。
    void characterRenameRequested();
    /// 右键「工具与帮助」：打开网页版 DeepSeek / 检查更新 / GitHub 项目页（旧版同款入口）。
    void deepseekWebRequested();
    void checkUpdateRequested();
    void githubProjectRequested();
    /// 右键「播放速率 / 大小」子菜单（M4-T23，旧版 build_speed_menu / build_size_menu）。
    void playbackSpeedChangeRequested(double speed);
    void scaleChangeRequested(double scale);
    /// 右键「Agent 联动」子菜单切换（M4-T24，旧版 add_agent_link_menu / toggle_agent_link）：
    /// key ∈ dsh/claude/cursor/opencode 或 custom_agents 的 key。
    void agentLinkToggleRequested(const QString &key, bool on);
    /// 点击头顶普通气泡（M4-T25，旧版 _on_speech_bubble_clicked → open_quick_chat）：
    /// 控制器打开「快速对话」气泡。
    void quickChatRequested();
    /// 文件拖到桌宠窗口上（M2b-2）：由控制器打开对话窗并按文本/图片分流。
    void filesDropped(const QStringList &paths);
    void clickReactionStarted(const QString &clipName);
    void animationError(const QString &message);
    /// 自动自言自语显示了一句（日志/测试观察用）。
    void selfTalkShown(const QString &text);
    /// 点击台词显示了一句（4.4.195：点击专用信号——控制器据此朗读并开启点击语音门禁；
    /// 自动自言自语仍走 selfTalkShown）。
    void clickSelfTalkShown(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void moveEvent(QMoveEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

private slots:
    void onClipFrame(const QImage &frame);
    void onClipFinished();
    void onClipFailed(const QString &error);
    void onBubbleHidden();
    void onIdleRollTimeout();
    void onLowFpsTick();
    void onMediaPrewarmTimeout();
    void onSelfTalkTimeout();
    void onPhysicsTick();

private:
    struct MovePlan {
        bool active = false;
        QPointF startPos;
        QPointF targetPos;
        int loops = 1;
        int framesPerLoop = 1;
        int totalFrames = 1;
        QVector<double> curve;
        int framesPlayed = 0;
    };

    QPoint defaultCornerPos() const;
    bool isOnSomeScreen(const QPoint &topLeft) const;
    /// 活动边界（M4-T27）：默认当前屏可用区；allow_cross_screen 时为所有屏并集。
    QRect playBounds() const;
    /// 拖动目标钳制（allow_cross_screen 关：留在当前屏可用区内；开：不钳制）。
    QPoint clampDragTarget(const QPoint &topLeft) const;
    /// 把 hide_from_capture 落到原生窗口（幂等；窗口重建后在 showEvent 重放）。
    void applyCaptureExclusion();
    /// 把 `effectiveMouseThrough()` 落到 Qt::WindowTransparentForInput（M4-T42）。
    void applyClickThrough();
    QRectF bodyLocalRectF() const;
    /// 帧内容在窗口里的原点：平时贴窗口底部（头顶余量只往上长），探头放大窗里居中。
    QPoint frameOriginLocal() const;
    QPointF frameOriginOnScreen() const;
    QRect bodyRectOnScreen() const;
    int probeWindowSide() const;
    void onEdgeProbeTick();
    void applyProbePose();
    void showContextMenu(const QPoint &globalPos);
    bool alphaHit(const QPoint &widgetPos) const;
    bool playClip(const QString &path, bool loop, Mode mode);
    void playIdle();
    void scheduleIdleRoll(int durationMs);
    void rescheduleIdleRollFromCurrent();
    void prewarmMedia();
    QString pickPrewarmCandidate() const;
    void rollNextAction();
    QString pickLinkAnim();
    bool isOneShotLinkPlaying() const;
    void playPendingLinkAnim();
    void updateModeForDrag();
    void interruptAutoBehavior();
    CharacterClip pickClip(const QList<CharacterClip> &clips,
                           const QString &excludeName) const;
    QPoint bubbleAnchorGlobal() const;
    SpeechBubble *ensureBubble();
    void dismissBubble();
    void scheduleSelfTalk(bool afterDisplay = false);
    void cancelMovePlan();
    /// 气泡配图（M4-T11R，旧 pick_self_talk_choice 口径）：掷骰 < 配图概率时
    /// 弹纯图气泡（内置池/自定义目录随机一张），返回 true 表示已出图。
    bool maybeShowSelfTalkImage(int durationMs);
    void refreshSelfTalkImages();

    /// 当前窗口所在屏的可用区 + 身体框局部矩形（已按 0.72 缩放）+ 身体中心可达界。
    bool moveSpace(double *cx, double *left, double *right, QRect *availOut,
                   QRect *bodyLocalOut) const;
    void finishMove();

    double nowSeconds() const;
    void startThrow(double vx, double vy);
    /// 记一次用户交互（M4-T49）：重置闲置计时、取消省电降帧、打断动画间隔氛围步。
    void noteInteraction();
    /// 进入动画间隔：播一段待机/转向氛围步，抑制自动掷骰 until 间隔结束。
    void startAnimationGap();
    bool playGapStep();

    // 弹弓瞄准（M4-T10-4，移植自旧 Python `pet/sprite_slingshot.py` 交互协议）：
    // 拖拽中右键进瞄准（角色定锚不动）；瞄准中左键松开=发射（拉拽方向），
    // Esc=取消回锚点，再点右键=取消并就地恢复拖拽。发射走既有 Thrown 通道。
    bool enterSlingshot(const QPoint &globalCursor);
    void updateSlingshotPull(const QPoint &globalCursor);
    void cancelSlingshot(bool resumeDrag);
    bool fireSlingshot();
    // 扔蛋彩蛋（M4-T10-4，旧 `pet/throw_egg.py`）：弹弓发射后飞行中整帧旋转
    // 使头部跟随速度方向；低速触碰边界回正。普通手动甩出不触发（旧版口径：
    // 非击飞来源维持现状）。
    void endThrowEgg();

    QString m_assetsDir;
    QString m_userDataDir;  ///< 用户角色包根（M4-T10-7；CharacterLibrary 搜索顺序第一位）
    QStringList m_legacyRoots;  ///< 旧版数据目录的角色根（M4-T93；只读发现）
    QPixmap m_icon;
    Config m_cfg;
    QuietService *m_quiet = nullptr;  ///< 免打扰运行态（M4-T18，控制器注入，不拥有）
    CharacterLibrary m_library;
    ClipPlayer *m_player = nullptr;
    SpeechBubble *m_bubble = nullptr;
    QTimer *m_idleTimer = nullptr;
    QTimer *m_lowFpsTimer = nullptr;   ///< 闲置省电降帧周期判定（M4-T49）
    QTimer *m_mediaPrewarmTimer = nullptr;  ///< 预测式接力预热（R37）
    QString m_mediaPrewarmCandidate;
    QString m_mediaPrewarm = QStringLiteral("balanced");
    int m_predictPrewarmLeadMs = 350;
    int m_ffmpegRecycleMinutes = 10;
    double m_lastMediaRecycleSec = 0.0;
    QTimer *m_selfTalkTimer = nullptr;
    QTimer *m_clickSpeechTimer = nullptr;  ///< 点击语音门禁 600s 兜底（4.4.195）
    QTimer *m_physicsTimer = nullptr;
    QElapsedTimer m_clock;
    QImage m_frame;
    QPoint m_suggestedPos{-1, -1};
    bool m_dragging = false;
    /// 语音播放期间压低点击音效（duck）。
    bool m_audioDuck = false;
    bool m_streamCaptureMode = false;
    int m_captureHeadroom = 0;  ///< 头顶透明余量（像素，M4-T85）：窗口向上多出来的部分
    bool m_suspended = false;
    bool m_bubbleSuppressed = false;
    bool m_dragMoved = false;
    /// 锁定位置（M4-T23）：按下只记点击候选，不进入拖动；松手走点击回应。
    bool m_clickOnlyPress = false;
    /// 显示大小倍率（M4-T23，旧版 scale；默认 0.72 = 461×259）。
    double m_scale = CharacterLibrary::kDefaultScale;
    QPoint m_dragOffset;
    QPoint m_pressGlobal;

    Mode m_mode = Mode::Idle;
    bool m_started = false;
    bool m_clickReactionActive = false;
    bool m_clickBubbleActive = false;
    QString m_clickLockText;       ///< 语音绑定气泡的文本（空 = 未锁）
    bool m_clickSpeechPending = false;  ///< 点击台词语音在生成/朗读中（4.4.195）
    QString m_clickSpeechText;          ///< 点击台词语音绑定的气泡文本
    double m_bubbleBusyUntil = 0.0;     ///< 重要气泡占用到此刻（单调秒，自言自语让路，4.4.195）
    bool m_alertActive = false;         ///< 有提醒在展示（4.4.196，自言自语让路）
    int m_lastClickIndex = -1;
    bool m_fsPassthrough = false;   ///< 全屏穿透态（M4-T27）
    bool m_userMouseThrough = false;  ///< 用户手动鼠标穿透（M4-T42，旧版 mouse_through）
    bool m_clickThroughApplied = false;  ///< Qt::WindowTransparentForInput 当前生效态
    bool m_captureApplied = false;  ///< 捕获排除当前是否已写进原生窗口
    bool m_allowCrossScreen = false;  ///< 允许跨屏（M4-T27，旧键 allow_cross_screen）
    edgeprobe::EdgeProbeState m_edgeProbe;
    QTimer *m_probeTimer = nullptr;
    bool m_probeWindowActive = false;   ///< 窗口已放大为旋转外接正方形
    double m_probeCenterY = 0.0;        ///< 探头会话期间帧中心屏幕 y
    QRect m_probeBounds;                ///< 进入探头时所在屏可用区
    QString m_probeExitSide;            ///< 会话期间最近一次贴边侧
    bool m_probeClickPending = false;   ///< 探头中的左键按下（松手拉直）

    // 动作池与朝向 / 计划
    QString m_lastAnim;
    QString m_currentClipPath;
    QString m_currentClipName;   ///< 当前片段名（文件名去扩展名），查 no_mirror 用
    QString m_facing = QStringLiteral("left");
    MovePlan m_movePlan;

    // 拖拽弹簧 + 抛掷
    QPoint m_dragTarget;
    double m_springX = 0.0;
    double m_springY = 0.0;
    double m_springVx = 0.0;
    double m_springVy = 0.0;
    QList<physics::TrailSample> m_dragTrail;
    double m_throwPx = 0.0;
    double m_throwPy = 0.0;
    double m_throwVx = 0.0;
    double m_throwVy = 0.0;
    bool m_throwBounced = false;
    physics::ThrowBounds m_throwBounds;
    qint64 m_lastPhysicsNs = 0;

    // 弹弓瞄准会话（M4-T10-4）
    bool m_slingAiming = false;
    QPoint m_slingAnchor;        ///< 进瞄准时的窗口位置（取消回锚点 / 发射起点）
    QPoint m_slingAnchorCursor;  ///< 进瞄准时光标全局位置（拉拽矢量原点）
    QPoint m_slingCursor;        ///< 当前光标全局位置（橡皮带末端，不回缩）
    /// 弹射保护窗（m_clock 纳秒）：发射/取消后短暂屏蔽右键菜单——瞄准中按住的
    /// 右键在松开（发射后）会走 Windows 的 WM_CONTEXTMENU（4.4.101 用户实测误触）。
    qint64 m_contextMenuSuppressUntilNs = 0;
    // 扔蛋彩蛋会话（M4-T10-4）
    bool m_throwEggActive = false;
    double m_throwEggAngle = 0.0;

    // 动画间隔（M4-T49，旧版 animation_gap_seconds）：动作/移动播完后强制插入待机/
    // 转向氛围步并抑制自动掷骰，直到间隔结束（交互打断）。
    double m_animationGapSeconds = 0.0;
    QString m_pendingLinkAnim;
    QString m_linkAnimCurrent;
    bool m_pendingLinkIdle = false;
    bool m_linkBusy = false;
    int m_linkSeq = 0;
    double m_gapStartedAt = -1.0;     ///< <0 = 不在间隔中
    // 闲置省电降帧（M4-T49，旧版 idle_low_fps_enabled/threshold）：
    // 长时间无交互且窗口可见时隔帧呈现（24fps→12fps），任何交互立即恢复全帧率。
    bool m_idleLowFpsEnabled = false;
    double m_idleLowFpsThreshold = 30.0;
    double m_lastInteractionSec = 0.0;
    bool m_lowFpsActive = false;
    bool m_lowFpsSkipNext = false;

    // 气泡配图（M4-T11R）：图片池缓存（目录内容不变不重扫）。
    QStringList m_selfTalkImages;
    QString m_selfTalkImageDirCache;
};

}  // namespace pet
