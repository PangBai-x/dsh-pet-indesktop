#include "app/AppController.h"

#include <QAction>
#include <QApplication>
#include <QBuffer>
#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QScreen>
#include <QStyle>
#include <QStringList>
#include <QSystemTrayIcon>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "core/DshClient.h"
#include "core/EdgeTts.h"
#include "core/FileInterpret.h"
#include "core/HotkeySpec.h"
#include "core/LegacyConfigImport.h"
#include "core/Logging.h"
#include "core/OcrService.h"
#include "core/ProactiveScheduler.h"
#include "core/ReplySpeechReader.h"
#include "core/VoiceChannel.h"
#include "core/VoicePlayer.h"
#include "platform/AudioIn.h"
#include "platform/AudioOut.h"
#include "platform/RawInputHotkeys.h"
#include "platform/ScreenCapture.h"
#include "platform/SoundPlayer.h"
#include "ui/ChatWindow.h"
#include "ui/PetWindow.h"
#include "ui/SettingsDialog.h"

namespace pet {

AppController::AppController(LaunchPaths paths, QObject *parent)
    : QObject(parent), m_paths(std::move(paths)), m_config(m_paths.dataDir) {}

AppController::~AppController() {
    delete m_window;  // 析构里先停解码线程、收气泡（shutdown）
    m_window = nullptr;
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

    if (!m_config.load()) {
        qWarning().noquote() << "配置读取失败，已回退默认值：" << m_config.lastError();
    } else {
        // 首次启动（cpp-config.json 尚不存在）：一次性导入旧 Python 版 config.json
        // （M4-T8；同名键容错导入，档/绑定/记忆等 AI 配置不导入，红线 1/2/8）。
        if (!m_config.configFileExists()) {
            QString sourcePath;
            int importedKeys = 0;
            int ignoredKeys = 0;
            if (m_config.importLegacyFrom(legacy::candidatePaths(legacy::roamingBaseDir()),
                                          &sourcePath, &importedKeys, &ignoredKeys) &&
                m_config.save()) {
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

    m_window = new PetWindow(m_paths.assetsDir, nullptr);
    m_window->applyConfig(m_config.config());
    connect(m_window, &PetWindow::positionCommitted, this, &AppController::savePosition);
    connect(m_window, &PetWindow::facingChanged, this, &AppController::saveFacing);
    connect(m_window, &PetWindow::hideRequested, m_window, &QWidget::hide);
    connect(m_window, &PetWindow::quitRequested, qApp, &QCoreApplication::quit);
    connect(m_window, &PetWindow::settingsRequested, this, &AppController::openSettings);
    connect(m_window, &PetWindow::chatRequested, this, &AppController::openChat);
    connect(m_window, &PetWindow::filesDropped, this, &AppController::onFilesDropped);
    connect(qApp, &QCoreApplication::aboutToQuit, m_window, &PetWindow::shutdown);
    m_window->restorePosition(m_config.config().windowPos);
    m_window->show();

    // DSH 客户端 + 对话窗（M2b）：单一真相在 DSH，本侧只做桥接与展示。
    m_dsh = new DshClient(this);
    m_dsh->setConnection(dshConnection());
    m_chat = new ChatWindow;
    refreshChatConnection();
    connect(m_chat, &ChatWindow::sendRequested, this, &AppController::onChatSend);
    connect(m_chat, &ChatWindow::interpretFilesRequested, this, &AppController::onInterpretFiles);
    connect(m_chat, &ChatWindow::stopRequested, m_dsh, &DshClient::cancelStream);
    connect(m_dsh, &DshClient::sessionResolved, m_chat,
            [this](const QString &, const QString &, const QString &title,
                   const QString &slotName, const QString &cardName) {
                m_chat->setSessionContext(slotName, cardName, title);
            });
    connect(m_dsh, &DshClient::tokenReceived, m_chat, [this](const QString &text) {
        if (!m_replyFromVision)
            m_chat->appendAssistantDelta(text);
    });
    connect(m_dsh, &DshClient::tokenReceived, this,
            [this](const QString &text) { m_replyText += text; });
    connect(m_dsh, &DshClient::activityReceived, m_chat, [this](const QString &label) {
        if (!m_replyFromVision)
            m_chat->appendActivity(label);
    });
    connect(m_dsh, &DshClient::streamFinished, this, [this](const QString &reason) {
        if (m_replyFromVision) {
            // 识屏回合（M3c-2）：不进对话窗，气泡展示 + 按「念出回复」投喂朗读。
            const QString text = m_replyText.trimmed();
            const QString entry = m_replyEntry;
            const QString kind = m_visionKind;
            m_replyFromVision = false;
            m_visionBusy = false;
            m_visionWaitingOcr = false;
            m_replyText.clear();
            if (reason == QLatin1String("completed")) {
                if (text.isEmpty()) {
                    showBubbleFor(QStringLiteral("看不清啊…DSH 视觉模型没说话（空回复）"), 5000);
                } else {
                    const int duration = std::max(4000, std::min(12000, int(text.size()) * 150));
                    showBubbleFor(text, duration);
                    if (m_replyReader != nullptr) {
                        const QString sessionId =
                            m_dsh != nullptr ? m_dsh->cachedSession(entry) : QString();
                        m_replyReader->feed(text, sessionId, entry);
                    }
                }
            } else {
                showBubbleFor(QStringLiteral("看不清啊…本次识屏已结束（%1）").arg(reason), 5000);
            }
            qInfo().noquote() << "识屏：回合结束 reason=" << reason << "kind=" << kind;
            return;
        }
        m_chat->finishAssistantReply(reason);
        m_chat->setBusy(false);
        qInfo().noquote() << "DSH 回合结束：reason=" << reason;
        if (reason == QLatin1String("completed") && m_replyReader != nullptr &&
            !m_replyText.trimmed().isEmpty()) {
            const QString sessionId =
                m_dsh != nullptr ? m_dsh->cachedSession(m_replyEntry) : QString();
            if (m_replyFromVoice)
                m_replyReader->speakNow(m_replyText, sessionId, m_replyEntry);
            else if (m_config.config().chatReplyVoiceEnabled)
                m_replyReader->feed(m_replyText, sessionId, m_replyEntry);
        }
        m_replyFromVoice = false;
        m_replyText.clear();
    });
    connect(m_dsh, &DshClient::streamFailed, this, [this](const QString &message) {
        if (m_replyFromVision) {
            m_replyFromVision = false;
            m_visionBusy = false;
            m_visionWaitingOcr = false;
            m_replyText.clear();
            showBubbleFor(QStringLiteral("看不清啊…%1")
                              .arg(pet::ocr::truncateForBubble(message, 60)),
                          5000);
            qWarning().noquote() << "识屏失败：" << message;
            return;
        }
        m_replyText.clear();
        m_replyFromVoice = false;
        m_chat->showError(message);
        m_chat->setBusy(false);
        qWarning().noquote() << "DSH 失败：" << message;
    });
    connect(m_dsh, &DshClient::transcribed, this, &AppController::onTranscribed);
    connect(m_dsh, &DshClient::transcriptionFailed, this,
            &AppController::onTranscriptionFailed);
    connect(m_dsh, &DshClient::historyLoaded, this,
            [this](const QString &, const QList<dsh::HistoryRow> &rows) {
                if (m_chat->isBusy())
                    return;  // 用户在历史返回前已开始新一轮：不覆盖正在进行的对话
                m_chat->appendHistory(rows);
            });
    connect(m_dsh, &DshClient::operationFailed, this,
            [this](const QString &operation, const QString &message) {
                if (operation == QLatin1String("history"))
                    m_chat->showError(message);
                else if (operation != QLatin1String("resolve"))
                    qWarning().noquote() << "DSH 操作失败：" << operation << message;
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
        if (!done)
            return;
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
    connect(m_voice, &VoiceChannel::speakingChanged, m_window, &PetWindow::setAudioDuck);
    connect(m_voice, &VoiceChannel::speechFailed, this, [this](const QString &, const QString &message) {
        qWarning().noquote() << "语音没念出来：" << message;
        if (m_chat != nullptr)
            m_chat->appendNotice(QStringLiteral("语音没念出来：%1").arg(message));
    });
    connect(m_voice, &VoiceChannel::speechRefused, this, [this](const QString &, const QString &message) {
        qInfo().noquote() << "语音未朗读（插件档设置）：" << message;
        if (m_chat != nullptr)
            m_chat->appendNotice(QStringLiteral("语音未朗读（插件档设置）：%1").arg(message));
    });
    m_voice->setVolume(m_config.config().chatReplyVoiceVolume);
    connect(m_voice, &VoiceChannel::speakingChanged, m_chat, [this](bool speaking) {
        if (speaking)
            m_chat->setReadingState(true);
    });
    connect(m_voice, &VoiceChannel::speechFinished, this, [this](const QString &) {
        updateReadingState();
    });
    connect(m_voice, &VoiceChannel::speechFailed, this, [this](const QString &, const QString &) {
        updateReadingState();
    });
    connect(m_voice, &VoiceChannel::speechRefused, this, [this](const QString &, const QString &) {
        updateReadingState();
    });
    connect(m_voice, &VoiceChannel::speechSkipped, this, [this](const QString &, const QString &) {
        updateReadingState();
    });
    connect(m_chat, &ChatWindow::readAloudRequested, this, &AppController::onChatReadAloud);
    connect(m_chat, &ChatWindow::stopReadRequested, this, &AppController::onChatStopRead);

    // 主动播报与唤醒（M3c-1）：报时 / 节日提醒 / 每日一签 / 主动唤醒取件。
    m_proactive = new ProactiveScheduler(this);
    m_proactive->setVoiceChannel(m_voice);
    m_proactive->setBubbleHandler([this](const QString &text, int durationMs) {
        if (m_window != nullptr)
            m_window->showBubbleNotice(text, false, durationMs);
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
    connect(m_window, &PetWindow::divinationDrawRequested, m_proactive,
            &ProactiveScheduler::drawDivinationNow);
    // 识屏（M3c-2）：本地 OCR 服务 + 右键「看看屏幕 / 截图提问」入口。
    m_ocr = new OcrService(this);
    connect(m_ocr, &OcrService::recognized, this, &AppController::onOcrRecognized);
    connect(m_window, &PetWindow::lookScreenRequested, this, &AppController::lookAtScreen);
    connect(m_window, &PetWindow::screenCaptureRequested, this,
            &AppController::screenCaptureAsk);
    connect(m_window, &PetWindow::clickReactionStarted, this, [this](const QString &) {
        if (m_proactive != nullptr)
            m_proactive->hintOnInteraction();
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
        if (m_recording) {
            m_recordTimer->stop();
            m_audioIn->cancel();
            m_recording = false;
        }
        if (m_replyReader != nullptr)
            m_replyReader->stop();
        if (m_edgeTts != nullptr)
            m_edgeTts->cancel();
        m_voiceFallbackDone = nullptr;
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
    QAction *chatAct = menu->addAction(QStringLiteral("打开对话…"));
    QAction *toggleAct = menu->addAction(QStringLiteral("显示 / 隐藏"));
    menu->addSeparator();
    QAction *lookAct = menu->addAction(QStringLiteral("看看屏幕"));
    QAction *shotAct = menu->addAction(QStringLiteral("截图提问"));
    QAction *chimeAct = menu->addAction(QStringLiteral("报时一下"));
    QAction *festivalAct = menu->addAction(QStringLiteral("今日节日"));
    QAction *divinationAct = menu->addAction(QStringLiteral("抽支签"));
    menu->addSeparator();
    QAction *settingsAct = menu->addAction(QStringLiteral("设置…"));
    QAction *cornerAct = menu->addAction(QStringLiteral("回到右下角"));
    menu->addSeparator();
    QAction *quitAct = menu->addAction(QStringLiteral("退出"));

    connect(chatAct, &QAction::triggered, this, &AppController::openChat);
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
    connect(settingsAct, &QAction::triggered, this, &AppController::openSettings);
    connect(cornerAct, &QAction::triggered, this, [this]() {
        if (m_window == nullptr)
            return;
        m_window->resetToDefaultCorner();
        savePosition(m_window->pos());
    });
    connect(quitAct, &QAction::triggered, qApp, &QCoreApplication::quit);
    connect(tray, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
                if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                    toggleWindow();
            });
    tray->setContextMenu(menu);
    tray->show();
    m_tray = tray;
}

void AppController::toggleWindow() {
    if (m_window == nullptr)
        return;
    if (m_window->isVisible()) {
        m_window->hide();
    } else {
        m_window->show();
        m_window->raise();
        qInfo() << "主窗显示（托盘切换）";
    }
}

void AppController::savePosition(const QPoint &pos) {
    m_config.config().windowPos = pos;
    if (!m_config.save()) {
        qWarning().noquote() << "保存窗口位置失败：" << m_config.lastError();
        return;
    }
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
    m_settings = new SettingsDialog(m_paths.assetsDir, m_config.config());
    m_settings->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_settings, &SettingsDialog::settingsApplied, this, &AppController::applySettings);
    connect(m_settings, &QObject::destroyed, this, [this]() { m_settings = nullptr; });
    m_settings->show();
    m_settings->raise();
    m_settings->activateWindow();
}

void AppController::refreshChatConnection() {
    if (m_chat == nullptr)
        return;
    const Config &cfg = m_config.config();
    m_chat->setConnectionState(cfg.dshEnabled && cfg.chatEnabled, cfg.dshBaseUrl, cfg.dshEntry);
}

void AppController::openChat() {
    showChatWindow(true);
}

void AppController::showChatWindow(bool syncHistory) {
    if (m_chat == nullptr)
        return;
    refreshChatConnection();
    if (!m_chat->isVisible()) {
        m_chat->show();
        m_chat->raise();
        m_chat->activateWindow();
    } else {
        m_chat->raise();
        m_chat->activateWindow();
    }
    const Config &cfg = m_config.config();
    if (syncHistory && cfg.dshEnabled && cfg.chatEnabled && !m_dsh->isBusy()) {
        // 打开即同步 DSH 历史与当前档/角色/会话标题（真相在 DSH）。
        m_dsh->fetchHistory(cfg.dshEntry);
    }
}

void AppController::onChatSend(const QString &text, const QList<dsh::ImageAttachment> &images) {
    if (m_chat == nullptr || m_dsh == nullptr)
        return;
    QString content = text.trimmed();
    if (content.isEmpty() && images.isEmpty())
        return;
    if (content.isEmpty())
        content = QStringLiteral("请看看这张图片。");
    const Config &cfg = m_config.config();
    if (!cfg.dshEnabled || !cfg.chatEnabled) {
        m_chat->showError(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        m_chat->showError(QStringLiteral("DSH 还在处理上一条消息，稍等或先点「停止」"));
        return;
    }
    m_chat->clearInput();
    m_chat->setBusy(true);
    m_chat->appendUserMessage(images.isEmpty()
                                  ? content
                                  : QStringLiteral("%1（附 %2 张图片）").arg(content).arg(images.size()));
    m_chat->beginAssistantReply();
    m_replyText.clear();
    m_replyFromVoice = false;
    m_replyEntry = cfg.dshEntry;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(content, cfg.dshEntry, images)) {
        m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        m_chat->setBusy(false);
    }
}

void AppController::onFilesDropped(const QStringList &paths) {
    if (m_chat == nullptr)
        return;
    openChat();
    m_chat->handlePaths(paths);
}

void AppController::onInterpretFiles(const QStringList &paths) {
    if (m_chat == nullptr || m_dsh == nullptr || paths.isEmpty())
        return;
    const Config &cfg = m_config.config();
    if (!cfg.fileInterpretEnabled) {
        m_chat->appendNotice(QStringLiteral("文件解读已在设置 → DSH 连接里关闭"));
        return;
    }
    if (!cfg.dshEnabled || !cfg.chatEnabled) {
        m_chat->showError(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        m_chat->showError(QStringLiteral("DSH 还在处理上一条消息，稍等或先点「停止」"));
        return;
    }
    const fileinterpret::Bundle bundle = fileinterpret::buildRequest(paths);
    if (!bundle.ok()) {
        m_chat->showError(QStringLiteral("文件读不出文本内容：%1").arg(bundle.files.join(QStringLiteral("、"))));
        return;
    }
    if (!bundle.skipped.isEmpty()) {
        m_chat->appendNotice(QStringLiteral("以下文件超出预算或读不出，本次未读取：%1")
                                 .arg(bundle.skipped.join(QStringLiteral("、"))));
    }
    m_chat->setBusy(true);
    m_chat->appendUserMessage(QStringLiteral("【文件解读】%1（%2 字）")
                                  .arg(bundle.files.join(QStringLiteral("、"))).arg(bundle.chars));
    m_chat->beginAssistantReply();
    m_replyText.clear();
    m_replyEntry = QStringLiteral("pet-files");
    m_dsh->setConnection(dshConnection());
    // D126：文件解读固定走 pet-files 入口（插件单列「桌宠·文件识别」会话），不混进 pet-ai。
    if (!m_dsh->sendMessage(bundle.userText, QStringLiteral("pet-files"))) {
        m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        m_chat->setBusy(false);
    }
}

void AppController::applySettings(const Config &cfg) {
    Config next = cfg;
    if (m_window != nullptr) {
        // 位置与朝向由主窗实时持有，不让设置页打开期间的旧快照覆盖。
        next.windowPos = m_window->pos();
        next.facing = m_window->facingName();
    }
    // 抽签状态由调度器实时持有，不让设置页打开期间的旧快照覆盖。
    next.divinationState = m_config.config().divinationState;
    const bool wasDshEnabled = m_config.config().dshEnabled && m_config.config().chatEnabled;
    m_config.config() = next;
    if (!m_config.save()) {
        qWarning().noquote() << "保存设置失败：" << m_config.lastError();
        QMessageBox::warning(nullptr, QStringLiteral("鲸鱼娘 · 保存失败"),
                             QStringLiteral("设置保存失败：\n%1").arg(m_config.lastError()));
    } else {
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
    if (m_window != nullptr)
        m_window->applyConfig(m_config.config());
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
    applyHotkeys();
    refreshChatConnection();
}

void AppController::onProactiveItems(const QList<ProactiveItem> &items) {
    for (const ProactiveItem &item : items) {
        if (m_window != nullptr)
            m_window->showBubbleNotice(item.text, false, 8000);
        if (m_replyReader != nullptr)
            m_replyReader->feed(item.text, QString(), item.entry);
        qInfo().noquote() << QStringLiteral("主动唤醒消息（入口 %1）：%2").arg(item.entry, item.text);
    }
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
    const QList<HotkeyFailure> failures = m_hotkeys->apply(bindings);
    for (const HotkeyFailure &failure : failures) {
        qWarning().noquote() << QStringLiteral("全局快捷键未生效：%1（%2）%3")
                                    .arg(hotkey::actionLabel(failure.action), failure.text,
                                         failure.reason);
    }
}

void AppController::onHotkeyActivated(const QString &action) {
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
    // 录音期间暂停朗读，避免扬声器漏音进麦克风。
    if (m_replyReader != nullptr)
        m_replyReader->stop();
    if (m_voice != nullptr)
        m_voice->stop();
    if (m_chat != nullptr)
        m_chat->setReadingState(false);
    showBubble(QStringLiteral("正在录音…再按录音键取消 / 按发送键结束并发送"), true);
    m_recordTimer->start(qRound(voiceinput::kMaxRecordSeconds * 1000.0));
    qInfo() << "语音输入：开始录音";
}

void AppController::cancelRecording() {
    if (m_recordTimer != nullptr)
        m_recordTimer->stop();
    if (m_audioIn != nullptr)
        m_audioIn->cancel();
    m_recording = false;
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
    m_voiceState.reset(QStringLiteral("idle"));
    releaseBubbleHold();
    showBubble(QStringLiteral("⏱ 已到录音上限（%1 秒），本次录音已取消丢弃")
                   .arg(int(voiceinput::kMaxRecordSeconds)));
    qInfo() << "语音输入：到录音上限，取消丢弃";
}

void AppController::onVoiceSend(bool capture) {
    if (m_recording) {
        if (m_recordTimer != nullptr)
            m_recordTimer->stop();
        QString error;
        const QByteArray wav = m_audioIn != nullptr ? m_audioIn->stop(&error) : QByteArray();
        m_recording = false;
        releaseBubbleHold();
        if (!error.isEmpty() || wav.isEmpty()) {
            m_voiceState.reset(QStringLiteral("idle"));
            showBubble(QStringLiteral("录音失败：%1")
                           .arg(error.isEmpty() ? QStringLiteral("没有录到内容") : error));
            return;
        }
        if (!voiceinput::wavHasSpeech(wav)) {
            m_voiceState.reset(QStringLiteral("idle"));
            if (capture)
                dispatchScreenshotOnly();
            else
                showBubble(QStringLiteral("无可发送内容（先按录音键录一段）"));
            return;
        }
        m_pendingVoiceWav = wav;
        m_pendingCapture = capture;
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
    if (m_dsh == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        m_voiceState.failSend();
        showBubble(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy() || m_pendingVoiceWav.isEmpty()) {
        m_voiceState.failSend();
        showBubble(QStringLiteral("DSH 正忙，语音未发送（已保留录音，可再按发送键重试）"));
        return;
    }
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->transcribe(m_pendingVoiceWav, cfg.dshEntry)) {
        m_voiceState.failSend();
        showBubble(QStringLiteral("语音识别请求未发出（DSH 正忙或未连接）"));
        return;
    }
    showBubble(QStringLiteral("正在识别语音…"), true);
    qInfo() << "语音输入：已上传录音，等待识别";
}

void AppController::onTranscribed(const QString &text) {
    releaseBubbleHold();
    QList<dsh::ImageAttachment> images;
    if (m_pendingCapture) {
        QString error;
        const QByteArray png = captureScreenshotPng(&error);
        if (!png.isEmpty()) {
            dsh::ImageAttachment image;
            image.name = QStringLiteral("screenshot.png");
            image.data = png;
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
    m_voiceState.failSend();
    showBubble(QStringLiteral("语音识别失败：%1（已保留录音，可再按发送键重试）").arg(message));
    qWarning().noquote() << "语音识别失败：" << message;
}

void AppController::sendVoiceMessage(const QString &text,
                                     const QList<dsh::ImageAttachment> &images) {
    const Config &cfg = m_config.config();
    if (m_dsh == nullptr || m_chat == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        m_voiceState.failSend();
        showBubble(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        m_voiceState.failSend();
        showBubble(QStringLiteral("DSH 还在处理上一条消息，语音未发送（已保留录音）"));
        return;
    }
    showChatWindow(false);
    m_chat->setBusy(true);
    const QString content = text.trimmed().isEmpty() ? QStringLiteral("请看看这张图片。") : text.trimmed();
    m_chat->appendUserMessage(images.isEmpty()
                                  ? QStringLiteral("🎤 %1").arg(content)
                                  : QStringLiteral("🎤 %1（附 %2 张截图）").arg(content).arg(images.size()));
    m_chat->beginAssistantReply();
    m_replyText.clear();
    m_replyEntry = cfg.dshEntry;
    m_replyFromVoice = true;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(content, cfg.dshEntry, images)) {
        m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        m_chat->setBusy(false);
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
    const QByteArray png = captureScreenshotPng(&error);
    if (png.isEmpty()) {
        showBubble(QStringLiteral("截图失败：%1").arg(error));
        return;
    }
    const Config &cfg = m_config.config();
    if (m_dsh == nullptr || m_chat == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        showBubble(dshNotEnabledMessage());
        return;
    }
    if (m_dsh->isBusy()) {
        showBubble(QStringLiteral("DSH 还在处理上一条消息，截图未发送"));
        return;
    }
    dsh::ImageAttachment image;
    image.name = QStringLiteral("screenshot.png");
    image.data = png;
    const QList<dsh::ImageAttachment> images{image};
    showChatWindow(false);
    m_chat->setBusy(true);
    m_chat->appendUserMessage(QStringLiteral("📷 截图（%1 KB）").arg(png.size() / 1024));
    m_chat->beginAssistantReply();
    m_replyText.clear();
    m_replyEntry = cfg.dshEntry;
    m_replyFromVoice = true;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(QStringLiteral("请看看这张图片。"), cfg.dshEntry, images)) {
        m_chat->showError(QStringLiteral("发送失败：DSH 客户端正忙"));
        m_chat->setBusy(false);
        m_replyFromVoice = false;
        showBubble(QStringLiteral("截图发送失败：DSH 客户端正忙"));
        return;
    }
    m_voiceState.reset(QStringLiteral("idle"));
    m_pendingVoiceWav.clear();
    m_pendingCapture = false;
    showBubble(QStringLiteral("已发送截图"));
    qInfo() << "语音输入：未录音，仅发送截图" << png.size() << "字节";
}

QImage AppController::capturePrimaryScreen(QString *error) {
    // M4-T7：实现移入平台层（platform/win|linux|macos/ScreenCapture），此处只委托。
    return ScreenCapture::capturePrimaryScreen(error);
}

QByteArray AppController::captureScreenshotPng(QString *error) {
    const QImage image = capturePrimaryScreen(error);
    if (image.isNull())
        return QByteArray();
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) {
        if (error != nullptr)
            *error = QStringLiteral("截图编码 PNG 失败");
        return QByteArray();
    }
    return bytes;
}

// ── 识屏（M3c-2）：看看屏幕 / 截图提问 ───────────────────────────────────

void AppController::showBubbleFor(const QString &text, int durationMs) {
    if (m_window != nullptr)
        m_window->showBubbleNotice(text, false, durationMs);
}

QString AppController::characterDisplayName() const {
    if (m_window != nullptr) {
        const QString name = m_window->library().displayName().trimmed();
        if (!name.isEmpty())
            return name;
    }
    return QString();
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
    if (m_ocr == nullptr) {
        showBubbleFor(QStringLiteral("看不清啊…本地 OCR 服务未初始化"), 5000);
        return;
    }
    QString error;
    const QImage screen = capturePrimaryScreen(&error);
    if (screen.isNull()) {
        showBubbleFor(QStringLiteral("看不清啊…%1")
                          .arg(pet::ocr::truncateForBubble(error, 60)),
                      5000);
        return;
    }
    QByteArray png;
    {
        QBuffer buffer(&png);
        if (!buffer.open(QIODevice::WriteOnly) || !screen.save(&buffer, "PNG")) {
            showBubbleFor(QStringLiteral("看不清啊…截图编码 PNG 失败"), 5000);
            return;
        }
    }
    m_visionBusy = true;
    m_visionWaitingOcr = true;
    m_visionKind = kind;
    m_visionEntry = kind == QLatin1String("look") ? QStringLiteral("pet-screen")
                                                   : QStringLiteral("pet-shot");
    m_visionPng = png;
    showBubbleFor(kind == QLatin1String("look") ? QStringLiteral("让我看看…")
                                                : QStringLiteral("让我看看这张图…"),
                  6000);
    qInfo().noquote() << QStringLiteral("识屏：开始本地 OCR（%1，%2×%3，%4 KB）")
                             .arg(kind)
                             .arg(screen.width())
                             .arg(screen.height())
                             .arg(png.size() / 1024);
    if (!m_ocr->recognizeAsync(screen)) {
        m_visionBusy = false;
        m_visionWaitingOcr = false;
        m_visionPng.clear();
        showBubbleFor(QStringLiteral("看不清啊…本地 OCR 正忙，请稍后再试"), 5000);
    }
}

void AppController::onOcrRecognized(const pet::OcrResult &result) {
    if (!m_visionWaitingOcr)
        return;
    m_visionWaitingOcr = false;
    if (!result.ok) {
        m_visionBusy = false;
        m_visionPng.clear();
        showBubbleFor(QStringLiteral("看不清啊…%1")
                          .arg(pet::ocr::truncateForBubble(result.error, 60)),
                      5000);
        qWarning().noquote() << "识屏：本地 OCR 失败：" << result.error;
        return;
    }
    const Config &cfg = m_config.config();
    if (m_dsh == nullptr || m_chat == nullptr || !cfg.dshEnabled || !cfg.chatEnabled) {
        m_visionBusy = false;
        m_visionPng.clear();
        showBubbleFor(dshNotEnabledMessage(), 6000);
        return;
    }
    if (m_dsh->isBusy()) {
        m_visionBusy = false;
        m_visionPng.clear();
        showBubbleFor(QStringLiteral("DSH 还在处理上一条消息，稍后再试"), 5000);
        return;
    }
    const QString appInfo = foregroundAppInfo();
    const QString petName = characterDisplayName();
    const QString prompt =
        m_visionKind == QLatin1String("look")
            ? pet::ocr::buildLookUserText(appInfo, petName, result.text)
            : pet::ocr::buildScreenCaptureUserText(appInfo, result.text, petName);

    dsh::ImageAttachment image;
    image.name = QStringLiteral("screenshot.png");
    image.data = m_visionPng;
    const QList<dsh::ImageAttachment> images{image};

    m_replyText.clear();
    m_replyFromVoice = false;
    m_replyFromVision = true;
    m_replyEntry = m_visionEntry;
    m_dsh->setConnection(dshConnection());
    if (!m_dsh->sendMessage(prompt, m_visionEntry, images)) {
        m_replyFromVision = false;
        m_visionBusy = false;
        m_visionPng.clear();
        showBubbleFor(QStringLiteral("看不清啊…DSH 客户端正忙"), 5000);
        return;
    }
    m_visionPng.clear();
    qInfo().noquote() << QStringLiteral("识屏：OCR 完成（%1 字），已发送 DSH（入口 %2，%3 张图）")
                             .arg(result.text.size())
                             .arg(m_visionEntry)
                             .arg(images.size());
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
    m_replyReader->stop();
    m_voice->stop();
    m_replyEntry = cfg.dshEntry;
    const QString sessionId = m_dsh != nullptr ? m_dsh->cachedSession(cfg.dshEntry) : QString();
    m_chat->setReadingState(true);
    m_replyReader->speakNow(text, sessionId, cfg.dshEntry);
    qInfo() << "手动朗读：开始（" << text.size() << "字）";
}

void AppController::onChatStopRead() {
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

}  // namespace pet
