#pragma once

#include <QHash>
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

class QHBoxLayout;
class QLabel;
class QProgressBar;
class QPushButton;
class QShowEvent;
class QVBoxLayout;

namespace pet {

/// 「角色与素材」页内容（移植旧版 `pet/character_packs_page.py`）：
/// 已安装角色包卡片（预览图 / 角色名·包名标题 / 状态徽标 / 「使用这套」写 active.json）
/// + 在线清单「可下载」**整包一卡**（后台拉清单、整包一个下载按钮、缺分件才逐个下、
/// 磁盘预检、装完删压缩包、进度条 / 跨重铺存活）+ 「从本地文件安装…」入口（本地 zip
/// 按包内 part.json 身份定向安装，走与在线安装完全相同的校验闸）。
/// 所有联网与安装都在后台线程，GUI 线程只渲染进度与结果；设置页构造不阻塞。
///
/// 后台线程归面板所有（M4-T84）：析构 = 撤回在途请求 + 逐条 join，**没有分离线程活过面板**。
/// 清单也改为**页面露面时才拉**：设置页一打开就联网，等于每个建设页的场景（含测试）
/// 都在后台起一条网络线程。
class PacksPanel : public QWidget {
    Q_OBJECT

public:
    /// 清单抓取出口（可注入，测试不依赖真实网络）：同 `packinst::fetchRegistry`，带取消谓词。
    using RegistryFetch = std::function<bool(const QStringList &, QList<packreg::PackEntry> *,
                                             QString *, const packinst::Cancel &)>;
    /// 分件下载出口（可注入，测试不依赖真实网络）：空 = 默认 QNAM 抓取。
    using PartFetcher = packinst::Fetcher;

    /// `userDataDir` = 用户数据目录（角色包装到 `packreg::charactersRoot(userDataDir)`，
    /// 即 `PET_PACK_DIR` 覆盖或 `<userDataDir>/characters`）。
    /// `currentCharacter` = 当前桌宠角色 id（算「当前使用」徽标与「使用这套」后续提示）。
    /// `currentAppVersion` = 用于 app_min 判定（旧版 app_supports）。
    /// `registryFetch` 为空 = 默认 `packinst::fetchRegistry`。
    explicit PacksPanel(const QString &userDataDir, const QString &currentCharacter,
                        const QString &currentAppVersion, const RegistryFetch &registryFetch = {},
                        QWidget *parent = nullptr);
    ~PacksPanel() override;

    /// 卡片标题里的角色显示名（别名 > 素材 manifest name；空串 = 退回包自带 name / 角色 id）。
    void setDisplayNameResolver(std::function<QString(const QString &)> resolver);
    /// 注入分件下载出口（测试用；空 = 默认网络抓取）。
    void setPartFetcher(const PartFetcher &fetcher);
    /// 从本地 zip 安装（「从本地文件安装…」选完文件后调用；测试直接调它）。
    void installLocalFile(const QString &path);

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
    void onDownloadProgress(const QString &targetKey, qint64 received, qint64 total);
    void onDownloadDone(const QString &targetKey, bool ok, const QString &message);
    void onLocalInstallDone(const QString &message, bool ok);

private:
    struct OnlineCard {
        packreg::PackEntry pack;
        QList<packreg::PackPart> parts;
        QString targetDir;       ///< 安装目录（卡片与后台任务的主键）
        QString staticHint;      ///< 无进度时的信息行（共 X MB · N 段动作 · W×H · 已安装）
        QString idleButtonText;  ///< 「下载（X MB）」
        QWidget *card = nullptr;
        QLabel *info = nullptr;
        QProgressBar *progress = nullptr;
        QPushButton *button = nullptr;
    };

    /// 一个目标目录上的下载态（跨重铺存活：另一个包装完重铺清单时进行中的进度不丢）。
    struct DownloadState {
        bool running = false;
        bool hasProgress = false;
        qint64 got = 0;
        qint64 total = 0;
        QString text;
    };

    struct PackCardWidgets {
        QWidget *frame = nullptr;
        QLabel *info = nullptr;
        QProgressBar *progress = nullptr;
        QHBoxLayout *actions = nullptr;
    };

    /// 一条归面板所有的后台线程；`done` 由线程自己在收尾时置位（供 `pruneFinished` 回收）。
    struct Worker {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };

    void rebuildInstalled();
    void renderOnline();
    void startFetchRegistry();
    void startDownload(const QString &targetKey);
    void usePackFromButton(const QString &versionDir, QPushButton *button);
    OnlineCard *findOnline(const QString &targetKey);
    /// 一个素材包一张卡：左预览 96×54，右侧 标题+徽标 / 信息行 / 操作区 / 进度条。
    PackCardWidgets buildPackCard(const QString &title, const QString &badge,
                                  const QString &infoText, const QString &versionDir);
    /// 起一条后台线程；线程体只经 `alive` 判断面板是否还要结果。
    void spawnWorker(std::function<void()> body, const std::shared_ptr<std::atomic<bool>> &alive);
    /// 回收已经收工的线程（不等待还在跑的）。
    void pruneFinished();

    QString m_userDataDir;
    QString m_currentCharacter;
    QString m_appVersion;
    RegistryFetch m_registryFetch;
    PartFetcher m_partFetcher;
    std::function<QString(const QString &)> m_displayName;
    QVBoxLayout *m_root = nullptr;
    QVBoxLayout *m_installedLayout = nullptr;
    QVBoxLayout *m_onlineLayout = nullptr;
    QList<OnlineCard> m_online;
    QList<packreg::PackEntry> m_packs;
    QString m_registryError;
    bool m_registryLoaded = false;
    bool m_fetching = false;
    bool m_shownOnce = false;  ///< 清单只在页面第一次露面时自动拉一次
    QHash<QString, DownloadState> m_downloads;  ///< 目标目录 → 进行中下载态
    // 「从本地文件安装…」行的状态（重铺时按它恢复按钮 / 状态文字）。
    QPushButton *m_localButton = nullptr;
    QLabel *m_localStatus = nullptr;
    bool m_localInstalling = false;
    QString m_localMessage;
    std::shared_ptr<std::atomic<bool>> m_alive =
        std::make_shared<std::atomic<bool>>(true);
    std::vector<Worker> m_workers;  ///< 后台线程账本，析构逐条 join
};

}  // namespace pet
