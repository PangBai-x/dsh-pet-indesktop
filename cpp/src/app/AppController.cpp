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

#include "core/Logging.h"
#include "platform/SoundPlayer.h"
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

bool AppController::start() {
    if (!m_paths.dataDir.isEmpty())
        QDir().mkpath(m_paths.dataDir);

    if (!m_config.load()) {
        qWarning().noquote() << "配置读取失败，已回退默认值：" << m_config.lastError();
    } else {
        qInfo().noquote() << "配置：" << m_config.filePath()
                          << "| 角色=" << m_config.config().character
                          << "| 朝向=" << m_config.config().facing;
    }

    m_window = new PetWindow(m_paths.assetsDir, nullptr);
    m_window->applyConfig(m_config.config());
    connect(m_window, &PetWindow::positionCommitted, this, &AppController::savePosition);
    connect(m_window, &PetWindow::facingChanged, this, &AppController::saveFacing);
    connect(m_window, &PetWindow::hideRequested, m_window, &QWidget::hide);
    connect(m_window, &PetWindow::quitRequested, qApp, &QCoreApplication::quit);
    connect(m_window, &PetWindow::settingsRequested, this, &AppController::openSettings);
    connect(qApp, &QCoreApplication::aboutToQuit, m_window, &PetWindow::shutdown);
    m_window->restorePosition(m_config.config().windowPos);
    m_window->show();

    setupTray();
    qInfo().noquote() << "主窗已显示 pos="
                      << QStringLiteral("%1,%2").arg(m_window->x()).arg(m_window->y())
                      << "| 托盘=" << (m_tray != nullptr ? "可用" : "不可用（无托盘环境）");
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
    QAction *toggleAct = menu->addAction(QStringLiteral("显示 / 隐藏"));
    QAction *settingsAct = menu->addAction(QStringLiteral("设置…"));
    QAction *cornerAct = menu->addAction(QStringLiteral("回到右下角"));
    menu->addSeparator();
    QAction *quitAct = menu->addAction(QStringLiteral("退出"));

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

void AppController::applySettings(const Config &cfg) {
    Config next = cfg;
    if (m_window != nullptr) {
        // 位置与朝向由主窗实时持有，不让设置页打开期间的旧快照覆盖。
        next.windowPos = m_window->pos();
        next.facing = m_window->facingName();
    }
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
                          << "| 禁止自动走动=" << (next.noMove ? "是" : "否");
    }
    if (m_window != nullptr)
        m_window->applyConfig(m_config.config());
}

}  // namespace pet
