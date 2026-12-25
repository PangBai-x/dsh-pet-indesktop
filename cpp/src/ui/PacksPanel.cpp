#include "ui/PacksPanel.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QShowEvent>
#include <QVBoxLayout>

#include <atomic>
#include <thread>

#include "core/PackInstall.h"
#include "ui/SettingsSectionGuide.h"

namespace pet {

namespace {

const QString kStyle =
    QStringLiteral("QFrame#packCard{background:#ffffff;border:1px solid #e6e8ef;"
                   "border-radius:8px;}"
                   "QLabel#packTitle{font-weight:600;color:#2b2f45;}"
                   "QLabel#packMeta{color:#7a809a;font-size:12px;}"
                   "QLabel#packStatus{color:#5a7fd6;font-size:12px;}"
                   "QPushButton#packAction{background:#f0f3ff;color:#3a5fd0;"
                   "border:1px solid #ccd8ff;border-radius:5px;padding:5px 12px;}"
                   "QPushButton#packAction:hover{background:#e4ebff;}");

QFrame *makeCardFrame(QWidget *parent) {
    auto *frame = new QFrame(parent);
    frame->setObjectName(QStringLiteral("packCard"));
    return frame;
}

QLabel *makeLabel(const QString &objectName, QWidget *parent) {
    auto *label = new QLabel(parent);
    label->setObjectName(objectName);
    label->setWordWrap(true);
    return label;
}

}  // namespace

PacksPanel::PacksPanel(const QString &userDataDir, const QString &currentCharacter,
                       const QString &currentAppVersion, const RegistryFetch &registryFetch,
                       QWidget *parent)
    : QWidget(parent), m_userDataDir(userDataDir), m_currentCharacter(currentCharacter),
      m_appVersion(currentAppVersion),
      m_registryFetch(registryFetch ? registryFetch
                                    : RegistryFetch(&packinst::fetchRegistry)) {
    setStyleSheet(kStyle);
    m_root = new QVBoxLayout(this);
    m_root->setContentsMargins(0, 0, 0, 0);
    m_root->setSpacing(12);

    auto *installedHost = makeCardFrame(this);
    auto *installedBox = new QVBoxLayout(installedHost);
    installedBox->setContentsMargins(14, 12, 14, 12);
    installedBox->setSpacing(8);
    auto *installedTitle = makeLabel(QStringLiteral("settingsSectionTitle"), installedHost);
    installedTitle->setText(QStringLiteral("已安装的角色包"));
    installedBox->addWidget(installedTitle);
    // M4-T88：分区标题下一句「这里是什么」（旧版 settings_page_guide 组描述）
    if (QLabel *desc = settingsguide::makeDescriptionLabel(installedTitle->text(), installedHost))
        installedBox->addWidget(desc);
    m_installedLayout = new QVBoxLayout;
    m_installedLayout->setSpacing(8);
    installedBox->addLayout(m_installedLayout);
    m_root->addWidget(installedHost);

    auto *onlineHost = makeCardFrame(this);
    auto *onlineBox = new QVBoxLayout(onlineHost);
    onlineBox->setContentsMargins(14, 12, 14, 12);
    onlineBox->setSpacing(8);
    auto *section = makeLabel(QStringLiteral("settingsSectionTitle"), onlineHost);
    section->setText(QStringLiteral("可下载的角色包"));
    onlineBox->addWidget(section);
    if (QLabel *desc = settingsguide::makeDescriptionLabel(section->text(), onlineHost))
        onlineBox->addWidget(desc);
    auto *hint = makeLabel(QStringLiteral("packMeta"), onlineHost);
    hint->setText(QStringLiteral("清单随仓库更新，装新素材包无需更新应用；分件断点续传并校验 SHA-256。"));
    onlineBox->addWidget(hint);
    m_onlineLayout = new QVBoxLayout;
    m_onlineLayout->setSpacing(8);
    onlineBox->addLayout(m_onlineLayout);
    m_root->addWidget(onlineHost);

    m_root->addStretch(1);
    rebuildInstalled();
    // 清单不在这里拉：等页面露面（showEvent）。
}

PacksPanel::~PacksPanel() {
    // 后台线程归面板所有：先撤回在途请求（取消谓词翻过来 → 阻塞抓取 100ms 内中止），
    // 再逐条 join——不留分离线程活过面板。
    m_alive->store(false);
    for (Worker &worker : m_workers) {
        if (worker.thread.joinable())
            worker.thread.join();
    }
}

void PacksPanel::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    // 页面真正露面时才拉清单：设置页一打开就联网，等于每个建设置页的场景都在后台
    // 起一条网络线程（关得快的话进程退出时它还在途）。
    if (m_shownOnce)
        return;
    m_shownOnce = true;
    startFetchRegistry();
}

void PacksPanel::spawnWorker(std::function<void()> body,
                             const std::shared_ptr<std::atomic<bool>> &alive) {
    Q_ASSERT(alive == m_alive);
    pruneFinished();
    auto done = std::make_shared<std::atomic<bool>>(false);
    m_workers.push_back(Worker{std::thread([body = std::move(body), done]() {
                                   body();
                                   done->store(true);
                               }),
                               done});
}

void PacksPanel::pruneFinished() {
    std::vector<Worker> running;
    running.reserve(m_workers.size());
    for (Worker &worker : m_workers) {
        if (worker.done->load()) {
            if (worker.thread.joinable())
                worker.thread.join();
        } else {
            running.push_back(std::move(worker));
        }
    }
    m_workers = std::move(running);
}

void PacksPanel::refresh() {
    rebuildInstalled();
    if (!m_fetching && m_online.isEmpty())
        startFetchRegistry();
}

void PacksPanel::rebuildInstalled() {
    while (m_installedLayout->count() > 0) {
        QLayoutItem *item = m_installedLayout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    const QList<packinst::InstalledPack> packs =
        packinst::installedPacks(QDir(m_userDataDir).filePath(QStringLiteral("characters")),
                                 m_currentCharacter);
    if (packs.isEmpty()) {
        auto *empty = makeLabel(QStringLiteral("packMeta"), this);
        empty->setText(QStringLiteral("暂无已安装的角色包；可在下方「可下载」里直接安装。"));
        m_installedLayout->addWidget(empty);
        return;
    }
    for (const packinst::InstalledPack &p : packs) {
        auto *card = makeCardFrame(this);
        auto *row = new QHBoxLayout(card);
        row->setContentsMargins(12, 10, 12, 10);
        row->setSpacing(10);
        auto *textCol = new QVBoxLayout;
        auto *title = makeLabel(QStringLiteral("packTitle"), card);
        const QString badge = p.inUse ? QStringLiteral(" ● 当前使用")
                                      : (p.active ? QStringLiteral(" ● 已选择，重启生效")
                                                  : QStringLiteral(" ○ 已安装"));
        title->setText(p.packName + badge);
        textCol->addWidget(title);
        auto *meta = makeLabel(QStringLiteral("packMeta"), card);
        meta->setText(QStringLiteral("%1 段动画 · %2 · 版本 %3")
                          .arg(p.clips)
                          .arg(packreg::fmtMb(p.bytes),
                               p.folder.section(QLatin1Char('-'), 0, 0)));
        textCol->addWidget(meta);
        row->addLayout(textCol, 1);
        if (!p.active) {
            auto *use = new QPushButton(QStringLiteral("使用这套"), card);
            use->setObjectName(QStringLiteral("packAction"));
            connect(use, &QPushButton::clicked, this, [this, path = p.path, btn = use] {
                if (packinst::usePack(path)) {
                    btn->setText(QStringLiteral("已选择，重启后生效"));
                    btn->setEnabled(false);
                    rebuildInstalled();
                    emit packsChanged();
                } else {
                    btn->setText(QStringLiteral("core 不完整，不可激活"));
                }
            });
            row->addWidget(use);
        }
        m_installedLayout->addWidget(card);
    }
}

void PacksPanel::startFetchRegistry() {
    if (m_fetching)
        return;
    m_fetching = true;
    const QStringList urls = packreg::registryUrls();
    const auto alive = m_alive;
    const RegistryFetch fetch = m_registryFetch;
    // 线程体只碰自己拷贝的东西：`this` 只用来排队回调，排队前先看 alive；主线程此时若正卡在
    // 析构的 join 里，`this` 就一定还活着——排队窗口被 join 关死。
    spawnWorker([this, urls, alive, fetch]() {
        QList<packreg::PackEntry> packs;
        QString error;
        const bool ok = fetch(urls, &packs, &error, [alive]() { return !alive->load(); });
        if (!alive->load())
            return;
        QMetaObject::invokeMethod(this, "onRegistryReady", Qt::QueuedConnection,
                                  Q_ARG(QList<pet::packreg::PackEntry>, packs),
                                  Q_ARG(QString, ok ? QString() : error));
    }, alive);
}

void PacksPanel::onRegistryReady(const QList<packreg::PackEntry> &packs, const QString &error) {
    m_fetching = false;
    while (m_onlineLayout->count() > 0) {
        QLayoutItem *item = m_onlineLayout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    m_online.clear();
    m_downloading.clear();
    if (error.isEmpty() && packs.isEmpty()) {
        auto *label = makeLabel(QStringLiteral("packMeta"), this);
        label->setText(QStringLiteral("官方清单暂无可下载的角色包。"));
        m_onlineLayout->addWidget(label);
        return;
    }
    if (!error.isEmpty()) {
        auto *label = makeLabel(QStringLiteral("packMeta"), this);
        label->setText(QStringLiteral("拉取清单失败：%1").arg(error));
        m_onlineLayout->addWidget(label);
        return;
    }
    int index = 0;
    for (const auto &pair : packreg::flattenParts(packs)) {
        OnlineCard card;
        card.pack = pair.first;
        card.part = pair.second;
        auto *frame = makeCardFrame(this);
        auto *col = new QVBoxLayout(frame);
        col->setContentsMargins(12, 10, 12, 10);
        col->setSpacing(6);
        auto *top = new QHBoxLayout;
        auto *title = makeLabel(QStringLiteral("packTitle"), frame);
        title->setText(QStringLiteral("%1 · %2 (%3)")
                           .arg(card.pack.name, card.part.archiveName(), card.part.name));
        top->addWidget(title, 1);
        auto *button = new QPushButton(QStringLiteral("下载并安装"), frame);
        button->setObjectName(QStringLiteral("packAction"));
        const bool supported = packreg::appSupports(card.pack.appMin, m_appVersion);
        if (!supported) {
            button->setText(QStringLiteral("需要更新应用"));
            button->setEnabled(false);
        }
        top->addWidget(button);
        col->addLayout(top);
        auto *meta = makeLabel(QStringLiteral("packMeta"), frame);
        meta->setText(QStringLiteral("%1 · %2 段 · 版本 %3 · 要求 v%4")
                          .arg(packreg::fmtMb(card.part.bytes),
                               QString::number(card.part.clips),
                               card.pack.version, card.pack.appMin));
        col->addWidget(meta);
        auto *status = makeLabel(QStringLiteral("packStatus"), frame);
        status->hide();
        col->addWidget(status);
        auto *progress = new QProgressBar(frame);
        progress->setRange(0, 100);
        progress->hide();
        col->addWidget(progress);
        card.card = frame;
        card.status = status;
        card.progress = progress;
        card.button = button;
        const int idx = index++;
        connect(button, &QPushButton::clicked, this, [this, idx] { startDownload(idx); });
        m_online.append(card);
        m_onlineLayout->addWidget(frame);
    }
}

void PacksPanel::startDownload(int index) {
    if (index < 0 || index >= m_online.size() || m_downloading.contains(index))
        return;
    m_downloading.append(index);
    OnlineCard &card = m_online[index];
    card.button->setEnabled(false);
    card.status->setText(QStringLiteral("下载中…"));
    card.status->show();
    card.progress->setValue(0);
    card.progress->show();

    const packreg::PackPart part = card.part;
    const QString dlDir = QDir(m_userDataDir).filePath(QStringLiteral("pack-downloads"));
    const QString targetDir = QDir(m_userDataDir).filePath(
        QStringLiteral("characters/%1/%2").arg(card.pack.id, card.pack.folderName()));
    const auto alive = m_alive;
    spawnWorker([this, index, part, dlDir, targetDir, alive]() {
        auto progress = [this, index, alive](qint64 received, qint64 total) {
            if (!alive->load())
                return;
            QMetaObject::invokeMethod(this, "onDownloadProgress", Qt::QueuedConnection,
                                      Q_ARG(int, index), Q_ARG(qint64, received),
                                      Q_ARG(qint64, total));
        };
        QString error;
        const QString archive =
            packinst::downloadPart(part, dlDir, progress, nullptr, &error,
                                   [alive]() { return !alive->load(); });
        bool ok = !archive.isEmpty();
        if (ok) {
            ok = packinst::installPart(archive, targetDir, true, &error);
            if (!ok)
                error = QStringLiteral("安装失败：") + error;
        }
        if (!alive->load())
            return;
        QMetaObject::invokeMethod(this, "onDownloadDone", Qt::QueuedConnection,
                                  Q_ARG(int, index), Q_ARG(bool, ok),
                                  Q_ARG(QString, ok ? QStringLiteral("安装完成，可在「已安装」点「使用这套」")
                                                    : error));
    }, alive);
}

void PacksPanel::onDownloadProgress(int index, qint64 received, qint64 total) {
    if (index < 0 || index >= m_online.size())
        return;
    const int pct = total > 0 ? static_cast<int>(received * 100 / total) : 0;
    m_online[index].progress->setValue(qMin(100, qMax(0, pct)));
    m_online[index].status->setText(
        QStringLiteral("下载中 %1 / %2").arg(packreg::fmtMb(received), packreg::fmtMb(total)));
}

void PacksPanel::onDownloadDone(int index, bool ok, const QString &message) {
    m_downloading.removeAll(index);
    if (index < 0 || index >= m_online.size())
        return;
    OnlineCard &card = m_online[index];
    card.status->setText(message);
    card.status->show();
    card.progress->hide();
    card.button->setEnabled(ok);
    card.button->setText(QStringLiteral("重新下载并安装"));
    if (ok) {
        rebuildInstalled();
        emit packsChanged();
    } else {
        qWarning().noquote() << QStringLiteral("角色包下载/安装失败：%1").arg(message);
    }
}

}  // namespace pet
