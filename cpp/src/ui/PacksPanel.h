#pragma once

#include <QList>
#include <QString>
#include <QWidget>

#include <atomic>
#include <memory>

#include "core/PackRegistry.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace pet {

/// 「角色与素材」页内容（移植旧版 `pet/character_packs_page.py`）：
/// 已安装角色包卡片（含「使用这套」写 active.json）+ 在线清单「可下载」卡片
/// （后台拉清单、分件 Range 断点续传下载、sha256/字节数校验、zip 安全解包安装）。
/// 所有联网与安装都在后台线程，GUI 线程只渲染进度与结果；设置页构造不阻塞。
class PacksPanel : public QWidget {
    Q_OBJECT

public:
    /// `userDataDir` = 用户数据目录（角色包装到 `<userDataDir>/characters`）。
    /// `currentCharacter` = 当前桌宠角色 id（算「当前使用」徽标）。
    /// `currentAppVersion` = 用于 app_min 判定（旧版 app_supports）。
    explicit PacksPanel(const QString &userDataDir, const QString &currentCharacter,
                        const QString &currentAppVersion, QWidget *parent = nullptr);
    ~PacksPanel() override;

signals:
    /// 安装或激活成功：控制器据此刷新角色下拉（与当前角色一致时可提示重启生效）。
    void packsChanged();

public slots:
    /// 重新拉清单并重画已安装区（外部打开设置页时可主动刷新）。
    void refresh();

private slots:
    void onRegistryReady(const QList<packreg::PackEntry> &packs, const QString &error);
    void onDownloadProgress(int index, qint64 received, qint64 total);
    void onDownloadDone(int index, bool ok, const QString &message);

private:
    struct OnlineCard {
        packreg::PackEntry pack;
        packreg::PackPart part;
        QWidget *card = nullptr;
        QLabel *status = nullptr;
        QProgressBar *progress = nullptr;
        QPushButton *button = nullptr;
    };

    void rebuildInstalled();
    void startFetchRegistry();
    void startDownload(int index);

    QString m_userDataDir;
    QString m_currentCharacter;
    QString m_appVersion;
    QVBoxLayout *m_root = nullptr;
    QVBoxLayout *m_installedLayout = nullptr;
    QVBoxLayout *m_onlineLayout = nullptr;
    QList<OnlineCard> m_online;
    bool m_fetching = false;
    QList<int> m_downloading;  ///< 正在下载/安装的卡片下标，防重入
    std::shared_ptr<std::atomic<bool>> m_alive =
        std::make_shared<std::atomic<bool>>(true);
};

}  // namespace pet
