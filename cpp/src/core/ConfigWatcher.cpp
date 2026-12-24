#include "core/ConfigWatcher.h"

#include <QDir>
#include <QFile>
#include <QFileSystemWatcher>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QTimer>

namespace pet {

ConfigWatcher::ConfigWatcher(QObject *parent) : QObject(parent) {
    m_watcher = new QFileSystemWatcher(this);
    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(300);
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &ConfigWatcher::onFileChanged);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this,
            &ConfigWatcher::onDirectoryChanged);
    connect(m_debounce, &QTimer::timeout, this, &ConfigWatcher::onDebounced);
}

ConfigWatcher::~ConfigWatcher() = default;

QByteArray ConfigWatcher::fileSignature(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha1);
}

bool ConfigWatcher::install(const QString &configPath) {
    if (configPath.isEmpty())
        return false;
    m_configPath = configPath;
    const QFileInfo info(configPath);
    const QString dir = info.absolutePath();
    if (!QDir(dir).exists() && !QDir().mkpath(dir))
        return false;
    m_signature = fileSignature(configPath);
    if (!m_watcher->addPath(dir))
        return false;
    if (info.exists())
        m_watcher->addPath(configPath);
    return true;
}

void ConfigWatcher::uninstall() {
    m_debounce->stop();
    const QStringList paths = m_watcher->files() + m_watcher->directories();
    if (!paths.isEmpty())
        m_watcher->removePaths(paths);
    m_configPath.clear();
}

void ConfigWatcher::setCurrentSignature(const QByteArray &signature) {
    m_signature = signature;
}

void ConfigWatcher::refreshSignature() {
    m_signature = fileSignature(m_configPath);
}

void ConfigWatcher::onFileChanged(const QString &path) {
    if (QFileInfo(path).absoluteFilePath() == QFileInfo(m_configPath).absoluteFilePath())
        m_debounce->start();
}

void ConfigWatcher::onDirectoryChanged(const QString &path) {
    if (QFileInfo(path).absoluteFilePath() != QFileInfo(QFileInfo(m_configPath).absolutePath()).absoluteFilePath())
        return;
    // QSaveFile 原子替换会换 inode：重新盯文件（已存在时）。
    if (QFileInfo::exists(m_configPath) && !m_watcher->files().contains(m_configPath))
        m_watcher->addPath(m_configPath);
    m_debounce->start();
}

void ConfigWatcher::onDebounced() {
    if (m_configPath.isEmpty())
        return;
    const QByteArray now = fileSignature(m_configPath);
    if (now == m_signature)
        return;
    m_signature = now;
    emit externalChanged();
}

}  // namespace pet
