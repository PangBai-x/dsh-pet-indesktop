#include "app/AppController.h"

#include <QAction>
#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QIcon>
#include <QMenu>
#include <QMessageBox>
#include <QStyle>
#include <QSystemTrayIcon>

#include "core/DshClient.h"
#include "core/FileInterpret.h"
#include "core/Logging.h"
#include "core/ReplySpeechReader.h"
#include "core/VoiceChannel.h"
#include "core/VoicePlayer.h"
#include "platform/AudioOut.h"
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
    connect(m_dsh, &DshClient::tokenReceived, m_chat, &ChatWindow::appendAssistantDelta);
    connect(m_dsh, &DshClient::tokenReceived, this,
            [this](const QString &text) { m_replyText += text; });
    connect(m_dsh, &DshClient::activityReceived, m_chat, &ChatWindow::appendActivity);
    connect(m_dsh, &DshClient::streamFinished, this, [this](const QString &reason) {
        m_chat->finishAssistantReply(reason);
        m_chat->setBusy(false);
        qInfo().noquote() << "DSH 回合结束：reason=" << reason;
        if (reason == QLatin1String("completed") && m_replyReader != nullptr &&
            m_config.config().chatReplyVoiceEnabled && !m_replyText.trimmed().isEmpty()) {
            const QString sessionId =
                m_dsh != nullptr ? m_dsh->cachedSession(m_replyEntry) : QString();
            m_replyReader->feed(m_replyText, sessionId, m_replyEntry);
        }
        m_replyText.clear();
    });
    connect(m_dsh, &DshClient::streamFailed, this, [this](const QString &message) {
        m_replyText.clear();
        m_chat->showError(message);
        m_chat->setBusy(false);
        qWarning().noquote() << "DSH 失败：" << message;
    });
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
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this]() {
        if (m_replyReader != nullptr)
            m_replyReader->stop();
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
    QAction *settingsAct = menu->addAction(QStringLiteral("设置…"));
    QAction *cornerAct = menu->addAction(QStringLiteral("回到右下角"));
    menu->addSeparator();
    QAction *quitAct = menu->addAction(QStringLiteral("退出"));

    connect(chatAct, &QAction::triggered, this, &AppController::openChat);
    connect(toggleAct, &QAction::triggered, this, &AppController::toggleWindow);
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
    if (cfg.dshEnabled && cfg.chatEnabled && !m_dsh->isBusy()) {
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
    if (m_voice != nullptr)
        m_voice->setConnection(dshConnection());
    if (!next.chatReplyVoiceEnabled) {
        if (m_replyReader != nullptr)
            m_replyReader->stop();
        if (m_voice != nullptr)
            m_voice->stop();
    }
    refreshChatConnection();
}

}  // namespace pet
