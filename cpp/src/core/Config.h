#pragma once

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QRectF>
#include <QPoint>
#include <QString>
#include <QStringList>

#include "core/CollisionSettings.h"
#include "core/ClickSound.h"
#include "core/MenuAppearance.h"

namespace pet {

/// 截图翻译供应商条目（M4-T20，移植自旧版 D93 形态）：同一家可以重复添加
/// 多个账号，`id` 是稳定实例名（`baidu` / `baidu-2` / `aliyun` …，密钥按 id
/// 存系统钥匙串——见 platform/SecretStore.h）；`cred` = appid（百度系）或
/// access_key_id（阿里云）。列表顺序即优先级。
struct TranslationProvider {
    QString id;
    QString type;  // baidu / baidu_llm / aliyun
    QString cred;
};

/// C++ 版的精简配置（M0 只含主宠窗口能用到的最小字段）。
///
/// 与旧 Python 版刻意分文件/分目录：并存期两边互不踩配置。后续里程碑逐步补齐
/// 角色/边界/热键/语音/DSH 等配置项（字段名与旧版 `config.json` 保持兼容，
/// 便于最后切换时一键导入）。
struct Config {
    QString character = QStringLiteral("dafeiyu");
    /// 窗口左上角（屏幕坐标）；(-1, -1) 表示未记录，按默认右下角。
    QPoint windowPos{-1, -1};
    /// 位置记忆增强（M4-T62，旧版 screen_name + rx/ry）：屏幕归属与窗口中心比例坐标。
    QString screenName;
    double rx = -1.0;
    double ry = -1.0;

    /// 碰撞设置组（旧版 collision_* 7 键，M4-T63）。
    collision::Settings collision;

    /// 直播捕获兼容（旧版 `stream_capture_mode`，默认关；Windows 下切普通顶层窗）。
    bool streamCaptureMode = false;
    /// 鼠标点击穿透（旧版键 `mouse_through`，M4-T42 接 Win32/Qt 透传；
    /// 兼容读取旧 C++ 导出键 `click_through`）。与全屏穿透叠加生效。
    bool mouseThrough = false;
    /// 点击音效开关与音量（0-100）。
    bool clickSoundEnabled = true;
    int clickSoundVolume = 70;
    /// 点击音效音源（M4-T26，旧版键 click_sound_pack）：内置默认/小黄鸭包，或
    /// 自定义单文件/文件夹随机。
    clicksound::ClickSoundPack clickSoundPack;
    /// 点击回应时是否弹自言自语气泡（旧版键 click_show_self_talk，默认关）。
    bool clickShowSelfTalk = false;
    /// 右键菜单「来点趣图」彩蛋开关（M4-T10-3，旧版键 menu_easter_egg.enabled，默认开）。
    bool menuEasterEggEnabled = true;
    /// 趣图弹窗图片目录（4.4.105，旧版键 menu_easter_egg.image_dir，C++ 平铺为
    /// menu_easter_egg_image_dir，默认 assets/big_blue_fat_fish）：相对路径兼容
    /// 旧写法（assets/ 前缀按内置 assets 根解析），失效回退内置彩蛋池。
    QString menuEasterEggImageDir = QStringLiteral("assets/big_blue_fat_fish");
    /// 彩蛋入口标题（M4-T29，旧版 menu_easter_egg.title，默认「厉害了我的鲸」，
    /// 清洗后 ≤40 字；空/非法回落默认）。
    QString menuEasterEggTitle = QStringLiteral("厉害了我的鲸");
    /// 彩蛋入口右侧提示（旧版 menu_easter_egg.hint，默认「请点击」，≤20 字）。
    QString menuEasterEggHint = QStringLiteral("请点击");
    /// 彩蛋入口圆形头像（旧版 menu_easter_egg.avatar，默认内置 ojingjing.jpg；
    /// 相对路径按内置 assets 根解析）。
    QString menuEasterEggAvatar = QStringLiteral("assets/big_blue_fat_fish/ojingjing.jpg");
    /// 动画菜单连播（M4-T29，旧键 anim_menu_stay_open，默认关）：开 = 点动作
    /// 叶子菜单不收起可连点；不进设置页（旧版口径：config.json 里改）。
    bool animMenuStayOpen = false;
    /// 自动检查更新（M4-T10-8，键 auto_update_enabled；默认关——手动「检查更新」不受它影响）。
    bool autoUpdateEnabled = false;
    /// 以管理员权限运行（M4-T50，旧键 run_elevated，默认关、重启生效；仅 Windows
    /// 生效：启动早期经 UAC 分流，拒绝授权则取消本次启动，D56/D57）。
    bool runElevated = false;
    /// 用户曾开启过开机自启（旧键 autostart_wanted，仅用于启动自检提醒：
    /// 自启注册表/登录项是否被系统或安全软件清理；系统配置仍是唯一真相）。
    bool autostartWanted = false;
    /// 窗口置顶（旧版键 on_top，默认开；右键「桌宠控制」子菜单切换）。
    bool onTop = true;
    /// 全屏应用出现时自动隐藏桌宠（M4-T27，旧版键 auto_hide_fullscreen，默认开；
    /// 仅 Windows 生效；同时进入免打扰等效）。
    bool autoHideFullscreen = true;
    /// 全屏时整窗鼠标穿透（旧版键 fullscreen_passthrough，默认关；隐藏优先，
    /// 需关闭 autoHideFullscreen 才生效）。
    bool fullscreenPassthrough = false;
    /// 显示 macOS Dock 图标（M4-T53，旧版键 show_dock_icon，默认开；仅 macOS 生效：
    /// 关 = NSApplicationActivationPolicyAccessory，Dock 无图标、不进 Cmd-Tab）。
    bool showDockIcon = true;
    /// 单宠活跃状态（M4-T72，旧版 overlay-active-pets.json 的 slot0 语义）：
    /// 全新安装默认无宠；关闭这只桌宠后写 false，托盘生成后写 true。
    bool petActive = false;
    /// 不出现在截屏/录屏中（旧版键 hide_from_capture，默认关；仅 Windows 生效）。
    bool hideFromCapture = false;
    /// 允许桌宠跨到其他显示器（旧版键 allow_cross_screen，默认关）。
    bool allowCrossScreen = false;
    /// 桌面右下角通知开关（旧版键 system_notifications_enabled，默认开）。
    bool systemNotificationsEnabled = true;
    /// 边缘探头（旧版键 edge_probe_enabled，默认关）。
    bool edgeProbeEnabled = false;
    /// 闲置自动自言自语开关（M1 只持久化，自动节奏在后续接入）。
    bool selfTalkEnabled = false;
    /// 自言自语候选台词（旧版键 self_talk_texts，默认五句）。
    QStringList selfTalkTexts;
    /// 气泡自动隐藏时长（秒，旧版键 self_talk_duration_seconds，默认 3.2）。
    double selfTalkDurationSeconds = 3.2;
    /// 闲置自动自言自语节奏：随机间隔下限/上限（秒，旧版键 self_talk_min_interval /
    /// self_talk_max_interval，默认 20 / 60，夹 5–3600，max ≥ min）。
    double selfTalkMinInterval = 20.0;
    double selfTalkMaxInterval = 60.0;
    /// 气泡配图（旧版键同名；M4-T11R）：自言自语/点击回应掷骰出图（纯图气泡），
    /// 否则出文本。dir 空 = 内置彩蛋池（assets/big_blue_fat_fish）。
    QString selfTalkImageDir;
    int selfTalkImageChance = 30;   ///< 配图概率 0-100（旧版默认 30）
    int selfTalkImageScale = 100;   ///< 配图显示尺寸 50-300（100 = 默认基准宽）
    /// 气泡文字缩放（M4-T24，旧版键 bubble_text_scale，50–300 百分比，默认 100）：
    /// 字号与列宽同一系数等比放大（只作用于文字气泡，配图气泡走 selfTalkImageScale）。
    int bubbleTextScale = 100;
    /// 桌宠窗口整体不透明度（M4-T24，旧版键 pet_opacity，10–100 百分比，默认 100 = 不透明）。
    int petOpacity = 100;
    /// 台词朗读（旧版键 self_talk_speak_enabled，默认关）：点击/自动自言自语
    /// 弹台词时同步朗读（旧版「点击台词朗读」，送报时同一音频通道口径）。
    bool selfTalkSpeakEnabled = false;
    /// 角色档案（M4-T33，旧版键 character_profiles）：
    /// {角色id: {click_talk_bindings: {动画id: [台词...]}}}，保留其它档案字段；
    /// 清洗见 clicktalk::cleanProfiles。
    QJsonObject characterProfiles;
    /// 角色显示名别名（M4-T51，旧版键 character_aliases：{角色id: 自定义名}；
    /// 空名恢复默认；右键「重命名当前角色…」与设置/气泡/托盘共用同一口径）。
    QHash<QString, QString> characterAliases;
    /// 台词语音预缓存（旧版键 self_talk_voice_precache_enabled，默认关）：
    /// 后台用报时同款 TTS 把全局台词 + 点击绑定台词落成缓存，点击朗读优先命中本地。
    bool selfTalkVoicePrecacheEnabled = false;
    /// 朝向（"left" / "right"，旧版键 facing，默认 "left" 即不镜像；right 水平镜像）。
    QString facing = QStringLiteral("left");
    /// 自动走动禁止（旧版键 no_move，默认 false）。
    bool noMove = false;
    /// 拖拽物理（旧版键 drag_physics，默认 false=窗口直接跟随、松手原地放下；
    /// true=弹簧跟随 + 按松手速度甩出（重力/弹跳/摩擦））。
    bool dragPhysics = false;
    /// 甩出力度档位（旧版键 throw_strength：gentle / standard / strong / crazy）。
    QString throwStrength = QStringLiteral("standard");
    /// 动作/移动播完后的强制间隔秒数（M4-T49，旧版键 animation_gap_seconds，
    /// 0–3600，0=关；期间插播待机/转向氛围步，抑制自动掷骰）。
    double animationGapSeconds = 0.0;
    /// 闲置省电降帧（M4-T49，旧版键 idle_low_fps_enabled，默认关）：
    /// 长时间无交互且窗口可见时按半帧率呈现并停止后台预热，任何交互立即恢复。
    bool idleLowFpsEnabled = false;
    /// 闲置判定秒数（旧版键 idle_low_fps_threshold，1–3600，默认 30）。
    double idleLowFpsThreshold = 30.0;
    /// 素材首帧预热力度（R37，旧版键 media_prewarm：full / balanced / minimal，默认 balanced）。
    QString mediaPrewarm = QStringLiteral("balanced");
    /// 首帧缓存全局预算 MB（旧版键 first_frame_cache_max_mb，4–64，默认 8；旧值 32 迁移为 8）。
    int firstFrameCacheMaxMb = 8;
    /// 预测式接力预热提前量毫秒（旧版键 predict_prewarm_lead_ms，200–600，默认 350）。
    int predictPrewarmLeadMs = 350;
    /// 解码器定期回收阈值分钟（旧版键 ffmpeg_recycle_minutes，0=关，否则 2–120，默认 10）。
    int ffmpegRecycleMinutes = 10;
    /// 共享解码 / 首帧缓存开关（旧版键 experimental_shared_decode，默认开）。
    bool experimentalSharedDecode = true;
    /// 动画播放速率（M4-T23，旧版键 playback_speed，0.1–8.0，默认 1.0）。
    double playbackSpeed = 1.0;
    /// 桌宠显示大小（M4-T23，旧版键 scale，0.1–4.0，默认 0.72）。
    double scale = 0.72;
    /// 锁定位置（旧版键 lock_position，默认 false）：不可拖动，点击回应仍有效。
    bool lockPosition = false;
    /// SHIFT+左键才能拖动（旧版键 shift_drag，默认 false）。
    bool shiftDrag = false;
    /// 静止放手下落（旧版键 drop_gravity，默认 false）：低速松手零初速受重力落地。
    bool dropGravity = false;
    /// 弹弓弹射开关（旧版键 slingshot_enabled，默认 true）。
    bool slingshotEnabled = true;
    /// 待办提醒（M4-T12c，键名沿用旧 Python 平铺键）：总开关（默认开）/
    /// 提前提醒分钟数（0-60）/ 到点是否语音播报。条目在独立 todo_items.json。
    bool todoReminderEnabled = true;
    int todoReminderLeadMinutes = 5;
    bool todoReminderSpeak = false;
    /// 手动免打扰默认档位分钟数（M4-T18，旧版平铺键 `quiet_minutes_default`，
    /// 读入即归一到 15/30/60/120 最近档，非法值回落 30；运行态倒计时本身不落盘）。
    int quietMinutesDefault = 30;
    /// 回收内存（M4-T19，旧版平铺键 mem_skip_foreground / mem_min_size_mb）：
    /// 跳过当前前台进程（默认 true，不抖用户正在用的窗口）/ 工作集阈值 MB
    /// （默认 50，读入归一到 [0, 8192]）。
    bool memSkipForeground = true;
    double memMinSizeMb = 50.0;
    /// 天气（M4-T12b，键名沿用旧 Python 平铺键）：总开关 / 当前城市 /
    /// 城市清单（上限 12）/ 城市 → 地区码（同名城市靠它区分，机器维护）。
    bool weatherEnabled = true;
    QString weatherCity;
    QStringList weatherCityList;
    QMap<QString, QString> weatherCityCodes;
    /// 主动识屏（M4-T12d，键名沿用旧 Python `proactive_screen` 平铺前缀）：
    /// 总开关 / 试运行（只记日志不请求）/ 预设（quiet/balanced/active/custom）/
    /// 鼠穿时允许 / 白名单（进程名 glob，`title:` 前缀才匹配标题）/
    /// 停留秒数 / 闲置门限开关与秒数 / 冷却分钟 / 每日上限 / 最小请求间隔 /
    /// dHash 变化阈值 / 先兆提示。有效配置经 proactive::effectiveProactiveConfig。
    bool proactiveScreenEnabled = false;
    bool proactiveScreenDryRun = false;
    QString proactiveScreenPreset = QStringLiteral("balanced");
    bool proactiveScreenAllowMouseThrough = true;
    QStringList proactiveScreenWhitelist;
    int proactiveScreenDwellSeconds = 45;
    bool proactiveScreenRequireIdle = false;
    int proactiveScreenMinIdleSeconds = 30;
    double proactiveScreenCooldownMinutes = 5.0;
    int proactiveScreenDailyCap = 15;
    int proactiveScreenMinRequestIntervalSeconds = 60;
    int proactiveScreenChangeThreshold = 8;
    bool proactiveScreenPreCue = true;
    /// 聊天总开关（旧版 config.json `chat.enabled`，默认 true）。
    bool chatEnabled = true;
    /// DSH 原生后端连接面（旧版 config.json `chat.dsh`）：未启用时所有 AI 入口显式报错，
    /// 无本地模型回退；entry = `/pet/v1` 的 channel（pet-ai / pet-files / …）。
    bool dshEnabled = false;
    QString dshBaseUrl = QStringLiteral("http://127.0.0.1:3001");
    QString dshToken;
    QString dshEntry = QStringLiteral("pet-ai");
    /// 拖入文本文件解读开关（旧版 config.json `file_interpret.enabled`，默认 true）。
    bool fileInterpretEnabled = true;
    /// 解读进度汇报间隔秒数（旧版 `file_interpret.progress_interval_seconds`，5–120，默认 15）。
    double fileInterpretProgressInterval = 15.0;
    /// 对话窗背景（M4-T32，旧版键 `modern_chat_background`，肥鱼版 DeepSeek 宽屏窗
    /// 那一套）：空=纯色；`builtin:<key>`=内置主题；否则自定义图片路径。
    /// 渲染规则见 core/ChatBackground.h。
    QString chatBackground;
    /// 背景图片不透明度（10–100，旧版键 `modern_chat_background_opacity`；默认 100）。
    int chatBackgroundOpacity = 100;
    /// 背景填充方式（旧版键 `modern_chat_background_fill`：cover=填充裁剪 /
    /// contain=完整适应 / stretch=拉伸铺满；默认 cover）。
    QString chatBackgroundFill = QStringLiteral("cover");
    /// 经典对话窗（肥鱼牌小手机）独立的一套背景键（M4-T88，旧版 `chat_background` /
    /// `chat_background_opacity` / `chat_background_fill`）：与上面 modern_* 那套
    /// 互不相干，各归各的窗口；设置页的背景控件跟随所选窗口风格编辑对应的那套。
    QString classicChatBackground;
    int classicChatBackgroundOpacity = 100;
    QString classicChatBackgroundFill = QStringLiteral("cover");
    /// 消息卡片不透明度（旧版键 `modern_chat_card_opacity`，10–100，默认 84）：
    /// 对话窗有背景图时气泡卡片透出背景的程度。
    int chatCardOpacity = 84;
    /// 对话窗口风格（旧版键 `chat_ui_style`：modern=肥鱼版 DeepSeek 宽屏 /
    /// classic=肥鱼牌小手机紧凑手机式；默认 modern，脏值回落 modern）。两形态共用
    /// 同一套会话投影/气泡/背景管线，只切换窗口形态与会话选择控件。
    QString chatUiStyle = QStringLiteral("modern");
    /// 背景裁切取景（旧版键 `chat_bg_crops`：{背景标识: [x,y,w,h] 归一化}）；
    /// 自定义选区优先于内置主题默认焦点，清洗见 chatbg::cleanCrops。
    QMap<QString, QRectF> chatBgCrops;
    /// 助手回复朗读（旧版 config.json `chat_reply_voice_enabled`，默认 false=主动打扰型默认关）。
    bool chatReplyVoiceEnabled = false;

    /// 对话窗「置顶」工具按钮（旧版 `chat_always_on_top`，默认关）。
    bool chatAlwaysOnTop = false;
    /// 对话窗「跟随桌宠」工具按钮（旧版 `chat_follow_pet`，默认关）。
    bool chatFollowPet = false;

    /// 气泡方案预设（旧版键 `self_talk_bubble_style`，默认 classic_top）。
    QString selfTalkBubbleStyle = QStringLiteral("classic_top");

    /// 手动指定 pnpm 入口（旧版键 `pnpm_bin`，空 = 自动发现 / DSH_PNPM_BIN）。
    QString pnpmBin;

    /// 录音上限秒数（旧版键 `voice_input_max_seconds`，10–240，默认 60）。
    int voiceInputMaxSeconds = 60;
    /// 朗读音量（0-100，默认 100；M3b 新增键 `chat_reply_voice_volume`）。
    int chatReplyVoiceVolume = 100;
    /// 本地 edge 兜底（M3b-2）：音色 / 语速 / 音调（键名沿用旧 Python `voice_chime_*`）。
    QString edgeTtsVoice = QStringLiteral("zh-CN-XiaoxiaoNeural");
    int edgeTtsRate = 0;
    int edgeTtsPitch = 0;
    /// 全局快捷键（旧版 config.json 同名键，默认都不绑；规范形式如 `Ctrl+Alt+P`，
    /// 不合法/未绑定 = 空串；裸键仅允许 F1..F24）。
    QString hotkeyLookScreen;
    QString hotkeyScreenCapture;
    QString hotkeyVoiceRecord;
    QString hotkeyVoiceSend;
    QString hotkeyVoiceCapture;
    /// 主动播报（M3c-1）：语音报时 / 节日提醒 / 每日一签（键名沿用旧 Python 平铺键；
    /// 音色/语速/音调沿用 `voice_chime_voice/rate/pitch` 即上面的 edgeTts* 字段）。
    bool chimeEnabled = false;
    QString chimeSchedule = QStringLiteral("hourly");
    QString chimeCustomTimes;
    int chimeVolume = 80;
    bool chimeShowBubble = true;
    bool chimeShowQuote = true;
    QString chimeCustomQuotesZh;
    QString chimeCustomQuotesEn;
    bool festivalReminderEnabled = false;
    bool festivalReminderCn = true;
    bool festivalReminderSolarTerms = true;
    bool festivalReminderWest = true;
    QString festivalReminderMode = QStringLiteral("times");
    int festivalReminderCount = 2;
    QString festivalReminderTimes = QStringLiteral("09:00");
    bool festivalReminderShowQuote = true;
    bool festivalReminderSpeak = false;
    /// 节日提醒是否播匹配动画（M4-T30，旧版键 festival_reminder_animation，默认开；
    /// 当前角色素材池有名字命中节日关键词的动作才播，没有静默跳过只出气泡）。
    bool festivalReminderAnimation = true;
    /// 你的生日（旧版键 festival_birthday；MM-DD，空=不提醒；规范化见
    /// core/Festival.h cleanFestivalBirthday；2 月 29 日仅闰年命中）。
    QString festivalBirthday;
    QString festivalCustomQuotesCn;
    QString festivalCustomQuotesWest;
    bool divinationEnabled = true;
    bool divinationSpeak = false;
    bool divinationHint = true;
    /// 抽签状态（`divination_state`：date / quote_id / hint_date / drawn）。
    QJsonObject divinationState;
    /// 截图翻译供应商（M4-T20，旧版 config.json `translation.providers` 嵌套；
    /// 出厂默认空列表——新装用户自己点「添加」，密钥不入配置只存钥匙串）。
    QList<TranslationProvider> translationProviders;
    /// 右键菜单布局覆写（M4-T21，旧版 `context_menu_layout`）：空对象 = 用内置
    /// 默认布局 `modern-default-v1`。非空是 `{schema_version:1, layout_id:"user",
    /// nodes:[...]}`（见 core/MenuLayout.h）。
    QJsonObject menuLayout;
    /// 右键菜单外观（M4-T21，旧版 `context_menu_appearance` 同名同形）。
    MenuAppearance menuAppearance;
    /// 表达风格（M4-T22，旧版 `dialogue_mode`：legacy / whale_maid / custom）。
    QString dialogueMode = QStringLiteral("legacy");
    /// 台词分层上次编辑作用域（旧版 dialogue_last_scope，默认 global）。
    QString dialogueLastScope = QStringLiteral("global");
    /// 自定义台词（M4-T22，旧版 `dialogue_phrases`：统一预设双层 {global, agents}
    /// 或旧扁平 {event: [...]}；见 core/PersonaPhrases.h）。
    QJsonObject dialoguePhrases;
    /// Agent 联动配置块（M4-T22，旧版 `agent_link`：dsh/claude/cursor/opencode +
    /// custom_agents；清洗见 core/AgentLink.h）。
    QJsonObject agentLink;

    /// 功能模块激活块（旧版 `feature_activation`；M4-T37）：version + enabled 列表。
    QJsonObject featureActivation;

    /// 右键菜单「网络信息」入口显隐（旧版 `network_info_menu_enabled`，默认开）。
    bool networkInfoMenuEnabled = true;

    static QStringList defaultSelfTalkTexts();
    static Config defaults();
    QJsonObject toJson() const;
    /// 容错解析：字段缺失/类型不对一律取默认值（不因为一条脏字段崩掉整份配置）。
    static Config fromJson(const QJsonObject &obj);
    /// 主动识屏的原始配置（旧版 `proactive_screen` 嵌套 dict 语义的平铺键集合
    /// 组装成同名 JSON dict；喂给 proactive::effectiveProactiveConfig）。
    QJsonObject proactiveScreenRaw() const;

    /// 某一种对话窗口风格生效的背景三件套（见 chatWindowBackgroundFor）。
    struct ChatBackgroundSet {
        QString value;
        int opacity = 100;
        QString fill = QStringLiteral("cover");
    };
    /// 按对话窗口风格取生效的那套背景（M4-T88）：classic = 经典小手机那套
    /// （`chat_background*`）；其余（modern / 脏值）= `modern_chat_background*` 那套。
    /// 两种窗口各存各的，互不回退（旧版口径）。
    ChatBackgroundSet chatWindowBackgroundFor(const QString &uiStyle) const;
};

/// 配置读写（`<dataDir>/cpp-config.json`，原子替换写盘）。
class ConfigStore {
public:
    explicit ConfigStore(QString dataDir);

    /// 读取配置。文件不存在视为首次启动（返回 true，使用默认值）；文件损坏/解析失败
    /// 时保留默认值并返回 false（由调用方记日志，不抛异常）。
    bool load();

    /// `cpp-config.json` 是否已存在（false = 首次启动，可尝试导入旧版配置）。
    bool configFileExists() const;

    /// 旧版 `config.json` 一次性导入（M4-T8）：按给定候选路径依次尝试，第一个
    /// 「存在且是合法 JSON 对象」的文件胜出，经 `legacy::importConfig`（与
    /// `fromJson` 同一套容错解析）覆盖内存配置。**只读旧文件，不写回旧目录**；
    /// 是否落盘由调用方决定（`save()` 原子写）。全部候选失败返回 false 并把
    /// 原因写进 lastError()。`importedKeys` / `ignoredKeys` 可空（键数统计）。
    bool importLegacyFrom(const QStringList &candidatePaths, QString *sourcePath = nullptr,
                          int *importedKeys = nullptr, int *ignoredKeys = nullptr);

    /// 原子写盘（QSaveFile）。失败返回 false，原因见 lastError()。
    bool save() const;

    Config &config() { return m_config; }
    const Config &config() const { return m_config; }
    QString filePath() const { return m_filePath; }
    QString lastError() const { return m_lastError; }

private:
    QString m_dataDir;
    QString m_filePath;
    Config m_config;
    mutable QString m_lastError;
};

}  // namespace pet
