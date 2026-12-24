#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

class QFileSystemWatcher;
class QTimer;

namespace pet {

/// 外部配置热重载（M4-T62，旧版 `pet/app.py::_install_config_watcher`）：
/// 盯 config.json 所在目录 + 文件（QSaveFile 原子写会换 inode，只盯文件必丢后续事件），
/// 300ms 去抖，按文件内容 SHA1 签名过滤进程内保存触发的自事件。
class ConfigWatcher : public QObject {
    Q_OBJECT

public:
    explicit ConfigWatcher(QObject *parent = nullptr);
    ~ConfigWatcher() override;

    bool install(const QString &configPath);
    void uninstall();

    /// 进程内保存后同步签名，避免把自身写入误判为外部变更。
    void setCurrentSignature(const QByteArray &signature);
    void refreshSignature();
    QByteArray currentSignature() const { return m_signature; }
    static QByteArray fileSignature(const QString &path);

signals:
    void externalChanged();

private:
    void onFileChanged(const QString &path);
    void onDirectoryChanged(const QString &path);
    void onDebounced();

    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_debounce = nullptr;
    QString m_configPath;
    QByteArray m_signature;
};

}  // namespace pet
