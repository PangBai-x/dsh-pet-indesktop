#pragma once

#include <QObject>
#include <QPoint>

#include "core/Config.h"
#include "core/DshProtocol.h"
#include "core/Paths.h"

class QSystemTrayIcon;

namespace pet {

struct DshConnection;
class ChatWindow;
class DshClient;
class PetWindow;
class SettingsDialog;

/// 应用控制器：配置读写 + 主窗 + 托盘 + 设置页 + 对话窗 + DSH 客户端 + 位置/朝向保存。
class AppController : public QObject {
    Q_OBJECT

public:
    explicit AppController(LaunchPaths paths, QObject *parent = nullptr);
    ~AppController() override;

    /// 加载配置、建窗、装托盘并显示主窗；致命失败返回 false（原因已写日志）。
    bool start();

    bool trayAvailable() const;
    PetWindow *window() const { return m_window; }
    DshClient *dshClient() const { return m_dsh; }
    ChatWindow *chatWindow() const { return m_chat; }

private:
    void setupTray();
    void toggleWindow();
    void savePosition(const QPoint &pos);
    void saveFacing(const QString &facing);
    void openSettings();
    void openChat();
    void onChatSend(const QString &text, const QList<dsh::ImageAttachment> &images);
    void onInterpretFiles(const QStringList &paths);
    void onFilesDropped(const QStringList &paths);
    void refreshChatConnection();
    void applySettings(const Config &cfg);
    DshConnection dshConnection() const;

    LaunchPaths m_paths;
    ConfigStore m_config;
    PetWindow *m_window = nullptr;
    QSystemTrayIcon *m_tray = nullptr;
    SettingsDialog *m_settings = nullptr;
    DshClient *m_dsh = nullptr;
    ChatWindow *m_chat = nullptr;
};

}  // namespace pet
