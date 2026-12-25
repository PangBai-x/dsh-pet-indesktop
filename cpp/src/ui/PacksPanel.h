#pragma once

#include <QList>
#include <QString>
#include <QWidget>

#include <atomic>
#include <functional>
#include <memory>
#include <thread>
#include <vector>

#include "core/PackInstall.h"
#include "core/PackRegistry.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QShowEvent;
class QVBoxLayout;

namespace pet {

/// 「角色与素材」页内容（移植旧版 `pet/character_packs_page.py`）：
/// 已安装角色包卡片（含「使用这套」写 active.json）+ 在线清单「可下载」卡片
/// （后台拉清单、分件 Range 断点续传下载、sha256/字节数校验、zip 安全解包安装）。
/// 所有联网与安装都在后台线程，GUI 线程只渲染进度与结果；设置页构造不阻塞。
///
/// 后台线程归面板所有（M4-T84）：析构 = 撤回在途请求 + 逐条 join，**没有分离线程活过面板**。
/// 此前清单抓取是 `std::thread(...).detach()`——面板没了它还在跑，进程跟着退出时被硬杀在
/// 网络栈半路，Qt 静态析构随即撞上被占着的互斥量（退出码 0xC0000409 或卡成僵尸）。
/// 清单也改为**页面露面时才拉**：设置页一打开就联网，等于每个建设置页的场景（含测试）
/// 都在后台起一条网络线程。
class PacksPanel : public QWidget {
    Q_OBJECT

public:
    /// 清单抓取出口（可注入，测试不依赖真实网络）：同 `packinst::fetchRegistry`，带取消谓词。
    using RegistryFetch = std::function<bool(const QStringList &, QList<packreg::PackEntry> *,
                                             QString *, const packinst::Cancel &)>;

    /// `userDataDir` = 用户数据目录（角色包装到 `<userDataDir>/characters`）。
    /// `currentCharacter` = 当前桌宠角色 id（算「当前使用」徽标）。
    /// `currentAppVersion` = 用于 app_min 判定（旧版 app_supports）。
    /// `registryFetch` 为空 = 默认 `packinst::fetchRegistry`。
    explicit PacksPanel(const QString &userDataDir, const QString &currentCharacter,
                        const QString &currentAppVersion, const RegistryFetch &registryFetch = {},
                        QWidget *parent = nullptr);
    ~PacksPanel() override;

signals:
    /// 安装或激活成功：控制器据此刷新角色下拉（与当前角色一致时可提示重启生效）。
    void packsChanged();

public slots:
    /// 重新拉清单并重画已安装区（外部打开设置页时可主动刷新）。
    void refresh();

protected:
    void showEvent(QShowEvent *event) override;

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

    /// 一条归面板所有的后台线程；`done` 由线程自己在收尾时置位（供 `pruneFinished` 回收）。
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };

    void rebuildInstalled();
    void startFetchRegistry();
    void startDownload(int index);
    /// 起一条后台线程；线程体只经 `alive` 判断面板是否还要结果。
    void spawnWorker(std::function<void()> body, const std::shared_ptr<std::atomic<bool>> &alive);
    /// 回收已经收工的线程（不等待还在跑的）。
    void pruneFinished();

    QString m_userDataDir;
    QString m_currentCharacter;
    QString m_appVersion;
    RegistryFetch m_registryFetch;
    QVBoxLayout *m_root = nullptr;
    QVBoxLayout *m_installedLayout = nullptr;
    QVBoxLayout *m_onlineLayout = nullptr;
    QList<OnlineCard> m_online;
    bool m_fetching = false;
    bool m_shownOnce = false;  ///< 清单只在页面第一次露面时自动拉一次
    QList<int> m_downloading;  ///< 正在下载/安装的卡片下标，防重入
    std::shared_ptr<std::atomic<bool>> m_alive =
        std::make_shared<std::atomic<bool>>(true);
    std::vector<Worker> m_workers;  ///< 后台线程账本，析构逐条 join
};

}  // namespace pet
