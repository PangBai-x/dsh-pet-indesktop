#include "app/AppController.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QDateTime>
#include <QDesktopServices>
#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QIcon>
#include <QImage>
#include <QMenu>
#include <QInputDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QScreen>
#include <QStyle>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QClipboard>
#include <QDialog>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTimer>

#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "core/CharacterAlias.h"
#include "core/CharacterLibrary.h"
#include "core/CharacterRoots.h"
#include "core/DshClient.h"
#include "core/EdgeTts.h"
#include "core/Feeding.h"
#include "core/FeatureActivation.h"
#include "core/FunEntry.h"
#include "core/FileInterpret.h"
#include "core/HotkeySpec.h"
#include "core/LegacyConfigImport.h"
#include "core/AgentLink.h"
#include "core/AgentLinkMonitors.h"
#include "core/CharacterMigration.h"
#include "core/PersonaPhrases.h"
#include "core/WriterLiveness.h"
#include "core/PetLifecycle.h"
#include "core/LiveRelay.h"
#include "core/Logging.h"
#include "core/MemoryTrim.h"
#include "core/OcrService.h"
#include "core/TranslateService.h"
#include "core/ProactiveScheduler.h"
#include "core/ProactiveScreen.h"
#include "core/ProactiveWatcher.h"
#include "core/QuietMode.h"
#include "core/TodoReminder.h"
#include "core/ReplySpeechReader.h"
#include "core/SpeechText.h"
#include "core/PackInstall.h"
#include "core/Updater.h"
#include "core/WindowHider.h"
#include "core/Weather.h"
#include "core/WeatherService.h"
#include "core/VoiceChannel.h"
#include "core/VoicePlayer.h"
#include "platform/AudioIn.h"
#include "platform/AudioOut.h"
#include "platform/AutoStart.h"
#include "platform/DockIcon.h"
#include "platform/ForegroundWindow.h"
#include "platform/SecretStore.h"
#include "platform/RawInputHotkeys.h"
#include "platform/ScreenCapture.h"
#include "platform/SoundPlayer.h"
#include "ui/ChatWindow.h"
#include "ui/NetworkInfoDialog.h"
#include "core/ScreenAskSession.h"
#include "core/DshBridge.h"
#include "ui/ScreenAskDialog.h"
#include "core/ChatBackground.h"
#include "core/ChatSessionPins.h"
#include "core/ChatHistoryCache.h"
#include "core/SelfTalkVoice.h"
#include "ui/FunImageWindow.h"
#include "ui/MenuCheckLayer.h"
#include "ui/NotificationPopup.h"
#include "ui/PetWindow.h"
#include "ui/QuickChatBubble.h"
#include "ui/ReleaseOnCloseHost.h"
#include "ui/SpeechBubble.h"
#include "ui/SettingsDialog.h"
#include "ui/TodoPanelDialog.h"
#include "ui/WeatherCityDialog.h"

namespace pet {

namespace {
/// M4-T92：把要发出去的图片附件解成 QImage，供对话窗气泡回显缩略图（解不出的跳过）。
QList<QImage> imagesFromAttachments(const QList<dsh::ImageAttachment> &images) {
    QList<QImage> out;
    for (const dsh::ImageAttachment &image : images) {
        const QImage decoded = QImage::fromData(image.data);
        if (!decoded.isNull())
            out.append(decoded);
    }
    return out;
}
}  // namespace

AppController::AppController(LaunchPaths paths, QObject *parent)
    : QObject(parent), m_paths(std::move(paths)), m_config(m_paths.dataDir) {
    // 会话结束探测器在 start() 里安装；本机即先构造，析构时优先摘除原生过滤器。
    m_sessionWatcher = new session::SessionWatcher(this);
    connect(m_sessionWatcher, &session::SessionWatcher::sessionEnding, this,
            [this](const QString &reason) {
                qInfo().noquote() << "会话结束收口（" << reason << "）";
                if (m_window != nullptr)
                    m_window->shutdown();
                if (m_ocr != nullptr)
                    m_ocr->shutdown();
                if (m_screenWatcher != nullptr)
                    m_screenWatcher->pause();
                if (m_agentMonitor != nullptr)
                    m_agentMonitor->stop();
                if (m_dsh != nullptr)
                    m_dsh->cancelStream();
            });
    connect(m_sessionWatcher, &session::SessionWatcher::suspendChanged, this,
            [this](bool active, const QString &reason) {
                qInfo().noquote() << "会话电源状态：" << reason
                                  << (active ? QStringLiteral("降档暂停")
                                             : QStringLiteral("恢复"));
                if (m_window != nullptr)
                    m_window->setSuspended(active);
                if (!active)
                    pumpAlerts();  // M4-T94：电源恢复后补投挂起期间到达的提醒
            });
}

AppController::~AppController() {
    if (m_sessionWatcher != nullptr) {
        m_sessionWatcher->uninstall();
        m_sessionWatcher = nullptr;
    }
    if (m_screenWatcher != nullptr)
        m_screenWatcher->pause();  // 停表 + 作废在飞任务
    delete m_quickChat;
    m_quickChat = nullptr;
    delete m_window;  // 析构里先停解码线程、收气泡（shutdown）
    m_window = nullptr;
    if (m_liveRelay != nullptr)
        m_liveRelay->stop();
    if (m_agentMonitor != nullptr)
        m_agentMonitor->stop();
    delete m_pendingRelease;
    m_pendingRelease = nullptr;
    SoundPlayer::shutdown();
}

DshConnection AppController::dshConnection() const {
    const Config &cfg = m_config.config();
    DshConnection conn;
    conn.enabled = cfg.dshEnabled && cfg.chatEnabled;
    conn.baseUrl = cfg.dshBaseUrl;
    conn.token = cfg.dshToken;
    conn.entry = cfg.dshEntry;
    return conn;
}

bool AppController::start() {
    if (!m_paths.dataDir.isEmpty())
        QDir().mkpath(m_paths.dataDir);

    // 4.4.79 旧角色 id 磁盘数据迁移（shenshen → dafeiyu，幂等、冲突保留新内容）。
    charmigration::migrateLegacyCharacterData(m_paths.dataDir);

    // 旧版数据目录已装角色 / 角色包发现（M4-T93）：只读发现，不迁移不写回。
    m_legacyCharacterRoots = charroots::legacyRoots(legacy::roamingBaseDir());
    if (!m_legacyCharacterRoots.isEmpty())
        qInfo().noquote() << "旧版角色目录："
                          << m_legacyCharacterRoots.join(QStringLiteral(" | "));

    // 在线角色包安装事务崩溃恢复（M4-T46）：逐角色目录收口 .__old__ 与暂存。
    {
        const QDir charsRoot(QDir(m_paths.dataDir).filePath(QStringLiteral("characters")));
        for (const QFileInfo &idDir : charsRoot.entryInfoList(
                 QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QDir idRoot(idDir.absoluteFilePath());
            for (const QFileInfo &verDir : idRoot.entryInfoList(
                     QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name))
                packinst::recoverInstalls(verDir.absoluteFilePath());
        }
    }

    const bool configExists = m_config.configFileExists();
    const bool configLoaded = m_config.load();
    const lifecycle::StartupDecision startup = lifecycle::decideStartup(
        configExists, configLoaded,
        configLoaded ? m_config.config().toJson() : QJsonObject{},
        m_config.filePath(), QDateTime::currentMSecsSinceEpoch(),
        quint64(QCoreApplication::applicationPid()));
    if (!configLoaded) {
        qWarning().noquote() << "配置读取失败，已回退默认值：" << m_config.lastError();
        // 损坏档案绝不静默覆盖：弹恢复诊断窗，用户选择「退出并保留原文件」时直接返回 false。
        if (!showCorruptConfigRecovery(m_config.lastError()))
            return false;
        QString backupError;
        const QString backup = lifecycle::backupCorruptFile(
            m_config.filePath(), QDateTime::currentMSecsSinceEpoch(),
            quint64(QCoreApplication::applicationPid()), &backupError);
        if (backup.isEmpty()) {
            qWarning().noquote() << "损坏配置备份失败，保持原文件不覆盖：" << backupError;
            return false;
        }
        qInfo().noquote() << "损坏配置已备份（原文件未覆盖）：" << backup;
        m_config.config() = Config::defaults();
    } else {
        // 首次启动（cpp-config.json 尚不存在）：一次性导入旧 Python 版 config.json
        // （M4-T8；同名键容错导入，档/绑定/记忆等 AI 配置不导入，红线 1/2/8）。
        if (!m_config.configFileExists()) {
            QString sourcePath;
            int importedKeys = 0;
            int ignoredKeys = 0;
            if (m_config.importLegacyFrom(legacy::candidatePaths(legacy::roamingBaseDir()),
                                          &sourcePath, &importedKeys, &ignoredKeys)) {
                // 全新 C++ 安装仍遵守「默认无宠」：导入旧别名/偏好后不自动出宠。
                Config imported = m_config.config();
                imported.petActive = false;
                m_config.config() = imported;
                if (!m_config.save())
                    qWarning().noquote() << "导入配置落盘失败：" << m_config.lastError();
                qInfo().noquote() << "已从旧版配置导入：" << sourcePath << "| 可导入键"
                                  << importedKeys << "项 / 忽略" << ignoredKeys << "项 →"
                                  << m_config.filePath();
            } else if (!m_config.lastError().isEmpty()) {
                qWarning().noquote() << "旧版配置导入未生效：" << m_config.lastError();
            } else {
                qInfo().noquote() << "未找到旧版 config.json，使用全新默认配置";
            }
        }
        qInfo().noquote() << "配置：" << m_config.filePath()
                          << "| 角色=" << m_config.config().character
                          << "| 朝向=" << m_config.config().facing
                          << "| DSH=" << (m_config.config().dshEnabled ? "启用" : "未启用");
    }

    // 开机自启失效项清理（M4-T10-1）：用户「更新后直接删除旧目录但忘了关自启」
    // 时，HKCU Run 残留的命令会让每次开机弹终端报「找不到文件夹」。
    // macOS Dock 图标（M4-T53，旧版 show_dock_icon）：启动即套用激活策略。
    DockIcon::setVisible(m_config.config().showDockIcon);

    if (const int removed = AutoStart::cleanupStaleEntries(); removed > 0) {
        qInfo().noquote() << "开机自启：已清理失效项" << removed << "条";
        systemNotify(QStringLiteral("鲸鱼娘"),
                     QStringLiteral("已清理 %1 条失效的开机自启项（指向的目录已不存在）。")
                         .arg(removed));
    }

    // 功能模块激活（M4-T37）：创建任何可选服务之前判定并冻结本次运行快照。
    // 新装纯核心 / 升级全基线；未判定时把初始集合写回配置随下次启动沿用。
    {
        const QJsonValue raw = m_config.config().featureActivation.contains(
                                   QStringLiteral("enabled"))
                                   ? QJsonValue(m_config.config().featureActivation)
                                   : QJsonValue();
        const QStringList snapshot =
            featureactivation::decideAndFreeze(m_paths.dataDir, raw);
        if (raw.isNull() || raw.isUndefined()) {
            Config next = m_config.config();
            next.featureActivation = featureactivation::makeActivationBlock(snapshot);
            m_config.config() = next;
            if (!m_config.save())
                qWarning().noquote() << "功能模块激活初始集合落盘失败：" << m_config.lastError();
        }
        qInfo().noquote() << "功能模块激活：本次启用" << snapshot.size() << "项";
        const featureactivation::RuntimeGates gates = featureactivation::runtimeGates();
        qInfo().noquote() << QStringLiteral("功能模块运行门控：看看屏幕=%1 文件解读=%2 主动识屏=%3 "
                                            "Agent联动=%4 直播弹幕=%5")
                                 .arg(gates.vision ? QStringLiteral("开") : QStringLiteral("关"),
                                      gates.fileInterpret ? QStringLiteral("开") : QStringLiteral("关"),
                                      gates.proactive ? QStringLiteral("开") : QStringLiteral("关"),
                                      gates.agentLink ? QStringLiteral("开") : QStringLiteral("关"),
                                      gates.live ? QStringLiteral("开") : QStringLiteral("关"));
    }
    m_window = new PetWindow(m_paths.assetsDir, nullptr, m_paths.dataDir,
                             m_legacyCharacterRoots);
    m_window->applyConfig(m_config.config());
    m_window->setMouseThrough(m_config.config().mouseThrough);
    connect(m_window, &PetWindow::positionCommitted, this, &AppController::savePosition);
    // 直播捕获兼容开关（M4-T85）：快速对话气泡跟着换形态（独立窗口 ↔ 主窗子控件）。
    connect(m_window, &PetWindow::streamCaptureModeChanged, this, [this](bool on) {
        if (m_quickChat != nullptr)
            m_quickChat->setCaptureCompat(on, m_window);
    });
    connect(m_window, &PetWindow::facingChanged, this, &AppController::saveFacing);
    connect(m_window, &PetWindow::hideRequested, this, &AppController::toggleWindow);
    connect(m_window, &PetWindow::quitRequested, qApp, &QCoreApplication::quit);
    connect(m_window, &PetWindow::settingsRequested, this, &AppController::openSettings);
    connect(m_window, &PetWindow::networkInfoRequested, this, [this]() {
        if (m_networkInfoDialog.isNull()) {
            m_networkInfoDialog = new NetworkInfoDialog(m_window);
            m_networkInfoDialog->setAttribute(Qt::WA_DeleteOnClose);
        }
        m_networkInfoDialog->showNormal();
        m_networkInfoDialog->raise();
        m_networkInfoDialog->activateWindow();
    });
    connect(m_window, &PetWindow::moved, this, [this](const QPoint &pos) {
        if (m_chat != nullptr)
            m_chat->setPetGlobalPos(pos);
    });
    // M4-T89：对话窗关闭即销毁、要用时按需重建（旧版 app.open_chat）。所有「窗 ↔ 控制器」
    // 的接线都集中到 wireChatWindow()，在建窗之后才做——此前有几条写在建窗之前，
    // 接的是空指针（Qt 只告警并返回无效连接），等于从来没接上。
    m_chatHost = std::make_unique<ReleaseOnCloseHost>(
        [this]() { return new ChatWindow(currentTheme()); },
        [this]() { return m_chat != nullptr && m_chat->isBusy(); });
    connect(m_window, &PetWindow::chatRequested, this, &AppController::openChat);
    connect(m_window, &PetWindow::quickChatRequested, this, &AppController::openQuickChat);
    connect(m_window, &PetWindow::filesDropped, this, &AppController::onFilesDropped);
    connect(qApp, &QCoreApplication::aboutToQuit, m_window, &PetWindow::shutdown);
    // 位置记忆增强（M4-T62）：优先按 screen_name + rx/ry 比例恢复；目标屏
    // 暂不在线时先落主屏，等 screenAdded 后自动恢复（不覆盖副屏记忆）。
    {
        const Config &cfg = m_config.config();
        const placement::Placement saved{cfg.screenName, cfg.rx, cfg.ry};
        QScreen *target = saved.screenName.isEmpty() ? nullptr
                                                     : placement::screenByName(saved.screenName);
        if (target == nullptr && !saved.screenName.isEmpty()) {
            m_awaitingScreenName = saved.screenName;
            qInfo().noquote() << "目标屏幕" << saved.screenName
                              << "暂不在线，先落主屏，等它上线后自动恢复";
        }
        QScreen *screen = target != nullptr ? target : QGuiApplication::primaryScreen();
        const QRect avail = screen != nullptr ? screen->availableGeometry() : QRect();
        const auto restored = placement::restore(saved, m_window->size(), avail);
        if (restored.has_value())
            m_window->move(*restored);
        else
            m_window->restorePosition(cfg.windowPos);
    }
    connect(qApp, &QGuiApplication::screenAdded, this, [this](QScreen *added) {
        if (m_awaitingScreenName.isEmpty() || added == nullptr
            || placement::screenNameFor(added) != m_awaitingScreenName)
            return;
        const QString wanted = m_awaitingScreenName;
        m_awaitingScreenName.clear();
        const Config &cfg = m_config.config();
        const placement::Placement saved{cfg.screenName, cfg.rx, cfg.ry};
        const auto pos = placement::restore(saved, m_window->size(), added->availableGeometry());
        if (pos.has_value()) {
            m_window->move(*pos);
            qInfo().noquote() << "目标屏幕已上线，恢复桌宠位置：" << wanted;
        }
    });
    // 单宠生命周期（M4-T72）：新装默认无宠，仅托盘；已有 C++ 配置/已保存有宠态自动出宠。
    m_petSpawned = startup.spawnPet && m_config.config().petActive;
    if (m_petSpawned) {
        m_window->show();
    } else {
        m_window->setSuspended(true);
        qInfo().noquote() << startup.reason;
    }
    // 外部手改 config.json 热重载：盯目录 + 文件，300ms 去抖，SHA1 签名过滤自事件。
    m_configWatcher = new ConfigWatcher(this);
    if (m_configWatcher->install(m_config.filePath())) {
        connect(m_configWatcher, &ConfigWatcher::externalChanged, this, [this]() {
            if (!m_config.load()) {
                qWarning().noquote() << "外部配置重载失败：" << m_config.lastError();
                return;
            }
            qInfo().noquote() << "检测到外部配置变更，已重新加载并应用";
            applySettings(m_config.config());
        });
    }
    if (m_sessionWatcher != nullptr) {
        m_sessionWatcher->install();
        m_sessionWatcher->registerSessionNotifications(m_window->winId());
    }

    // DSH 客户端 + 对话窗（M2b）：单一真相在 DSH，本侧只做桥接与展示。对话窗不在这里
    // 建：M4-T89 起关闭即销毁，首次要用时由 ensureChatWindow() 按需建，窗自身的状态
    // （置顶 / 跟随 / 主题 / 背景 / 连接状态 / 钉选与投影）在 applyChatWindowState() 统一套。
    m_dsh = new DshClient(this);
    m_dsh->setConnection(dshConnection());
    connect(m_dsh, &DshClient::streamStarted, this,
            [this](const QString &entry, const QString &sessionId) {
                // M4-T39：流开始时记下本轮真实会话 id，后续 token/activity 都写进那条会话视图。
                // 这份账与有没有对话窗无关（识屏回合没有窗也要记）。
                if (entry != m_replyEntry || m_screenAskReply || m_replyFromQuickChat)
                    return;
                m_replySessionId = sessionId;
                if (!m_replyFromVision && !sessionId.isEmpty() && m_chat != nullptr
                    && m_chat->activeEntry() == entry)
                    m_chat->selectProjectedSession(entry, sessionId);
            });
    // 快捷对话的流式正文只进它自己的气泡（M4-T77：与主聊天窗彻底隔离），所以这条接线
    // 挂在控制器上、与有没有对话窗无关；主聊天窗那条（写进窗口视图）在 wireChatWindow()。
    connect(m_dsh, &DshClient::tokenReceived, this, [this](const QString &text) {
        if (m_replyFromVision || m_screenAskReply || !m_replyFromQuickChat)
            return;
        if (m_quickChat != nullptr)
            m_quickChat->appendDelta(text);
    });
    // 快捷对话的工具活动提示（4.4.197，B10；旧版 quick_chat._activity）：只写气泡
    // 提示行，不碰主聊天窗；出字后气泡自己忽略。
    connect(m_dsh, &DshClient::activityReceived, this, [this](const QString &label) {
        if (m_replyFromVision || m_screenAskReply || !m_replyFromQuickChat)
            return;
        if (m_quickChat != nullptr)
            m_quickChat->showActivity(QStringLiteral("status"), label);
    });
    connect(m_dsh, &DshClient::tokenReceived, this, [this](const QString &text) {
        m_replyText += text;
        if (m_fileInterpretActive)
            m_fileInterpretChars += text.size();
        // 对话窗回合的流式状态泡（M4-T81，截 60 字）；识屏 / 截图问答 / 快捷对话 /
        // 文件解读各有自己的气泡口径，不走这里。
        if (!m_replyFromVision && !m_screenAskReply && !m_replyFromQuickChat
            && !m_fileInterpretActive) {
            m_chatLink.replyDelta(m_replyText);
        }
    });
    connect(m_dsh, &DshClient::streamFinished, this, [this](const QString &reason) {
        if (m_screenAskReply) {
            const QString text = m_replyText.trimmed();
            const int gen = m_screenAskGeneration;
            m_screenAskReply = false;
            m_replyText.clear();
            if (m_screenAsk != nullptr) {
                if (reason == QLatin1String("completed"))
                    m_screenAsk->appendReply(text, gen);
                else
                    m_screenAsk->setError(
                        reason == QLatin1String("cancelled")
                            ? QStringLiteral("已停止")
                            : QStringLiteral("本次问答已结束（%1）").arg(reason), gen);
            }
            // 识屏问答也是「AI 回复」：投喂朗读订阅（旧版 notify_reply_finished，entry=pet-shot）。
            if (reason == QLatin1String("completed") && !text.isEmpty()
                && m_replyReader != nullptr) {
                const QString sessionId =
                    m_dsh != nullptr ? m_dsh->cachedSession(QStringLiteral("pet-shot")) : QString();
                m_replyReader->feed(text, sessionId, QStringLiteral("pet-shot"));
            }
            return;
        }
        if (m_replyFromVision) {
            // 识屏回合（M3c-2）：不进对话窗，气泡展示 + 按「念出回复」投喂朗读。
            const QString text = m_replyText.trimmed();
            const QString entry = m_replyEntry;
            const QString kind = m_visionKind;
            m_replyFromVision = false;
            m_visionBusy = false;
            m_replyText.clear();
            if (reason == QLatin1String("completed")) {
                if (text.isEmpty()) {
                    showBubbleFor(QStringLiteral("看不清啊…DSH 视觉模型没说话（空回复）"), 5000);
                    if (kind == QLatin1String("proactive")) {
                        releaseBubbleHold();
                        m_screenWatcher->finishRequest(false, m_visionProcess,
                                                       m_visionActivity);
                    }
                } else if (kind == QLatin1String("proactive")) {
                    // 主动识屏（M4-T12d）：气泡时长按内容长度缩放（太短读不完；
                    // 旧版 6s 起步、每字 +150ms、封顶 20s）；回复全文同步进
                    // pet-screen 会话（标记不含窗口标题，隐私约定与陪伴记忆一致）。
                    releaseBubbleHold();
                    const int duration =
                        std::max(6000, std::min(20000, 4000 + int(text.size()) * 150));
                    // 免打扰（M4-T18）：主动识屏答复属普通气泡——被拦则不冒也不
                    // 念（不投喂朗读），回复全文进暂存队列，结束后统一汇报；会话
                    // 记录与陪伴记忆照常落（旧版 proactive 只拦 bubble 口径）。
                    const bool quietBlocked = m_quiet != nullptr && m_quiet->blocked();
                    if (quietBlocked)
                        m_quiet->remember(text);
                    else
                        showBubbleFor(text, duration);
                    // 会话记录的本地视图：有窗才写。没窗（关掉已销毁）不为摆本地标记去
                    // 建一扇——真相在 DSH，重开对话窗时同步历史就看得见。
                    if (m_chat != nullptr) {
                        m_chat->switchToSession(entry, m_replySessionId);
                        m_chat->appendUserMessage(proactive::buildSyncMarker(
                            m_visionProcess, m_visionActivity));
                        m_chat->appendAssistantMessage(text);
                    }
                    if (m_replyReader != nullptr && !quietBlocked) {
                        const QString sessionId =
                            m_dsh != nullptr ? m_dsh->cachedSession(entry) : QString();
                        m_replyReader->feed(text, sessionId, entry);
                    }
                    m_screenWatcher->finishRequest(true, m_visionProcess,
                                                   m_visionActivity);
                    qInfo().noquote() << "主动识屏：回复（" << text.size()
                                      << "字，前台=" << m_visionProcess
                                      << "，活动=" << m_visionActivity << "）";
                } else {
                    const int duration = std::max(4000, std::min(12000, int(text.size()) * 150));
                    showBubbleFor(text, duration);
                    // 会话记录（M4-T11R）：看看屏幕/截图提问的回合进左侧对应会话；
                    // 没有对话窗时同样不建窗（真相在 DSH）。
                    if (m_chat != nullptr) {
                        m_chat->switchToSession(entry, m_replySessionId);
                        m_chat->appendUserMessage(
                            kind == QLatin1String("look")
                                ? QStringLiteral("【看看屏幕】看一眼当前屏幕")
                                : QStringLiteral("【截图提问】看一眼当前屏幕截图"));
                        m_chat->appendAssistantMessage(text);
                    }
                    if (m_replyReader != nullptr) {
                        const QString sessionId =
                            m_dsh != nullptr ? m_dsh->cachedSession(entry) : QString();
                        m_replyReader->feed(text, sessionId, entry);
                    }
                }
            } else {
                showBubbleFor(QStringLiteral("看不清啊…本次识屏已结束（%1）").arg(reason), 5000);
                if (kind == QLatin1String("proactive")) {
                    releaseBubbleHold();
                    m_screenWatcher->finishRequest(false, m_visionProcess,
                                                   m_visionActivity);
                }
            }
            qInfo().noquote() << "识屏：回合结束 reason=" << reason << "kind=" << kind;
            return;
        }
        if (m_replyFromQuickChat) {
            m_replyFromQuickChat = false;
            if (m_quickChat != nullptr)
                m_quickChat->finishReply(reason);
            qInfo().noquote() << "快捷对话回合结束：reason=" << reason;
            if (reason == QLatin1String("completed") && m_replyReader != nullptr &&
                !m_replyText.trimmed().isEmpty()) {
                const QString sessionId =
                    m_dsh != nullptr ? m_dsh->cachedSession(m_replyEntry) : QString();
                m_replyReader->feed(m_replyText, sessionId, m_replyEntry);
            }
            m_replyText.clear();
            return;
        }
        // 对话窗回合收尾。有窗在飞时关窗会挂起销毁（等这一刻），所以从窗里发起的回合走到
        // 这里窗一定还在；判空是为后台发起的文件解读（没有窗也能跑）兜底。
        if (m_chat != nullptr) {
            m_chat->finishAssistantReply(reason);
            setChatBusy(false);  // 关过窗且现在空闲 → 排一轮销毁
        }
        qInfo().noquote() << "DSH 回合结束：reason=" << reason;
        const QString reply = m_replyText.trimmed();
        // M4-T81（旧版 pet_link.reply / file_interpret._on_finished）：回复**全文**上屏
        // 桌宠头顶；会朗读的回复与语音绑定（最后一句念完才收、期间锁住点击互动）；
        // 对话窗不在前台时另发桌面通知。文件解读带「解读完成：」前缀、不通知。
        if (reason == QLatin1String("completed") && !reply.isEmpty()) {
            m_chatLink.replyFinished(reply, chatIsActiveWindow(),
                                     m_fileInterpretActive
                                         ? QStringLiteral("解读完成：")
                                         : QString());
        }
        if (reason == QLatin1String("completed") && m_replyReader != nullptr && !reply.isEmpty()) {
            const QString sessionId =
                m_dsh != nullptr ? m_dsh->cachedSession(m_replyEntry) : QString();
            // 旧版 _voice_reply_speaker 也先检查「助手回复朗读」开关；语音输入不绕过。
            if (m_config.config().chatReplyVoiceEnabled)
                m_replyReader->feed(reply, sessionId, m_replyEntry);
        }
        // 文件解读收尾（M4-T43，旧版 _on_finished / _on_error / _on_stopped）：
        // 停心跳；完成态的「解读完成：…」气泡由上面的 m_chatLink 呈现（全文、会念则绑定语音）。
        if (m_fileInterpretActive) {
            stopFileInterpretHeartbeat();
            if (reason == QLatin1String("cancelled"))
                showBubbleFor(QStringLiteral("解读已停止"), 3200);
        }
        m_replyFromVoice = false;
        m_replyText.clear();
    });
    connect(m_dsh, &DshClient::streamFailed, this, [this](const QString &message) {
        if (m_replyFromVision) {
            m_replyFromVision = false;
            m_visionBusy = false;
            m_replyText.clear();
            showBubbleFor(QStringLiteral("看不清啊…%1")
                              .arg(pet::ocr::truncateForBubble(message, 60)),
                          5000);
            if (m_visionKind == QLatin1String("proactive")) {
                releaseBubbleHold();
                m_screenWatcher->finishRequest(false, m_visionProcess, m_visionActivity);
            }
            qWarning().noquote() << "识屏失败：" << message;
            return;
        }
        if (m_screenAskReply) {
            const int gen = m_screenAskGeneration;
            m_screenAskReply = false;
            m_replyText.clear();
            if (m_screenAsk != nullptr)
                m_screenAsk->setError(message, gen);
            qWarning().noquote() << "截图问答失败：" << message;
            return;
        }
        m_replyText.clear();
        m_replyFromVoice = false;
        if (m_replyFromQuickChat) {
            m_replyFromQuickChat = false;
            if (m_quickChat != nullptr)
                m_quickChat->showError(message);
            qWarning().noquote() << "快捷对话失败：" << message;
            return;
        }
        if (m_chat != nullptr) {
            m_chat->showError(message);
            setChatBusy(false);
        }
        if (m_quickChat != nullptr && m_quickChat->isVisible())
            m_quickChat->showError(message);
        if (m_fileInterpretActive) {
            stopFileInterpretHeartbeat();
            showBubbleFor(QStringLiteral("解读失败了：%1").arg(message), 6000);
        } else {
            // M4-T81：错误状态泡（截 80 字）+ 对话窗不在前台时的桌面通知（认证类 →「需要授权」）。
            m_chatLink.replyFailed(message, chatIsActiveWindow());
        }
        qWarning().noquote() << "DSH 失败：" << message;
    });
    connect(m_dsh, &DshClient::transcribed, this, &AppController::onTranscribed);
    connect(m_dsh, &DshClient::transcriptionFailed, this,
            &AppController::onTranscriptionFailed);
    // 历史代次守卫（M4-T77）：一律用响应自带的 sessionId 对齐当前视图/待加载键，
    // 即使底层取消失败也不会把 A 的历史倒灌进 B 的会话视图。
    const auto historySessionMatches = [this](const QString &sessionId) {
        const QString expected =
            m_pendingHistoryKey.isEmpty()
                ? (m_chat != nullptr ? m_chat->activeSessionId() : QString())
                : m_pendingHistoryKey;
        return sessionId.isEmpty() || expected.isEmpty() || expected == sessionId;
    };
    connect(m_dsh, &DshClient::historyLoaded, this,
            [this, historySessionMatches](const QString &sessionId,
                                          const QList<dsh::HistoryRow> &rows) {
                // M4-T89：对话窗关闭即销毁，历史回来时可能已经没有窗——视图那一步跳过，
                // 只读缓存照存（下次开窗先用它垫）。
                if (m_chat != nullptr) {
                    if (m_chat->isBusy())
                        return;  // 用户在历史返回前已开始新一轮：不覆盖正在进行的对话
                    // 4.4.95/M4-T39 + M4-T77：切会话/旧响应晚到 → 丢弃（倒错视图）。
                    if (!historySessionMatches(sessionId))
                        return;
                    m_chat->appendHistory(rows);
                }
                // 只读离线缓存（红线 6：绝不回写 DSH）：供下次冷启动/断线降级展示。
                chathistory::save(m_paths.dataDir, sessionId, rows);
            });
    // M4-T16 翻页：最新一页的分页元数据（hasMore → 顶部「加载更早」行）。
    connect(m_dsh, &DshClient::historyMetaLoaded, this,
            [this, historySessionMatches](const QString &sessionId, bool hasMore,
                                          qint64 nextBefore) {
                if (m_chat == nullptr)
                    return;
                if (m_chat->isBusy())
                    return;
                if (!historySessionMatches(sessionId))
                    return;
                m_chat->setHistoryPaging(hasMore, nextBefore);
            });
    // M4-T16 翻页：更早一页 → 顶部插入对应会话视图（用户中途切了会话则丢弃）。
    connect(m_dsh, &DshClient::olderHistoryLoaded, this,
            [this, historySessionMatches](const QString &sessionId,
                                          const QList<dsh::HistoryRow> &rows,
                                          bool hasMore, qint64 nextBefore) {
                if (m_chat == nullptr || !historySessionMatches(sessionId))
                    return;
                m_chat->prependHistory(sessionId.isEmpty() ? m_chat->activeSession() : sessionId,
                                       rows, hasMore, nextBefore);
            });
    // 4.4.95：侧栏 = DSH 会话投影（D103 口径）——打开窗口拉总览重建；
    // 拉不到（HTTP 失败/非 JSON）显式空态，不静默留旧内容。
    // 接在控制器上而不是窗上（M4-T89）：会话清单是控制器要留着的账——窗关掉销毁了
    // 回来也要记下，下次建窗由 applyChatWindowState() 直接套上去。
    connect(m_dsh, &DshClient::petOverviewLoaded, this, [this](const QList<PetSessionRow> &rows) {
        m_petSessions = rows;
        applyPetSessions();
    });
    connect(m_dsh, &DshClient::petOverviewFailed, this, [this](const QString &message) {
        m_petSessions.clear();
        if (m_chat != nullptr)
            m_chat->setProjectedSessions({}, message);
        qWarning().noquote() << "DSH 会话投影失败：" << message;
    });
    connect(m_dsh, &DshClient::operationFailed, this,
            [this](const QString &operation, const QString &message) {
                if (operation == QLatin1String("history")) {
                    if (m_chat == nullptr)
                        return;  // 窗已关掉销毁：没有视图可兜底，缓存留着下次开窗用
                    // M4-T77：冷启动/断线时按会话载入上次缓存；没有缓存才直接报错。
                    const QList<dsh::HistoryRow> cached =
                        chathistory::load(m_paths.dataDir, m_chat->activeSessionId());
                    if (!cached.isEmpty())
                        m_chat->appendHistory(cached);
                    m_chat->showOfflineFallback(message);  // M4-T16：离线兜底（展示上次对话）
                }
                else if (operation != QLatin1String("resolve"))
                    qWarning().noquote() << "DSH 操作失败：" << operation << message;
            });
    // 换档探测结果（旧版 _check_slot_change）：新档会话 id 变化时切到新会话并提示；
    // 发送前探测排队中的那条消息待确认后自动续发到新档（旧版 _slot_check_send_pending）。
    connect(m_dsh, &DshClient::sessionResolved, this,
            [this](const QString &entry, const QString &sessionId,
                   const QString &, const QString &, const QString &) {
                if (sessionId.isEmpty())
                    return;
                if (m_chatSlotCheckPending && entry == m_pendingChatEntry) {
                    const QString text = m_pendingChatText;
                    const QList<dsh::ImageAttachment> images = m_pendingChatImages;
                    const QString requestText = m_pendingChatRequestText;
                    const bool fromRetry = m_pendingChatFromRetry;
                    m_pendingChatText.clear();
                    m_pendingChatRequestText.clear();
                    m_pendingChatEntry.clear();
                    m_pendingChatImages.clear();
                    m_pendingChatFromRetry = false;
                    m_chatSlotCheckPending = false;
                    if (m_chat == nullptr) {
                        if (m_replyFromQuickChat)
                            m_replyFromQuickChat = false;
                        return;
                    }
                    const QString oldSession = m_chat->activeSessionId();
                    if (oldSession != sessionId)
                        m_chat->forceSelectSession(entry, sessionId);
                    if (!oldSession.isEmpty() && oldSession != sessionId)
                        m_chat->showStatus(QStringLiteral("档已切换，这条消息进新档的对话"));
                    sendChatMessageNow(text, images, false, requestText, fromRetry);
                    return;
                }
                if (m_chat == nullptr || m_chat->activeEntry() != entry)
                    return;
                const QString oldSession = m_chat->activeSessionId();
                if (oldSession == sessionId) {
                    if (m_resyncChatAfterResolve && entry == m_resyncChatEntry) {
                        m_resyncChatAfterResolve = false;
                        m_resyncChatEntry.clear();
                        if (m_dsh != nullptr && !m_dsh->isBusy()) {
                            m_pendingHistoryEntry = entry;
                            m_pendingHistoryKey = sessionId;
                            m_dsh->fetchHistory(entry);
                            m_dsh->fetchPetOverview();
                        }
                    }
                    return;
                }
                if (!m_chat->selectProjectedSession(entry, sessionId))
                    m_chat->forceSelectSession(entry, sessionId);
                if (!oldSession.isEmpty()) {
                    m_chat->showStatus(QStringLiteral("档已切换，这条消息进新档的对话"));
                    m_pendingHistoryEntry = entry;
                    m_pendingHistoryKey = sessionId;
                }
                const bool resync = m_resyncChatAfterResolve && entry == m_resyncChatEntry;
                if (resync) {
                    m_resyncChatAfterResolve = false;
                    m_resyncChatEntry.clear();
                }
                if (!oldSession.isEmpty() || resync) {
                    m_pendingHistoryEntry = entry;
                    m_pendingHistoryKey = sessionId;
                    QTimer::singleShot(0, this, [this, entry, sessionId]() {
                        if (m_chat == nullptr || m_dsh == nullptr || m_dsh->isBusy() ||
                            m_chat->activeEntry() != entry ||
                            m_chat->activeSessionId() != sessionId)
                            return;
                        const Config &c = m_config.config();
                        if (!c.dshEnabled || !c.chatEnabled)
                            return;
                        m_dsh->fetchHistory(entry);
                        m_dsh->fetchPetOverview();
                    });
                }
            });
    connect(m_dsh, &DshClient::sessionRefreshFailed, this,
            [this](const QString &entry, const QString &message) {
                if (!m_chatSlotCheckPending || entry != m_pendingChatEntry) {
                    qWarning().noquote() << "换档探测失败：" << message;
                    if (m_resyncChatAfterResolve && entry == m_resyncChatEntry) {
                        m_resyncChatAfterResolve = false;
                        m_resyncChatEntry.clear();
                        if (m_chat != nullptr && m_dsh != nullptr && !m_dsh->isBusy()) {
                            m_pendingHistoryEntry = entry;
                            m_pendingHistoryKey = m_chat->activeSession();
                            m_dsh->fetchHistory(entry);
                            m_dsh->fetchPetOverview();
                        }
                    }
                    return;
                }
                qWarning().noquote() << "换档探测失败，按当前会话发送：" << message;
                const QString text = m_pendingChatText;
                const QList<dsh::ImageAttachment> images = m_pendingChatImages;
                const QString requestText = m_pendingChatRequestText;
                const bool fromRetry = m_pendingChatFromRetry;
                m_pendingChatText.clear();
                m_pendingChatRequestText.clear();
                m_pendingChatEntry.clear();
                m_pendingChatImages.clear();
                m_pendingChatFromRetry = false;
                m_chatSlotCheckPending = false;
                if (m_chat == nullptr)
                    return;
                sendChatMessageNow(text, images, false, requestText, fromRetry);
            });

    // 语音通道 + 回复朗读（M3a）：DSH 语音合成为主链；播放用独立 waveOut 设备。
    auto *audioOut = new AudioOut(this);
    m_player = audioOut;
    m_voice = new VoiceChannel(QDir(m_paths.dataDir).filePath(QStringLiteral("tts-cache")),
                               audioOut, this);
    m_voice->setConnection(dshConnection());
    // 本地 edge 兜底（M3b-2）：DSH 未启用或合成失败（非拒绝/非无可念）时自动接上。
    m_edgeTts = new EdgeTts(this);
    {
        EdgeTtsOptions options;
        options.voice = m_config.config().edgeTtsVoice;
        options.rate = m_config.config().edgeTtsRate;
        options.pitch = m_config.config().edgeTtsPitch;
        m_edgeTts->setOptions(options);
    }
    connect(m_edgeTts, &EdgeTts::finished, this, [this](const EdgeTtsResult &result) {
        auto done = std::move(m_voiceFallbackDone);
        m_voiceFallbackDone = nullptr;
        if (done) {
            if (result.kind == EdgeTtsResult::Kind::Audio) {
                qInfo().noquote() << QStringLiteral("语音来源：本地 edge 兜底 · 音色 %1 · %2 · 尝试 %3 次")
                                         .arg(result.voice,
                                              result.cached ? QStringLiteral("本地缓存命中")
                                                            : QStringLiteral("新合成"))
                                         .arg(result.attempts);
                if (result.fallbackVoice) {
                    qWarning().noquote()
                        << QStringLiteral("本地 edge 主音色不可用，已改用默认音色 %1").arg(result.voice);
                }
                done(true, result.audioPath, QString());
            } else {
                done(false, QString(), result.message);
            }
            }
        pumpSelfTalkPrecache();
    });
    m_voice->setFallbackSynth([this](const QString &text,
                                     std::function<void(bool, const QString &, const QString &)> done) {
        if (m_edgeTts == nullptr) {
            done(false, QString(), QStringLiteral("本地 edge 兜底未初始化"));
            return;
        }
        m_voiceFallbackDone = std::move(done);
        if (!m_edgeTts->synthesize(text, m_voice->cacheDir())) {
            auto pending = std::move(m_voiceFallbackDone);
            m_voiceFallbackDone = nullptr;
            if (pending)
                pending(false, QString(), QStringLiteral("本地 edge 兜底合成客户端忙"));
        }
    });
    m_replyReader = new ReplySpeechReader(this);
    m_replyReader->setSpeak([this](const QString &sentence, const QString &sessionId,
                                   const QString &entry) {
        return m_voice->speak(sentence, sessionId, entry, QStringLiteral("回复朗读"));
    });
    m_replyReader->setIdle([this]() { return m_voice != nullptr && !m_voice->isBusy(); });
    m_replyReader->setEnabled([this]() { return m_config.config().chatReplyVoiceEnabled; });
    setupChatPetLink();
    // D97：每条助手气泡的「朗读这条 / 再点停止」——接线随窗走，在 wireChatWindow()；
    // 这里只管念完之后的收尾计时。
    m_bubbleSpeakWatch.setInterval(400);
    connect(&m_bubbleSpeakWatch, &QTimer::timeout, this, [this]() {
        if (m_bubbleSpeakText.isEmpty() || m_replyReader == nullptr ||
            m_voice == nullptr) {
            m_bubbleSpeakWatch.stop();
            return;
        }
        if (m_replyReader->pending() == 0 && !m_voice->isBusy()) {
            if (++m_bubbleSpeakIdleTicks >= 2)
                stopBubbleSpeak();
        } else {
            m_bubbleSpeakIdleTicks = 0;
        }
    });
    // 点击台词语音门禁轮询（4.4.195，旧版 _schedule_click_poll 80ms）：点击台词开始
    // 朗读后由 PetWindow 暂停气泡倒计时并挡住新点击；语音念完/失败/被停即收尾放行。
    m_clickSpeechWatch.setInterval(80);
    connect(&m_clickSpeechWatch, &QTimer::timeout, this, [this]() {
        if (m_window == nullptr || !m_window->clickSpeechPending()) {
            m_clickSpeechWatch.stop();
            return;
        }
        const bool busy = (m_replyReader != nullptr && m_replyReader->pending() > 0)
                          || (m_voice != nullptr && m_voice->isBusy());
        if (!busy) {
            m_window->endClickSelfTalkSpeech();
            m_clickSpeechWatch.stop();
        }
    });
    connect(m_voice, &VoiceChannel::speakingChanged, m_window, &PetWindow::setAudioDuck);
    connect(m_voice, &VoiceChannel::speakingChanged, this, [this](bool speaking) {
        if (speaking || !m_edgePreviewTemporary)
            return;
        m_edgePreviewTemporary = false;
        if (m_edgeTts != nullptr) {
            EdgeTtsOptions restore;
            restore.voice = m_config.config().edgeTtsVoice;
            restore.rate = m_config.config().edgeTtsRate;
            restore.pitch = m_config.config().edgeTtsPitch;
            m_edgeTts->setOptions(restore);
        }
    });
    connect(m_voice, &VoiceChannel::speechFailed, this, [this](const QString &, const QString &message) {
        qWarning().noquote() << "语音没念出来：" << message;
        if (m_chat != nullptr)
            m_chat->appendNotice(QStringLiteral("语音没念出来：%1").arg(message));
        // 4.4.194（红线 7 降级不静默）：双链都失败时头顶冒泡；聊天窗没开时改道桌面通知。
        const QString brief = message.size() > 40 ? message.left(40) + QStringLiteral("…") : message;
        showBubbleOrNotify(QStringLiteral("语音合成失败（%1）").arg(brief), 6000,
                           QStringLiteral("语音提示"));
    });
    connect(m_voice, &VoiceChannel::speechFallbackNotice, this, [this](const QString &category) {
        // 4.4.69：本地引擎替 DSH 出声时每进程一次性冒泡说明「为什么音色变了」。
        const QString note =
            QStringLiteral("DSH 语音合成没成功（%1），这句改用本地语音").arg(category);
        if (m_announcedVoiceNotes.contains(note)) {
            qWarning().noquote() << "已提示过：" << note;
            return;
        }
        m_announcedVoiceNotes.insert(note);
        qWarning().noquote() << note;
        showBubbleOrNotify(note, 6000, QStringLiteral("语音提示"));
    });
    connect(m_voice, &VoiceChannel::speechRefused, this, [this](const QString &, const QString &message) {
        qInfo().noquote() << "语音未朗读（插件档设置）：" << message;
        if (m_chat != nullptr)
            m_chat->appendNotice(QStringLiteral("语音未朗读（插件档设置）：%1").arg(message));
    });
    m_voice->setVolume(m_config.config().chatReplyVoiceVolume);
    connect(m_voice, &VoiceChannel::speechFinished, this, [this](const QString &spoken) {
        m_chatLink.speechSentenceFinished(spoken);  // 绑定气泡：最后一句念完才收（M4-T81）
        updateReadingState();
    });
    // 一句没念出来：没有剩下的要念了，绑定气泡就解绑（气泡按兜底时长自己收）。
    const auto speechDropped = [this]() { m_chatLink.speechSentenceDropped(); };
    connect(m_voice, &VoiceChannel::speechFailed, this, [this, speechDropped](const QString &, const QString &) {
        speechDropped();
        updateReadingState();
    });
    connect(m_voice, &VoiceChannel::speechRefused, this, [this, speechDropped](const QString &, const QString &) {
        speechDropped();
        updateReadingState();
    });
    connect(m_voice, &VoiceChannel::speechSkipped, this, [this, speechDropped](const QString &, const QString &) {
        speechDropped();
        updateReadingState();
    });

    // 手动免打扰（M4-T18，旧版 quiet_mode.py）：进程级运行态、不落盘；唯一持久
    // 配置是默认档位 quiet_minutes_default（右键菜单只读标注「（默认）」）。
    // 普通提醒在免打扰期间进暂存队列（上限 20、单条截 60 字），结束（到期/提前）
    // 后由 1Hz 轮询表汇报；交付确认制：气泡真的交付出去了才排空，失败保持重试。
    m_quiet = new QuietService([this]() { return m_config.config().autoHideFullscreen; },
                               {}, this);
    m_quiet->setDeliverer([this](const QString &text) {
        // 4.4.196（旧版 report_quiet_summary）：汇报走提醒队列的 lifecycle 提醒
        // （穿透类、priority=3），不绕过队列直发气泡——否则设置页开着/挂起时会被
        // 静默丢弃且误报交付成功，还会盖掉正在展示的粘滞审批/提问气泡。
        return showAlert(quietSummaryAlertItem(text));
    });
    if (m_window != nullptr)
        m_window->setQuietService(m_quiet);

    // 全屏行为（M4-T27）：1Hz 探测前台全屏；自动隐藏 / 全屏穿透两开关都关时停表。
    m_fsTimer = new QTimer(this);
    m_fsTimer->setInterval(1000);
    connect(m_fsTimer, &QTimer::timeout, this, &AppController::onFullscreenTick);
    applyFullscreenConfig();

    // 主动播报与唤醒（M3c-1）：报时 / 节日提醒 / 每日一签 / 主动唤醒取件。
    m_proactive = new ProactiveScheduler(this);
    m_proactive->setVoiceChannel(m_voice);
    m_proactive->setTaggedBubbleHandler(
        [this](const QString &text, int durationMs, const QString &source) {
            showBubbleOrNotify(text, durationMs,
                               source.isEmpty() ? QStringLiteral("鲸鱼娘 · 提醒") : source);
        });
    // 免打扰门（M4-T18）：报时/节日提醒属普通提醒——被拦则进暂存并吞掉本次呈现。
    m_proactive->setQuietDeferHandler([this](const QString &text) {
        if (m_quiet != nullptr && m_quiet->blocked()) {
            m_quiet->remember(text);
            return true;
        }
        return false;
    });
    m_proactive->setConfig(m_config.config());
    connect(m_proactive, &ProactiveScheduler::divinationStateChanged, this,
            [this](const QJsonObject &state) {
                m_config.config().divinationState = state;
                if (!m_config.save())
                    qWarning().noquote() << "保存抽签状态失败：" << m_config.lastError();
            });
    connect(m_proactive, &ProactiveScheduler::claimRequested, this, [this]() {
        if (m_dsh == nullptr || !m_dsh->enabled()) {
            m_proactive->onProactiveClaim(true, false, {}, QString());
            return;
        }
        if (!m_dsh->claimProactive())
            m_proactive->onProactiveClaim(false, false, {},
                                          QStringLiteral("取件请求未发出（客户端忙）"));
    });
    connect(m_dsh, &DshClient::proactiveClaimed, m_proactive,
            &ProactiveScheduler::onProactiveClaim);
    connect(m_proactive, &ProactiveScheduler::proactiveItemsArrived, this,
            &AppController::onProactiveItems);
    connect(m_window, &PetWindow::chimeNowRequested, m_proactive,
            &ProactiveScheduler::sayChimeNow);
    connect(m_window, &PetWindow::festivalNowRequested, m_proactive,
            &ProactiveScheduler::remindFestivalNow);
    // 节日动画（M4-T30，旧键 festival_reminder_animation）：提醒触发时按节日名匹配播放。
    connect(m_proactive, &ProactiveScheduler::festivalAnimationRequested, this,
            [this](const QString &festivalName, bool birthday) {
                if (m_window != nullptr)
                    m_window->playFestivalAnimation(festivalName, birthday);
            });
    connect(m_window, &PetWindow::divinationDrawRequested, m_proactive,
            &ProactiveScheduler::drawDivinationNow);
    // 趣图彩蛋（M4-T10-3）：右键「来点趣图」→「厉害了我的鲸」弹窗。
    connect(m_window, &PetWindow::funImagesRequested, this, &AppController::openFunImages);
    connect(m_window, &PetWindow::weatherNowRequested, this, &AppController::showWeatherNow);
    connect(m_window, &PetWindow::weatherCityRequested, this,
            &AppController::onWeatherCityCommand);
    connect(m_window, &PetWindow::todoPanelRequested, this, &AppController::openTodoPanel);
    connect(m_window, &PetWindow::quietModeStartRequested, this, &AppController::onQuietStart);
    connect(m_window, &PetWindow::quietModeEndRequested, this, &AppController::onQuietEnd);
    // 系统工具「回收内存」（M4-T19，旧版 memory_trim.py）：后台线程收拾其它进程
    // 工作集，完成后气泡汇报 6000ms（点击路径立刻返回，不卡菜单）。
    m_memTrim = new MemoryTrimService(this);
    connect(m_memTrim, &MemoryTrimService::reportReady, this,
            [this](const QString &text) { showBubbleFor(text, 6000); });
    connect(m_window, &PetWindow::memoryTrimRequested, this, [this]() {
        if (m_memTrim == nullptr)
            return;
        const Config &cfg = m_config.config();
        m_memTrim->trigger(cfg.memMinSizeMb, cfg.memSkipForeground);
    });

    // live 桌宠半表达侧（M4-T10-6）：三窗轮询 + 仲裁 + 呈现。呈现 = 头顶气泡
    // （来源徽标 subtitle + 分源配色 accent，4.4.194 对齐 D67/D69；聊天窗不动）+ 朗读投喂
    // （speak 门）；轮询即在线心跳。
    m_liveRelay = new LiveRelay(m_dsh, this);
    m_liveRelay->onReply = [this](const LiveReplyEvent &event) {
        if (m_window != nullptr)
            m_window->showBubbleNotice(event.text, false, 8000, false, event.sourceLabel,
                                       event.accent);
        if (event.speak && m_replyReader != nullptr)
            m_replyReader->feed(event.text, event.sessionId, event.entry, event.entry,
                                event.priority);
        qInfo().noquote() << QStringLiteral("live 回复（%1）：%2")
                                 .arg(event.sourceLabel, event.text.left(60));
    };
    // live 轮询双闸（M4-T38）：live 模块激活 ∧ DSH 启用（旧版 `_live_relay_wanted`）；
    // 设置保存后由 applySettings 随配置收敛。
    if (featureactivation::liveRelayWanted(m_config.config().dshEnabled))
        m_liveRelay->start();

    // Agent 联动（M4-T22）：DSH 桥事件 / 自定义 Agent 本地事件文件 → 统一状态 → 气泡。    // 默认全关（旧版 agent_link 全 False）；配置里开了 dsh 或自定义 Agent 才实际 tail。
    m_agentMonitor = new agentlink::AgentEventMonitor(m_paths.dataDir, this);
    connect(m_agentMonitor, &agentlink::AgentEventMonitor::stateChanged, this,
            &AppController::onAgentStateChanged);
    connect(m_agentMonitor, &agentlink::AgentEventMonitor::recordObserved, this,
            &AppController::onAgentRecordObserved);
    connect(m_agentMonitor, &agentlink::AgentEventMonitor::userMessageObserved, this,
            &AppController::onAgentUserMessage);
    connect(m_agentMonitor, &agentlink::AgentEventMonitor::dshOnlineChanged, this,
            &AppController::onDshOnlineChanged);
    connect(m_window, &PetWindow::alertButtonClicked, this,
            &AppController::onAlertButtonClicked);
    connect(m_window, &PetWindow::bubbleHidden, this, [this]() {
        if (m_activeAlertId.isEmpty())
            return;
        m_activeAlertId.clear();
        m_alertDismissTimer.stop();
        m_alertQueue.dismissCurrent();
        pumpAlerts();
    });
    m_alertDismissTimer.setSingleShot(true);
    connect(&m_alertDismissTimer, &QTimer::timeout, this, [this]() {
        if (!m_activeAlertId.isEmpty())
            resolveAlert(m_activeAlertId);
    });
    m_completionTimer.setInterval(100);
    connect(&m_completionTimer, &QTimer::timeout, this,
            &AppController::onAgentCompletionTick);
    m_dshProbeTimer.setSingleShot(true);
    m_dshProbeTimer.setInterval(5000);
    connect(&m_dshProbeTimer, &QTimer::timeout, this,
            &AppController::probeDshOnline);
    applyAgentLinkConfig();

    // DSH 桥接 link 自检（M4-T57，旧版 schedule_link_refresh_check）：
    // 仅在已开启联动且 link 陈旧（换构建目录/插件版本更新）时后台刷新，绝不新建安装。
    if (agentlink::agentLinkFlag(m_config.config().agentLink, QStringLiteral("dsh"))) {
        QPointer<AppController> self = this;
        const QString pluginDir = dshbridge::bundledPluginDir(executableDir());
        const QString home = dshbridge::dshHome();
        const QString pnpmBin = m_config.config().pnpmBin;
        QThreadPool::globalInstance()->start([self, pluginDir, home, pnpmBin]() {
            const QStringList refreshed =
                dshbridge::refreshStaleLinks(pluginDir, home, pnpmBin);
            if (!refreshed.isEmpty())
                QMetaObject::invokeMethod(qApp, [self, refreshed]() {
                    if (self != nullptr)
                        qInfo().noquote() << "DSH 桥接 link 已刷新："
                                          << refreshed.join(QStringLiteral("、"));
                });
        });
    }

    // 自动更新（M4-T10-8 / M4-T41）：托盘手动检查入口 + 设置「在线更新」页
    // （检查更新 / 下载并安装 / 打开下载页 / 进度条）；启动 15s 后开关开着才自动查。
    m_updater = new Updater(this);
    connect(m_updater, &Updater::updateChecked, this,
            [this](bool ok, bool newer, const QString &message, const ReleaseInfo &info) {
                if (!ok) {
                    systemNotify(QStringLiteral("鲸鱼娘 · 检查更新"), message);
                    if (m_settings != nullptr)
                        m_settings->setUpdateResult(false, false, message, QString(), false, true);
                    return;
                }
                if (newer) {
                    if (m_pendingRelease != nullptr)
                        delete m_pendingRelease;
                    m_pendingRelease = new ReleaseInfo(info);
                    syncUpdatePageFromPendingRelease();
                    systemNotify(QStringLiteral("鲸鱼娘 · 检查更新"),
                                 QStringLiteral("发现新版本 %1，点击这里打开下载页。")
                                     .arg(info.tag),
                                 [this]() {
                                     if (m_updater == nullptr)
                                         return;
                                     if (m_pendingRelease != nullptr)
                                         m_updater->openDownloadPage(*m_pendingRelease);
                                     else
                                         m_updater->openDownloadPage();
                                 },
                                 10000);
                } else {
                    showBubble(message);
                    if (m_settings != nullptr)
                        m_settings->setUpdateResult(true, false, message,
                                                    QStringLiteral("当前没有可用更新。"), false,
                                                    true);
                }
            });
    connect(m_updater, &Updater::checkStarted, this, [this]() {
        if (m_settings != nullptr && m_updater != nullptr && !m_updater->isDownloading())
            m_settings->setUpdateChecking(true);
    });
    // 文件解读心跳（M4-T43，旧版 FileInterpretController._heartbeat）：按配置的
    // 5–120s 间隔冒泡汇报「已读字数 / 已耗时」，流结束/失败时停表。
    m_fileInterpretHeartbeat = new QTimer(this);
    connect(m_fileInterpretHeartbeat, &QTimer::timeout, this, [this]() {
        if (!m_fileInterpretActive || m_window == nullptr)
            return;
        const int elapsed = int(m_fileInterpretElapsed.elapsed() / 1000);
        showBubbleFor(QStringLiteral("正在解读《%1》…（已读 %2 字 / %3 秒）")
                          .arg(m_fileInterpretTitle)
                          .arg(m_fileInterpretChars)
                          .arg(elapsed),
                      3500);  // 旧版 _PROGRESS_BUBBLE_MS
    });
    connect(m_updater, &Updater::downloadProgress, this,
            [this](qint64 received, qint64 total) {
                if (m_settings != nullptr)
                    m_settings->setUpdateProgress(received, total);
            });
    connect(m_updater, &Updater::checkFailed, this, [this](const QString &message) {
        qWarning().noquote() << "更新失败：" << message;
        if (m_settings != nullptr)
            m_settings->setUpdateFailed(message);
        if (m_settings == nullptr || !m_settings->isVisible())
            systemNotify(QStringLiteral("鲸鱼娘 · 更新失败"), message);
    });
    connect(m_updater, &Updater::installReady, this, [this](const QString &path) {
        qInfo().noquote() << "更新安装包已启动：" << path << "；桌宠即将退出";
        if (m_settings != nullptr)
            m_settings->setUpdateInstalling();
        QCoreApplication::quit();
    });
    QTimer::singleShot(15000, this, [this]() {
        if (m_updater != nullptr && m_config.config().autoUpdateEnabled)
            m_updater->checkForUpdate();
    });
    // 台词语音预缓存（M4-T33）：启动后延时补一次，避免与开机动画/网络初始化抢资源。
    QTimer::singleShot(9000, this, [this]() { startSelfTalkPrecache(QStringLiteral("启动时")); });
    // 识屏（M3c-2）：本地 OCR 服务 + 右键「看看屏幕 / 截图提问」入口。
    m_weather = new WeatherService(weather::HttpGetter(), this);
    connect(m_weather, &WeatherService::weatherReady, this,
            [this](bool ok, const QString &text) {
                if (text.isEmpty())
                    return;
                showBubbleFor(text, ok ? 8000 : 12000);
                if (ok)
                    qInfo().noquote() << "天气气泡：" << text;
                else
                    qWarning().noquote() << "天气气泡（失败）：" << text;
            });
    connect(m_weather, &WeatherService::citySearchReady, this,
            &AppController::onWeatherCitySearchReady);
    // 待办提醒（M4-T12c）：30s tick 推进触发（旧版 TICK_INTERVAL_MS=30000）；
    // 启动即推进一次（登录自启场景宽限窗内的提醒不必等首个 tick）。
    m_todoItems = todo::TodoStore(todo::todoItemsPath(m_paths.dataDir)).load();
    // 会话置顶（M4-T67）：只读本地 chat-session-pins.json，刷新 DSH 投影后仍置顶优先。
    m_sessionPins = chattpins::load(m_paths.dataDir);
    m_todoTimer = new QTimer(this);
    m_todoTimer->setInterval(30 * 1000);
    connect(m_todoTimer, &QTimer::timeout, this, &AppController::onTodoTick);
    m_todoTimer->start();
    onTodoTick();
    // 开机自启自检（M4-T77，旧版 app.py::_check_autostart_wanted）：
    // 曾开过自启但被系统/安全软件清掉时，启动 3.5s 冒一条明确提示。
    QTimer::singleShot(3500, this, [this]() {
        if (m_config.config().autostartWanted && !AutoStart::isEnabled())
            showBubbleFor(QStringLiteral("检测到开机自启已被系统或安全软件关闭，可在设置中重新启用。"),
                          7000);
    });
    m_ocr = new OcrService(this);
    connect(m_ocr, &OcrService::recognized, this, &AppController::onOcrRecognized);
    // 截图翻译（M4-T20）：官方翻译 API 异步引擎（语言行重翻也走它）。
    m_translate = new TranslateService(this);
    connect(m_translate, &TranslateService::finished, this, &AppController::onTranslateFinished);
    // 主动识屏（M4-T12d）：8s 心跳观察器（守卫回调现场查询；core 层不依赖 ui）。
    m_screenWatcher = new ProactiveWatcher(
        ProactiveWatcher::Callbacks{
            [this]() { return m_window != nullptr && m_window->isVisible(); },
            [this]() { return m_window != nullptr && m_window->mode() != PetWindow::Mode::Idle; },
            [this]() { return m_window != nullptr && m_window->effectiveMouseThrough(); },
            [this]() { return m_config.config().dshEnabled && m_config.config().chatEnabled; },
            // G2.5 联动去重（M4-T40）：前台窗口所属 Agent 联动开启且正忙 → 识屏跳过。
            [this](const QString &processName, const QString &title) {
                return agentlink::busyAgentOwnsProcess(m_config.config().agentLink,
                                                       m_agentLastState, processName, title);
            },
        },
        m_paths.dataDir, this);
    connect(m_screenWatcher, &ProactiveWatcher::preCueRequested, this, [this]() {
        // 先兆提示：占住气泡位防自言自语顶掉（旧版 hold_bubble(30s) 口径，
        // 回复/中止时 releaseBubbleHold）；先兆是桌宠自身动作的即时反馈，
        // 刻意不被免打扰拦（旧版口径）。
        if (!featureactivation::isActive(QStringLiteral("proactive")))
            return;
        if (m_window != nullptr)
            m_window->showBubbleNotice(QStringLiteral("让我看看……"), true);
        qInfo().noquote() << "主动识屏：触发先兆";
    });
    connect(m_screenWatcher, &ProactiveWatcher::lookTriggered, this,
            &AppController::onProactiveLook);
    connect(m_screenWatcher, &ProactiveWatcher::dshMissingNotice, this,
            &AppController::onProactiveDshMissing);
    // 主动识屏模块未激活（M4-T38）：不启动 8s 心跳（旧版构造前挡同口径）。
    applyProactiveScreenConfig(m_config.config());
    // 右键菜单直连开关/入口（M4-T11R：菜单树对齐旧版 modern-default-v1）。
    // 台词朗读（M4-T11R3，旧 self_talk_speak_enabled 口径）：点击/自动自言自语
    // 弹台词时同步朗读（复用回复朗读通道，respect_quiet 语义由该通道自持）。
    connect(m_window, &PetWindow::selfTalkShown, this, [this](const QString &text) {
        if (!m_config.config().selfTalkSpeakEnabled || m_replyReader == nullptr ||
            text.trimmed().isEmpty())
            return;
        m_replyReader->speakNow(text, QString(), QStringLiteral("pet-ai"));
    });
    // 点击台词朗读（4.4.195，旧版 show_click_self_talk → speak_click_self_talk →
    // begin_click_interaction(speech_pending=True)）：语音真正排上队才暂停气泡倒计时
    // 并锁点击互动；念完/失败/被停后由 m_clickSpeechWatch 放行。不朗读时仍由点击
    // 回应门禁守到气泡消失（旧版 speech_pending=False 口径）。
    connect(m_window, &PetWindow::clickSelfTalkShown, this, [this](const QString &text) {
        if (!m_config.config().selfTalkSpeakEnabled || m_replyReader == nullptr ||
            m_window == nullptr || text.trimmed().isEmpty())
            return;
        if (!m_replyReader->speakNow(text, QString(), QStringLiteral("pet-ai")))
            return;
        const bool speechPending = m_replyReader->pending() > 0
                                   || (m_voice != nullptr && m_voice->isBusy());
        if (!speechPending)
            return;
        m_window->beginClickSelfTalkSpeech(text);
        m_clickSpeechWatch.start();
    });
    connect(m_window, &PetWindow::configToggled, this, &AppController::onConfigToggled);
    connect(m_window, &PetWindow::characterSwitchRequested, this,
            &AppController::onCharacterSwitch);
    connect(m_window, &PetWindow::characterRenameRequested, this,
            &AppController::renameCurrentCharacter);
    connect(m_window, &PetWindow::checkUpdateRequested, this, [this]() {
        if (m_updater != nullptr)
            m_updater->checkForUpdate();
    });
    connect(m_window, &PetWindow::githubProjectRequested, this, []() {
        QDesktopServices::openUrl(
            QUrl(QStringLiteral("https://github.com/PangBai-x/dsh-pet-indesktop")));
    });
    connect(m_window, &PetWindow::deepseekWebRequested, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://chat.deepseek.com/")));
    });
    // 右键「播放速率 / 大小」子菜单（M4-T23）：改配置 → 落盘 → 全链回放。
    connect(m_window, &PetWindow::playbackSpeedChangeRequested, this,
            [this](double speed) {
                Config next = m_config.config();
                next.playbackSpeed = qBound(0.1, speed, 8.0);
                m_config.config() = next;
                if (!m_config.save())
                    qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
                applySettings(next);
            });
    connect(m_window, &PetWindow::scaleChangeRequested, this, [this](double scale) {
        Config next = m_config.config();
        next.scale = qBound(0.1, scale, 4.0);
        m_config.config() = next;
        if (!m_config.save())
            qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
        applySettings(next);
    });
    // 右键「Agent 联动」子菜单（M4-T24，旧版 toggle_agent_link）：写 agent_link 配置 →
    // 落盘 → 全链回放（applyAgentLinkConfig 重装监视器）；开启时冒泡提示。
    connect(m_window, &PetWindow::agentLinkToggleRequested, this,
            [this](const QString &key, bool on) {
                if (key.trimmed().isEmpty())
                    return;
                // Claude Code hooks 写在用户外部配置 ~/.claude/settings.json，必须先弹窗授权。
                if (key == QLatin1String("claude")) {
                    if (on) {
                        const auto answer = QMessageBox::question(
                            m_window, QStringLiteral("开启 Claude Code 联动"),
                            QStringLiteral("开启联动需要在 ~/.claude/settings.json 中配置事件 hooks，\n"
                                           "用于在 Agent 干活时同步通知桌宠播放对应动作。\n\n"
                                           "是否允许注入 hooks 配置？（关闭联动时会自动移除）"));
                        if (answer != QMessageBox::Yes) {
                            applySettings(m_config.config());  // 回滚菜单勾选态
                            return;
                        }
                        if (!agentlink::ClaudeHooks::installHooks(
                                agentlink::BuiltinAgentMonitors::eventsDirFor(m_paths.dataDir))) {
                            QMessageBox::warning(
                                m_window, QStringLiteral("开启 Claude Code 联动"),
                                QStringLiteral("hooks 配置写入失败，联动未开启。"));
                            applySettings(m_config.config());
                            return;
                        }
                    } else if (!agentlink::ClaudeHooks::uninstallHooks()) {
                        qWarning().noquote() << "Claude hooks 卸载未完全成功";
                    }
                }
                // DSH 联动需一键安装/卸载桥接插件，走统一授权 + 后台流程（M4-T57）。
                if (key == QLatin1String("dsh")) {
                    onDshBridgeToggle(on);
                    return;
                }
                QJsonObject link = m_config.config().agentLink;
                link.insert(key, on);
                Config next = m_config.config();
                next.agentLink = agentlink::cleanAgentLink(link);
                m_config.config() = next;
                if (!m_config.save())
                    qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
                applySettings(next);
                if (!on)
                    return;
                bool wired = key == QLatin1String("dsh") || key == QLatin1String("claude")
                             || key == QLatin1String("cursor") || key == QLatin1String("opencode");
                if (!wired) {
                    for (const agentlink::CustomAgent &agent :
                         agentlink::customAgents(next.agentLink)) {
                        if (agent.key == key) {
                            wired = true;
                            break;
                        }
                    }
                }
                const QString upper = key.toUpper();
                if (wired)
                    showBubbleFor(QStringLiteral("已开启 %1 状态联动监听～").arg(upper), 4000);
                else
                    showBubbleFor(
                        QStringLiteral("已开启 %1 状态联动（暂只接内置 Agent 与自定义通道）")
                            .arg(upper),
                        4000);
            });
    connect(m_window, &PetWindow::lookScreenRequested, this, &AppController::lookAtScreen);
    connect(m_window, &PetWindow::screenCaptureRequested, this,
            &AppController::screenCaptureAsk);
    connect(m_window, &PetWindow::clickReactionStarted, this, [this](const QString &) {
        if (m_proactive != nullptr)
            m_proactive->hintOnInteraction();
        // 点击桌宠把已打开的趣图卡片唤回前台（旧版 on_restore_fun_windows）。
        if (m_funWindows != nullptr)
            m_funWindows->restoreAll();
    });
    m_proactive->setClaimEnabled(m_config.config().dshEnabled && m_config.config().chatEnabled);
    m_proactive->start();

    // 全局热键 + 语音输入（M3b）：Raw Input 主通道 + 旧通道回退；录音 60 秒上限。
    m_audioIn = new AudioIn(this);
    m_recordTimer = new QTimer(this);
    m_recordTimer->setSingleShot(true);
    connect(m_recordTimer, &QTimer::timeout, this, &AppController::onRecordLimit);
    m_hotkeys = new RawInputHotkeys(this);
    connect(m_hotkeys, &RawInputHotkeys::activated, this, &AppController::onHotkeyActivated);
    applyHotkeys();

    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_proactive != nullptr)
            m_proactive->stop();
        if (m_ocr != nullptr)
            m_ocr->shutdown();
            if (m_todoTimer != nullptr)
                m_todoTimer->stop();
        if (m_recording) {
            m_recordTimer->stop();
            m_audioIn->cancel();
            m_recording = false;
        }
        if (m_replyReader != nullptr)
            m_replyReader->stop();
        m_clickSpeechWatch.stop();
        if (m_edgeTts != nullptr)
            m_edgeTts->cancel();
        m_voiceFallbackDone = nullptr;
        m_alertQueue.clearByType(QStringLiteral("file_interpret"));
        if (m_voice != nullptr)
            m_voice->stop();
    });

    setupTray();
    qInfo().noquote() << "主窗已显示 pos="
                      << QStringLiteral("%1,%2").arg(m_window->x()).arg(m_window->y())
                      << "| 托盘=" << (m_tray != nullptr ? "可用" : "不可用（无托盘环境）")
                      << "| DSH 对话窗就绪";
    return true;
}

bool AppController::trayAvailable() const {
    return m_tray != nullptr;
}

void AppController::setupTray() {
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        qInfo() << "系统托盘不可用，仅显示主窗";
        return;
    }
    auto *tray = new QSystemTrayIcon(m_window->trayIcon(), this);
    tray->setToolTip(QStringLiteral("鲸鱼娘 · C++ 重构版"));

    auto *menu = new QMenu;
    // 托盘菜单（M4-T42，对齐旧版 app.py::_build_tray）：显示隐藏 / 快捷入口 /
    // 桌宠设置 / 切换角色子菜单 / 鼠标穿透 / 全屏自动隐藏 / 开机自启 / 打开 DSH
    // 界面 / 检查更新 / 回到右下角 / 退出；勾选态在 aboutToShow 前同步（旧版
    // sync_tray_checks 口径）。C++ 版额外的功能快捷入口保留不回退。
    menu->setAttribute(Qt::WA_TranslucentBackground, true);
    menu->setWindowFlags(menu->windowFlags() | Qt::NoDropShadowWindowHint);
    menu->setStyleSheet(uitheme::menuStyleSheet(
        currentTheme(), m_config.config().menuAppearance,
        QGuiApplication::palette().color(QPalette::Window).lightness() < 128));
    menu->setFont(uitheme::menuFont(m_config.config().menuAppearance));
    QAction *chatAct = menu->addAction(QStringLiteral("AI 对话"));
    QAction *quickChatAct = menu->addAction(QStringLiteral("快速对话（气泡）"));
    m_chatAct = chatAct;
    m_quickChatAct = quickChatAct;
    QAction *toggleAct = menu->addAction(QStringLiteral("显示 / 隐藏"));
    menu->addSeparator();
    QAction *lookAct = menu->addAction(QStringLiteral("看看屏幕"));
    QAction *shotAct = menu->addAction(QStringLiteral("截图提问"));
    QAction *chimeAct = menu->addAction(QStringLiteral("立即报时"));
    QAction *festivalAct = menu->addAction(QStringLiteral("今日节日"));
    QAction *divinationAct = menu->addAction(QStringLiteral("抽支签"));
    QAction *weatherAct = menu->addAction(QStringLiteral("查看天气"));
    QAction *todoAct = menu->addAction(QStringLiteral("待办提醒"));
    menu->addSeparator();
    QAction *settingsAct = menu->addAction(QStringLiteral("桌宠设置"));
    QMenu *charMenu = menu->addMenu(QStringLiteral("切换角色"));
    charMenu->setFont(menu->font());
    QList<QPair<QString, QAction *>> charActions;
    // M4-T93：内置 / 用户目录 / 旧版数据目录下的全部可用角色（统一发现口径）。
    const QStringList characterIds = CharacterLibrary::discoverCharacterIds(
        m_paths.assetsDir, m_paths.dataDir, m_legacyCharacterRoots);
    // B10：与旧版 config.character_display_name 同口径——用户别名 > manifest name > cid；
    // aboutToShow 时按最新别名/清单重刷文字（4.4.73 老 bug：改名后托盘不刷新）。
    auto displayFor = [this](const QString &cid) {
        const QString fallback = CharacterLibrary::manifestDisplayName(
            m_paths.assetsDir, m_paths.dataDir, cid, m_legacyCharacterRoots);
        return charalias::displayName(cid, fallback.isEmpty() ? cid : fallback,
                                      m_config.config().characterAliases);
    };
    if (characterIds.isEmpty()) {
        QAction *empty = charMenu->addAction(QStringLiteral("（没有可用角色）"));
        empty->setEnabled(false);
    }
    for (const QString &cid : characterIds) {
        QAction *item = charMenu->addAction(displayFor(cid));
        item->setCheckable(true);
        item->setChecked(cid == CharacterLibrary::canonicalId(m_config.config().character));
        charActions.append({cid, item});
    }
    QAction *mouseThroughAct = menu->addAction(QStringLiteral("鼠标穿透"));
    mouseThroughAct->setCheckable(true);
    mouseThroughAct->setChecked(m_config.config().mouseThrough);
    QAction *autoHideAct = nullptr;
#ifdef Q_OS_WIN
    autoHideAct = menu->addAction(QStringLiteral("全屏时自动隐藏"));
    autoHideAct->setCheckable(true);
    autoHideAct->setChecked(m_config.config().autoHideFullscreen);
#endif
    menu->addSeparator();
    QAction *autostartAct = menu->addAction(QStringLiteral("开机自启"));
    autostartAct->setCheckable(true);
    autostartAct->setChecked(AutoStart::isEnabled());
    menu->addSeparator();
    QAction *openDshAct = menu->addAction(QStringLiteral("打开 DSH 界面"));
    QAction *deepseekWebAct = menu->addAction(QStringLiteral("打开网页版 DeepSeek"));
    m_openDshAct = openDshAct;
    m_deepseekWebAct = deepseekWebAct;
    QAction *updateAct = menu->addAction(QStringLiteral("检查更新"));
    QAction *cornerAct = menu->addAction(QStringLiteral("回到右下角"));
    menu->addSeparator();
    QAction *spawnAct = menu->addAction(QStringLiteral("生成 / 恢复桌宠"));
    QAction *closePetAct = menu->addAction(QStringLiteral("关闭这只桌宠"));
    m_spawnPetAct = spawnAct;
    m_closePetAct = closePetAct;
    menu->addSeparator();
    QAction *quitAct = menu->addAction(QStringLiteral("退出"));

    connect(chatAct, &QAction::triggered, this, &AppController::openChat);
    connect(quickChatAct, &QAction::triggered, this, &AppController::openQuickChat);
    connect(toggleAct, &QAction::triggered, this, &AppController::toggleWindow);
    connect(lookAct, &QAction::triggered, this, &AppController::lookAtScreen);
    connect(shotAct, &QAction::triggered, this, &AppController::screenCaptureAsk);
    connect(chimeAct, &QAction::triggered, this, [this]() {
        if (m_proactive != nullptr)
            m_proactive->sayChimeNow();
    });
    connect(festivalAct, &QAction::triggered, this, [this]() {
        if (m_proactive != nullptr)
            m_proactive->remindFestivalNow();
    });
    connect(divinationAct, &QAction::triggered, this, [this]() {
        if (m_proactive != nullptr)
            m_proactive->drawDivinationNow();
    });
    connect(weatherAct, &QAction::triggered, this, &AppController::showWeatherNow);
    connect(todoAct, &QAction::triggered, this, &AppController::openTodoPanel);
    connect(settingsAct, &QAction::triggered, this, &AppController::openSettings);
    for (const auto &entry : charActions) {
        connect(entry.second, &QAction::triggered, this,
                [this, cid = entry.first]() { onCharacterSwitch(cid); });
    }
    connect(mouseThroughAct, &QAction::triggered, this,
            [this](bool checked) { onConfigToggled(QStringLiteral("mouse_through"), checked); });
#ifdef Q_OS_WIN
    connect(autoHideAct, &QAction::triggered, this, [this](bool checked) {
        onConfigToggled(QStringLiteral("auto_hide_fullscreen"), checked);
    });
#endif
    connect(autostartAct, &QAction::triggered, this,
            [this](bool checked) { onConfigToggled(QStringLiteral("autostart"), checked); });
    connect(openDshAct, &QAction::triggered, this, [this]() {
        // D78：打开桌宠所连接的 DSH 地址，不拉起本机服务；未启用/空地址/打不开显式提示。
        const Config &cfg = m_config.config();
        if (!cfg.dshEnabled || cfg.dshBaseUrl.trimmed().isEmpty()) {
            showBubbleFor(QStringLiteral("DSH 未启用或地址为空，请先到「桌宠设置 → DSH 连接」配置。"),
                          6000);
            return;
        }
        QString url = cfg.dshBaseUrl.trimmed();
        if (!url.startsWith(QLatin1String("http://")) && !url.startsWith(QLatin1String("https://")))
            url.prepend(QStringLiteral("http://"));
        if (!QDesktopServices::openUrl(QUrl(url)))
            showBubbleFor(QStringLiteral("打不开浏览器：%1").arg(url), 6000);
    });
    connect(deepseekWebAct, &QAction::triggered, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://chat.deepseek.com/")));
    });
    connect(updateAct, &QAction::triggered, this, [this]() {
        if (m_updater != nullptr)
            m_updater->checkForUpdate();
    });
    connect(cornerAct, &QAction::triggered, this, [this]() {
        if (m_window == nullptr)
            return;
        m_window->resetToDefaultCorner();
        savePosition(m_window->framePos());
    });
    connect(spawnAct, &QAction::triggered, this, &AppController::spawnPet);
    connect(closePetAct, &QAction::triggered, this, &AppController::closePet);
    connect(quitAct, &QAction::triggered, qApp, &QCoreApplication::quit);
    syncPetTrayActions();
    // 弹出前同步勾选态（鼠标穿透/全屏隐藏/开机自启/当前角色），并收起头顶气泡；
    // 勾选态接线走 triggered，程序化 setChecked 不会触发副作用（旧版同口径）。
    connect(menu, &QMenu::aboutToShow, this,
            [this, mouseThroughAct, autoHideAct, autostartAct, charActions, displayFor]() {
                syncPetTrayActions();
                if (m_window != nullptr && m_window->bubble() != nullptr)
                    m_window->bubble()->dismiss();
                mouseThroughAct->setChecked(m_config.config().mouseThrough);
                if (autoHideAct != nullptr)
                    autoHideAct->setChecked(m_config.config().autoHideFullscreen);
                autostartAct->setChecked(AutoStart::isEnabled());
                const QString current =
                    CharacterLibrary::canonicalId(m_config.config().character);
                for (const auto &entry : charActions) {
                    entry.second->setText(displayFor(entry.first));
                    entry.second->setChecked(entry.first == current);
                }
            });
    // 勾选状态画在每行右侧（菜单 QSS 把原生勾选框压成了 1px；M4-T86）。
    menucheck::installRecursive(menu);
    connect(tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                // M4-T94：旧版只在双击托盘图标时切换显隐；单击（Trigger）不抢显隐
                // （此前 Trigger||DoubleClick 都切，单击托盘图标桌宠就忽隐忽现）。
                if (reason == QSystemTrayIcon::DoubleClick)
                    toggleWindow();
            });
    tray->setContextMenu(menu);
    tray->show();
    m_tray = tray;
}

void AppController::syncPetTrayActions() {
    if (m_spawnPetAct != nullptr)
        m_spawnPetAct->setEnabled(!m_petSpawned);
    if (m_closePetAct != nullptr)
        m_closePetAct->setEnabled(m_petSpawned);
    syncTrayChatActions();
}

void AppController::applyTrayChatVisibility(bool chatEnabled, QAction *chatAct,
                                            QAction *quickChatAct, QAction *openDshAct,
                                            QAction *deepseekWebAct) {
    // B11：与旧版 app.py::_build_tray 同口径——`chat.enabled` 关掉时托盘不提供
    // AI 对话 / 快速对话 / 打开 DSH 界面（点开必然失败的入口没有意义），
    // 改只留「打开网页版 DeepSeek」；配置在设置页改过也能随下次弹出即时收敛。
    if (chatAct != nullptr)
        chatAct->setVisible(chatEnabled);
    if (quickChatAct != nullptr)
        quickChatAct->setVisible(chatEnabled);
    if (openDshAct != nullptr)
        openDshAct->setVisible(chatEnabled);
    if (deepseekWebAct != nullptr)
        deepseekWebAct->setVisible(!chatEnabled);
}

void AppController::syncTrayChatActions() {
    applyTrayChatVisibility(m_config.config().chatEnabled, m_chatAct, m_quickChatAct,
                            m_openDshAct, m_deepseekWebAct);
}

bool AppController::showCorruptConfigRecovery(const QString &error) {
    QMessageBox box;
    box.setIcon(QMessageBox::Warning);
    box.setWindowTitle(QStringLiteral("桌宠配置恢复诊断"));
    box.setText(lifecycle::recoveryMessage(m_config.filePath(), error));
    QPushButton *resetBtn = box.addButton(QStringLiteral("备份并重新开始"),
                                          QMessageBox::AcceptRole);
    QPushButton *quitBtn = box.addButton(QStringLiteral("退出并保留原文件"),
                                         QMessageBox::RejectRole);
    box.setDefaultButton(quitBtn);  // 默认最保守：不改动原文件
    box.exec();
    return box.clickedButton() == resetBtn;
}

void AppController::spawnPet() {
    if (m_petSpawned) {
        if (m_window != nullptr) {
            m_window->show();
            m_window->raise();
        }
        return;
    }
    if (m_window == nullptr)
        return;
    Config cfg = m_config.config();
    const QString cid = CharacterLibrary::canonicalId(cfg.character);
    const QString existing = cfg.characterAliases.value(cid, QString());
    QString name = existing;
    if (existing.trimmed().isEmpty()) {
        bool ok = false;
        const QString input = QInputDialog::getText(
            nullptr, QStringLiteral("给桌宠起个名字"), QStringLiteral("给桌宠起个名字："),
            QLineEdit::Normal, QString(), &ok);
        name = lifecycle::resolvePetName(existing, input, ok);
        if (!ok)
            return;  // 取消：不写盘、不出宠
    }
    if (!name.isEmpty())
        charalias::setAlias(&cfg.characterAliases, cid, name);
    cfg.petActive = true;
    m_config.config() = cfg;
    if (!m_config.save())
        qWarning().noquote() << "桌宠活跃状态落盘失败：" << m_config.lastError();
    m_window->applyConfig(cfg);
    m_window->setMouseThrough(cfg.mouseThrough);
    m_petSpawned = true;
    m_window->setSuspended(false);
    m_window->show();
    m_window->raise();
    syncPetTrayActions();
    pumpAlerts();  // M4-T94：隐藏/挂起期间到达的提醒恢复显示后补投（旧版补投口径）
    qInfo().noquote() << "桌宠已生成：" << characterDisplayName();
}

void AppController::closePet() {
    if (!m_petSpawned)
        return;
    m_petSpawned = false;
    Config cfg = m_config.config();
    cfg.petActive = false;
    m_config.config() = cfg;
    if (!m_config.save())
        qWarning().noquote() << "桌宠关闭状态落盘失败：" << m_config.lastError();
    if (m_window != nullptr) {
        if (m_window->bubble() != nullptr)
            m_window->bubble()->hideQuietly();  // 静默收起：提醒队列保留，恢复显示补投
        m_window->setSuspended(true);
        m_window->hide();
    }
    syncPetTrayActions();
    qInfo() << "已关闭这只桌宠（应用仍在托盘，退出不会清除活跃状态）";
}

void AppController::toggleWindow() {
    if (m_window == nullptr || !m_petSpawned)
        return;
    if (m_window->isVisible()) {
        m_window->hide();
        if (m_tray != nullptr) {
            m_tray->showMessage(
                QStringLiteral("桌宠已隐藏"),
                QStringLiteral("点击托盘图标或 Dock 图标即可恢复。"),
                QSystemTrayIcon::Information, 4000);
        }
        qInfo() << "主窗隐藏（托盘/右键）";
    } else {
        m_window->show();
        m_window->raise();
        pumpAlerts();  // M4-T94：隐藏期间到达的提醒在重新显示时补投
        qInfo() << "主窗显示（托盘切换）";
    }
}

void AppController::savePosition(const QPoint &pos) {
    if (!m_awaitingScreenName.isEmpty())
        return;  // 临时落脚主屏，不覆盖保存的副屏坐标
    m_config.config().windowPos = pos;
    if (m_window != nullptr) {
        QScreen *screen = placement::screenForPoint(
            pos + QPoint(m_window->width() / 2, m_window->height() / 2));
        const placement::Placement saved = placement::capture(
            pos, m_window->contentRect().size(),
            screen != nullptr ? screen->availableGeometry() : QRect(),
            placement::screenNameFor(screen));
        m_config.config().screenName = saved.screenName;
        m_config.config().rx = saved.rx;
        m_config.config().ry = saved.ry;
    }
    if (!m_config.save()) {
        qWarning().noquote() << "保存窗口位置失败：" << m_config.lastError();
        return;
    }
    if (m_configWatcher != nullptr)
        m_configWatcher->setCurrentSignature(ConfigWatcher::fileSignature(m_config.filePath()));
    qInfo().noquote() << QStringLiteral("窗口位置已保存：%1,%2").arg(pos.x()).arg(pos.y());
}

void AppController::saveFacing(const QString &facing) {
    const QString normalized =
        facing == QLatin1String("right") ? QStringLiteral("right") : QStringLiteral("left");
    if (m_config.config().facing == normalized)
        return;
    m_config.config().facing = normalized;
    if (!m_config.save()) {
        qWarning().noquote() << "保存朝向失败：" << m_config.lastError();
        return;
    }
    qInfo().noquote() << "朝向已保存：" << normalized;
}

void AppController::openSettings() {
    if (m_settings != nullptr) {
        m_settings->showNormal();
        m_settings->raise();
        m_settings->activateWindow();
        return;
    }
    m_settings = new SettingsDialog(currentTheme(), m_paths.assetsDir,
                                    m_config.config(), m_paths.dataDir,
                                    m_legacyCharacterRoots);
    m_settings->setConfigFilePath(m_config.filePath());
    m_settings->setAttribute(Qt::WA_DeleteOnClose);
    if (m_window != nullptr)
        m_window->setBubbleSuppressed(true);  // 设置窗开着时暂停普通气泡（M4-T77）
    // M4-T91：保存走回调（落盘成功才关窗；失败留在窗口里给「继续编辑 / 放弃并关闭」）。
    m_settings->setSaveHandler(
        [this](const Config &cfg) { return applySettingsFromDialog(cfg); });
    connect(m_settings, &SettingsDialog::dshBridgeToggleRequested, this,
            &AppController::onDshBridgeToggle);
    // 重置/导入已由设置窗直接写盘（M4-T36）：重新加载并全链应用，避免控件旧值回写。
    connect(m_settings, &SettingsDialog::externalConfigReset, this,
            [this]() { m_resetPlacementPending = true; });
    connect(m_settings, &SettingsDialog::externalConfigWritten, this, [this]() {
        if (!m_config.load())
            qWarning().noquote() << "重置/导入后重新加载配置失败：" << m_config.lastError();
        applySettings(m_config.config());
    });
    // 节日设置「立即试听」（M4-T30）：按界面当前（未保存）节日配置演示一次。
    connect(m_settings, &SettingsDialog::festivalPreviewRequested, this,
            [this](const Config &preview) {
                if (m_proactive != nullptr)
                    m_proactive->previewFestival(preview);
            });
    // 报时「立即试听」（M4-T47）：按界面未保存的音色/语速/音调与报时音量试听一句，
    // 临时套 edge 参数到本地兜底，播报结束（或未进入播放）后恢复已保存配置。
    connect(m_settings, &SettingsDialog::divinationPreviewRequested, this,
            [this](const Config &preview) {
                if (m_proactive != nullptr)
                    m_proactive->previewDivination(preview);
            });
    connect(m_settings, &SettingsDialog::chimePreviewRequested, this,
            [this](const Config &preview) {
                if (m_proactive == nullptr)
                    return;
                const Config saved = m_config.config();
                if (m_edgeTts != nullptr) {
                    EdgeTtsOptions options;
                    options.voice = preview.edgeTtsVoice;
                    options.rate = preview.edgeTtsRate;
                    options.pitch = preview.edgeTtsPitch;
                    m_edgeTts->setOptions(options);
                    m_edgePreviewTemporary = true;
                }
                m_proactive->previewChime(preview);
                if ((m_voice == nullptr || !m_voice->isBusy()) && m_edgePreviewTemporary) {
                    m_edgePreviewTemporary = false;
                    if (m_edgeTts != nullptr) {
                        EdgeTtsOptions restore;
                        restore.voice = saved.edgeTtsVoice;
                        restore.rate = saved.edgeTtsRate;
                        restore.pitch = saved.edgeTtsPitch;
                        m_edgeTts->setOptions(restore);
                    }
                }
            });
    // 更新页操作（M4-T41，旧版 UpdatePage）：检查更新 / 下载并安装 / 打开下载页。
    connect(m_settings, &SettingsDialog::updateCheckRequested, this, [this]() {
        if (m_updater == nullptr)
            return;
        m_updater->checkForUpdate();
    });
    connect(m_settings, &SettingsDialog::updateInstallRequested, this, [this]() {
        if (m_updater == nullptr || m_pendingRelease == nullptr) {
            if (m_settings != nullptr)
                m_settings->setUpdateFailed(
                    QStringLiteral("还没有检查到可安装的新版本，请先检查更新。"));
            return;
        }
        m_settings->setUpdateDownloading();
        m_updater->downloadAndInstall(*m_pendingRelease);
    });
    connect(m_settings, &SettingsDialog::updateOpenDownloadPageRequested, this, [this]() {
        if (m_updater == nullptr)
            return;
        if (m_pendingRelease != nullptr)
            m_updater->openDownloadPage(*m_pendingRelease);
        else
            m_updater->openDownloadPage();
    });
    // 在线角色包安装/激活（M4-T46）：提示重启生效，并让主窗启动期崩溃恢复。
    connect(m_settings, &SettingsDialog::packsChanged, this, [this]() {
        showBubbleFor(QStringLiteral("角色包已安装或已选择，重启鲸鱼娘后生效～"), 3600);
    });
    syncUpdatePageFromPendingRelease();
    connect(m_settings, &QObject::destroyed, this, [this]() {
        m_settings = nullptr;
        restoreAfterSuppression();  // 抑制解除后恢复粘滞/排队提醒（旧版 restore_after_suppression）
    });
    m_settings->show();
    m_settings->raise();
    m_settings->activateWindow();
}

void AppController::syncUpdatePageFromPendingRelease() {
    if (m_settings == nullptr)
        return;
    if (m_updater != nullptr && m_updater->isDownloading()) {
        m_settings->setUpdateDownloading();
        return;
    }
    if (m_updater != nullptr && m_updater->isChecking()) {
        m_settings->setUpdateChecking(true);
        return;
    }
    if (m_pendingRelease == nullptr)
        return;
    const ReleaseInfo &info = *m_pendingRelease;
    const bool installable = info.installable();
    QString status;
    if (!info.hasAsset()) {
        status = QStringLiteral("发现新版本 %1，但发布里没有 Windows 安装包，请打开下载页。")
                     .arg(info.tag);
    } else if (!installable) {
        status = QStringLiteral("发现新版本 %1，但安装包缺少完整性校验信息，请打开下载页手动更新。")
                     .arg(info.tag);
    } else {
        status = QStringLiteral("发现新版本 %1，下载后会自动关闭并重启安装。").arg(info.tag);
    }
    m_settings->setUpdateResult(true, true, status, info.notes, installable, true);
}

void AppController::refreshChatConnection() {
    const Config &cfg = m_config.config();
    const bool enabled = cfg.dshEnabled && cfg.chatEnabled;
    const QString tokenHash = QCryptographicHash::hash(cfg.dshToken.toUtf8(),
                                                       QCryptographicHash::Sha1)
                                  .toHex()
                                  .left(16);
    const QString key = QStringLiteral("%1|%2|%3|%4")
                            .arg(enabled ? 1 : 0)
                            .arg(cfg.dshBaseUrl, cfg.dshEntry, tokenHash);
    const QString previousKey = m_chatConnectionKey;
    m_chatConnectionKey = key;
    if (m_chat == nullptr)
        return;
    m_chat->setConnectionState(enabled, cfg.dshBaseUrl, cfg.dshEntry);
    if (previousKey.isEmpty() || previousKey == key)
        return;
    // 旧版 refresh_settings：连接/入口变更时作废旧会话视图并重新对齐（不能继续显示旧地址的对话）。
    if (m_dsh != nullptr && m_dsh->isStreaming() && !m_replyFromQuickChat &&
        !m_replyFromVision && !m_screenAskReply) {
        m_dsh->cancelStream();
    }
    if (!enabled) {
        m_chat->clearSessionContext();
        m_chat->clearTranscript();
        m_chat->setProjectedSessions({}, QStringLiteral("DSH 未启用或 AI 对话已关闭"));
        return;
    }
    if (m_dsh == nullptr || m_dsh->isBusy())
        return;
    m_dsh->setConnection(dshConnection());
    m_chat->switchSession(cfg.dshEntry);
    m_pendingHistoryEntry = cfg.dshEntry;
    m_pendingHistoryKey =
        (m_chat->activeEntry() == cfg.dshEntry) ? m_chat->activeSession() : QString();
    m_resyncChatEntry = cfg.dshEntry;
    m_resyncChatAfterResolve = true;
    if (!m_dsh->refreshSession(cfg.dshEntry) && m_resyncChatAfterResolve) {
        m_resyncChatAfterResolve = false;
        m_dsh->fetchHistory(cfg.dshEntry);
        m_dsh->fetchPetOverview();
    }
}

// ── 对话窗的生老病死（M4-T89：旧版 pet/chat/lifecycle 关闭即销毁 + app.open_chat 按需重建）──
//
// 窗不再常驻：首次要用才建（ensureChatWindow），收起后由 m_chatHost 在空闲时销毁。
// 控制器自己留着的账（会话清单 / 钉选 / 在飞回合 / 历史缓存）不随窗走；窗只是视图，
// 重建时由 applyChatWindowState() 把这些账重新套上去。

ChatWindow *AppController::ensureChatWindow() {
    if (m_chat != nullptr)
        return m_chat;
    if (m_chatHost == nullptr)
        return nullptr;
    auto *window = qobject_cast<ChatWindow *>(m_chatHost->ensure());
    if (window == nullptr)
        return nullptr;
    m_chat = window;  // QPointer：窗被销毁时自动变空
    wireChatWindow(window);
    applyChatWindowState();
    return window;
}

void AppController::applyChatWindowState() {
    if (m_chat == nullptr)
        return;
    const Config &cfg = m_config.config();
    m_chat->setWindowPinned(cfg.chatAlwaysOnTop);
    m_chat->setFollowPet(cfg.chatFollowPet);
    // D97：每条助手气泡的「朗读这条 / 再点停止」与一键复制原文。
    m_chat->setSpeakAvailable(true);
    applyChatAppearance();  // 主题 / 窗口风格 / 背景
    refreshChatConnection();
    applyPetSessions();  // 钉选 + 上次拉到的会话投影
}

void AppController::applyPetSessions() {
    if (m_chat == nullptr)
        return;
    m_chat->setPinnedSessions(m_sessionPins);
    if (m_petSessions.isEmpty())
        return;  // 还没拉到总览：保持窗刚建时的样子，等总览回来再套
    QList<ProjectedSession> sessions;
    for (const PetSessionRow &row : m_petSessions) {
        ProjectedSession item;
        item.entry = row.entry;
        item.sessionId = row.sessionId;
        item.title = row.title;
        item.slotName = row.slotName;
        sessions.append(item);
    }
    m_chat->setProjectedSessions(sessions);
}

void AppController::setChatBusy(bool busy) {
    if (m_chat != nullptr)
        m_chat->setBusy(busy);
    // 回合结束：关过窗的等的就是这一刻（在飞期间不销毁）→ 排一轮销毁。
    if (!busy && m_chatHost != nullptr)
        m_chatHost->releaseIfIdle();
}

bool AppController::chatIsActiveWindow() const {
    // 没有窗 = 对话窗不在前台（通知 / 气泡口径照常走）。
    return m_chat != nullptr && m_chat->isActiveWindow();
}

void AppController::wireChatWindow(ChatWindow *window) {
    Q_ASSERT(window != nullptr);
    // 接线只在这里做、只在建窗之后：对空指针 connect 只告警并返回无效连接。带窗口
    // 上下文的 lambda 一律捕 window——上下文对象就是窗本身，窗没了 lambda 不再被调。
    connect(window, &ChatWindow::pinToggled, this, [this](bool on) {
        Config next = m_config.config();
        next.chatAlwaysOnTop = on;
        m_config.config() = next;
        if (!m_config.save())
            qWarning().noquote() << "对话窗置顶配置落盘失败：" << m_config.lastError();
    });
    connect(window, &ChatWindow::followToggled, this, [this, window](bool on) {
        Config next = m_config.config();
        next.chatFollowPet = on;
        m_config.config() = next;
        if (!m_config.save())
            qWarning().noquote() << "对话窗跟随配置落盘失败：" << m_config.lastError();
        if (m_window != nullptr)
            window->setPetGlobalPos(m_window->contentRect().topLeft());
    });
    connect(window, &ChatWindow::micToggleRequested, this, &AppController::onChatMicToggle);
    connect(window, &ChatWindow::recordingCancelRequested, this, &AppController::cancelRecording);
    connect(window, &ChatWindow::chatActivated, this, [this, window]() {
        if (m_chat != window || m_chatSlotCheckPending || m_dsh == nullptr)
            return;
        const Config &cfg = m_config.config();
        if (!cfg.dshEnabled || !cfg.chatEnabled || m_dsh->isBusy() || window->isBusy())
            return;
        const QString entry =
            window->activeEntry().isEmpty() ? cfg.dshEntry : window->activeEntry();
        m_dsh->setConnection(dshConnection());
        m_dsh->refreshSession(entry);
    });
    connect(window, &ChatWindow::windowClosed, this, [this, window]() {
        if (m_chat != window)
            return;
        if (m_recording)
            cancelRecording();
        if (m_chatSlotCheckPending) {
            m_chatSlotCheckPending = false;
            m_pendingChatText.clear();
            m_pendingChatRequestText.clear();
            m_pendingChatEntry.clear();
            m_pendingChatImages.clear();
            m_pendingChatFromRetry = false;
        }
        stopBubbleSpeak();
        if (window->isBusy() && m_dsh != nullptr && !m_replyFromQuickChat &&
            !m_replyFromVision && !m_screenAskReply) {
            m_dsh->cancelStream();
        }
    });
    connect(window, &ChatWindow::retryRequested, this, [this, window]() {
        if (!m_lastChatText.isEmpty() || !m_lastChatImages.isEmpty()) {
            window->clearLastError();
            onChatSend(m_lastChatText, m_lastChatImages, false, m_lastChatRequestText, true);
        }
    });
    connect(window, &ChatWindow::sendRequested, this,
            [this](const QString &text, const QList<dsh::ImageAttachment> &images,
                   const QString &requestText) {
                onChatSend(text, images, false, requestText);
            });
    connect(window, &ChatWindow::interpretFilesRequested, this, &AppController::onInterpretFiles);
    connect(window, &ChatWindow::sessionPinToggled, this,
            [this, window](const QString &, const QString &sessionId, bool pinned) {
                if (sessionId.isEmpty())
                    return;
                bool changed = false;
                m_sessionPins = chattpins::toggle(m_sessionPins, sessionId, pinned, &changed);
                if (!changed)
                    return;
                chattpins::save(m_paths.dataDir, m_sessionPins);
                window->setPinnedSessions(m_sessionPins);
            });
    // 切会话拉对应会话的 DSH 历史（旧版 D103：点侧栏哪条，消息/历史就进哪条）。
    connect(window, &ChatWindow::sessionSelected, this,
            [this, window](const QString &entry, const QString &sessionId) {
                // 钉会话（本地缓存，不联网）：之后的历史与发送都进这条会话。
                if (m_dsh != nullptr && !sessionId.isEmpty()) {
                    QString title;
                    QString slotName;
                    for (const PetSessionRow &row : m_petSessions) {
                        if (row.entry == entry && row.sessionId == sessionId) {
                            title = row.title;
                            slotName = row.slotName;
                            break;
                        }
                    }
                    m_dsh->pinSession(entry, sessionId, title, slotName);
                }
                const Config &cfg = m_config.config();
                if (!cfg.dshEnabled || !cfg.chatEnabled || m_dsh == nullptr || m_dsh->isBusy())
                    return;
                m_pendingHistoryEntry = entry;
                m_pendingHistoryKey = window->activeSession();
                // 先展示本会话离线缓存（换会话立即可见），随后 DSH 成功覆盖；真相仍在 DSH。
                const auto cached = chathistory::load(m_paths.dataDir, sessionId);
                if (!cached.isEmpty())
                    window->appendHistory(cached);
                m_dsh->fetchHistory(entry);
            });
    // M4-T16 翻页：点击「加载更早的消息」→ 带 before 游标拉上一页。
    connect(window, &ChatWindow::loadEarlierRequested, this,
            [this, window](const QString &sessionKey, qint64 before) {
                const Config &cfg = m_config.config();
                if (!cfg.dshEnabled || !cfg.chatEnabled || m_dsh == nullptr || m_dsh->isBusy())
                    return;
                m_pendingHistoryEntry = window->activeEntry();
                m_pendingHistoryKey = sessionKey;
                m_dsh->fetchOlderHistory(window->activeEntry(), before);
            });
    // D97：每条助手气泡的「朗读这条 / 再点停止」。
    connect(window, &ChatWindow::bubbleSpeakToggled, this, [this, window](const QString &text) {
        if (text.isEmpty())
            return;
        if (m_bubbleSpeakText == text) {
            stopBubbleSpeak();  // 同一条再点 = 停止
            return;
        }
        stopBubbleSpeak();  // 换一条 = 先停旧的，再念新的
        const QString entry = window->activeEntry();
        const QString sessionId =
            m_dsh != nullptr ? m_dsh->cachedSession(entry) : QString();
        m_bubbleSpeakText = text;
        m_bubbleSpeakIdleTicks = 0;
        window->setSpeakingBubbleText(text);
        if (m_replyReader != nullptr)
            m_replyReader->speakNow(text, sessionId, entry);
        m_bubbleSpeakWatch.start();
    });
    connect(window, &ChatWindow::readAloudRequested, this, &AppController::onChatReadAloud);
    connect(window, &ChatWindow::stopReadRequested, this, &AppController::onChatStopRead);
    if (m_voice != nullptr) {
        connect(m_voice, &VoiceChannel::speakingChanged, window, [window](bool speaking) {
            if (speaking)
                window->setReadingState(true);
        });
    }
    if (m_dsh == nullptr)
        return;
    connect(window, &ChatWindow::stopRequested, m_dsh, &DshClient::cancelStream);
    connect(m_dsh, &DshClient::sessionResolved, window,
            [this, window](const QString &entry, const QString &sessionId, const QString &title,
                           const QString &slotName, const QString &cardName) {
                window->setSessionContext(slotName, cardName, title);
                // M4-T39：解析结果对齐侧栏投影行（同入口多档时选中当前绑定档那条）；
                // 占位行（尚未进投影）保持 entry 键，历史归属按入口比对。
                if (window->activeEntry() == entry && !sessionId.isEmpty()) {
                    if (!window->selectProjectedSession(entry, sessionId))
                        window->forceSelectSession(entry, sessionId);
                    if (m_pendingHistoryEntry == entry)
                        m_pendingHistoryKey = window->activeSession();
                }
            });
    connect(m_dsh, &DshClient::tokenReceived, window, [this, window](const QString &text) {
        if (m_replyFromVision || m_screenAskReply || m_replyFromQuickChat)
            return;
        // 流式气泡已归属发起回合的会话视图；不再每 token 强切回回复会话，
        // 让用户可以在流式期间切去别的会话阅读（旧版 _stream_follow_output 口径）。
        window->appendAssistantDelta(text);
    });
    connect(m_dsh, &DshClient::activityReceived, window, [this, window](const QString &label) {
        if (m_replyFromVision || m_screenAskReply || m_replyFromQuickChat)
            return;
        window->switchToSession(m_replyEntry, m_replySessionId);
        window->appendActivity(label);
    });
}

void AppController::openChat() {
    showChatWindow(true);
}

void AppController::openQuickChat() {
    // 快速对话气泡（M4-T25，旧版 app.open_quick_chat / _show_quick_chat 口径）：
    // chat.enabled 门；懒建单例常驻（关闭只 hide）；发送与流式回复复用 DSH 管线。
    // 与主聊天窗无关（M4-T77 彻底隔离）：主窗没建 / 已关掉销毁都能用。
    if (m_window == nullptr || m_dsh == nullptr)
        return;
    if (!m_config.config().chatEnabled)
        return;
    if (m_quickChat == nullptr) {
        m_quickChat = new QuickChatBubble(currentTheme());
        connect(m_quickChat, &QuickChatBubble::sendRequested, this,
                [this](const QString &text) { onQuickChatSend(text); });
        connect(m_quickChat, &QuickChatBubble::stopRequested, this, [this]() {
            if (m_dsh != nullptr)
                m_dsh->cancelStream();
        });
        connect(m_quickChat, &QuickChatBubble::openFullChatRequested, this, [this]() {
            if (m_quickChat != nullptr)
                m_quickChat->hide();
            openChat();
        });
        // 直播捕获兼容（M4-T85）：气泡是主窗子控件时，头顶放不下就请主窗向上长透明余量
        // （旧版 quick_chat 经宿主的 set_capture_headroom 申请、关窗时收回）。
        m_quickChat->setHeadroomRequester([this](int px) {
            return m_window != nullptr && m_window->setCaptureHeadroom(px);
        });
        m_quickChat->setCaptureCompat(m_window->streamCaptureMode(), m_window);
    } else {
        m_quickChat->applyTheme(currentTheme());
        // 旧版 reopen 时 quick_chat.refresh_session()：重新对齐当前绑定档会话。
        const Config &cfg = m_config.config();
        if (m_dsh != nullptr && cfg.dshEnabled && cfg.chatEnabled && !m_dsh->isBusy()) {
            m_dsh->setConnection(dshConnection());
            m_dsh->refreshSession(cfg.dshEntry);
        }
    }
    applyChatAppearance();
    // 快捷气泡占据桌宠头顶上方位置：点掉原气泡（旧版点气泡后不再压着输入框）。
    if (m_window->bubble() != nullptr)
        m_window->bubble()->dismiss();
    // 以角色画布（不含头顶余量）为锚：落位算法与余量多少无关。
    m_quickChat->showNear(m_window->contentRect());
}

void AppController::onQuickChatSend(const QString &text) {
    if (m_quickChat == nullptr || m_dsh == nullptr)
        return;
    const QString content = text.trimmed();
    if (content.isEmpty())
        return;
    const Config &cfg = m_config.config();
    if (!cfg.chatEnabled) {
        m_quickChat->showError(QStringLiteral("AI 对话已关闭（设置 → 功能）"));
        return;
    }
    if (!cfg.dshEnabled) {
        m_quickChat->showError(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        m_quickChat->showError(QStringLiteral("DSH 还在处理上一条消息，稍等或先点「停止」"));
        return;
    }
    m_replyFromQuickChat = true;
    onChatSend(content, {}, true);
}

void AppController::showChatWindow(bool syncHistory) {
    if (m_dsh == nullptr)
        return;
    // M4-T89：窗关闭即销毁，打开时按需重建；挂起中的销毁（在飞回合期间关的）就此撤回。
    const bool fresh = (m_chat == nullptr);
    ChatWindow *window = ensureChatWindow();
    if (window == nullptr)
        return;
    refreshChatConnection();
    if (!window->isVisible()) {
        window->show();
        window->raise();
        window->activateWindow();
    } else {
        window->raise();
        window->activateWindow();
    }
    const Config &cfg = m_config.config();
    // 刚重建的窗是空白的：不管带不带同步标记，首次露面都先同步一次（与冷启动后首次
    // 打开同一条路径）。
    if ((syncHistory || fresh) && cfg.dshEnabled && cfg.chatEnabled && !m_dsh->isBusy()) {
        // 打开即回到配置入口会话（旧版 D103：当前会话 = 插件当前绑定的档），
        // 同步 DSH 历史与当前档/角色/会话标题（真相在 DSH）。
        window->switchSession(cfg.dshEntry);
        m_pendingHistoryEntry = cfg.dshEntry;
        m_pendingHistoryKey =
            (window->activeEntry() == cfg.dshEntry) ? window->activeSession() : QString();
        m_dsh->fetchHistory(cfg.dshEntry);
        // 4.4.95：侧栏 = DSH 会话投影（真实存在的会话才列出来）。
        m_dsh->fetchPetOverview();
    }
}

void AppController::stopBubbleSpeak() {
    m_bubbleSpeakWatch.stop();
    m_bubbleSpeakIdleTicks = 0;
    m_bubbleSpeakText.clear();
    m_chatLink.speechStopped();
    if (m_replyReader != nullptr)
        m_replyReader->stop();
    if (m_voice != nullptr)
        m_voice->stop();
    if (m_chat != nullptr)
        m_chat->setSpeakingBubbleText(QString());
}

void AppController::setupChatPetLink() {
    // 对话窗 ↔ 桌宠联动（M4-T81，旧版 pet/chat/pet_link.py + window_alerts 语音绑定气泡）：
    // 协调器只管口径与时序，这里把气泡位 / 点击锁 / 桌面通知 / 朗读器接上去。
    // 提醒（审批 / 提问）占着气泡位时不覆盖；桌宠关闭 / 挂起时上屏失败。
    m_chatLink.setBubbleHandler([this](const QString &text, bool hold, int durationMs) {
        if (m_window == nullptr || m_alertQueue.hasActive())
            return false;
        return m_window->showBubbleNotice(text, hold, durationMs);
    });
    m_chatLink.setDismissHandler([this](const QString &boundText) {
        // 当前气泡仍是这条回复才收；已被新内容覆盖时不关别人的气泡。
        if (m_window != nullptr && !m_alertQueue.hasActive()) {
            SpeechBubble *bubble = m_window->bubble();
            if (bubble != nullptr && bubble->text() == boundText)
                bubble->dismiss();
        }
    });
    m_chatLink.setReleaseHoldHandler([this]() { releaseBubbleHold(); });
    m_chatLink.setClickLockHandler([this](const QString &boundText) {
        if (m_window == nullptr)
            return;
        if (boundText.isEmpty())
            m_window->clearClickInteractionLock();
        else
            m_window->lockClickInteraction(boundText);
    });
    m_chatLink.setNotifyHandler(
        [this](const QString &title, const QString &message, chatlink::NoticeAction action) {
            std::function<void()> onClick;
            if (action == chatlink::NoticeAction::FocusChat)
                onClick = [this]() { showChatWindow(false); };
            else if (action == chatlink::NoticeAction::OpenAuthSettings)
                onClick = [this]() { openSettings(); };
            return systemNotify(title, message, onClick);
        });
    m_chatLink.setWillSpeakHandler([this](const QString &reply) {
        // 判据问在用的朗读器，不只看配置键：朗读器不在 / 拆不出句子的回复，
        // 不去等一个不会来的「念完了」。
        return m_replyReader != nullptr && m_voice != nullptr
               && m_replyReader->enabled()
               && !speech::splitSentences(reply).isEmpty();
    });
    m_chatLink.setSpeechPendingHandler([this]() {
        return (m_replyReader != nullptr && m_replyReader->pending() > 0)
               || (m_voice != nullptr && m_voice->isBusy());
    });
}

void AppController::onChatSend(const QString &text, const QList<dsh::ImageAttachment> &images,
                               bool fromQuickChat, const QString &requestText, bool fromRetry) {
    if (m_dsh == nullptr)
        return;
    if (!fromQuickChat && ensureChatWindow() == nullptr)
        return;
    const QString content = text.trimmed();
    const QString wireText = requestText.trimmed().isEmpty() ? content : requestText.trimmed();
    if (content.isEmpty() && images.isEmpty())
        return;
    if (!fromQuickChat && !fromRetry) {
        m_lastChatText = content;
        m_lastChatImages = images;
        m_lastChatRequestText = wireText;
    }
    const Config &cfg = m_config.config();
    if (!cfg.dshEnabled || !cfg.chatEnabled) {
        if (m_chat != nullptr)
            m_chat->showError(dshNotEnabledMessage());
        if (!fromQuickChat)
            m_chatLink.replyFailed(dshNotEnabledMessage(), chatIsActiveWindow());
        return;
    }
    if (m_dsh->isBusy()) {
        if (m_chat != nullptr)
            m_chat->showError(QStringLiteral("DSH 还在处理上一条消息，稍等或先点「停止」"));
        if (!fromQuickChat) {
            m_chatLink.replyFailed(QStringLiteral("DSH 还在处理上一条消息，稍等或先点「停止」"),
                                   chatIsActiveWindow());
        }
        return;
    }
    if (fromQuickChat) {
        sendChatMessageNow(text, images, true, requestText, false);
        return;
    }
    if (m_chatSlotCheckPending) {
        if (m_chat != nullptr)
            m_chat->showStatus(QStringLiteral("正在确认当前会话…"));
        return;
    }
    // 发送前强制对一次当前绑定档（旧版 _check_slot_change）：确认后消息进新档的会话。
    const QString entry =
        m_chat->activeEntry().isEmpty() ? cfg.dshEntry : m_chat->activeEntry();
    m_chatSlotCheckPending = true;
    m_pendingChatText = text;
    m_pendingChatImages = images;
    m_pendingChatRequestText = requestText;
    m_pendingChatEntry = entry;
    m_pendingChatFromRetry = fromRetry;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->refreshSession(entry) && m_chatSlotCheckPending) {
        m_chatSlotCheckPending = false;
        m_pendingChatText.clear();
        m_pendingChatImages.clear();
        m_pendingChatRequestText.clear();
        m_pendingChatEntry.clear();
        m_pendingChatFromRetry = false;
        sendChatMessageNow(text, images, false, requestText, fromRetry);
        return;
    }
    if (m_chat != nullptr)
        m_chat->showStatus(QStringLiteral("正在确认当前会话…"));
}

void AppController::sendChatMessageNow(const QString &text,
                                       const QList<dsh::ImageAttachment> &images,
                                       bool fromQuickChat, const QString &requestText,
                                       bool fromRetry) {
    if (m_dsh == nullptr)
        return;
    const QString content = text.trimmed();
    const QString wireText = requestText.trimmed().isEmpty() ? content : requestText.trimmed();
    if (content.isEmpty() && images.isEmpty())
        return;
    m_replyFromQuickChat = fromQuickChat;
    const Config &cfg = m_config.config();
    QString entry = cfg.dshEntry;
    QString sessionId;
    if (fromQuickChat) {
        m_quickChat->beginReply(content.isEmpty() ? QStringLiteral("请看看这张图片。") : content);
    } else {
        if (m_chat == nullptr) {
            m_replyFromQuickChat = false;
            return;
        }
        if (fromRetry)
            m_chat->clearLastError();
        else
            m_chat->clearInput();
        m_chat->setBusy(true);
        // M4-T39（旧版 D103 修正）：在哪条会话里打字，消息就进哪条（不再强制回 dshEntry）。
        entry = m_chat->activeEntry().isEmpty() ? cfg.dshEntry : m_chat->activeEntry();
        sessionId = m_chat->activeSessionId();
        if (!sessionId.isEmpty())
            m_dsh->pinSession(entry, sessionId);  // 已由 sessionSelected 钉过；兜底
        if (!fromRetry)  // 旧版 retry_last 不重复追加用户气泡
            m_chat->appendUserMessage(content, imagesFromAttachments(images));
        m_chat->beginAssistantReply();
        m_chatLink.replyStarted();  // 头顶「正在想怎么回答…」（M4-T81）
    }
    m_replyText.clear();
    m_replyFromVoice = false;
    m_replyEntry = entry;
    m_replySessionId = sessionId;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(wireText, entry, images)) {
        if (fromQuickChat) {
            m_replyFromQuickChat = false;
            m_quickChat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        } else if (m_chat != nullptr) {
            m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
            setChatBusy(false);
            m_chatLink.replyFailed(QStringLiteral("发送失败：DSH 客户端正忙"),
                                   chatIsActiveWindow());
        }
    }
}

void AppController::onFilesDropped(const QStringList &paths) {
    // 文件投喂（M4-T10-5，旧 file_eater 口径）：统计 + 吃动画 + 气泡反馈，
    // 文件保持不动（只是做个样子）；随后走既有解读询问链（旧 interpret_offer 接缝）。
    const feeding::MeasureResult result = feeding::measurePaths(paths);
    feeding::recordStats(m_paths.dataDir, result);
    const feeding::FeedStats stats = feeding::loadStats(m_paths.dataDir);
    if (m_window != nullptr)
        m_window->playEatingAnimation();
    showBubble(QStringLiteral("%1\n%2")
                   .arg(feeding::feedingBubbleText(result, stats),
                        feeding::feedingBubbleSubtitle()));
    // 文件解读模块未激活（M4-T38）：只留吃动画与统计，不开聊天窗、不询问不解读（旧版口径）。
    if (!featureactivation::isActive(QStringLiteral("file_interpret"))) {
        qInfo().noquote() << "文件解读模块未激活：仅投喂，不进入解读";
        return;
    }
    // 旧版「拖文件后询问解读」开关：关闭则只播吃动画，不询问（M4-T43）。
    if (!m_config.config().fileInterpretEnabled)
        return;
    offerFileInterpret(paths);
}

void AppController::offerFileInterpret(const QStringList &paths) {
    // M4-T43 / M4-T94：旧版 FileInterpretController.offer —— 确认气泡走统一提醒队列
    // （priority=1 sticky，带「解读 / 不用了」按钮与说明副标题）：审批/提问（priority=0）
    // 在屏时排队让行，绝不顶掉或丢弃在屏提醒（旧版 show_alert 口径）。
    // 4.4.197：DSH 未启用不在 offer 阶段拦（旧版先询问，确认后 _start 再报
    // DSH_NOT_ENABLED_MESSAGE）；收集走投喂同款扫描预算，触预算如实提示只收了前 N 个。
    if (m_fileInterpretActive
        || !m_alertQueue.idsByPrefix(QStringLiteral("file_interpret:")).isEmpty()) {
        showBubbleFor(QStringLiteral("正在解读上一个文件，先等等它～"), 3200);
        return;
    }
    bool truncated = false;
    const QStringList eligible = fileinterpret::collectInterpretable(paths, &truncated);
    if (eligible.isEmpty()) {
        showBubbleFor(truncated ? fileinterpret::kBudgetExhaustedHint
                                : QStringLiteral("这些文件我读不了：目前只认文本类文件哦"),
                      3200);
        return;
    }
    if (m_window == nullptr)
        return;
    m_pendingInterpretPaths = eligible;
    QString names;
    for (int k = 0; k < qMin(3, eligible.size()); ++k) {
        if (k > 0)
            names.append(QStringLiteral("、"));
        names.append(QFileInfo(eligible.at(k)).fileName());
    }
    if (eligible.size() > 3)
        names.append(QStringLiteral("…"));
    AlertItem item;
    item.id = QStringLiteral("file_interpret:confirm");
    item.text = QStringLiteral("要解读刚吃掉的 %1 吗？").arg(names);
    item.subtitle =
        QStringLiteral("内容将发送给当前配置的 AI 模型进行解读；文件本身不会被修改或上传");
    if (truncated)
        item.subtitle += fileinterpret::collectTruncatedSuffix(eligible.size());
    item.priority = 1;
    item.sticky = true;
    item.alertType = QStringLiteral("file_interpret");
    item.buttons = {QStringLiteral("解读"), QStringLiteral("不用了")};
    showAlert(item);
}

void AppController::onInterpretFiles(const QStringList &paths) {
    // 对话窗里主动拖入文本文件：直接走解读链（不走桌宠投喂的询问气泡）。
    startFileInterpret(paths);
}

void AppController::startFileInterpret(const QStringList &paths) {
    if (m_dsh == nullptr || paths.isEmpty())
        return;
    if (!featureactivation::isActive(QStringLiteral("file_interpret"))) {
        qInfo().noquote() << "文件解读模块未激活：忽略解读请求";
        return;
    }
    // M4-T89：解读是后台发起的回合（桌宠吃文件 / 拖拽），有没有对话窗都能跑——窗开着
    // 就把回合写进「文件识别」会话视图，没窗不为摆本地标记去建一扇；真相在 DSH，
    // 重开对话窗点那条会话就是完整记录。
    const auto chatNotice = [this](const QString &text) {
        if (m_chat != nullptr)
            m_chat->appendNotice(text);
    };
    const auto chatError = [this](const QString &text) {
        if (m_chat != nullptr)
            m_chat->showError(text);
    };
    const Config &cfg = m_config.config();
    if (!cfg.fileInterpretEnabled) {
        chatNotice(QStringLiteral("文件解读已在设置 → DSH 连接里关闭"));
        return;
    }
    if (!cfg.dshEnabled || !cfg.chatEnabled) {
        showBubbleFor(dshNotEnabledMessage(), 6000);
        chatError(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        chatError(QStringLiteral("DSH 还在处理上一条消息，稍等或先点「停止」"));
        return;
    }
    const fileinterpret::Bundle bundle = fileinterpret::buildRequest(paths);
    if (!bundle.ok()) {
        chatError(QStringLiteral("文件读不出文本内容：%1").arg(bundle.files.join(QStringLiteral("、"))));
        return;
    }
    if (!bundle.skipped.isEmpty()) {
        chatNotice(QStringLiteral("以下文件超出预算或读不出，本次未读取：%1")
                       .arg(bundle.skipped.join(QStringLiteral("、"))));
    }
    if (m_chat != nullptr) {
        m_chat->setBusy(true);
        m_chat->switchSession(QStringLiteral("pet-files"));  // 写进「文件识别」会话
        m_chat->appendUserMessage(QStringLiteral("【文件解读】%1（%2 字）")
                                      .arg(bundle.files.join(QStringLiteral("、"))).arg(bundle.chars));
        m_chat->beginAssistantReply();
    }
    m_replyText.clear();
    m_replyFromVoice = false;
    m_replyEntry = QStringLiteral("pet-files");
    m_replySessionId = m_chat != nullptr ? m_chat->activeSessionId() : QString();
    // 心跳进度（M4-T43）：按配置的 progress_interval_seconds 冒泡汇报。
    m_fileInterpretActive = true;
    m_fileInterpretChars = 0;
    m_fileInterpretTitle = paths.size() == 1
                               ? QFileInfo(paths.first()).fileName()
                               : QStringLiteral("%1 个文件").arg(paths.size());
    m_fileInterpretElapsed.restart();
    m_fileInterpretHeartbeat->setInterval(
        int(qBound(5.0, cfg.fileInterpretProgressInterval, 120.0) * 1000));
    m_fileInterpretHeartbeat->start();
    showBubbleFor(QStringLiteral("开始解读《%1》～读完了告诉你").arg(m_fileInterpretTitle), 3200);
    m_dsh->setConnection(dshConnection());
    // D126：文件解读固定走 pet-files 入口（插件单列「桌宠·文件识别」会话），不混进 pet-ai。
    if (!m_dsh->sendMessage(bundle.userText, QStringLiteral("pet-files"))) {
        stopFileInterpretHeartbeat();
        chatError(QStringLiteral("发送失败：DSH 客户端正忙"));
        setChatBusy(false);
    }
}

void AppController::stopFileInterpretHeartbeat() {
    m_fileInterpretActive = false;
    if (m_fileInterpretHeartbeat != nullptr)
        m_fileInterpretHeartbeat->stop();
}

void AppController::applyAgentLinkConfig() {
    if (m_agentMonitor == nullptr)
        return;
    // Agent 联动模块未激活（M4-T38）：监视器不启动（旧版「模块停用时管理器不构造」等价口径）。
    if (!featureactivation::isActive(QStringLiteral("agent_link"))) {
        m_agentMonitor->stop();
        m_completionTimer.stop();
        m_dshProbeTimer.stop();
        m_completionGuard.reset();
        return;
    }
    m_completionTimer.start();
    const bool dshWanted = agentlink::agentLinkFlag(m_config.config().agentLink,
                                                    QStringLiteral("dsh"));
    if (dshWanted && !m_dshProbeTimer.isActive())
        m_dshProbeTimer.start();
    else if (!dshWanted)
        m_dshProbeTimer.stop();
    const QJsonObject agentLink = m_config.config().agentLink;
    m_agentMonitor->applyConfig(agentLink);
    warnMissingAgents(agentLink);
    const bool hasWork = agentlink::agentLinkFlag(agentLink, QStringLiteral("dsh"))
                         || agentlink::agentLinkFlag(agentLink, QStringLiteral("claude"))
                         || agentlink::agentLinkFlag(agentLink, QStringLiteral("cursor"))
                         || agentlink::agentLinkFlag(agentLink, QStringLiteral("opencode"))
                         || !agentlink::customAgents(agentLink).isEmpty();
    if (hasWork) {
        m_agentMonitor->start();
        if (!m_agentMonitor->active())
            qInfo().noquote() << "Agent 联动监视启动：桥目录 ="
                              << agentlink::bridgeDirFor(m_paths.dataDir);
    } else {
        m_agentMonitor->stop();
        m_modelAccessTracker.clear();  // 禁用联动清掉模型访问告警 streak（M4-T60）
    }
}

void AppController::warnMissingAgents(const QJsonObject &agentLink) {
    if (m_window == nullptr || !featureactivation::isActive(QStringLiteral("agent_link")))
        return;
    const Config &cfg = m_config.config();
    struct Hint {
        const char *key;
        const char *name;
        const char *marker;
    };
    static const Hint hints[] = {
        {"cursor", "Cursor", ".cursor/projects"},
        {"opencode", "OpenCode", ".local/share/opencode/opencode.db"},
    };
    for (const Hint &hint : hints) {
        if (!agentlink::agentLinkFlag(agentLink, QLatin1String(hint.key)))
            continue;
        if (QFileInfo::exists(QDir(QDir::homePath()).filePath(QLatin1String(hint.marker))))
            continue;
        const QString name = QLatin1String(hint.name);
        const QString text = persona::phraseForMode(
            m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases,
            QStringLiteral("agent.missing"),
            QStringLiteral("已开启 %1 联动监听，但没检测到本机安装 %1——装了它我才能感知到哦").arg(name),
            {{QStringLiteral("name"), name}}, {}, QLatin1String(hint.key));
        showBubbleFor(text, 6000);
        break;
    }
    for (const agentlink::CustomAgent &agent : agentlink::customAgents(agentLink)) {
        const QString path = agent.path.startsWith(QLatin1String("~/"))
                                 ? QDir::homePath() + agent.path.mid(1)
                                 : agent.path;
        if (!QFileInfo::exists(path)) {
            showBubbleFor(QStringLiteral("已开启 %1 联动监听，但事件文件还没出现——%2 有事件我才能感知到哦")
                              .arg(agent.name, path), 6000);
            break;
        }
    }
}

void AppController::applyProactiveScreenConfig(const Config &cfg) {
    if (m_screenWatcher == nullptr)
        return;
    // 主动识屏模块未激活（M4-T38）：观察器暂停，不跑 8s 心跳、不抓图（旧版构造前挡同口径）。
    if (!featureactivation::isActive(QStringLiteral("proactive"))) {
        m_screenWatcher->pause();
        return;
    }
    m_screenWatcher->applyConfig(proactive::effectiveProactiveConfig(cfg.proactiveScreenRaw()));
}

void AppController::onAgentStateChanged(const QString &agentKey, const QString &agentName,
                                        const QString &state, const QString &tool,
                                        const QString &eventName, const QString &owner) {
    if (!featureactivation::isActive(QStringLiteral("agent_link")))
        return;
    // 旧版 _on_dsh_converged_state：idle 只有来自 turn/end（用户中止）才注入呈现；
    // AgentStatus{idle} 与上线基线 idle 不进完成闸门，绝不误排完成确认。
    if (state == QLatin1String("idle") && eventName != QLatin1String("turn/end")
        && eventName != QLatin1String("success"))
        return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    // 原始状态流先入完成确认闸门：busy→闲/成功/Claude Stop 由 800ms 稳定确认出完成文案；
    // aborted（idle + turn/end）立即撤销待定确认，绝不误报「已完成本轮任务」。
    m_completionGuard.observeState(agentKey, owner, state, eventName, nowMs);
    if (m_window != nullptr)
        m_window->setLinkBusy(m_completionGuard.isBusy(agentKey));

    // 事件→状态去重：同态重复投递（密集 PreToolUse 等）不重复弹气泡。
    const QString previous = m_agentLastState.value(agentKey);
    if (previous == state)
        return;
    const bool wasBusy = (previous == QLatin1String("thinking")
                          || previous == QLatin1String("working"));
    m_agentLastState.insert(agentKey, state);
    const QString displayName = agentName.trimmed().isEmpty() ? agentKey : agentName;

    QString key;
    QString fallback;
    if (state == QLatin1String("thinking")) {
        key = QStringLiteral("thinking");
        fallback = QStringLiteral("%1 正在思考。").arg(displayName);
    } else if (state == QLatin1String("working")) {
        if (wasBusy)
            return;  // 思考→执行/连续工具：不打断，不重复报
        key = QStringLiteral("start");
        fallback = QStringLiteral("%1 已开始执行任务。").arg(displayName);
    } else if (state == QLatin1String("attention")) {
        if (wasBusy)
            return;  // busy 后 Stop/SubagentStop/审批：交给 800ms 确认，不立即弹
        key = QStringLiteral("agent.attention");
        fallback = QStringLiteral("%1 需要你确认一下。").arg(displayName);
    } else if (state == QLatin1String("error")) {
        if (wasBusy)
            return;  // busy 后 error 进完成确认/硬失败通道，不立即弹通用错误泡
        key = QStringLiteral("agent.error");
        fallback = QStringLiteral("%1 运行时出现了错误，请检查一下。").arg(displayName);
    } else {
        // idle / success / sleeping：完成文案统一由 onAgentCompletionTick 到期后弹出。
        return;
    }

    QHash<QString, QString> values;
    values.insert(QStringLiteral("name"), displayName);
    values.insert(QStringLiteral("agent"), displayName);
    values.insert(QStringLiteral("agentName"), displayName);
    if (!tool.isEmpty()) {
        values.insert(QStringLiteral("tool"), tool);
        values.insert(QStringLiteral("toolName"), tool);
    }
    const QString text = persona::phraseForMode(
        m_personaPicker, m_config.config().dialogueMode, m_config.config().dialoguePhrases, key,
        fallback, values, {}, agentKey);
    if (text.trimmed().isEmpty())
        return;
    qInfo().noquote() << QStringLiteral("Agent 联动：%1 [%2] %3 → %4")
                             .arg(displayName, agentKey, state, text.left(60));
    showBubbleFor(text, qBound(3000, 1500 + text.size() * 150, 9000));
}

void AppController::onAgentCompletionTick() {
    const QList<agentlink::CompletionDecision> decisions =
        m_completionGuard.fire(QDateTime::currentMSecsSinceEpoch());
    const Config &cfg = m_config.config();
    for (const auto &decision : decisions) {
        const QString displayName = decision.agentKey == QLatin1String("dsh")
                                        ? QStringLiteral("DSH")
                                        : decision.agentKey;
        const bool attention = decision.key == QLatin1String("done.attention");
        const QString fallback = attention
                                     ? QStringLiteral("%1 那边停了，结果怎么样要主人自己看一眼哦")
                                           .arg(displayName)
                                     : QStringLiteral("%1 干完活啦，去看看成果吧～").arg(displayName);
        QHash<QString, QString> values;
        values.insert(QStringLiteral("name"), displayName);
        values.insert(QStringLiteral("agent"), displayName);
        values.insert(QStringLiteral("agentName"), displayName);
        const QString text = persona::phraseForMode(
            m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases, decision.key, fallback,
            values, {}, decision.agentKey);
        if (!text.trimmed().isEmpty()) {
            qInfo().noquote() << QStringLiteral("Agent 联动完成：%1 → %2")
                                     .arg(decision.agentKey, text.left(60));
            showBubbleFor(text, 4500);
        }
        if (decision.restoreIdle && !m_completionGuard.isBusy(decision.agentKey)
            && m_window != nullptr)
            m_window->setLinkBusy(false);
    }
}

void AppController::onAgentUserMessage(const QString &agentKey, const QString &, const QString &) {
    if (!featureactivation::isActive(QStringLiteral("agent_link")))
        return;
    // 真人消息 = 对话开始的稳定触发点（旧版 _on_dsh_converged_user_message）：
    // 立即注入 thinking，与收敛器状态边沿竞态解耦；同态由 m_agentLastState 去重。
    if (agentKey == QLatin1String("dsh"))
        onAgentStateChanged(agentKey, QStringLiteral("DSH"), QStringLiteral("thinking"), {}, {}, {});
}

void AppController::onDshOnlineChanged(bool online) {
    if (!online) {
        m_completionGuard.reset();  // DSH 离线：待定完成确认与写者分片一并作废
        if (m_window != nullptr)
            m_window->setLinkBusy(false);
        m_alertQueue.clearByType(QStringLiteral("approval"));
        m_alertQueue.clearByType(QStringLiteral("question"));
        m_activeAlertId.clear();
        if (m_window != nullptr) {
            m_window->setAlertButtons({});
            m_window->setAlertActive(m_alertQueue.hasActive());
        }
    }
}

void AppController::probeDshOnline() {
    if (m_agentMonitor == nullptr || !featureactivation::isActive(QStringLiteral("agent_link")))
        return;
    const QList<int> ports = agentlink::candidatePorts();
    QPointer<AppController> self = this;
    QThreadPool::globalInstance()->start([self, ports]() {
        const bool online = !agentlink::probePorts(ports, 100).isEmpty()
                            || agentlink::desktopProcessRunning();
        QMetaObject::invokeMethod(qApp, [self, online]() {
            if (self == nullptr || self->m_agentMonitor == nullptr)
                return;
            self->m_agentMonitor->setDshOnline(online);
            if (featureactivation::isActive(QStringLiteral("agent_link")))
                self->m_dshProbeTimer.start(15000);
        });
    });
}

void AppController::onConfigToggled(const QString &key, bool value) {
    // 右键「桌宠控制/功能」开关（M4-T11R）：改配置 → 落盘 → 全链回放；
    // 开机自启例外（系统注册表是唯一真相，不走 Config）。
    if (key == QLatin1String("autostart")) {
        const bool ok = value ? AutoStart::enable() : AutoStart::disable();
        if (ok) {
            Config next = m_config.config();
            next.autostartWanted = value;
            m_config.config() = next;
            m_config.save();
        }
        showBubbleFor(ok ? (value ? QStringLiteral("开机自启已打开")
                                  : QStringLiteral("开机自启已关闭"))
                         : QStringLiteral("开机自启设置未生效（可能被安全软件拦截）"), 3000);
        return;
    }
    Config next = m_config.config();
    if (key == QLatin1String("drag_physics"))
        next.dragPhysics = value;
    else if (key == QLatin1String("no_move"))
        next.noMove = value;
    else if (key == QLatin1String("on_top"))
        next.onTop = value;
    else if (key == QLatin1String("edge_probe_enabled"))
        next.edgeProbeEnabled = value;
    else if (key == QLatin1String("chime_enabled"))
        next.chimeEnabled = value;
    else if (key == QLatin1String("festival_reminder_enabled"))
        next.festivalReminderEnabled = value;
    else if (key == QLatin1String("weather_enabled"))
        next.weatherEnabled = value;
    else if (key == QLatin1String("proactive_screen_enabled"))
        next.proactiveScreenEnabled = value;
    else if (key == QLatin1String("proactive_screen_allow_when_mouse_through"))
        next.proactiveScreenAllowMouseThrough = value;
    else if (key == QLatin1String("proactive_screen_pre_cue"))
        next.proactiveScreenPreCue = value;
    else if (key == QLatin1String("proactive_screen_require_idle"))
        next.proactiveScreenRequireIdle = value;
    else if (key == QLatin1String("proactive_screen_dry_run"))
        next.proactiveScreenDryRun = value;
    else if (key == QLatin1String("mouse_through")) {
        next.mouseThrough = value;
        applySettingsFromToggle(next);
        if (value && m_window != nullptr && m_window->isVisible()) {
            showBubbleFor(QStringLiteral("已开启鼠标穿透～我现在点不动啦。需要恢复点击时，"
                                         "右键系统托盘图标 → 取消勾选「鼠标穿透」。"),
                          7000);
        }
        return;
    }
    else if (key == QLatin1String("auto_hide_fullscreen"))
        next.autoHideFullscreen = value;
    else
        return;
    applySettingsFromToggle(next);
}

void AppController::applySettingsFromToggle(const Config &next) {
    m_config.config() = next;
    if (!m_config.save())
        qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
    applySettings(next);
}

void AppController::onCharacterSwitch(const QString &characterId) {
    // 右键「切换角色」（旧版同款入口）：走 applySettings 全链（素材重载/主题刷新/落盘）。
    if (characterId.isEmpty() ||
        characterId == CharacterLibrary::canonicalId(m_config.config().character))
        return;
    Config next = m_config.config();
    next.character = characterId;
    m_config.config() = next;
    if (!m_config.save())
        qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
    applySettings(next);
    showBubbleFor(QStringLiteral("已切换到「%1」").arg(characterId), 2600);
}

void AppController::applySettings(const Config &cfg) {
    applySettingsInternal(cfg, false);
}

bool AppController::applySettingsFromDialog(const Config &cfg) {
    return applySettingsInternal(cfg, true);
}

bool AppController::applySettingsInternal(const Config &cfg, bool fromDialog) {
    Config next = cfg;
    const bool resetPlacement = m_resetPlacementPending;
    m_resetPlacementPending = false;
    if (m_window != nullptr && !resetPlacement) {
        // 位置与朝向由主窗实时持有，不让设置页打开期间的旧快照覆盖。
        next.windowPos = m_window->framePos();
        if (m_awaitingScreenName.isEmpty()) {
            QScreen *screen = placement::screenForPoint(
                next.windowPos + QPoint(m_window->width() / 2, m_window->height() / 2));
            const placement::Placement saved = placement::capture(
                next.windowPos, m_window->contentRect().size(),
                screen != nullptr ? screen->availableGeometry() : QRect(),
                placement::screenNameFor(screen));
            next.screenName = saved.screenName;
            next.rx = saved.rx;
            next.ry = saved.ry;
        }
        next.facing = m_window->facingName();
    }
    // 抽签状态由调度器实时持有，不让设置页打开期间的旧快照覆盖。
    next.divinationState = m_config.config().divinationState;
    const bool wasDshEnabled = m_config.config().dshEnabled && m_config.config().chatEnabled;
    const Config previous = m_config.config();
    m_config.config() = next;
    // macOS Dock 图标（M4-T53）：设置保存即时切换 NSApplication 激活策略。
    DockIcon::setVisible(next.showDockIcon);
    if (!m_config.save()) {
        qWarning().noquote() << "保存设置失败：" << m_config.lastError();
        if (fromDialog) {
            // M4-T91：设置窗保存失败——运行期保持旧配置（不半应用），由设置窗让用户决定。
            m_config.config() = previous;
            return false;
        }
        QMessageBox::warning(nullptr, QStringLiteral("鲸鱼娘 · 保存失败"),
                             QStringLiteral("设置保存失败：\n%1").arg(m_config.lastError()));
    } else {
        if (m_configWatcher != nullptr)
            m_configWatcher->setCurrentSignature(
                ConfigWatcher::fileSignature(m_config.filePath()));
        qInfo().noquote() << "设置已保存：" << m_config.filePath()
                          << "| 角色=" << next.character
                          << "| 点击音效=" << (next.clickSoundEnabled ? "开" : "关")
                          << "音量=" << next.clickSoundVolume
                          << "| 自动自言自语=" << (next.selfTalkEnabled ? "开" : "关")
                          << QStringLiteral("间隔=%1-%2s").arg(next.selfTalkMinInterval).arg(next.selfTalkMaxInterval)
                          << "| 拖拽物理=" << (next.dragPhysics ? "开" : "关")
                          << next.throwStrength
                          << "| 禁止自动走动=" << (next.noMove ? "是" : "否")
                          << "| DSH=" << (next.dshEnabled ? "启用" : "未启用")
                          << next.dshBaseUrl << next.dshEntry;
    }
    // 角色切换后刷新对话窗主题（M4-T11：大肥鱼蓝白 / 小克橙白 / manifest theme_color）。
    if (m_chat != nullptr)
        m_chat->applyTheme(currentTheme());
    if (m_quickChat != nullptr)
        m_quickChat->applyTheme(currentTheme());
    applyChatAppearance();
    if (m_chat != nullptr) {
        m_chat->setWindowPinned(next.chatAlwaysOnTop);
        m_chat->setFollowPet(next.chatFollowPet);
    }
    startSelfTalkPrecache(QStringLiteral("设置保存后"));
    if (m_window != nullptr)
        m_window->applyConfig(m_config.config());
    if (m_window != nullptr && resetPlacement)
        m_window->resetToDefaultCorner();
    if (m_window != nullptr)
        m_window->setMouseThrough(next.mouseThrough);
    if (m_fileInterpretHeartbeat != nullptr && m_fileInterpretActive)
        m_fileInterpretHeartbeat->setInterval(
            int(qBound(5.0, next.fileInterpretProgressInterval, 120.0) * 1000));
    // 缩放（M4-T23）等即时几何变更：applyConfig 内可能已重排窗口位置，补写回配置。
    if (m_window != nullptr && m_window->framePos() != m_config.config().windowPos) {
        savePosition(m_window->framePos());
    }
    applyAgentLinkConfig();  // Agent 联动（M4-T22）：开关/自定义列表即时生效
    applyFullscreenConfig();  // 全屏行为（M4-T27）：相关开关即时生效并立即收敛一次
    if (m_dsh != nullptr) {
        const bool nowEnabled = next.dshEnabled && next.chatEnabled;
        if (wasDshEnabled && !nowEnabled && m_dsh->isStreaming())
            m_dsh->cancelStream();
        m_dsh->setConnection(dshConnection());
    }
    if (m_voice != nullptr) {
        m_voice->setConnection(dshConnection());
        m_voice->setVolume(next.chatReplyVoiceVolume);
    }
    if (m_edgeTts != nullptr) {
        EdgeTtsOptions options;
        options.voice = next.edgeTtsVoice;
        options.rate = next.edgeTtsRate;
        options.pitch = next.edgeTtsPitch;
        m_edgeTts->setOptions(options);
    }
    if (!next.chatReplyVoiceEnabled) {
        m_chatLink.speechStopped();  // 不会再有自动朗读：绑定气泡放行（旧版 release_all）
        if (m_replyReader != nullptr)
            m_replyReader->stop();
        if (m_voice != nullptr)
            m_voice->stop();
        if (m_chat != nullptr)
            m_chat->setReadingState(false);
    }
    if (m_proactive != nullptr) {
        m_proactive->setConfig(m_config.config());
        m_proactive->setClaimEnabled(next.dshEnabled && next.chatEnabled);
    }
    if (m_screenWatcher != nullptr)
        applyProactiveScreenConfig(next);
    if (m_liveRelay != nullptr) {
        // live 双闸（M4-T38）：模块激活 ∧ DSH 启用；设置保存后随配置收敛。
        if (featureactivation::liveRelayWanted(next.dshEnabled))
            m_liveRelay->start();
        else
            m_liveRelay->stop();
    }
    applyHotkeys();
    refreshChatConnection();
    return true;
}

void AppController::onProactiveItems(const QList<ProactiveItem> &items) {
    for (const ProactiveItem &item : items) {
        if (m_window != nullptr)
            m_window->showBubbleNotice(item.text, false, 8000);
        if (m_replyReader != nullptr)
            m_replyReader->feed(item.text, QString(), item.entry,
                                QStringLiteral("proactive:") + item.entry);
        qInfo().noquote() << QStringLiteral("主动唤醒消息（入口 %1）：%2").arg(item.entry, item.text);
    }
}

// ── 桌面通知（M4-T10-2）─────────────────────────────────────────────────

uitheme::Theme AppController::currentTheme() const {
    // 主窗素材库已加载 → 用 manifest 主题色与显示名；否则按 config 角色 id 映射
    //（启动早期 ChatWindow 构造时素材尚未加载，小克也不致错配成蓝）。
    if (m_window != nullptr && m_window->library().isValid())
        return m_window->theme();
    return uitheme::themeForCharacter(m_config.config().character, QString(),
                                      m_config.config().character);
}

// ── 全屏行为（M4-T27，移植旧版 window_screen.on_fullscreen_changed / overlay_peripherals）──

void AppController::onFullscreenTick() {
    if (m_window == nullptr)
        return;
    const bool hit = ForegroundWindow::foregroundFullscreen();
    if (m_fsPolicy.onProbe(hit, m_window->isVisible()))
        applyFullscreenBehavior();
}

void AppController::applyChatAppearance() {
    // M4-T32 / M4-T88：对话窗背景跟随所选窗口风格各取各的那套（经典小手机 =
    // chat_background*，宽屏现代 = modern_chat_background*，互不回退）；快速气泡
    // 与对话窗共用同一套（主题/取景/不透明度/卡片透出），取景按背景值共用。
    const Config &cfg = m_config.config();
    const Config::ChatBackgroundSet windowBg = cfg.chatWindowBackgroundFor(cfg.chatUiStyle);
    const chatbg::Background background = chatbg::resolveBackground(
        windowBg.value, windowBg.opacity, windowBg.fill, cfg.chatBgCrops, m_paths.assetsDir);
    if (m_chat != nullptr) {
        // M4-T44：设置页「对话窗口」风格切换即时生效（宽屏现代 / 紧凑经典）。
        m_chat->setUiStyle(cfg.chatUiStyle);
        m_chat->setBackground(background, cfg.chatCardOpacity);
    }
    if (m_quickChat != nullptr) {
        m_quickChat->setBubbleStyle(cfg.selfTalkBubbleStyle);
        m_quickChat->setBackground(background, cfg.chatCardOpacity);
    }
}

void AppController::applyFullscreenConfig() {
    const Config &cfg = m_config.config();
    const bool needWatch = cfg.autoHideFullscreen || cfg.fullscreenPassthrough;
    const bool visible = m_window != nullptr && m_window->isVisible();
    if (!needWatch) {
        // 两开关都关：停表并清掉全屏态（旧版"关门即恢复"，不滞留隐藏 / 穿透）。
        m_fsPolicy.configure(cfg.autoHideFullscreen, cfg.fullscreenPassthrough, visible);
        m_fsPolicy.onProbe(false, visible);
        if (m_fsTimer != nullptr && m_fsTimer->isActive())
            m_fsTimer->stop();
    } else {
        m_fsPolicy.configure(cfg.autoHideFullscreen, cfg.fullscreenPassthrough, visible);
        if (m_fsTimer != nullptr) {
            if (!m_fsTimer->isActive())
                m_fsTimer->start();
            onFullscreenTick();  // 启动 / 开关变化时立即探测收敛一次
        }
    }
    applyFullscreenBehavior();
}

void AppController::applyFullscreenBehavior() {
    if (m_window == nullptr)
        return;
    const bool hidden = m_fsPolicy.hidden();
    if (hidden) {
        if (m_window->isVisible()) {
            if (m_window->bubble() != nullptr)
                m_window->bubble()->dismiss();
            m_window->hide();
            qInfo().noquote() << "全屏应用出现：自动隐藏桌宠";
        }
        m_fsHiddenApplied = true;
    } else if (m_fsHiddenApplied) {
        m_fsHiddenApplied = false;
        m_window->show();
        qInfo().noquote() << "退出全屏：恢复显示桌宠";
    }
    m_window->setFullscreenPassthrough(m_fsPolicy.passthrough());
    if (m_quiet != nullptr)
        m_quiet->setFullscreen(m_fsPolicy.fullscreen());
}

bool AppController::systemNotify(const QString &title, const QString &message,
                                 const std::function<void()> &onClick, int durationMs) {
    // 桌面通知开关（M4-T27，旧键 system_notifications_enabled，默认开）。
    if (!m_config.config().systemNotificationsEnabled) {
        qInfo().noquote() << "桌面通知已关闭，忽略：" << title << "|" << message;
        return false;
    }
    // 摘除已关闭的旧通知（旧版 _prune_toasts 口径），再按序堆叠定位。
    m_toasts.removeAll(QPointer<NotificationPopup>());
    auto *toast = new NotificationPopup(title, message, durationMs);
    QPointer<NotificationPopup> guard(toast);
    m_toasts.append(guard);
    if (onClick) {
        connect(toast, &NotificationPopup::clicked, this, [onClick]() { onClick(); });
    }
    // 关闭/销毁后从列表摘除（含点击关闭与定时消失）。
    connect(toast, &QObject::destroyed, this, [this, guard]() {
        m_toasts.removeAll(guard);
        m_toasts.removeAll(QPointer<NotificationPopup>());
        // 剩余通知重新堆叠（旧版 position_stack 口径）。
        for (int i = 0; i < m_toasts.size(); ++i)
            if (NotificationPopup *popup = m_toasts.at(i).data())
                popup->positionBottomRight(i);
    });
    toast->positionBottomRight(m_toasts.size() - 1);
    toast->show();
    toast->raise();
    return true;
}

// ── 趣图彩蛋（M4-T10-3）─────────────────────────────────────────────────

void AppController::openFunImages() {
    if (m_funWindows == nullptr)
        m_funWindows = new FunImageWindows(this);
    const Config &cfg = m_config.config();
    // 4.4.105：读旧版 menu_easter_egg.image_dir 键；4.4.124（M4-T29）目录/标题
    // 解析收口到 core/FunEntry（相对路径按内置 assets 根，失效回退内置彩蛋池）。
    const QString dir = funentry::resolveImageDir(cfg.menuEasterEggImageDir, m_paths.assetsDir);
    const QString title = cfg.menuEasterEggTitle.isEmpty()
                              ? QStringLiteral("厉害了我的鲸")
                              : cfg.menuEasterEggTitle;
    if (!m_funWindows->open(dir, title)) {
        showBubble(QStringLiteral("没有可读取的彩蛋图片。"));
        qWarning().noquote() << "趣图彩蛋：没有可读取的图片，目录" << dir;
    }
}

// ── 天气（M4-T12b）───────────────────────────────────────────────────────

void AppController::showWeatherNow() {
    if (m_weather == nullptr)
        return;
    const Config &cfg = m_config.config();
    // 当前城市：weather_city 优先，空退回列表首项（已在 Config::fromJson 落实）。
    QString code = weather::cityCodeFor(cfg.weatherCityCodes, cfg.weatherCity);
    if (code.isEmpty()) {
        // 基础名再查一遍（「朝阳 · 辽宁」存码时可能只挂基础名）。
        code = weather::cityCodeFor(cfg.weatherCityCodes,
                                    weather::baseCityName(cfg.weatherCity));
    }
    m_weather->showWeather(cfg.weatherEnabled, cfg.weatherCity, code);
}

void AppController::onWeatherCityCommand(const QString &command, const QString &name) {
    if (m_weather == nullptr)
        return;
    Config cfg = m_config.config();
    if (command == QLatin1String("select")) {
        // 旧版 weather/menu.py::_on_city_picked：点城市 = 切换 + 立刻冒一次泡
        // （否则用户还要再点一次「查看天气」；点已选城市同样重报一次天气）。
        const QString city = weather::normalizeCityName(name);
        if (!city.isEmpty()) {
            if (!weather::sameCity(city, cfg.weatherCity)) {
                cfg.weatherCity = city;
                if (!cfg.weatherCityList.contains(city))
                    cfg.weatherCityList.append(city);
                m_config.config() = cfg;
                if (!m_config.save())
                    qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
                applySettings(cfg);
            }
            showWeatherNow();
        }
        return;
    }
    if (command == QLatin1String("remove")) {
        auto [remaining, newCurrent] =
            weather::removeCity(cfg.weatherCityList, name, cfg.weatherCity);
        bool changed = remaining.size() != cfg.weatherCityList.size() ||
                       newCurrent != cfg.weatherCity;
        if (!changed) {
            showBubbleFor(QStringLiteral("列表里没有「%1」").arg(name), 3200);
            return;
        }
        cfg.weatherCityList = remaining;
        cfg.weatherCity = newCurrent;
        cfg.weatherCityCodes = weather::retainCodesForCities(cfg.weatherCityCodes, remaining);
        m_config.config() = cfg;
        if (!m_config.save())
            qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
        applySettings(cfg);
        showBubbleFor(newCurrent.isEmpty()
                          ? QStringLiteral("已删除「%1」，城市清单已清空")
                                .arg(weather::normalizeCityName(name))
                          : QStringLiteral("已删除「%1」，当前城市切到「%2」")
                                .arg(weather::normalizeCityName(name), newCurrent),
                      4000);
        return;
    }
    if (command == QLatin1String("add")) {
        // 4.4.197（旧版 weather/menu.py::WeatherCityDialog）：搜索候选 + 手填兜底；
        // 同名候选才附地区标签；用户改字后的迟到结果按查询版本丢弃。
        WeatherCityDialog dialog(m_window);
        m_weatherCityDialog = &dialog;
        connect(&dialog, &WeatherCityDialog::searchRequested, this,
                [this, &dialog](const QString &query) {
                    if (m_weather == nullptr)
                        return;
                    if (m_weather->isBusy()) {
                        dialog.setSearchResults(
                            {}, QStringLiteral("上一次城市检索还没结束，稍后再试"),
                            dialog.searchEpoch());
                        return;
                    }
                    m_weatherCitySearchEpoch = dialog.searchEpoch();
                    m_weather->searchCity(query);
                });
        const int result = dialog.exec();
        m_weatherCityDialog = nullptr;
        if (result != QDialog::Accepted)
            return;
        const weather::CityCandidate entry = dialog.chosenEntry();
        if (entry.name.isEmpty())
            return;
        const QString label = entry.name;
        auto [newList, err] = weather::addCity(cfg.weatherCityList, label);
        if (!err.isEmpty()) {
            showBubbleFor(err, 6000);
            return;
        }
        cfg.weatherCityList = newList;
        cfg.weatherCity = label;  // 旧版 apply_added_city：新增城市总是设为当前
        if (!entry.code.isEmpty()) {
            cfg.weatherCityCodes.insert(label, entry.code);
            cfg.weatherCityCodes.insert(weather::baseCityName(label), entry.code);
        }
        m_config.config() = cfg;
        if (!m_config.save())
            qWarning().noquote() << "配置落盘失败：" << m_config.lastError();
        applySettings(cfg);
        showWeatherNow();  // 旧版 add_city_flow：添加后立即展示天气
        return;
    }
}

void AppController::onWeatherCitySearchReady(bool ok,
                                             const QList<weather::CityCandidate> &candidates,
                                             const QString &error) {
    if (m_weatherCityDialog != nullptr) {
        m_weatherCityDialog->setSearchResults(candidates, ok ? error : (error.isEmpty()
                                                                            ? QStringLiteral("网络不可用")
                                                                            : error),
                                              m_weatherCitySearchEpoch);
        return;
    }
    // 对话框已关闭（取消/输入改动后迟到）：丢弃，不静默加城市。
    qInfo().noquote() << "天气城市检索结果已无对话框接收：" << error;
}

// ── 待办提醒（M4-T12c）─────────────────────────────────────────────────────

void AppController::onTodoTick() {
    const Config &cfg = m_config.config();
    todo::TodoPrefs prefs;
    prefs.enabled = cfg.todoReminderEnabled;
    prefs.leadMinutes = cfg.todoReminderLeadMinutes;
    auto [fires, newItems] =
        todo::advanceTodoState(m_todoItems, prefs, QDateTime::currentDateTime());
    if (newItems.size() != m_todoItems.size() || fires.size() > 0) {
        // 盖戳/归档只在条目变化时落盘（旧版口径）；这里粗略以「有 fire 或状态
        // 可能变」为条件重存一次（advanceTodoState 出窗静默盖戳也会变列表）。
    }
    bool changed = false;
    if (newItems.size() == m_todoItems.size()) {
        for (int i = 0; i < newItems.size(); ++i) {
            if (!(newItems[i].firedLeadSlot == m_todoItems[i].firedLeadSlot &&
                  newItems[i].firedDueSlot == m_todoItems[i].firedDueSlot &&
                  newItems[i].enabled == m_todoItems[i].enabled)) {
                changed = true;
                break;
            }
        }
    } else {
        changed = true;
    }
    if (changed) {
        m_todoItems = newItems;
        if (!todo::TodoStore(todo::todoItemsPath(m_paths.dataDir)).save(m_todoItems))
            qWarning().noquote() << "待办条目落盘失败：" << m_paths.dataDir;
    }
    for (const todo::TodoFire &fire : fires) {
        const QString text = todo::fireText(fire);
        if (m_quiet != nullptr && m_quiet->blocked()) {
            // 免打扰（M4-T18）：待办提醒属普通提醒——气泡与朗读一并压住，提醒
            // 文本进暂存队列，结束（到期/提前）后统一汇报（旧版 todo/reminder.py）。
            m_quiet->remember(text);
            qInfo().noquote() << "待办提醒：免打扰暂存" << fire.title << fire.phase;
            continue;
        }
        // 交付确认制（M4-T77）：审批/提问占着气泡位或桌宠关闭到托盘时改道桌面通知，
        // 点击通知直达待办面板；盖戳已落盘，绝不静默吞掉这条提醒。
        showBubbleOrNotify(text, 8000, QStringLiteral("待办提醒"),
                           QStringLiteral("%1（%2）").arg(fire.title, fire.time),
                           [this]() { openTodoPanel(); });
        qInfo().noquote() << "待办提醒：" << fire.title << fire.phase;
        if (cfg.todoReminderSpeak && m_voice != nullptr)
            m_voice->speak(text, QString(), QStringLiteral("pet-ai"),
                           QStringLiteral("待办提醒"), cfg.chimeVolume);
    }
}

void AppController::onQuietStart(int minutes) {
    if (m_quiet == nullptr)
        return;
    m_quiet->startMinutes(minutes);  // 重选重新计时（旧版 QuietState.start 同口径）
    qInfo().noquote() << "免打扰：开始" << quietDurationLabel(minutes);
}

void AppController::onQuietEnd() {
    if (m_quiet == nullptr)
        return;
    // 只停计时；QuietService 立即结算一次（有暂存则汇报，空暂存则确认排空）。
    m_quiet->endNow();
    qInfo().noquote() << "免打扰：提前结束";
}

void AppController::openTodoPanel() {
    // 4.4.197（B12，旧版 todo/panel.py + app.open_todo_panel）：非模态单例，条目
    // 增删改即时落盘（set_items 口径）；重开时复用并聚焦已开的面板。
    if (m_todoPanel != nullptr) {
        m_todoPanel->show();
        m_todoPanel->raise();
        m_todoPanel->activateWindow();
        return;
    }
    auto *dialog =
        new TodoPanelDialog(m_todoItems, m_window, m_config.config().todoReminderEnabled);
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    const QString storePath = todo::todoItemsPath(m_paths.dataDir);
    dialog->setSaveHandler([this, storePath](const QList<todo::TodoItem> &items,
                                             QString *error) -> bool {
        const QJsonArray cleaned = todo::itemsToJson(items);
        QList<todo::TodoItem> cleanedItems = todo::cleanTodoItems(cleaned);
        if (!todo::TodoStore(storePath).save(cleanedItems)) {
            if (error != nullptr) {
                *error = QStringLiteral("待办未能写入磁盘，这次改动没有保存。\n\n条目文件：")
                         + storePath;
            }
            return false;
        }
        m_todoItems = cleanedItems;
        return true;
    });
    m_todoPanel = dialog;
    connect(dialog, &QDialog::finished, this, [this, dialog]() {
        if (m_todoPanel == dialog)
            m_todoPanel = nullptr;
    });
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

// ── 全局热键（M3b）───────────────────────────────────────────────────────

void AppController::applyHotkeys() {
    if (m_hotkeys == nullptr)
        return;
    const Config &cfg = m_config.config();
    QMap<QString, QString> bindings;
    bindings.insert(QStringLiteral("look_screen"), cfg.hotkeyLookScreen);
    bindings.insert(QStringLiteral("screen_capture"), cfg.hotkeyScreenCapture);
    bindings.insert(QStringLiteral("voice_record"), cfg.hotkeyVoiceRecord);
    bindings.insert(QStringLiteral("voice_send"), cfg.hotkeyVoiceSend);
    bindings.insert(QStringLiteral("voice_capture_send"), cfg.hotkeyVoiceCapture);
    const QMap<QString, QString> activeBindings =
        featureactivation::filterHotkeyBindings(bindings);
    const QList<HotkeyFailure> failures = m_hotkeys->apply(activeBindings);
    for (const HotkeyFailure &failure : failures) {
        qWarning().noquote() << QStringLiteral("全局快捷键未生效：%1（%2）%3")
                                    .arg(hotkey::actionLabel(failure.action), failure.text,
                                         failure.reason);
    }
}

void AppController::onHotkeyActivated(const QString &action) {
    // 功能模块激活门控（M4-T38）：模块停用后残留绑定/直连回调一律早退（旧版同口径）。
    if ((action == QLatin1String("look_screen") || action == QLatin1String("screen_capture"))
        && !featureactivation::isActive(QStringLiteral("vision")))
        return;
    if ((action == QLatin1String("voice_record") || action == QLatin1String("voice_send")
         || action == QLatin1String("voice_capture_send"))
        && !featureactivation::isActive(QStringLiteral("voice_input")))
        return;
    qInfo().noquote() << "全局快捷键触发：" << hotkey::actionLabel(action);
    if (action == QLatin1String("voice_record")) {
        onRecordToggle();
        return;
    }
    if (action == QLatin1String("voice_send")) {
        onVoiceSend(false);
        return;
    }
    if (action == QLatin1String("voice_capture_send")) {
        onVoiceSend(true);
        return;
    }
    // 看看屏幕 / 截图提问（M3c-2）：本地 OCR → 附文本/截图发 DSH（入口 pet-screen / pet-shot）。
    if (action == QLatin1String("look_screen")) {
        lookAtScreen();
        return;
    }
    if (action == QLatin1String("screen_capture")) {
        screenCaptureAsk();
        return;
    }
}

// ── 语音输入（M3b）───────────────────────────────────────────────────────

void AppController::showBubble(const QString &text, bool hold) {
    if (m_window != nullptr)
        m_window->showBubbleNotice(text, hold);
}

void AppController::releaseBubbleHold() {
    if (m_window != nullptr)
        m_window->releaseBubbleHold();
}

void AppController::onRecordToggle() {
    if (m_recording) {
        cancelRecording();
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_recordArmAtMs > 0 && now - m_recordArmAtMs <= 600) {
        m_recordArmAtMs = 0;
        startRecording();
        return;
    }
    m_recordArmAtMs = now;
    showBubble(QStringLiteral("再按一次录音键开始录音（防误触）"));
}

void AppController::startRecording() {
    if (m_recording || m_audioIn == nullptr)
        return;
    QString error;
    if (!m_audioIn->start(&error)) {
        showBubble(QStringLiteral("录音启动失败：%1").arg(error));
        return;
    }
    m_recording = true;
    m_pendingVoiceWav.clear();
    m_pendingCapture = false;
    m_voiceState.reset(QStringLiteral("recording"));
    m_pendingVoiceDictation = false;
    // 录音期间暂停朗读并全局压制新播报，避免扬声器漏音进麦克风（旧版 pause_for_recording）。
    m_chatLink.speechStopped();
    if (m_replyReader != nullptr)
        m_replyReader->stop();
    if (m_voice != nullptr)
        m_voice->setSuppressed(true);
    if (m_chat != nullptr)
        m_chat->setReadingState(false);
    showBubble(m_chatMicDictation
                   ? QStringLiteral("正在录音…点麦克风结束并转写，✕ 取消")
                   : QStringLiteral("正在录音…再按录音键取消 / 按发送键结束并发送"),
               true);
    m_recordTimer->start(m_config.config().voiceInputMaxSeconds * 1000);
    qInfo() << "语音输入：开始录音";
}

void AppController::cancelRecording() {
    if (m_recordTimer != nullptr)
        m_recordTimer->stop();
    if (m_audioIn != nullptr)
        m_audioIn->cancel();
    m_recording = false;
    m_chatMicDictation = false;
    m_pendingVoiceDictation = false;
    if (m_voice != nullptr)
        m_voice->setSuppressed(false);
    if (m_chat != nullptr)
        m_chat->setRecording(false);
    m_voiceState.reset(QStringLiteral("idle"));
    releaseBubbleHold();
    showBubble(QStringLiteral("已取消录音（录音已丢弃）"));
    qInfo() << "语音输入：取消录音";
}

void AppController::onRecordLimit() {
    if (!m_recording)
        return;
    m_audioIn->cancel();
    m_recording = false;
    m_chatMicDictation = false;
    m_pendingVoiceDictation = false;
    if (m_voice != nullptr)
        m_voice->setSuppressed(false);
    if (m_chat != nullptr)
        m_chat->setRecording(false);
    m_voiceState.reset(QStringLiteral("idle"));
    releaseBubbleHold();
    showBubble(QStringLiteral("⏱ 已到录音上限（%1 秒），本次录音已取消丢弃")
                   .arg(m_config.config().voiceInputMaxSeconds));
    qInfo() << "语音输入：到录音上限，取消丢弃";
}

void AppController::onVoiceSend(bool capture) {
    if (m_recording) {
        if (m_recordTimer != nullptr)
            m_recordTimer->stop();
        const bool dictation = m_chatMicDictation;
        QString error;
        const QByteArray wav = m_audioIn != nullptr ? m_audioIn->stop(&error) : QByteArray();
        m_recording = false;
        m_chatMicDictation = false;
        if (m_voice != nullptr)
            m_voice->setSuppressed(false);
        if (m_chat != nullptr)
            m_chat->setRecording(false, true);
        releaseBubbleHold();
        if (!error.isEmpty() || wav.isEmpty()) {
            m_pendingVoiceDictation = false;
            if (m_chat != nullptr)
                m_chat->setRecording(false);
            m_voiceState.reset(QStringLiteral("idle"));
            showBubble(QStringLiteral("录音失败：%1")
                           .arg(error.isEmpty() ? QStringLiteral("没有录到内容") : error));
            return;
        }
        if (!voiceinput::wavHasSpeech(wav)) {
            m_pendingVoiceDictation = false;
            if (m_chat != nullptr)
                m_chat->setRecording(false);
            m_voiceState.reset(QStringLiteral("idle"));
            if (capture)
                dispatchScreenshotOnly();
            else
                showBubble(QStringLiteral("无可发送内容（先按录音键录一段）"));
            return;
        }
        m_pendingVoiceWav = wav;
        m_pendingCapture = capture;
        m_pendingVoiceDictation = dictation;
        m_voiceState.forceSending();
        startVoiceTranscribe();
        return;
    }
    if (m_voiceState.state() == QLatin1String("pending") && !m_pendingVoiceWav.isEmpty()) {
        m_voiceState.forceSending();
        m_pendingCapture = capture;
        startVoiceTranscribe();
        return;
    }
    if (m_voiceState.state() == QLatin1String("sending")) {
        showBubble(QStringLiteral("正在处理上一条语音，请稍候"));
        return;
    }
    if (capture) {
        dispatchScreenshotOnly();
        return;
    }
    showBubble(QStringLiteral("无可发送内容（先按录音键录一段）"));
}

void AppController::startVoiceTranscribe() {
    const Config &cfg = m_config.config();
    const auto resetChatRecording = [this]() {
        m_pendingVoiceDictation = false;
        if (m_chat != nullptr)
            m_chat->setRecording(false);
    };
    if (m_dsh == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        resetChatRecording();
        m_voiceState.failSend();
        showBubble(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy() || m_pendingVoiceWav.isEmpty()) {
        resetChatRecording();
        m_voiceState.failSend();
        showBubble(QStringLiteral("DSH 正忙，语音未发送（已保留录音，可再按发送键重试）"));
        return;
    }
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->transcribe(m_pendingVoiceWav, cfg.dshEntry)) {
        resetChatRecording();
        m_voiceState.failSend();
        showBubble(QStringLiteral("语音识别请求未发出（DSH 正忙或未连接）"));
        return;
    }
    showBubble(QStringLiteral("正在识别语音…"), true);
    qInfo() << "语音输入：已上传录音，等待识别";
}

void AppController::onTranscribed(const QString &text) {
    releaseBubbleHold();
    const bool dictation = m_pendingVoiceDictation || m_chatMicDictation;
    m_pendingVoiceDictation = false;
    m_chatMicDictation = false;
    if (dictation) {
        m_voiceState.reset(QStringLiteral("idle"));
        if (m_chat != nullptr) {
            m_chat->setRecording(false);
            m_chat->insertTranscript(text);
        }
        qInfo() << "对话窗语音转写：已填入输入框（不自动发送）";
        return;
    }
    if (m_chat != nullptr)
        m_chat->setRecording(false);
    QList<dsh::ImageAttachment> images;
    if (m_pendingCapture) {
        QString error;
        const QByteArray jpeg = captureScreenshotJpeg(&error);
        if (!jpeg.isEmpty()) {
            dsh::ImageAttachment image;
            image.name = QStringLiteral("screenshot.jpg");
            image.data = jpeg;
            images.append(image);
        } else {
            qWarning().noquote() << "语音输入：截图失败：" << error;
            showBubble(QStringLiteral("截图失败：%1").arg(error));
        }
    }
    sendVoiceMessage(text, images);
}

void AppController::onTranscriptionFailed(const QString &message) {
    releaseBubbleHold();
    m_chatMicDictation = false;
    m_pendingVoiceDictation = false;
    if (m_chat != nullptr)
        m_chat->setRecording(false);
    m_voiceState.failSend();
    showBubble(QStringLiteral("语音识别失败：%1（已保留录音，可再按发送键重试）").arg(message));
    qWarning().noquote() << "语音识别失败：" << message;
}

void AppController::sendVoiceMessage(const QString &text,
                                     const QList<dsh::ImageAttachment> &images) {
    const Config &cfg = m_config.config();
    if (m_dsh == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        m_voiceState.failSend();
        showBubble(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        m_voiceState.failSend();
        showBubble(QStringLiteral("DSH 还在处理上一条消息，语音未发送（已保留录音）"));
        return;
    }
    // M4-T89：对话窗关闭即销毁；语音回合要写进窗，所以先按需重建（重建后首次露面自带
    // 一次历史同步）。
    showChatWindow(false);
    if (m_chat == nullptr) {
        m_voiceState.failSend();
        showBubble(QStringLiteral("对话窗没能打开，语音未发送（已保留录音，可再按发送键重试）"));
        return;
    }
    m_chat->switchSession(cfg.dshEntry);  // 语音回合固定写进「AI 对话」会话
    m_chat->setBusy(true);
    const QString content = text.trimmed().isEmpty() ? QStringLiteral("请看看这张图片。") : text.trimmed();
    m_chat->appendUserMessage(images.isEmpty()
                                  ? QStringLiteral("🎤 %1").arg(content)
                                  : QStringLiteral("🎤 %1（附 %2 张截图）").arg(content).arg(images.size()),
                              imagesFromAttachments(images));
    m_chat->beginAssistantReply();
    m_replyText.clear();
    m_replyEntry = cfg.dshEntry;
    m_replyFromVoice = true;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(content, cfg.dshEntry, images)) {
        m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        setChatBusy(false);
        m_replyFromVoice = false;
        m_voiceState.failSend();
        showBubble(QStringLiteral("语音消息发送失败（已保留录音，可再按发送键重试）"));
        return;
    }
    m_voiceState.succeedSend();
    m_pendingVoiceWav.clear();
    m_pendingCapture = false;
    showBubble(QStringLiteral("已发送语音消息"));
    qInfo() << "语音输入：已发送（" << content.size() << "字，" << images.size() << "张图）";
}

void AppController::dispatchScreenshotOnly() {
    QString error;
    const QByteArray jpeg = captureScreenshotJpeg(&error);
    if (jpeg.isEmpty()) {
        showBubble(QStringLiteral("截图失败：%1").arg(error));
        return;
    }
    const Config &cfg = m_config.config();
    if (m_dsh == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        showBubble(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        showBubble(QStringLiteral("DSH 还在处理上一条消息，截图未发送"));
        return;
    }
    dsh::ImageAttachment image;
    image.name = QStringLiteral("screenshot.jpg");
    image.data = jpeg;
    const QList<dsh::ImageAttachment> images{image};
    // M4-T89：对话窗关闭即销毁；截图回合要写进窗，所以先按需重建。
    showChatWindow(false);
    if (m_chat == nullptr) {
        showBubble(QStringLiteral("对话窗没能打开，截图未发送"));
        return;
    }
    m_chat->switchSession(cfg.dshEntry);  // 截图回合固定写进「AI 对话」会话
    m_chat->setBusy(true);
    m_chat->appendUserMessage(QStringLiteral("📷 截图（%1 KB）").arg(jpeg.size() / 1024),
                              imagesFromAttachments(images));
    m_chat->beginAssistantReply();
    m_replyText.clear();
    m_replyEntry = cfg.dshEntry;
    m_replyFromVoice = true;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(QStringLiteral("请看看这张图片。"), cfg.dshEntry, images)) {
        m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        setChatBusy(false);
        m_replyFromVoice = false;
        showBubble(QStringLiteral("截图发送失败：DSH 客户端正忙"));
        return;
    }
    m_voiceState.reset(QStringLiteral("idle"));
    m_pendingVoiceWav.clear();
    m_pendingCapture = false;
    showBubble(QStringLiteral("已发送截图"));
    qInfo() << "语音输入：未录音，仅发送截图" << jpeg.size() << "字节";
}

QImage AppController::captureAllScreens(QString *error) {
    // 全显示器虚拟画布（M4-T97，旧版 vision.capture_screen_bytes 口径）。
    return ScreenCapture::captureAllScreens(error);
}

QImage AppController::capturePrimaryScreen(QString *error) {
    // M4-T7：实现移入平台层（platform/win|linux|macos/ScreenCapture），此处只委托。
    return ScreenCapture::capturePrimaryScreen(error);
}

QByteArray AppController::captureScreenshotJpeg(QString *error) {
    // 旧版 vision.capture_screen_bytes：全屏（含多显示器）→ 缩到最长边 768 → JPEG q70，
    // 全程内存不落盘；不再发全尺寸 PNG（token 贵且多屏只抓主屏）。
    const QImage image = captureAllScreens(error);
    if (image.isNull())
        return QByteArray();
    const QByteArray bytes = screenask::encodeJpeg(image, screenask::kMaxEdge,
                                                   screenask::kJpegQuality);
    if (bytes.isEmpty() && error != nullptr)
        *error = QStringLiteral("截图编码 JPEG 失败");
    return bytes;
}

// ── 识屏（M3c-2）：看看屏幕 / 截图提问 ───────────────────────────────────

bool AppController::showBubbleFor(const QString &text, int durationMs) {
    // 旧版 _show_link_bubble：提醒队列非空时其它气泡一律让路，不覆盖常驻提醒。
    if (m_window == nullptr || m_alertQueue.hasActive())
        return false;
    return m_window->showBubbleNotice(text, false, durationMs);
}

bool AppController::showBubbleOrNotify(const QString &text, int durationMs,
                                       const QString &notifyTitle,
                                       const QString &notifyMessage,
                                       const std::function<void()> &onClick) {
    if (showBubbleFor(text, durationMs))
        return true;
    const QString msg = notifyMessage.isEmpty() ? text : notifyMessage;
    if (systemNotify(notifyTitle, msg, onClick, durationMs))
        return true;
    qWarning().noquote() << notifyTitle << "既未上屏也未发出桌面通知：" << msg;
    return false;
}

bool AppController::showAlert(const AlertItem &item) {
    if (m_window == nullptr)
        return false;
    // 免打扰门（4.4.195，旧版 window_alerts.show_alert）：普通提醒在免打扰期间
    // 不冒泡、转存暂存队列，结束（到期/提前/退出全屏）后统一汇报；审批/提问等
    // 状态类（alertSurvivesSuppression）照常穿透。
    if (m_quiet != nullptr && m_quiet->blocked()
        && !alertSurvivesSuppression(item.alertType, item.sticky, !item.buttons.isEmpty(),
                                     item.priority)) {
        m_quiet->remember(item.text);
        return false;
    }
    if (!m_alertQueue.enqueue(item))
        return false;
    pumpAlerts();
    return true;
}

void AppController::resolveAlert(const QString &id) {
    if (id.isEmpty())
        return;
    const auto removed = m_alertQueue.resolve(id);
    if (removed.has_value() && m_activeAlertId == id) {
        m_activeAlertId.clear();
        m_alertDismissTimer.stop();
        m_window->setAlertButtons({});
        if (!m_alertQueue.hasActive() && m_window->bubble() != nullptr) {
            // M4-T94：队列清空时把仍 hold 在屏上的提醒气泡收掉（旧版 resolve 后
            // 无后续提醒即隐藏；否则常驻气泡会一直停在屏幕上）。
            m_window->bubble()->dismiss();
        }
        pumpAlerts();
    }
}

void AppController::resolveInteractionAlerts(const QString &source,
                                              const QString &sessionId,
                                              const QString &kindPrefix) {
    const QString prefix = kindPrefix + source + QLatin1Char(':')
                           + (sessionId.isEmpty() ? QString() : sessionId + QLatin1Char(':'));
    for (const QString &id : m_alertQueue.idsByPrefix(prefix))
        resolveAlert(id);
}

void AppController::pumpAlerts() {
    if (m_window == nullptr)
        return;
    // 免打扰门（4.4.195，旧版 window_alerts.pump_alerts）：免打扰开始之前已入队的
    // 普通提醒一并转存暂存队列，结束（到期/提前/退出全屏）后统一汇报；审批/提问
    // 等状态类留在队列里照常推进。正在屏上展示的那条不动（旧版 pump 在 current
    // 非空时直接返回）。
    if (m_quiet != nullptr && m_quiet->blocked() && m_activeAlertId.isEmpty()) {
        m_alertQueue.deferNonSurviving(
            [](const AlertItem &queued) {
                return alertSurvivesSuppression(queued.alertType, queued.sticky,
                                                !queued.buttons.isEmpty(), queued.priority);
            },
            [this](const QString &text) { m_quiet->remember(text); });
    }
    const auto current = m_alertQueue.current();
    if (!current.has_value()) {
        m_activeAlertId.clear();
        m_alertDismissTimer.stop();
        m_window->setAlertButtons({});
        m_window->setAlertActive(false);
        return;
    }
    const AlertItem item = *current;
    m_activeAlertId = item.id;
    m_window->setAlertActive(true);
    SpeechBubble *bubble = m_window->bubble();
    if (!bubble->isVisible() || bubble->text() != item.text
        || m_window->isBubbleHeld() != item.sticky) {
        m_window->showBubbleNotice(item.text, item.sticky, item.durationMs, item.sticky,
                                   item.subtitle);
    } else if (bubble->subtitle() != item.subtitle) {
        bubble->setSubtitle(item.subtitle);
    }
    m_window->setAlertButtons(item.buttons);
    if (!item.sticky && item.durationMs > 0)
        m_alertDismissTimer.start(item.durationMs);
    else
        m_alertDismissTimer.stop();
}

void AppController::restoreAfterSuppression() {
    if (m_window == nullptr)
        return;
    m_window->setBubbleSuppressed(false);
    // 抑制解除但桌宠仍挂起/关闭：不推进队列，等恢复显示时 pumpAlerts 补投。
    if (m_window->isSuspended()) {
        m_window->setAlertActive(m_alertQueue.hasActive());
        return;
    }
    // 抑制期间被隐藏的普通限时提醒（非 sticky 且不存活）：结束它并推进队列，
    // 否则后续提醒会被永久吞掉（旧版 restore_after_suppression）。存活类
    // （粘滞审批/提问或 lifecycle 等）保留 current，由 pumpAlerts 重挂。
    if (m_alertQueue
            .dropCurrentUnless([](const AlertItem &current) {
                return alertSurvivesSuppression(current.alertType, current.sticky,
                                                !current.buttons.isEmpty(),
                                                current.priority);
            })
            .has_value()) {
        m_activeAlertId.clear();
        m_alertDismissTimer.stop();
        m_window->setAlertButtons({});
    }
    pumpAlerts();
}

void AppController::onAlertButtonClicked(int index) {
    if (m_activeAlertId.isEmpty())
        return;
    const auto current = m_alertQueue.current();
    if (!current.has_value() || index < 0 || index >= current->buttons.size())
        return;
    const QString label = current->buttons.at(index);
    const QString id = m_activeAlertId;
    if (current->alertType == QLatin1String("file_interpret")) {
        // 旧版 CONFIRM_ALERT_ID 两按钮：「解读」/「不用了」（M4-T94）。
        resolveAlert(id);
        const QStringList pending = m_pendingInterpretPaths;
        m_pendingInterpretPaths.clear();
        if (index == 0)
            startFileInterpret(pending);
        return;
    }
    if (label != QLatin1String("知道了"))
        return;
    if (current->alertType == QLatin1String("model_access")) {
        m_modelAccessTracker.dismissAlert(m_modelAccessKeys.take(id));
        m_modelAccessFirstMs.remove(id);
    }
    resolveAlert(id);
}

QString AppController::characterDisplayName() const {
    const QString cid = CharacterLibrary::canonicalId(m_config.config().character);
    const Config &cfg = m_config.config();
    QString fallback = m_window != nullptr ? m_window->library().displayName().trimmed()
                                           : QString();
    if (fallback.isEmpty())
        fallback = CharacterLibrary::manifestDisplayName(
            m_paths.assetsDir, m_paths.dataDir, cid, m_legacyCharacterRoots);
    return charalias::displayName(cid, fallback.isEmpty() ? cid : fallback,
                                  cfg.characterAliases);
}

void AppController::renameCurrentCharacter() {
    const Config &current = m_config.config();
    const QString cid = CharacterLibrary::canonicalId(current.character);
    const QString shown = characterDisplayName();
    bool ok = false;
    const QString name = QInputDialog::getText(
        m_window, QStringLiteral("重命名角色"),
        QStringLiteral("给桌宠起个名字（留空恢复默认）："), QLineEdit::Normal, shown, &ok);
    if (!ok)
        return;
    Config next = current;
    charalias::setAlias(&next.characterAliases, cid, name);
    m_config.config() = next;
    if (!m_config.save()) {
        qWarning().noquote() << "角色别名落盘失败：" << m_config.lastError();
        return;
    }
    applySettings(next);
    showBubbleFor(QStringLiteral("角色名：%1").arg(characterDisplayName()), 2600);
}

QString AppController::foregroundAppInfo() const {
#ifdef Q_OS_WIN
    const HWND hwnd = GetForegroundWindow();
    if (hwnd == nullptr)
        return QString();
    wchar_t title[256] = {0};
    GetWindowTextW(hwnd, title, 256);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    QString process;
    if (pid != 0) {
        HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (handle != nullptr) {
            wchar_t path[MAX_PATH] = {0};
            DWORD size = MAX_PATH;
            if (QueryFullProcessImageNameW(handle, 0, path, &size))
                process = QFileInfo(QString::fromWCharArray(path)).fileName();
            CloseHandle(handle);
        }
    }
    QStringList parts;
    if (!process.isEmpty())
        parts.append(process);
    const QString windowTitle = QString::fromWCharArray(title).trimmed();
    if (!windowTitle.isEmpty())
        parts.append(windowTitle);
    return parts.join(QStringLiteral(" | "));
#else
    return QString();
#endif
}

void AppController::lookAtScreen() {
    // 看看屏幕模块未激活（M4-T38）：热键/回调兜底早退（菜单已由 PetWindow 门控剔除）。
    if (!featureactivation::isActive(QStringLiteral("vision")))
        return;
    const Config &cfg = m_config.config();
    if (!cfg.dshEnabled || !cfg.chatEnabled) {
        showBubbleFor(dshNotEnabledMessage(), 6000);
        return;
    }
    if (m_visionBusy) {
        showBubbleFor(QStringLiteral("上一张还没看完呢…"), 3200);
        return;
    }
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_lastLookAtMs > 0 && now - m_lastLookAtMs < 4000) {
        showBubbleFor(QStringLiteral("喘口气嘛，刚看过啦…"), 3200);
        return;
    }
    m_lastLookAtMs = now;
    startVisionAsk(QStringLiteral("look"));
}

void AppController::screenCaptureAsk() {
    if (!featureactivation::isActive(QStringLiteral("vision")))
        return;
    const Config &cfg = m_config.config();
    if (!cfg.dshEnabled || !cfg.chatEnabled) {
        showBubbleFor(dshNotEnabledMessage(), 6000);
        return;
    }
    if (m_visionBusy) {
        showBubbleFor(QStringLiteral("上一张还没看完呢…"), 3200);
        return;
    }
    startVisionAsk(QStringLiteral("shot"));
}

void AppController::startVisionAsk(const QString &kind) {
    if (!featureactivation::isActive(QStringLiteral("vision")))
        return;
    // 截图提问走框选（M4-T17）：冻结帧 → 框选覆盖层 → 动作条；看看屏幕
    // 保持全屏直抓（旧版口径：look 无框选，纯视觉不再依赖本地 OCR）。
    if (kind == QLatin1String("shot")) {
        startScreenshotSelection();
        return;
    }
    QString error;
    const QImage screen = captureAllScreens(&error);
    if (screen.isNull()) {
        showBubbleFor(QStringLiteral("看不清啊…%1")
                          .arg(pet::ocr::truncateForBubble(error, 60)),
                      5000);
        return;
    }
    startVisionPipeline(kind, screen, QString(), QString(), QString());
}

void AppController::startScreenshotSelection() {
    if (m_captureHider != nullptr) {
        // 已在采集中（含等帧那 60ms）：不重复隐藏、不叠第二层覆盖层。
        showBubbleFor(QStringLiteral("上一轮截图还没收口，稍等一下"), 2500);
        return;
    }
    // M4-T83（旧版 screen_capture WindowHider）：抓屏前让自家顶层窗口（桌宠 / 对话窗 /
    // 设置页……）从屏幕上消失，冻结帧里不拍到自家的脸；只还原自己藏过的——用户手动藏
    // 起来的桌宠不因一次截图被唤出。头顶气泡是「藏了就算收起」的一次性窗口：先收掉、
    // 不进账本，否则还原时会冒出一条早已过期的旧气泡。
    if (m_window != nullptr && m_window->bubble() != nullptr)
        m_window->bubble()->dismiss();
    // 旧版 _WatcherGate：截图会话期间暂停主动识屏观察器，收口后按原状态恢复。
    if (m_screenWatcher != nullptr && m_screenWatcher->isRunning() &&
        !m_screenWatcherPausedForCapture) {
        m_screenWatcherPausedForCapture = true;
        m_screenWatcher->pause();
    }
    m_captureHider = std::make_unique<WindowHider>(visibleTopLevelWindows());
    m_captureHider->hideAll();
    // 给合成器一帧时间收走刚藏掉的窗口再抓屏（旧版 settle_before_grab：等不到也不算失败，照常抓）。
    QTimer::singleShot(kCaptureSettleMs, this, [this]() { showSelectionOverlay(); });
}

void AppController::showSelectionOverlay() {
    if (m_captureHider == nullptr)
        return;  // 本轮已经收口
    QString error;
    const QImage frame = capturePrimaryScreen(&error);
    if (frame.isNull()) {
        restoreCaptureWindows();
        showBubbleFor(QStringLiteral("看不清啊…%1")
                          .arg(pet::ocr::truncateForBubble(error, 60)),
                      5000);
        return;
    }
    m_overlayFrame = frame;
    auto *overlay = new SelectionOverlay(frame);
    m_selectionOverlay = overlay;
    const Config &cfg = m_config.config();
    overlay->setCapabilities(
        m_ocr != nullptr && !m_ocr->isBusy(),
        cfg.dshEnabled && cfg.chatEnabled && m_dsh != nullptr && !m_dsh->isBusy()
            && !m_visionBusy,
        translationConfigured());
    connect(overlay, &SelectionOverlay::actionTriggered, this,
            &AppController::onSelectionAction);
    connect(overlay, &SelectionOverlay::cancelled, this, [this](const QString &reason) {
        qInfo().noquote() << QStringLiteral("截图提问：框选取消（%1）").arg(reason);
        m_overlayFrame = QImage();
        restoreCaptureWindows();
    });
    // 覆盖层被 Qt 直接销毁（异常退出 / 被系统回收）时没有 Esc / Enter 信号可等——
    // 不接这一手，窗口就永远留在隐藏态、桌宠凭空消失。
    connect(overlay, &QObject::destroyed, this, [this]() { restoreCaptureWindows(); });
    overlay->show();
    overlay->raise();
    overlay->activateWindow();
    overlay->setFocus();
}

void AppController::restoreCaptureWindows() {
    if (m_captureHider == nullptr)
        return;
    m_captureHider->restoreAll();
    m_captureHider.reset();
    if (m_screenWatcherPausedForCapture) {
        m_screenWatcherPausedForCapture = false;
        if (m_screenWatcher != nullptr &&
            featureactivation::isActive(QStringLiteral("proactive"))) {
            m_screenWatcher->resume(
                proactive::effectiveProactiveConfig(m_config.config().proactiveScreenRaw()));
        }
    }
}

void AppController::onSelectionAction(SelectionOverlay::Action action,
                                      const QRect &selection) {
    // 覆盖层 WA_DeleteOnClose：信号已带选区，本地冻结帧完成裁剪后即可清。
    const qreal dpr =
        m_overlayFrame.devicePixelRatio() > 0 ? m_overlayFrame.devicePixelRatio() : 1.0;
    // 旧版 device_rect 口径：左/上取 floor、右/下取 ceil——宁可多覆盖一像素不漏。
    const int left = int(std::floor(selection.x() * dpr));
    const int top = int(std::floor(selection.y() * dpr));
    const int right = int(std::ceil((selection.x() + selection.width()) * dpr));
    const int bottom = int(std::ceil((selection.y() + selection.height()) * dpr));
    QRect phys(left, top, right - left, bottom - top);
    phys = phys.intersected(m_overlayFrame.rect());
    if (phys.isEmpty()) {
        showBubbleFor(QStringLiteral("框选区域无效"), 4000);
        return;
    }
    const QImage crop = m_overlayFrame.copy(phys);
    m_overlayFrame = QImage();
    // 选区已拿到：先把自家窗口还回来，不等覆盖层关闭 / OCR 出结果。
    restoreCaptureWindows();
    // 平移翻译定位：选区逻辑坐标 + 覆盖层窗口原点 = 全局屏幕坐标。
    QRect globalSelection = selection;
    if (m_selectionOverlay != nullptr)
        globalSelection.translate(m_selectionOverlay->pos());
    // M4-T77：只给进入 OCR/翻译管线的动作记快照；「复制图像」「问问肥鱼」不得覆盖
    // 还摆在屏上的结果卡片的图/锚点（旧版按卡片 _OpContext/_continue_image 快照）。
    switch (action) {
    case SelectionOverlay::Action::Ask:
        // 截图问答浮窗（M4-T54）：图进输入栏上方，用户自己打字点「发送」才出网。
        openScreenAsk(crop, QString(), globalSelection);
        break;
    case SelectionOverlay::Action::Copy:
        QApplication::clipboard()->setImage(crop);
        showBubbleFor(QStringLiteral("截图已复制到剪贴板"), 4000);
        break;
    case SelectionOverlay::Action::Ocr:
        if (m_ocr == nullptr || m_ocr->isBusy()) {
            showBubbleFor(QStringLiteral("本地 OCR 不可用或正忙"), 4000);
            return;
        }
        m_overlayCrop = crop;
        m_overlayAnchor = globalSelection;
        m_overlayOcrPending = true;
        ++m_screenResultRound;
        showOcrLoading();
        if (!m_ocr->recognizeAsync(crop)) {
            m_overlayOcrPending = false;
            if (m_ocrPanel != nullptr)
                m_ocrPanel->endLoading(m_screenResultRound);
            showBubbleFor(QStringLiteral("本地 OCR 启动失败"), 4000);
        }
        break;
    case SelectionOverlay::Action::Translate:
        // 截图翻译（M4-T20）：先本地 OCR 取字（原图不出本机），再走官方翻译 API。
        if (m_ocr == nullptr || m_ocr->isBusy()) {
            showBubbleFor(QStringLiteral("本地 OCR 不可用或正忙"), 4000);
            return;
        }
        m_translateCrop = crop;
        m_translateAnchor = globalSelection;
        if (m_translate != nullptr)
            m_translate->cancel();
        m_translateOcrPending = true;
        ++m_screenResultRound;
        if (m_translatePanel == nullptr) {
            ensureTranslatePanel();
        }
        // M4-T79：先过程态加载动画（与后续「正在翻译」同轮，不重抽图标）。
        m_translatePanel->startLoading(m_screenResultRound);
        m_translatePanel->showBelow(globalSelection);
        if (!m_ocr->recognizeAsync(crop)) {
            m_translateOcrPending = false;
            m_translatePanel->endLoading(m_screenResultRound);
            showBubbleFor(QStringLiteral("本地 OCR 启动失败"), 4000);
        }
        break;
    }
}

bool AppController::translationConfigured() const {
    const Config &cfg = m_config.config();
    for (const TranslationProvider &provider : cfg.translationProviders) {
        if (provider.type != QLatin1String("baidu")
            && provider.type != QLatin1String("baidu_llm")
            && provider.type != QLatin1String("aliyun"))
            continue;
        if (provider.cred.trimmed().isEmpty())
            continue;
        if (!secret::readSecret(secret::secretRefFor(provider.id)).trimmed().isEmpty())
            return true;
    }
    return false;
}

TranslatePanel *AppController::ensureTranslatePanel() {
    if (m_translatePanel == nullptr) {
        m_translatePanel = new TranslatePanel(currentTheme(), m_paths.assetsDir);
        connect(m_translatePanel, &TranslatePanel::languageChanged, this,
                &AppController::retranslate);
        connect(m_translatePanel, &TranslatePanel::askRequested, this, [this]() {
            openScreenAsk(m_translateCrop, m_translateSource, m_translateAnchor);
        });
    }
    return m_translatePanel;
}

void AppController::startTranslateFromSource(const QString &source) {
    ensureTranslatePanel();
    if (m_translate != nullptr)
        m_translate->cancel();  // 新一次翻译覆盖在飞的那一次
    m_translateSource = source;
    if (source.isEmpty()) {
        m_translatePanel->showStatus(QString(), QStringLiteral("没有识别到文字，无可翻译"));
        m_translatePanel->showBelow(m_translateAnchor);
        return;
    }
    if (!translationConfigured() || m_translate == nullptr) {
        // 旧版口径：一家都没配齐 → 显式报「要先添加翻译服务」，原文照摆不白屏。
        m_translatePanel->showStatus(source, translate::unavailableReason());
        m_translatePanel->showBelow(m_translateAnchor);
        return;
    }
    m_translatePanel->showLoading(source);
    m_translatePanel->showBelow(m_translateAnchor);
    if (!m_translate->translate(source, m_config.config().translationProviders,
                                QStringLiteral("auto"))) {
        m_translatePanel->showStatus(source, QStringLiteral("翻译失败：翻译引擎正忙"),
                                     true);
        m_translatePanel->showBelow(m_translateAnchor);
    }
}

void AppController::onTranslateFinished(bool ok, const QString &translated,
                                        const QString &error) {
    if (m_translatePanel == nullptr)
        return;
    if (ok) {
        const QString status = QStringLiteral("已翻译 · %1 字").arg(translated.size());
        m_translatePanel->showResult(m_translateSource, translated, status, true);
        qInfo().noquote() << QStringLiteral("截图翻译：完成（%1 字 → %2 字）")
                                 .arg(m_translateSource.size())
                                 .arg(translated.size());
    } else {
        m_translatePanel->showStatus(m_translateSource,
                                     QStringLiteral("翻译失败：%1").arg(error), true);
        qWarning().noquote() << "截图翻译：失败：" << error;
    }
    m_translatePanel->showBelow(m_translateAnchor);
}

void AppController::retranslate(const QString &target) {
    if (m_translatePanel == nullptr || m_translate == nullptr)
        return;
    const QString source = m_translateSource;
    if (source.trimmed().isEmpty())
        return;
    if (!translationConfigured()) {
        m_translatePanel->showStatus(source, translate::unavailableReason(), true);
        return;
    }
    m_translate->cancel();  // 重翻是一次独立操作：覆盖在飞请求，OCR 不重跑
    m_translatePanel->showLoading(source);
    m_translate->translate(source, m_config.config().translationProviders, target);
}

TranslatePanel *AppController::ensureOcrPanel() {
    if (m_ocrPanel == nullptr) {
        m_ocrPanel = new TranslatePanel(currentTheme(), m_paths.assetsDir);
        connect(m_ocrPanel, &TranslatePanel::askRequested, this, [this]() {
            if (m_ocrPanel == nullptr)
                return;
            const QString current = m_ocrPanel->primaryText();
            m_ocrPanel->hide();
            openScreenAsk(m_overlayCrop, current, m_overlayAnchor);
        });
    }
    return m_ocrPanel;
}

void AppController::showOcrLoading() {
    // M4-T79：点下「提取文字」即弹加载动画占位卡（旧版 result_panel.py 同口径）。
    TranslatePanel *panel = ensureOcrPanel();
    panel->showOcrLoading(m_screenResultRound);
    panel->showBelow(m_overlayAnchor);
}

void AppController::showOcrResultDialog(const QString &text) {
    // M4-T78：对齐旧版 `result_panel.py`——非模态、可拖动可缩放、摆在选区下方的
    // 结果浮层（不再是居中模态 QDialog）。复用 `TranslatePanel` 的浮层骨架，
    // 切到 OCR 展示态：复制全文不关窗 + 继续提问带本卡快照的图与选区。
    TranslatePanel *panel = ensureOcrPanel();
    const QString trimmed = text.trimmed();
    const QString status = trimmed.isEmpty()
                               ? QStringLiteral("没有识别到文字")
                               : QStringLiteral("本地识别 · %1 字").arg(trimmed.size());
    panel->showOcrResult(trimmed, status);
    panel->showBelow(m_overlayAnchor);
}

void AppController::startVisionPipeline(const QString &kind, const QImage &screen,
                                        const QString &memoryContext,
                                        const QString &process, const QString &activity) {
    // 看看屏幕模块未激活（M4-T38）：识屏管线入口早退（主动识屏依赖闭包含 vision，不会误伤）。
    if (!featureactivation::isActive(QStringLiteral("vision"))) {
        if (kind == QLatin1String("proactive") && m_screenWatcher != nullptr)
            m_screenWatcher->abortRequest();
        return;
    }
    const auto abortProactive = [this, kind]() {
        if (kind == QLatin1String("proactive") && m_screenWatcher != nullptr) {
            releaseBubbleHold();
            m_screenWatcher->abortRequest();
        }
    };
    // M4-T97：纯视觉管线，不跑本地 OCR、不把 OCR 文本塞进提示词
    //（旧版 D81/D124：capture_screen_bytes → 768px JPEG q70 → ask_about_screen_via_dsh）。
    const QByteArray jpeg = screenask::encodeJpeg(screen, screenask::kMaxEdge,
                                                  screenask::kJpegQuality);
    if (jpeg.isEmpty()) {
        showBubbleFor(QStringLiteral("看不清啊…截图编码 JPEG 失败"), 5000);
        abortProactive();
        return;
    }
    m_visionBusy = true;
    m_visionKind = kind;
    m_visionEntry = kind == QLatin1String("shot") ? QStringLiteral("pet-shot")
                                                  : QStringLiteral("pet-screen");
    m_visionJpeg = jpeg;
    m_visionMemoryContext = memoryContext;
    m_visionProcess = process;
    m_visionActivity = activity;
    if (kind != QLatin1String("proactive")) {
        showBubbleFor(kind == QLatin1String("look") ? QStringLiteral("让我看看…")
                                                    : QStringLiteral("让我看看这张图…"),
                      6000);
    }
    qInfo().noquote() << QStringLiteral("识屏：截图编码 JPEG（%1，%2×%3，%4 KB）")
                             .arg(kind)
                             .arg(screen.width())
                             .arg(screen.height())
                             .arg(jpeg.size() / 1024);
    sendVisionRequest();
}

void AppController::onOcrRecognized(const pet::OcrResult &result) {
    // M4-T20：框选「翻译」的回传路由——OCR 原文 → 翻译链（与识屏/提取文字互不占用）。
    if (m_translateOcrPending) {
        m_translateOcrPending = false;
        if (!result.ok) {
            showBubbleFor(QStringLiteral("看不清啊…%1")
                              .arg(pet::ocr::truncateForBubble(result.error, 60)),
                          5000);
            qWarning().noquote() << "框选翻译：本地 OCR 失败：" << result.error;
            if (m_translatePanel != nullptr)
                m_translatePanel->endLoading(m_screenResultRound);
            return;
        }
        startTranslateFromSource(result.text.trimmed());
        return;
    }
    // M4-T17：框选「提取文字」的回传路由（与识屏管线互不占用）。
    if (m_overlayOcrPending) {
        m_overlayOcrPending = false;
        if (!result.ok) {
            showBubbleFor(QStringLiteral("看不清啊…%1")
                              .arg(pet::ocr::truncateForBubble(result.error, 60)),
                          5000);
            qWarning().noquote() << "框选提取文字：本地 OCR 失败：" << result.error;
            if (m_ocrPanel != nullptr)
                m_ocrPanel->endLoading(m_screenResultRound);
            return;
        }
        showOcrResultDialog(result.text);
        return;
    }
}

void AppController::sendVisionRequest() {
    const bool proactive = m_visionKind == QLatin1String("proactive");
    const Config &cfg = m_config.config();
    // 识屏回合不依赖对话窗（回复走气泡；有窗才顺带写进会话视图）。
    if (m_dsh == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        m_visionBusy = false;
        m_visionJpeg.clear();
        if (proactive) {
            releaseBubbleHold();
            m_screenWatcher->abortRequest();
        } else {
            showBubbleFor(dshNotEnabledMessage(), 6000);
        }
        return;
    }
    if (m_dsh->isBusy()) {
        m_visionBusy = false;
        m_visionJpeg.clear();
        if (proactive) {
            releaseBubbleHold();
            m_screenWatcher->abortRequest();
        } else {
            showBubbleFor(QStringLiteral("DSH 还在处理上一条消息，稍后再试"), 5000);
        }
        return;
    }
    if (proactive) {
        // 真实请求前的额度消耗（旧版 consume_budget：按真实请求计费；落盘失败
        // fail-closed；超额 = 当日额度用完，按旧版语义记熔断计数）
        if (m_screenWatcher->limiter()->consumeBudget() == false) {
            m_visionBusy = false;
            m_visionJpeg.clear();
            releaseBubbleHold();
            m_screenWatcher->finishRequest(false, m_visionProcess, m_visionActivity);
            qWarning().noquote() << "主动识屏：今日额度已用完，本次中止";
            return;
        }
    }
    const QString appInfo = foregroundAppInfo();
    const QString petName = characterDisplayName();
    const QString prompt = m_visionKind == QLatin1String("shot")
                               ? screenask::defaultQuestion()
                               : pet::ocr::buildLookUserText(appInfo, petName,
                                                             m_visionMemoryContext);

    dsh::ImageAttachment image;
    image.name = QStringLiteral("screenshot.jpg");
    image.data = m_visionJpeg;
    const QList<dsh::ImageAttachment> images{image};

    m_replyText.clear();
    m_replyFromVoice = false;
    m_replyFromVision = true;
    m_replyEntry = m_visionEntry;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(prompt, m_visionEntry, images)) {
        m_replyFromVision = false;
        m_visionBusy = false;
        m_visionJpeg.clear();
        showBubbleFor(QStringLiteral("看不清啊…DSH 客户端正忙"), 5000);
        if (proactive) {
            // 额度已消耗但请求没发出（DSH 忙）：按旧版语义记失败（熔断计数）
            releaseBubbleHold();
            m_screenWatcher->finishRequest(false, m_visionProcess, m_visionActivity);
        }
        return;
    }
    m_visionJpeg.clear();
    qInfo().noquote() << QStringLiteral("识屏：已发送 DSH（入口 %1，%2 张图，%3 KB）")
                             .arg(m_visionEntry)
                             .arg(images.size())
                             .arg(image.data.size() / 1024);
}

void AppController::onProactiveLook(const QImage &image, const QString &appInfo,
                                    const QString &process, const QString &activity,
                                    const QString &memoryContext) {
    Q_UNUSED(appInfo);
    if (!featureactivation::isActive(QStringLiteral("proactive"))) {
        releaseBubbleHold();
        if (m_screenWatcher != nullptr)
            m_screenWatcher->abortRequest();
        return;
    }
    // 宿主侧守卫（观察器 G0-G6 之后）：DSH 未启用 / 上一轮未完 → 中止不计熔断
    //（配置/资源状态；观察器的在飞标志同步复位）
    const Config &cfg = m_config.config();
    if (!cfg.dshEnabled || !cfg.chatEnabled || m_visionBusy ||
        (m_dsh != nullptr && m_dsh->isBusy())) {
        releaseBubbleHold();
        m_screenWatcher->abortRequest();
        qInfo().noquote() << "主动识屏：宿主侧守卫拦截，本次跳过";
        return;
    }
    startVisionPipeline(QStringLiteral("proactive"), image, memoryContext, process,
                        activity);
}

void AppController::onProactiveDshMissing() {
    if (!featureactivation::isActive(QStringLiteral("proactive")))
        return;
    // 未连接 DSH 的留痕（红线 7：不静默）——后台功能没有用户在等，只记日志
    // 不冒泡；连上后由观察器复位留痕标志。
    qWarning().noquote() << QStringLiteral(
        "主动识屏：还没连接 DSH，已跳过（到「设置 → DSH 连接」打开后自动恢复）");
}

// ── 手动朗读 / 停止朗读（M3b T4）────────────────────────────────────────

void AppController::onChatReadAloud() {
    if (m_chat == nullptr || m_voice == nullptr || m_replyReader == nullptr)
        return;
    const QString text = m_chat->lastAssistantText().trimmed();
    if (text.isEmpty()) {
        m_chat->appendNotice(QStringLiteral("没有可朗读的 AI 回复"));
        return;
    }
    const Config &cfg = m_config.config();
    m_chatLink.speechStopped();  // 换念别的：正在绑定的回复气泡不再等语音
    m_replyReader->stop();
    m_voice->stop();
    m_replyEntry = cfg.dshEntry;
    const QString sessionId = m_dsh != nullptr ? m_dsh->cachedSession(cfg.dshEntry) : QString();
    m_chat->setReadingState(true);
    m_replyReader->speakNow(text, sessionId, cfg.dshEntry);
    qInfo() << "手动朗读：开始（" << text.size() << "字）";
}

void AppController::onChatStopRead() {
    m_chatLink.speechStopped();
    if (m_replyReader != nullptr)
        m_replyReader->stop();
    if (m_voice != nullptr)
        m_voice->stop();
    if (m_chat != nullptr)
        m_chat->setReadingState(false);
    qInfo() << "手动朗读：已停止";
}

void AppController::updateReadingState() {
    if (m_chat == nullptr)
        return;
    const bool busy = (m_voice != nullptr && m_voice->isBusy()) ||
                      (m_replyReader != nullptr && m_replyReader->pending() > 0);
    if (!busy)
        m_chat->setReadingState(false);
}

void AppController::startSelfTalkPrecache(const QString &reason) {
    const Config &cfg = m_config.config();
    if (!cfg.selfTalkVoicePrecacheEnabled || m_edgeTts == nullptr || m_voice == nullptr)
        return;
    if (cfg.dshEnabled && cfg.chatEnabled) {
        // 同旧版 _plugin_answers：连着 DSH 时点击出声由插件 TTS 链管，不预生成快照。
        qInfo().noquote() << "台词语音预缓存：已连接 DSH，跳过";
        return;
    }
    EdgeTtsOptions options;
    options.voice = cfg.edgeTtsVoice;
    options.rate = cfg.edgeTtsRate;
    options.pitch = cfg.edgeTtsPitch;
    const QStringList pending = selftalkvoice::pendingLines(
        m_voice->cacheDir(), cfg.selfTalkTexts, cfg.characterProfiles, options);
    if (pending.isEmpty())
        return;
    for (const QString &line : pending) {
        if (!m_selfTalkPrecacheQueue.contains(line))
            m_selfTalkPrecacheQueue.append(line);
    }
    qInfo().noquote() << "台词语音预缓存：待合成" << m_selfTalkPrecacheQueue.size() << "句"
                      << (reason.isEmpty() ? QString() : QStringLiteral("（%1）").arg(reason));
    pumpSelfTalkPrecache();
}

void AppController::pumpSelfTalkPrecache() {
    if (m_selfTalkPrecacheQueue.isEmpty() || m_edgeTts == nullptr || m_voice == nullptr)
        return;
    const Config &cfg = m_config.config();
    if (!cfg.selfTalkVoicePrecacheEnabled) {
        m_selfTalkPrecacheQueue.clear();
        return;
    }
    if (m_edgeTts->isBusy() || m_voice->isBusy())
        return;
    EdgeTtsOptions options;
    options.voice = cfg.edgeTtsVoice;
    options.rate = cfg.edgeTtsRate;
    options.pitch = cfg.edgeTtsPitch;
    while (!m_selfTalkPrecacheQueue.isEmpty()) {
        const QString line = m_selfTalkPrecacheQueue.takeFirst();
        if (selftalkvoice::isCached(m_voice->cacheDir(), line, options))
            continue;
        if (!m_edgeTts->synthesize(line, m_voice->cacheDir())) {
            qWarning().noquote() << "台词语音预缓存：合成客户端忙，稍后重试：" << line;
            m_selfTalkPrecacheQueue.prepend(line);
            return;
        }
        qInfo().noquote() << "台词语音预缓存：开始合成" << line;
        return;
    }
}

void AppController::openScreenAsk(const QImage &image, const QString &contextText,
                                  const QRect &anchorGlobal) {
    if (image.isNull())
        return;
    if (!featureactivation::isActive(QStringLiteral("vision"))) {
        showBubbleFor(QStringLiteral("看看屏幕模块未激活，暂时不能截图问答"), 4000);
        return;
    }
    const Config &cfg = m_config.config();
    if (m_dsh == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        showBubbleFor(dshNotEnabledMessage(), 5000);
        return;
    }
    if (m_screenAsk.isNull()) {
        m_screenAsk = new ScreenAskDialog(currentTheme());
        m_screenAsk->setAttribute(Qt::WA_DeleteOnClose, false);
        // 用户点「发送」才把图与问题送进 DSH（entry = pet-shot）。
        connect(m_screenAsk, &ScreenAskDialog::sendRequested, this,
                [this](const QString &text, const QList<dsh::ImageAttachment> &images,
                       int generation) {
                    const Config &nowCfg = m_config.config();
                    if (m_dsh == nullptr || !nowCfg.dshEnabled || !nowCfg.chatEnabled) {
                        if (m_screenAsk != nullptr)
                            m_screenAsk->setError(dshNotEnabledMessage(), generation);
                        return;
                    }
                    if (m_dsh->isBusy()) {
                        if (m_screenAsk != nullptr)
                            m_screenAsk->setError(
                                QStringLiteral("DSH 还在处理上一条消息，稍后再试"), generation);
                        return;
                    }
                    m_replyFromVision = false;
                    m_screenAskReply = true;
                    m_screenAskGeneration = generation;
                    m_replyEntry = QStringLiteral("pet-shot");
                    m_replyText.clear();
                    m_dsh->setConnection(dshConnection());
                    if (!m_dsh->sendMessage(text, m_replyEntry, images)) {
                        m_screenAskReply = false;
                        if (m_screenAsk != nullptr)
                            m_screenAsk->setError(QStringLiteral("DSH 客户端正忙"), generation);
                    }
                });
    }
    if (!m_screenAsk->startWithImage(image, contextText, anchorGlobal)) {
        showBubbleFor(QStringLiteral("截图无效，无法打开问答"), 4000);
        return;
    }
    qInfo().noquote() << QStringLiteral("截图问答：浮窗已就位（%1×%2，附参考文字 %3 字），等待用户发送")
                             .arg(image.width())
                             .arg(image.height())
                             .arg(contextText.size());
}

void AppController::onChatMicToggle() {
    if (m_recording) {
        onVoiceSend(false);
        return;
    }
    m_chatMicDictation = true;
    startRecording();
    if (!m_recording) {
        m_chatMicDictation = false;
        if (m_chat != nullptr)
            m_chat->setRecording(false);
        return;
    }
    if (m_chat != nullptr)
        m_chat->setRecording(true);
}

void AppController::onDshBridgeToggle(bool on) {
    const Config &cfg = m_config.config();
    const QString pluginDir = dshbridge::bundledPluginDir(executableDir());
    const QString home = dshbridge::dshHome();
    const QString pnpmBin = cfg.pnpmBin;
    if (on) {
        const auto answer = QMessageBox::question(
            m_window, QStringLiteral("开启 DSH 联动"),
            QStringLiteral("开启联动需要向 DeepSeek Harness 安装一个桥接小插件\n"
                           "（把 DSH 的运行状态写到本地文件给桌宠读，仅本地、无网络）。\n\n"
                           "是否允许一键安装？（关闭联动时会自动卸载）"));
        if (answer != QMessageBox::Yes) {
            rollbackDshBridgeConfig(false);
            return;
        }
    }
    const Config &cfgPending = m_config.config();
    showBubbleFor(on ? persona::phraseForMode(
                            m_personaPicker, cfgPending.dialogueMode, cfgPending.dialoguePhrases,
                            QStringLiteral("bridge.install.pending"),
                            QStringLiteral("正在安装 DSH 桥接插件…"),
                            {{QStringLiteral("name"), QStringLiteral("DSH")}}, {}, QStringLiteral("dsh"))
                     : QStringLiteral("正在卸载 DSH 桥接插件…"), 4000);
    QPointer<AppController> self = this;
    QThreadPool::globalInstance()->start([self, on, pluginDir, home, pnpmBin]() {
        dshbridge::Result result;
        if (on)
            result = dshbridge::installBridge(pluginDir, home, pnpmBin);
        else
            result = dshbridge::uninstallBridge(home, pnpmBin);
        QMetaObject::invokeMethod(qApp, [self, on, result]() {
            if (self != nullptr)
                self->applyDshBridgeResult(on, result);
        });
    });
}

void AppController::applyDshBridgeResult(bool enabling, const dshbridge::Result &result) {
    if (result.ok) {
        QJsonObject link = m_config.config().agentLink;
        link.insert(QStringLiteral("dsh"), enabling);
        Config next = m_config.config();
        next.agentLink = agentlink::cleanAgentLink(link);
        m_config.config() = next;
        if (!m_config.save())
            qWarning().noquote() << "DSH 联动配置落盘失败：" << m_config.lastError();
        applySettings(next);
        if (m_settings != nullptr)
            m_settings->syncDshBridgeCheck(enabling);
        const Config &cfgDone = m_config.config();
        showBubbleFor(enabling ? persona::phraseForMode(
                                      m_personaPicker, cfgDone.dialogueMode, cfgDone.dialoguePhrases,
                                      QStringLiteral("bridge.install.success"),
                                      QStringLiteral("DSH 桥接插件已装好，联动开启～"),
                                      {{QStringLiteral("name"), QStringLiteral("DSH")}}, {}, QStringLiteral("dsh"))
                               : QStringLiteral("DSH 桥接插件已卸载"),
                      4000);
    } else {
        qWarning().noquote() << "DSH 桥接插件操作失败：" << result.message;
        const Config &cfgFail = m_config.config();
        const QString failKey = enabling ? QStringLiteral("bridge.install.failed")
                                         : QStringLiteral("bridge.uninstall.failed");
        const QString failFallback = enabling
                                         ? QStringLiteral("DSH 桥接插件安装失败：%1").arg(result.message)
                                         : QStringLiteral("DSH 桥接插件卸载未完全成功：%1").arg(result.message);
        showBubbleFor(persona::phraseForMode(
                          m_personaPicker, cfgFail.dialogueMode, cfgFail.dialoguePhrases,
                          failKey, failFallback,
                          {{QStringLiteral("name"), QStringLiteral("DSH")},
                           {QStringLiteral("detail"), result.message}}, {}, QStringLiteral("dsh")),
                      6000);
        rollbackDshBridgeConfig(!enabling);
    }
}

void AppController::rollbackDshBridgeConfig(bool wanted) {
    QJsonObject link = m_config.config().agentLink;
    link.insert(QStringLiteral("dsh"), wanted);
    Config next = m_config.config();
    next.agentLink = agentlink::cleanAgentLink(link);
    m_config.config() = next;
    if (!m_config.save())
        qWarning().noquote() << "DSH 联动回滚落盘失败：" << m_config.lastError();
    if (m_settings != nullptr)
        m_settings->syncDshBridgeCheck(wanted);
    applySettings(next);
}

void AppController::onAgentRecordObserved(const QString &source, const QJsonObject &record,
                                          const QString &owner) {
    if (!featureactivation::isActive(QStringLiteral("agent_link")))
        return;
    const QString event = record.value(QStringLiteral("event")).toString();
    if (event == QLatin1String("execution/failed") || event == QLatin1String("llm_error")) {
        m_completionGuard.markFailure(source, owner, QDateTime::currentMSecsSinceEpoch());
        if (event == QLatin1String("execution/failed") && m_window != nullptr)
            m_window->playLinkFailAnim();
    }
    const Config &cfg = m_config.config();
    const QString agentName = source == QLatin1String("dsh") ? QStringLiteral("DSH") : source;
    const QString sessionId = record.value(QStringLiteral("sessionId")).toString().trimmed();
    const QString step = record.value(QStringLiteral("step")).toString().trimmed();
    const QString tool = record.value(QStringLiteral("tool")).toString().trimmed();
    const QString label = record.value(QStringLiteral("label")).toString().trimmed();
    const QString payloadRequestId = record.value(QStringLiteral("payload")).toObject()
                                         .value(QStringLiteral("requestId")).toString().trimmed();

    // 审批/提问常驻提醒（旧版 _on_cordis_request / _on_approval_request / _on_question_request）：
    // priority=0 sticky 队列，一次只展示一条；resolved 时按 alert_id 精确撤销并弹下一条。
    if (event == QLatin1String("cordis/request-run") || event == QLatin1String("approval/request")) {
        const QString reqId = payloadRequestId.isEmpty() ? step : payloadRequestId;
        QString key = QStringLiteral("approval.generic");
        QString fallback = QStringLiteral("%1 有审批等你决定，请到 DSH 界面处理～").arg(agentName);
        if (!tool.isEmpty() || !label.isEmpty()) {
            key = QStringLiteral("approval.tool");
            fallback = QStringLiteral("%1 在请求审批：%2，请到 DSH 界面处理～")
                           .arg(agentName, label.isEmpty() ? tool : label);
        }
        QHash<QString, QString> values;
        values.insert(QStringLiteral("name"), agentName);
        values.insert(QStringLiteral("tool"), tool);
        values.insert(QStringLiteral("label"), label.isEmpty() ? tool : label);
        const QString text = persona::phraseForMode(
            m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases, key, fallback, values, {}, source);
        AlertItem item;
        item.id = QStringLiteral("approval:") + source + QLatin1Char(':') + sessionId
                  + QLatin1Char(':') + reqId;
        item.text = text;
        item.priority = 0;
        item.sticky = true;
        item.alertType = QStringLiteral("approval");
        showAlert(item);
    } else if (event == QLatin1String("question/requested")) {
        const QJsonArray questions = record.value(QStringLiteral("questions")).toArray();
        QString key = QStringLiteral("question.empty");
        QString fallback = QStringLiteral("%1 在等你回答一个问题，快去看一下～").arg(agentName);
        QHash<QString, QString> values;
        values.insert(QStringLiteral("name"), agentName);
        values.insert(QStringLiteral("count"), QString::number(questions.size()));
        if (questions.size() > 1) {
            key = QStringLiteral("question.many");
            fallback = QStringLiteral("%1 有 %2 个问题等你回答，快去看一下～")
                           .arg(agentName).arg(questions.size());
        } else if (questions.size() == 1) {
            const QString qText = questions.at(0).toObject()
                                      .value(QStringLiteral("question")).toString().trimmed();
            key = QStringLiteral("question.one");
            fallback = qText.isEmpty()
                           ? QStringLiteral("%1 在等你回答一个问题，快去看一下～").arg(agentName)
                           : QStringLiteral("%1 在等你回答一个问题：%2，快去看一下～")
                                 .arg(agentName, qText);
            values.insert(QStringLiteral("question"), qText);
        }
        const QString text = persona::phraseForMode(
            m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases, key, fallback, values, {}, source);
        AlertItem item;
        item.id = QStringLiteral("question:") + source + QLatin1Char(':') + sessionId
                  + QLatin1Char(':') + step;
        item.text = text;
        item.priority = 0;
        item.sticky = true;
        item.alertType = QStringLiteral("question");
        showAlert(item);
    } else if (event == QLatin1String("approval/decided")
               || event == QLatin1String("cordis/request-run-resolved")) {
        resolveInteractionAlerts(source, sessionId, QStringLiteral("approval:"));
    } else if (event == QLatin1String("question/resolved")
               || event == QLatin1String("interaction/resolved")) {
        resolveInteractionAlerts(source, sessionId, QStringLiteral("question:"));
        resolveInteractionAlerts(source, sessionId, QStringLiteral("approval:"));
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    std::optional<modelaccess::Alert> alert = m_modelAccessTracker.consumeAndAlert(
        source, record, nowMs,
        [this, &cfg, &source](int count) -> QString {
            const QString key = count > 1
                                    ? QStringLiteral("model_access.many")
                                    : QStringLiteral("model_access.one");
            const QString fallback =
                count > 1
                    ? QStringLiteral("模型访问失败，已连续 %1 次；请稍后重试。").arg(count)
                    : QStringLiteral("模型访问失败，本次请求未完成；请稍后重试。");
            return persona::phraseForMode(
                m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases, key, fallback,
                {{QStringLiteral("count"), QString::number(count)}}, {}, source);
        });
    if (alert.has_value()) {
        AlertItem item;
        item.id = QStringLiteral("model_access:") + source + QLatin1Char(':')
                  + alert->sessionKey;
        item.text = alert->text;
        // M4-T94：旧版 _MODEL_ACCESS_PRIORITY = 1（与 failure 同级；审批/提问 0 可抢占）。
        item.priority = 1;
        item.sticky = true;
        item.durationMs = 15000;
        item.alertType = QStringLiteral("model_access");
        item.buttons = {QStringLiteral("知道了")};
        m_modelAccessKeys.insert(item.id, alert->sessionKey);
        // 旧版 _schedule_model_access_dismiss：基础 15s、同一 session 首次触发起 30s 硬上限；
        // 按提醒 id 单独定时（不再共用 m_alertDismissTimer——排队中的告警不能关掉在屏的审批）。
        const qint64 first = m_modelAccessFirstMs.value(item.id, 0) == 0
                                 ? nowMs
                                 : m_modelAccessFirstMs.value(item.id);
        m_modelAccessFirstMs.insert(item.id, first);
        const qint64 remaining = 30000 - (nowMs - first);
        const int delay = static_cast<int>(qMax<qint64>(200, qMin<qint64>(15000, remaining)));
        showAlert(item);
        const QString alertId = item.id;
        QTimer::singleShot(delay, this, [this, alertId]() {
            m_modelAccessFirstMs.remove(alertId);
            m_modelAccessKeys.remove(alertId);
            resolveAlert(alertId);
        });
    }

    // 硬失败三分类（旧版 _on_execution_failed）：failure.retry / failure.tool / failure.generic
    // + 条件占位符；同 session 限流告警在屏时跳过，避免与 model_access 双份提醒。
    if (event == QLatin1String("execution/failed")) {
        const QString errCode = record.value(QStringLiteral("errorCode")).toString().trimmed().toUpper();
        const QString errMsg = record.value(QStringLiteral("errorMessage")).toString().toLower();
        const bool rateLimit = errCode == QLatin1String("429")
                               || errCode == QLatin1String("RATE_LIMIT")
                               || errCode == QLatin1String("TOO_MANY_REQUESTS")
                               || errCode == QLatin1String("RESOURCE_EXHAUSTED")
                               || errMsg.contains(QLatin1String("429"))
                               || errMsg.contains(QLatin1String("rate limit"));
        const auto cur = m_alertQueue.current();
        const bool modelAccessActive = cur.has_value()
                                       && cur->alertType == QLatin1String("model_access");
        if (!(rateLimit && modelAccessActive)) {
            const QString failureType = record.value(QStringLiteral("failureType")).toString().trimmed();
            const bool exhausted = record.value(QStringLiteral("retryExhausted")).toBool(false)
                                   || failureType == QLatin1String("model_retry_exhausted");
            const QString key = exhausted ? QStringLiteral("failure.retry")
                                          : (failureType == QLatin1String("tool_failed")
                                                 ? QStringLiteral("failure.tool")
                                                 : QStringLiteral("failure.generic"));
            const QString fallback = exhausted
                                         ? QStringLiteral("%1 本轮运行失败——模型请求多次重试后仍未成功，需要检查或重新运行")
                                               .arg(agentName)
                                         : (failureType == QLatin1String("tool_failed")
                                                ? QStringLiteral("%1 本轮运行失败——工具执行最终失败，需要检查或重新运行")
                                                      .arg(agentName)
                                                : QStringLiteral("%1 本轮运行失败，需要检查或重新运行")
                                                      .arg(agentName));
            QHash<QString, QString> values;
            values.insert(QStringLiteral("name"), agentName);
            for (const char *field : {"failureType", "errorCode", "errorMessage", "retries",
                                      "sessionName", "projectName", "label"}) {
                const QString v = record.value(QLatin1String(field)).toString().trimmed();
                if (!v.isEmpty())
                    values.insert(QLatin1String(field), v);
            }
            if (record.value(QStringLiteral("retryExhausted")).toBool(false))
                values.insert(QStringLiteral("retryExhausted"), QStringLiteral("true"));
            const QString text = persona::phraseForMode(
                m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases, key, fallback, values,
                {QStringLiteral("failureType"), QStringLiteral("errorCode"),
                 QStringLiteral("errorMessage"), QStringLiteral("retries"),
                 QStringLiteral("retryExhausted"), QStringLiteral("sessionName"),
                 QStringLiteral("projectName"), QStringLiteral("label")}, source);
            AlertItem item;
            item.id = QStringLiteral("failure:") + source + QLatin1Char(':') + sessionId;
            item.text = text;
            item.priority = 1;
            item.durationMs = 6000;
            item.alertType = QStringLiteral("execution/failed");
            showAlert(item);
        }
    } else if (event == QLatin1String("llm_error")) {
        // AI 服务错误（bad_response_status_code 等 HTTP 404/5xx）：按 session 15s 冷却，
        // 不合并次数（旧版 _on_llm_error）。
        if (nowMs - m_llmErrorLastMs.value(sessionId, -15000) >= 15000) {
            m_llmErrorLastMs.insert(sessionId, nowMs);
            const QString errCode = record.value(QStringLiteral("errorCode")).toString().trimmed();
            const QString errMsg = record.value(QStringLiteral("errorMessage")).toString().trimmed();
            const QString fallback = QStringLiteral("AI 服务错误（%1）：%2")
                                         .arg(errCode.isEmpty() ? QStringLiteral("UNKNOWN") : errCode,
                                              errMsg.isEmpty() ? QStringLiteral("AI 服务不可用") : errMsg);
            QHash<QString, QString> values;
            values.insert(QStringLiteral("errorCode"), errCode);
            values.insert(QStringLiteral("errorMessage"), errMsg);
            values.insert(QStringLiteral("name"), agentName);
            const QString text = persona::phraseForMode(
                m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases,
                QStringLiteral("llm_error.api"), fallback, values,
                {QStringLiteral("errorCode"), QStringLiteral("errorMessage")}, source);
            AlertItem item;
            item.id = QStringLiteral("llm_error:") + source + QLatin1Char(':') + sessionId;
            item.text = text;
            item.priority = 1;  // M4-T94：旧版 _MODEL_ACCESS_PRIORITY = 1
            item.sticky = true;
            item.alertType = QStringLiteral("llm_error");
            item.buttons = {QStringLiteral("知道了")};
            showAlert(item);
            const QString alertId = item.id;
            QTimer::singleShot(15000, this, [this, alertId]() { resolveAlert(alertId); });
        }
    } else if (event == QLatin1String("tool/call") && !tool.isEmpty()) {
        // 过程汇报气泡（旧版 _on_agent_activity）：白名单工具标签 + 三重限流 + 80 字截断。
        const QString activityLabel = agentlink::activityToolLabel(tool);
        if (m_activityThrottle.allow(source, activityLabel, nowMs)) {
            QHash<QString, QString> values;
            values.insert(QStringLiteral("name"), agentName);
            values.insert(QStringLiteral("tool"), tool);
            values.insert(QStringLiteral("label"), activityLabel);
            const QString text = agentlink::truncateActivityText(
                persona::phraseForMode(
                    m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases,
                    agentlink::activityPhraseKey(tool),
                    QStringLiteral("%1 %2…").arg(agentName, activityLabel), values,
                    {QStringLiteral("callId"), QStringLiteral("step"),
                     QStringLiteral("sessionName"), QStringLiteral("projectName")}, source),
                80);
            showBubbleFor(text, 3000);
        }
    }

    // 未知桥接事件冷却提示（旧版 bridge.unknown）：提示桥版本过旧需更新/重装。
    if (source == QLatin1String("dsh") && !event.isEmpty()) {
        static const QSet<QString> knownBridgeEvents{
            QStringLiteral("AgentStatus"), QStringLiteral("turn/start"),
            QStringLiteral("turn/end"), QStringLiteral("user/message"),
            QStringLiteral("tool/call"), QStringLiteral("tool/result"),
            QStringLiteral("step/start"), QStringLiteral("step/end"),
            QStringLiteral("command/run"), QStringLiteral("command/done"),
            QStringLiteral("tool-workflow/run-start"), QStringLiteral("tool-workflow/run-end"),
            QStringLiteral("assistant/message"), QStringLiteral("assistant/chunk"),
            QStringLiteral("cordis/request-run"), QStringLiteral("cordis/request-run-resolved"),
            QStringLiteral("approval/asked"), QStringLiteral("approval/request"),
            QStringLiteral("approval/decided"), QStringLiteral("question/requested"),
            QStringLiteral("question/resolved"), QStringLiteral("interaction/resolved"),
            QStringLiteral("agent/request-error"), QStringLiteral("llm/retry"),
            QStringLiteral("model_access"), QStringLiteral("llm_error"),
            QStringLiteral("execution/failed"), QStringLiteral("bridge/diagnostic")};
        if (!knownBridgeEvents.contains(event)
            && nowMs - m_unknownBridgeLastMs.value(source, -600000) >= 600000) {
            m_unknownBridgeLastMs.insert(source, nowMs);
            const QString text = persona::phraseForMode(
                m_personaPicker, cfg.dialogueMode, cfg.dialoguePhrases,
                QStringLiteral("bridge.unknown"),
                QStringLiteral("检测到未知的桥接事件（%1），当前桌宠不认识它——可能是 bridge 版本过旧，请更新或重装 bridge 插件")
                    .arg(event),
                {{QStringLiteral("event"), event}, {QStringLiteral("name"), agentName}},
                {QStringLiteral("event")}, source);
            showBubbleFor(text, 6000);
        }
    }
}

}  // namespace pet
