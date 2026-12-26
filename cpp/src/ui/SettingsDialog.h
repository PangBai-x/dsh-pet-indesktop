#pragma once

#include <QDialog>
#include <QHash>
#include <QPointer>
#include <QTimer>

#include <functional>

#include "core/Config.h"
#include "core/SettingsSearch.h"
#include "core/FeatureActivation.h"
#include "core/CollisionSettings.h"
#include "core/PersonaTemplate.h"
#include "ui/UiTheme.h"

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFrame;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

namespace pet {

class MenuLayoutEditor;

/// 设置窗（M2a）：角色、点击音效（开关/音量）、点击自言自语、自动自言自语
/// （开关/间隔/气泡时长/台词）、行为（拖拽物理/甩出力度/禁止自动走动）。
///
/// M4-T11R：分类对齐旧版一级域——常规 / 桌宠行为 / 互动 / DSH 连接 / 功能 /
/// 更新与关于（快捷键归互动、文件识别归功能、朗读归 DSH 连接，均为旧版口径）；
/// 补齐气泡配图（图片目录 / 配图概率 / 配图大小，旧版键同名）。
/// 弹窗编辑一份配置副本，保存时发 `settingsApplied`；调用方落盘并应用到主窗。
class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    /// ``userDataDir`` = 用户角色包根（M4-T10-7：「导入角色包…」拷贝目标 + 角色下拉额外来源）。
    /// ``legacyRoots`` = 旧版数据目录的角色根（M4-T93：角色下拉额外来源，只读发现）。
    /// ``theme`` = 当前角色主题（M4-T11：设置窗配色自适应——大肥鱼蓝白 / 小克橙白）。
    SettingsDialog(const uitheme::Theme &theme, const QString &assetsDir,
                   const Config &current, const QString &userDataDir = QString(),
                   const QStringList &legacyRoots = QStringList(),
                   QWidget *parent = nullptr);
    /// 设置文件路径（M4-T36 重置/导入导出直接写盘；空则禁用这些命令）。
    void setConfigFilePath(const QString &path) { m_configFilePath = path; }
    /// 保存回调（M4-T91，旧版 settings_close_flow 口径）：由控制器注入，返回是否落盘成功。
    /// 注入后 accept() 先走它；失败时弹「继续编辑 / 放弃未保存的改动并关闭」，不再关窗。
    void setSaveHandler(std::function<bool(const Config &)> handler) {
        m_saveHandler = std::move(handler);
    }
    /// 异步安装/卸载结果回来后同步勾选态（不触发信号）。
    void syncDshBridgeCheck(bool on);
    /// 在线角色包页刷新（M4-T46）：打开/切换角色后同步「已安装」列表与指针徽标。
    void refreshPacks();

    // ---- 更新页（M4-T41，旧版 update_settings.UpdatePage 口径）----
    /// 检查开始（禁用按钮；已有检查进行中时也用它恢复界面状态）。
    void setUpdateChecking(bool checking = true);
    /// 检查结果：ok=false 时 status 为失败原因；newer/installable 决定「下载并安装」可用性；
    /// hasPage 决定「打开下载页」可用性；notes 进版本说明区。
    void setUpdateResult(bool ok, bool newer, const QString &status, const QString &notes,
                         bool installable, bool hasPage);
    /// 下载开始（禁用三按钮、显示进度条 0）。
    void setUpdateDownloading();
    void setUpdateProgress(qint64 received, qint64 total);
    /// 下载/校验/安装失败（恢复按钮，隐藏进度条，状态行显示原因）。
    void setUpdateFailed(const QString &message);
    /// 安装器已启动（状态行提示关闭并重启）。
    void setUpdateInstalling();

    // ---- 「已修改」标记 / 默认值小字 / 单项「改回默认」（M4-T87，旧版 settings_default_marks）----
    /// 已登记标记的控件数。
    int defaultMarkCount() const { return m_defaultMarks.size(); }
    /// 某个控件下面挂的标记行（「· 已修改 · 默认：X」+「改回默认」）；没登记返回 nullptr。
    QWidget *defaultMarkRow(const QWidget *control) const;
    /// 按控件当前值刷新全部标记（任一受支持控件改动时内部自动调用）。
    void refreshDefaultMarks();

signals:
    void settingsApplied(const Config &cfg);
    /// 节日设置「立即试听」（M4-T30）：携带界面当前（未保存）节日配置，
    /// 控制器据此立即演示一次提醒（气泡 + 可选朗读/动画），不写调度状态。
    void festivalPreviewRequested(const Config &cfg);
    /// DSH 联动开关保存后触发授权与后台安装/卸载（M4-T57）。
    void dshBridgeToggleRequested(bool on);
    /// 报时「立即试听」（M4-T47）：携带界面当前（未保存）报时配置，立即播报一句。
    void chimePreviewRequested(const Config &cfg);
    void divinationPreviewRequested(const Config &cfg);
    /// 重置/导入已直接写盘（M4-T36）：控制器应重新加载配置并应用，且不要再回写控件值。
    void externalConfigWritten();
    /// 重置设置已写盘（D-pet 第九轮）：控制器应用时不要用当前窗口位置/朝向覆盖默认值，
    /// 并把桌宠恢复到默认右下角落位。
    void externalConfigReset();
    /// 更新页操作（M4-T41）：检查更新 / 下载并安装 / 打开下载页（控制器转给 Updater）。
    void updateCheckRequested();
    void updateInstallRequested();
    void updateOpenDownloadPageRequested();
    /// 在线角色包安装或激活成功（M4-T46）：控制器可提示重启生效。
    void packsChanged();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

public slots:
    void accept() override;

private:
    void collectCharacters(const QString &assetsDir, const QString &currentId);
    /// 当前界面选中的点击音效音源（M4-T26，试听与保存共用）。
    clicksound::ClickSoundPack clickSoundPackFromUi() const;
    /// 节日设置「立即试听」用的当前界面配置副本（只覆盖节日相关字段）。
    Config festivalPreviewConfig() const;

    // ---- 截图翻译（M4-T20）：供应商动态卡片（旧版 D93 可重复实例列表口径）----
    struct TranslationCard {
        QString id;             // 稳定实例 id（baidu / baidu-2 / aliyun …）
        QString type;           // baidu / baidu_llm / aliyun
        QString cred;           // appid / access_key_id（动态同步自输入框）
        QString secret;         // 密钥输入框内容（同步自输入框；绝不落 Config）
        QString initialSecret;  // 打开设置窗时读到的已存密钥（保存时对比：没动过不碰）
        // 卡片控件（每次重排重建）
        QWidget *frame = nullptr;
        QLabel *title = nullptr;
        QLabel *orderHint = nullptr;
        QLabel *secretHint = nullptr;
        QLineEdit *credEdit = nullptr;
        QLineEdit *secretEdit = nullptr;
        QPushButton *reveal = nullptr;
        QPushButton *up = nullptr;
        QPushButton *down = nullptr;
        QPushButton *remove = nullptr;
    };
    void syncTranslationFromWidgets();
    void rebuildTranslationCards();
    void addTranslationProvider(const QString &type);
    void removeTranslationProvider(const QString &id);
    void moveTranslationProvider(const QString &id, int step);
    int translationCardIndex(const QString &id) const;
    QList<TranslationCard> m_translationCards;
    QStringList m_removedTranslationIds;
    // ---- 菜单（M4-T21）：菜单外观 + 菜单编排 ----
    QComboBox *m_menuTheme = nullptr;
    QComboBox *m_menuDensity = nullptr;
    QComboBox *m_menuRadius = nullptr;
    QComboBox *m_menuFont = nullptr;
    QComboBox *m_menuFontSize = nullptr;
    QCheckBox *m_menuTranslucent = nullptr;
    QDoubleSpinBox *m_menuOpacity = nullptr;
    QHash<QString, QLineEdit *> m_menuColorEdits;
    MenuLayoutEditor *m_menuEditor = nullptr;
    // 彩蛋入口（M4-T29，旧版「菜单 · 外观 · 彩蛋入口」）：开关 / 标题 / 提示 / 头像。
    QCheckBox *m_eggEnabled = nullptr;
    QLineEdit *m_eggTitle = nullptr;
    QLineEdit *m_eggHint = nullptr;
    QLineEdit *m_eggAvatar = nullptr;

    // ---- Agent 联动（M4-T22）：表达风格 + 台词模式 + 自定义 Agent 列表 ----
    struct AgentRow {
        QWidget *row = nullptr;
        QLineEdit *key = nullptr;
        QLineEdit *name = nullptr;
        QLineEdit *path = nullptr;
    };
    void addAgentRow(const QString &key, const QString &name, const QString &path);
    QComboBox *m_dialogueMode = nullptr;
    QPlainTextEdit *m_dialoguePhrasesEdit = nullptr;
    QComboBox *m_dialogueScope = nullptr;
    QPlainTextEdit *m_templateImportEdit = nullptr;
    QPushButton *m_templateExportBtn = nullptr;
    QPushButton *m_templateImportBtn = nullptr;
    QHash<QString, QString> m_dialogueLayers;
    QString m_currentDialogueScope = QStringLiteral("global");
    QStringList m_dialogueAgentKeys;
    QString m_dialoguePhrasesInitial;
    QCheckBox *m_agentDsh = nullptr;
    QLineEdit *m_pnpmBin = nullptr;
    QSpinBox *m_voiceMaxSeconds = nullptr;
    // 碰撞设置组（M4-T63，旧版 collision_* 7 键）
    QCheckBox *m_collisionEnabled = nullptr;
    QDoubleSpinBox *m_collisionRestitution = nullptr;
    QDoubleSpinBox *m_collisionFriction = nullptr;
    QDoubleSpinBox *m_collisionMassScale = nullptr;
    QDoubleSpinBox *m_collisionImpulseCap = nullptr;
    QCheckBox *m_collisionSoundEnabled = nullptr;
    QDoubleSpinBox *m_collisionSoundVolume = nullptr;
    QCheckBox *m_agentClaude = nullptr;
    QCheckBox *m_agentCursor = nullptr;
    QCheckBox *m_agentOpenCode = nullptr;
    QList<AgentRow> m_agentRows;
    QWidget *m_agentListHost = nullptr;
    QVBoxLayout *m_agentListLayout = nullptr;

    QComboBox *m_translationAdd = nullptr;
    QWidget *m_translationListHost = nullptr;
    QVBoxLayout *m_translationListLayout = nullptr;
    QLabel *m_translationEmptyHint = nullptr;

    // ---- M4-T11 修订：分类分页骨架 ----
    QWidget *makePage(const QString &title, const QList<QWidget *> &cards);
    QFrame *makeCard(const QString &sectionTitle, QWidget *formWidget);
    QWidget *makeHint(const QString &text);

    // Chat-window style + appearance (M4-T32 / M4-T44 / M4-T88): ui style + background value +
    // opacity/fill/crop + card opacity. 两种窗口风格各存一套背景（值 / 不透明度 /
    // 填充），背景控件始终显示并编辑 m_chatBgStyle 那一套；切换风格时先把控件上的值
    // 收回旧风格、再载入新风格（旧版 _background_values / _capture_background_value）。
    struct ChatBgStyle {
        QString value;
        int opacity = 100;
        QString fill = QStringLiteral("cover");
    };
    QMap<QString, ChatBgStyle> m_chatBgByStyle;  ///< 键 modern / classic
    QString m_chatBgStyle = QStringLiteral("modern");  ///< 控件当前显示的风格
    QComboBox *m_chatUiStyle = nullptr;
    QComboBox *m_chatBgSelect = nullptr;
    QWidget *m_chatBgCustomRow = nullptr;
    QLineEdit *m_chatBgPath = nullptr;
    QSpinBox *m_chatBgOpacity = nullptr;
    QComboBox *m_chatBgFill = nullptr;
    QLabel *m_chatBgCropLabel = nullptr;
    QPushButton *m_chatBgCropBtn = nullptr;
    QSpinBox *m_chatCardOpacity = nullptr;
    QMap<QString, QRectF> m_chatBgCrops;
    QString chatBgStyleLabel() const;   ///< 控件当前风格的展示名（肥鱼版 DeepSeek / 肥鱼牌小手机）
    void captureChatBg();               ///< 控件上的值 → 当前风格那套
    void loadChatBg();                  ///< 当前风格那套 → 控件（静音，不算编辑）
    void onChatUiStyleChanged();
    QString chatBgValueFromUi() const;
    void updateChatBgRows();
    void browseChatBg();
    void cropChatBg();

    Config m_base;
    QString m_assetsDir;
    QString m_userDataDir;
    QStringList m_legacyRoots;  ///< 旧版数据目录的角色根（M4-T93）
    uitheme::Theme m_theme;
    QListWidget *m_sidebar = nullptr;
    QStackedWidget *m_pages = nullptr;
    // 通用（M4-T10-1/T10-8）：开机自启（系统注册表是唯一真相，不走 Config）+ 自动检查更新
    QCheckBox *m_autostart = nullptr;
    QCheckBox *m_autoUpdate = nullptr;
    QCheckBox *m_runElevated = nullptr;  ///< 以管理员权限运行（M4-T50，仅 Windows）
    // 窗口与系统（M4-T27，旧版「常规 · 窗口与系统」分组）
    QCheckBox *m_autoHideFullscreen = nullptr;
    QCheckBox *m_fullscreenPassthrough = nullptr;
    QCheckBox *m_hideFromCapture = nullptr;
    QCheckBox *m_streamCaptureMode = nullptr;
    QCheckBox *m_onTop = nullptr;
    QCheckBox *m_allowCrossScreen = nullptr;
    QCheckBox *m_systemNotifications = nullptr;
    QCheckBox *m_networkInfoMenu = nullptr;
    QCheckBox *m_showDockIcon = nullptr;  ///< 显示 macOS Dock 图标（M4-T53，仅 macOS）
    QHash<QString, QCheckBox *> m_featureChecks;
    QCheckBox *m_edgeProbe = nullptr;
    // 角色包导入（M4-T10-7）
    QLabel *m_importStatus = nullptr;
    // 在线角色包清单与分件下载安装（M4-T46）
    class PacksPanel *m_packsPanel = nullptr;
    QLineEdit *m_searchEdit = nullptr;
    QLabel *m_searchStatus = nullptr;
    QPushButton *m_resetDefaultsBtn = nullptr;
    QPushButton *m_exportConfigBtn = nullptr;
    QPushButton *m_importConfigBtn = nullptr;
    QString m_configFilePath;
    std::function<bool(const Config &)> m_saveHandler;  ///< M4-T91：落盘回调（空=直接发信号）
    QList<settingssearch::Entry> m_searchEntries;
    // QPointer：动态页（角色与素材）会重铺卡片并 deleteLater 旧控件，裸指针会在搜索时悬空。
    QHash<QString, QPointer<QWidget>> m_searchWidgets;
    QHash<QString, QString> m_searchFeatureByKey;  ///< 搜索键 → 所属模块 id（未激活重定向用）
    QStringList m_searchMatchKeys;
    int m_searchIndex = -1;
    QComboBox *m_character = nullptr;
    QCheckBox *m_clickSoundEnabled = nullptr;
    QSpinBox *m_clickSoundVolume = nullptr;
    // 点击音效音源（M4-T26，旧版键 click_sound_pack）
    QComboBox *m_clickSoundPackMode = nullptr;
    QWidget *m_clickSoundPathRow = nullptr;
    QLineEdit *m_clickSoundPackPath = nullptr;
    QPushButton *m_clickSoundBrowse = nullptr;
    QPushButton *m_clickSoundPreview = nullptr;
    QCheckBox *m_clickShowSelfTalk = nullptr;
    QPushButton *m_clickTalkBindingsBtn = nullptr;
    QCheckBox *m_selfTalkPrecache = nullptr;
    QJsonObject m_clickTalkProfiles;
    QCheckBox *m_selfTalkEnabled = nullptr;
    QDoubleSpinBox *m_selfTalkMin = nullptr;
    QDoubleSpinBox *m_selfTalkMax = nullptr;
    QDoubleSpinBox *m_selfTalkDuration = nullptr;
    QPlainTextEdit *m_selfTalkTexts = nullptr;
    // 气泡配图（M4-T11R，旧版键 self_talk_image_dir/chance/scale）
    QLineEdit *m_selfTalkImageDir = nullptr;
    QLineEdit *m_funImageDir = nullptr;
    QSpinBox *m_selfTalkImageChance = nullptr;
    QSpinBox *m_selfTalkImageScale = nullptr;
    // 气泡文字缩放 / 桌宠不透明度（M4-T24，旧版键 bubble_text_scale / pet_opacity）
    QSpinBox *m_bubbleTextScale = nullptr;
    QComboBox *m_bubbleStyle = nullptr;
    QSpinBox *m_petOpacity = nullptr;
    QCheckBox *m_selfTalkSpeak = nullptr;
    QCheckBox *m_dragPhysics = nullptr;
    QComboBox *m_throwStrength = nullptr;
    QCheckBox *m_noMove = nullptr;
    // 动画速率 / 大小 / 拖拽输入开关（M4-T23，旧版键 playback_speed / scale /
    // lock_position / shift_drag / drop_gravity / slingshot_enabled）
    QComboBox *m_playbackSpeed = nullptr;
    // 动画间隔与闲置省电降帧（M4-T49，旧版 animation_gap_seconds / idle_low_fps_*）
    QDoubleSpinBox *m_animationGap = nullptr;
    QCheckBox *m_idleLowFpsCheck = nullptr;
    QDoubleSpinBox *m_idleLowFpsThreshold = nullptr;
    QComboBox *m_petScale = nullptr;
    QCheckBox *m_lockPosition = nullptr;
    QCheckBox *m_shiftDrag = nullptr;
    QCheckBox *m_dropGravity = nullptr;
    QCheckBox *m_slingshot = nullptr;
    // DSH 连接（M2b）：启用 / 地址 / 口令 / 入口
    QCheckBox *m_dshEnabled = nullptr;
    QLineEdit *m_dshBaseUrl = nullptr;
    QLineEdit *m_dshToken = nullptr;
    QLineEdit *m_dshEntry = nullptr;
    QCheckBox *m_fileInterpret = nullptr;
    QSpinBox *m_fileInterpretInterval = nullptr;
    // 语音（M3a/M3b/M3b-2）：回复朗读开关、音量、本地 edge 兜底音色/语速/音调
    QCheckBox *m_replyRead = nullptr;
    QSpinBox *m_voiceVolume = nullptr;
    QComboBox *m_edgeVoice = nullptr;
    QSpinBox *m_edgeRate = nullptr;
    QSpinBox *m_edgePitch = nullptr;
    // 全局快捷键（M3b）：五个动作各一行（录制/清除）
    QLineEdit *m_hotkeyLookScreen = nullptr;
    QLineEdit *m_hotkeyScreenCapture = nullptr;
    QLineEdit *m_hotkeyVoiceRecord = nullptr;
    QLineEdit *m_hotkeyVoiceSend = nullptr;
    QLineEdit *m_hotkeyVoiceCapture = nullptr;
    // 主动播报（M3c-1）：报时 / 节日提醒 / 每日一签
    QCheckBox *m_chimeEnabled = nullptr;
    QComboBox *m_chimeSchedule = nullptr;
    QLineEdit *m_chimeCustomTimes = nullptr;
    QCheckBox *m_chimeShowBubble = nullptr;
    QCheckBox *m_chimeShowQuote = nullptr;
    // 报时设置行补全（M4-T47）：音量 / 音色·语速·音调 / 立即试听 / 中英文自定义台词。
    QSpinBox *m_chimeVolume = nullptr;
    QComboBox *m_chimeEdgeVoice = nullptr;
    QSpinBox *m_chimeEdgeRate = nullptr;
    QSpinBox *m_chimeEdgePitch = nullptr;
    QPushButton *m_chimePreviewBtn = nullptr;
    QPlainTextEdit *m_chimeCustomZh = nullptr;
    QPlainTextEdit *m_chimeCustomEn = nullptr;
    QCheckBox *m_festivalEnabled = nullptr;
    QCheckBox *m_festivalCn = nullptr;
    QCheckBox *m_festivalSolarTerms = nullptr;
    QCheckBox *m_festivalWest = nullptr;
    QComboBox *m_festivalMode = nullptr;
    QSpinBox *m_festivalCount = nullptr;
    QLineEdit *m_festivalTimes = nullptr;
    QCheckBox *m_festivalShowQuote = nullptr;
    QCheckBox *m_festivalSpeak = nullptr;
    QCheckBox *m_festivalAnimation = nullptr;
    QLineEdit *m_festivalBirthday = nullptr;
    QPlainTextEdit *m_festivalCustomCn = nullptr;
    QPlainTextEdit *m_festivalCustomWest = nullptr;
    QPushButton *m_festivalPreviewBtn = nullptr;
    QCheckBox *m_weatherEnabled = nullptr;
    QLineEdit *m_weatherCity = nullptr;
    QPlainTextEdit *m_weatherCityList = nullptr;
    QCheckBox *m_divinationEnabled = nullptr;
    QCheckBox *m_divinationSpeak = nullptr;
    QCheckBox *m_todoReminderEnabled = nullptr;
    QSpinBox *m_todoReminderLead = nullptr;
    QCheckBox *m_todoReminderSpeak = nullptr;
    QCheckBox *m_divinationHint = nullptr;
    // 主动识屏（M4-T12d）：开关 / 预设 / 白名单 / 停留 / 冷却 / 每日上限
    QCheckBox *m_proScreenEnabled = nullptr;
    QCheckBox *m_proScreenDryRun = nullptr;
    QComboBox *m_proScreenPreset = nullptr;
    QPlainTextEdit *m_proScreenWhitelist = nullptr;
    QSpinBox *m_proScreenDwell = nullptr;
    QDoubleSpinBox *m_proScreenCooldown = nullptr;
    QSpinBox *m_proScreenCap = nullptr;
    // 主动识屏设置细项（M4-T48，对齐旧版 modern_settings_dialog.py）：
    QSpinBox *m_proScreenMinInterval = nullptr;
    QCheckBox *m_proScreenRequireIdle = nullptr;
    QSpinBox *m_proScreenMinIdle = nullptr;
    QCheckBox *m_proScreenAllowMouseThrough = nullptr;
    QCheckBox *m_proScreenPreCue = nullptr;
    QPushButton *m_proScreenAddBtn = nullptr;
    QPushButton *m_proScreenClearMemBtn = nullptr;
    QTimer m_proAddTimer;
    void doProAddForeground();

    // 「已修改」标记（M4-T87）：受支持的设置控件 → 出厂默认值 + 它下面那一行标记。
    struct DefaultMark {
        QVariant defaultValue;
        QWidget *row = nullptr;
        QLabel *defaultLabel = nullptr;
        QPushButton *reset = nullptr;
    };
    void installDefaultMarks();
    QHash<const QWidget *, DefaultMark> m_defaultMarks;

    // 更新页（M4-T41，旧版 UpdatePage）：状态/按钮/进度/版本说明
    QLabel *m_updateStatus = nullptr;
    QLabel *m_updateNotes = nullptr;
    QPushButton *m_updateCheck = nullptr;
    QPushButton *m_updateInstall = nullptr;
    QPushButton *m_updatePage = nullptr;
    QProgressBar *m_updateProgress = nullptr;
    bool m_updateBusy = false;
    bool m_updateDownloading = false;
    bool m_updateCanInstall = false;

    // 设置搜索 / 重置 / 导入导出（M4-T36）
    void rebuildSearchIndex();
    void onSearchChanged(const QString &query);
    void jumpToSearchMatch(int delta);
    void onResetDefaults();
    void onExportConfig();
    void onImportConfig();
    void closeAfterExternalWrite();
    void onDialogueScopeChanged();
    void onExportPersonaTemplate();
    void onImportPersonaTemplate();
    QJsonObject mergedDialoguePhrases(QString *error = nullptr) const;
};

}  // namespace pet
