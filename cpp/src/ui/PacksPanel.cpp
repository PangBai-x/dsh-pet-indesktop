#include "ui/PacksPanel.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPixmap>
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
                   "QLabel#packPreview{background:#f4f6fb;border-radius:6px;color:#9aa0b8;"
                   "font-size:11px;}"
                   "QPushButton#packAction{background:#f0f3ff;color:#3a5fd0;"
                   "border:1px solid #ccd8ff;border-radius:5px;padding:5px 12px;}"
                   "QPushButton#packAction:hover{background:#e4ebff;}"
                   "QPushButton#packAction:disabled{color:#9aa0b8;background:#f5f6fa;"
                   "border-color:#e6e8ef;}");

// 状态徽标（旧版 character_packs_page._BADGE_* 的 rich text 口径）。
QString badgeActive() {
    return QStringLiteral("<span style='color:#3a7bd5'>●</span> 当前使用");
}
QString badgeNone() {
    return QStringLiteral("<span style='color:#999999'>○</span> 未安装");
}
QString badgeInstalled() {
    return QStringLiteral("<span style='color:#3d9a50'>●</span> 已安装");
}
QString badgeStandby() {
    return QStringLiteral("<span style='color:#3a7bd5'>○</span> 已选择，切到这个角色后生效");
}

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

/// 包预览图：core 的 idle 第一段首帧（96×54；读不到返回空 QPixmap，卡片显示占位）。
QPixmap previewPixmap(const QString &versionDir) {
    const QDir idleRoot(QDir(versionDir).filePath(QStringLiteral("anim/idle")));
    if (!idleRoot.exists())
        return {};
    const QFileInfoList clips =
        idleRoot.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &clip : clips) {
        const QString frame =
            QDir(clip.absoluteFilePath()).filePath(QStringLiteral("f_0001.webp"));
        if (!QFileInfo::exists(frame))
            continue;
        QPixmap pm(frame);
        if (!pm.isNull())
            return pm.scaled(96, 54, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return {};
}

}  // namespace

PacksPanel::PacksPanel(const QString &userDataDir, const QString &currentCharacter,
                       const QString &currentAppVersion, const RegistryFetch &registryFetch,
                       QWidget *parent)
    : QWidget(parent), m_userDataDir(userDataDir),
      m_currentCharacter(packreg::canonicalCharacterId(currentCharacter)),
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
    renderOnline();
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

void PacksPanel::setDisplayNameResolver(std::function<QString(const QString &)> resolver) {
    m_displayName = std::move(resolver);
    // 构造后才注入（设置页 new 完紧接着调）：此时页面还没露面，不重铺一次旧卡片；
    // 首次 showEvent 会带着解析器重建已安装区（避免构造期留下一批 deleteLater 的旧控件）。
    if (isVisible())
        rebuildInstalled();
}

void PacksPanel::setPartFetcher(const PartFetcher &fetcher) {
    m_partFetcher = fetcher;
}

void PacksPanel::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    // 页面真正露面时才拉清单：设置页一打开就联网，等于每个建设置页的场景都在后台
    // 起一条网络线程（关得快的话进程退出时它还在途）。
    if (m_shownOnce)
        return;
    m_shownOnce = true;
    rebuildInstalled();  // 带着显示名解析器重建已安装区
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
    if (m_registryLoaded)
        renderOnline();
    else if (!m_fetching)
        startFetchRegistry();
}

PacksPanel::PackCardWidgets PacksPanel::buildPackCard(const QString &title, const QString &badge,
                                                      const QString &infoText,
                                                      const QString &versionDir) {
    PackCardWidgets out;
    auto *frame = makeCardFrame(this);
    auto *outer = new QHBoxLayout(frame);
    outer->setContentsMargins(14, 12, 14, 12);
    outer->setSpacing(12);

    auto *preview = new QLabel(frame);
    preview->setObjectName(QStringLiteral("packPreview"));
    preview->setFixedSize(96, 54);
    preview->setAlignment(Qt::AlignCenter);
    const QPixmap pm = previewPixmap(versionDir);
    if (pm.isNull()) {
        preview->setText(QStringLiteral("无预览"));
    } else {
        preview->setPixmap(pm);
    }
    outer->addWidget(preview, 0, Qt::AlignTop);

    auto *right = new QVBoxLayout;
    right->setContentsMargins(0, 0, 0, 0);
    right->setSpacing(4);
    auto *head = new QHBoxLayout;
    auto *titleLabel = makeLabel(QStringLiteral("packTitle"), frame);
    titleLabel->setText(title);
    head->addWidget(titleLabel, 1);
    auto *badgeLabel = new QLabel(badge, frame);
    badgeLabel->setObjectName(QStringLiteral("packMeta"));
    head->addWidget(badgeLabel, 0, Qt::AlignRight);
    right->addLayout(head);

    auto *info = makeLabel(QStringLiteral("packMeta"), frame);
    info->setText(infoText);
    right->addWidget(info);

    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    right->addLayout(actions);

    auto *progress = new QProgressBar(frame);
    progress->setObjectName(QStringLiteral("packProgress"));
    progress->setRange(0, 100);
    progress->setValue(0);
    progress->hide();
    right->addWidget(progress);

    outer->addLayout(right, 1);

    out.frame = frame;
    out.info = info;
    out.progress = progress;
    out.actions = actions;
    return out;
}

void PacksPanel::rebuildInstalled() {
    while (m_installedLayout->count() > 0) {
        QLayoutItem *item = m_installedLayout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    const QList<packinst::InstalledPack> packs =
        packinst::installedPacks(packreg::charactersRoot(m_userDataDir), m_currentCharacter);
    if (packs.isEmpty()) {
        // 旧版 _InfoRow：「暂无已安装的角色包」+ 一句去向说明。
        auto *frame = makeCardFrame(this);
        auto *col = new QVBoxLayout(frame);
        col->setContentsMargins(12, 10, 12, 10);
        col->setSpacing(2);
        auto *head = makeLabel(QStringLiteral("packTitle"), frame);
        head->setText(QStringLiteral("暂无已安装的角色包"));
        col->addWidget(head);
        auto *hint = makeLabel(QStringLiteral("packMeta"), frame);
        hint->setText(QStringLiteral("角色素材会装到用户数据目录；下面的「可下载」里可直接安装。"));
        col->addWidget(hint);
        m_installedLayout->addWidget(frame);
        return;
    }
    for (const packinst::InstalledPack &p : packs) {
        // 标题 = 角色名 · 包名（包名里已含角色名时只留包名；旧版 pack_title）。
        QString who = m_displayName ? m_displayName(p.id).trimmed() : QString();
        if (who.isEmpty() || who == p.id)
            who = p.name.isEmpty() ? p.id : p.name;
        const QString name = p.packName;
        const QString title = (!name.isEmpty() && name != who)
                                  ? QStringLiteral("%1 · %2").arg(who, name)
                                  : (name.isEmpty() ? who : name);
        const QString badge = p.inUse ? badgeActive()
                                      : (p.active ? badgeStandby() : badgeInstalled());
        const QStringList seg = p.folder.split(QLatin1Char('-'));
        const QString version = seg.isEmpty() ? QString() : seg.at(0);
        const QString variant = (seg.size() >= 3 && seg.at(1) != QLatin1String("base"))
                                    ? QStringLiteral(" · %1").arg(seg.at(1))
                                    : QString();
        const QString quality =
            p.canvasW > 0 ? packreg::qualityLabel(p.canvasW, p.canvasH) : p.name;
        const QString infoText =
            QStringLiteral("%1 段动画 · 约 %2 · 版本 %3%4 · %5角色包")
                .arg(p.clips)
                .arg(packreg::fmtMbRounded(p.bytes), version, variant, quality);
        PackCardWidgets card = buildPackCard(title, badge, infoText, p.path);
        if (!p.active) {
            auto *use = new QPushButton(QStringLiteral("使用这套"), card.frame);
            use->setObjectName(QStringLiteral("packAction"));
            connect(use, &QPushButton::clicked, this, [this, path = p.path, btn = use] {
                usePackFromButton(path, btn);
            });
            card.actions->addWidget(use);
        }
        m_installedLayout->addWidget(card.frame);
    }
}

void PacksPanel::renderOnline() {
    while (m_onlineLayout->count() > 0) {
        QLayoutItem *item = m_onlineLayout->takeAt(0);
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    m_online.clear();
    m_localButton = nullptr;
    m_localStatus = nullptr;

    auto addInfoRow = [this](const QString &title, const QString &hint) {
        auto *frame = makeCardFrame(this);
        auto *col = new QVBoxLayout(frame);
        col->setContentsMargins(12, 10, 12, 10);
        col->setSpacing(2);
        auto *head = makeLabel(QStringLiteral("packTitle"), frame);
        head->setText(title);
        col->addWidget(head);
        if (!hint.isEmpty()) {
            auto *hintLabel = makeLabel(QStringLiteral("packMeta"), frame);
            hintLabel->setText(hint);
            col->addWidget(hintLabel);
        }
        m_onlineLayout->addWidget(frame);
    };
    auto addLocalRow = [this](const QString &title, const QString &desc) {
        auto *frame = makeCardFrame(this);
        auto *col = new QVBoxLayout(frame);
        col->setContentsMargins(12, 10, 12, 10);
        col->setSpacing(4);
        auto *head = makeLabel(QStringLiteral("packTitle"), frame);
        head->setText(title);
        col->addWidget(head);
        auto *hint = makeLabel(QStringLiteral("packMeta"), frame);
        hint->setText(desc);
        col->addWidget(hint);
        auto *btn = new QPushButton(QStringLiteral("从本地文件安装…"), frame);
        btn->setObjectName(QStringLiteral("packAction"));
        btn->setEnabled(!m_localInstalling);
        connect(btn, &QPushButton::clicked, this, [this] {
            const QString selected = QFileDialog::getOpenFileName(
                this, QStringLiteral("选择素材包"), QDir::homePath(),
                QStringLiteral("素材包 (*.zip)"));
            if (!selected.isEmpty())
                installLocalFile(selected);
        });
        col->addWidget(btn, 0, Qt::AlignLeft);
        auto *status = makeLabel(QStringLiteral("packMeta"), frame);
        status->setText(m_localInstalling ? QStringLiteral("安装中…") : m_localMessage);
        status->setVisible(!status->text().isEmpty());
        col->addWidget(status);
        m_localButton = btn;
        m_localStatus = status;
        m_onlineLayout->addWidget(frame);
    };

    if (!m_registryLoaded) {
        addInfoRow(QStringLiteral("正在拉取角色包列表…"),
                   QStringLiteral("网络慢或源不可达时不会卡住设置页"));
        return;
    }
    if (!m_registryError.isEmpty()) {
        // 说人话：原始错误进日志，不甩给用户（旧版 _on_failed）。
        qInfo().noquote() << QStringLiteral("角色包清单拉取失败：%1").arg(m_registryError);
        addInfoRow(QStringLiteral("暂时拉不到素材清单"),
                   QStringLiteral("网络不通或清单还没发布；已安装的素材不受影响。"));
        addLocalRow(QStringLiteral("手动下载的素材包"),
                    QStringLiteral("从本地 zip 文件安装（文件名随意，按包内的版本信息定向）"));
        return;
    }
    if (m_packs.isEmpty()) {
        // 「清单里一个包都没有」是合法状态（仓库还没发布素材包）：只留本地安装入口。
        addLocalRow(QStringLiteral("从本地安装"),
                    QStringLiteral("还没有已发布的素材包；从本地 zip 文件安装"
                                   "（文件名随意，按包内的版本信息定向）"));
        return;
    }

    const QString charsRoot = packreg::charactersRoot(m_userDataDir);
    for (const packreg::PackEntry &pack : m_packs) {
        const QString label = packreg::qualityLabel(pack.canvasW, pack.canvasH);
        if (!packreg::appSupports(pack.appMin, m_appVersion)) {
            // 不兼容的包显示但置灰（不许假装它不存在）。
            addInfoRow(QStringLiteral("%1角色包 · %2（%3×%4）")
                           .arg(label, pack.version)
                           .arg(pack.canvasW)
                           .arg(pack.canvasH),
                       QStringLiteral("需要应用 ≥ %1 才能使用，请先升级应用").arg(pack.appMin));
            continue;
        }
        const QString targetDir = QDir(charsRoot).filePath(
            QStringLiteral("%1/%2").arg(pack.id, pack.folderName()));
        const bool active = packinst::isActive(targetDir);
        const bool inUse = active && (m_currentCharacter.isEmpty() || pack.id == m_currentCharacter);
        const bool done = packinst::packInstalled(targetDir, pack.parts);
        qint64 total = 0;
        int clips = 0;
        for (const packreg::PackPart &p : pack.parts) {
            total += p.bytes;
            clips += p.clips;
        }
        const QString badge = inUse ? badgeActive()
                                    : (active ? badgeStandby()
                                              : (done ? badgeInstalled() : badgeNone()));
        // 卡片标题 = 压缩包名（单分件 / 整包形态）；多分件才退回「画质角色包 · 版本」。
        const QString title = pack.parts.size() == 1
                                  ? pack.parts.at(0).archiveName()
                                  : QStringLiteral("%1角色包 · %2").arg(label, pack.version);
        QStringList bits{QStringLiteral("共 %1").arg(packreg::fmtMbRounded(total))};
        if (clips > 0)
            bits.append(QStringLiteral("%1 段动作").arg(clips));
        bits.append(QStringLiteral("%1×%2").arg(pack.canvasW).arg(pack.canvasH));
        if (done)
            bits.append(QStringLiteral("已安装"));
        const QString staticHint = bits.join(QStringLiteral(" · "));

        PackCardWidgets widgets = buildPackCard(title, badge, staticHint, targetDir);
        OnlineCard card;
        card.pack = pack;
        card.parts = pack.parts;
        card.targetDir = targetDir;
        card.staticHint = staticHint;
        card.idleButtonText = QStringLiteral("下载（%1）").arg(packreg::fmtMbRounded(total));
        card.card = widgets.frame;
        card.info = widgets.info;
        card.progress = widgets.progress;

        const DownloadState live = m_downloads.value(targetDir);
        if (live.running) {
            // 另一个包刚装完触发了重铺：这一个还在下载，按最新进度续画（线程没断）。
            auto *btn = new QPushButton(QStringLiteral("下载中…"), widgets.frame);
            btn->setObjectName(QStringLiteral("packAction"));
            btn->setEnabled(false);
            widgets.actions->addWidget(btn);
            card.button = btn;
            if (live.hasProgress) {
                card.info->setText(live.text);
                if (live.total > 0 && live.got >= 0 && live.got < live.total) {
                    card.progress->setValue(
                        qMin(99, static_cast<int>(live.got * 100 / qMax<qint64>(1, live.total))));
                    card.progress->show();
                }
            } else {
                card.info->setText(QStringLiteral("下载中…"));
            }
        } else if (done) {
            if (!active) {
                auto *btn = new QPushButton(QStringLiteral("使用这套"), widgets.frame);
                btn->setObjectName(QStringLiteral("packAction"));
                connect(btn, &QPushButton::clicked, this, [this, targetDir, btn] {
                    usePackFromButton(targetDir, btn);
                });
                widgets.actions->addWidget(btn);
                card.button = btn;
            }
        } else {
            auto *btn = new QPushButton(card.idleButtonText, widgets.frame);
            btn->setObjectName(QStringLiteral("packAction"));
            connect(btn, &QPushButton::clicked, this,
                    [this, targetDir] { startDownload(targetDir); });
            widgets.actions->addWidget(btn);
            card.button = btn;
        }
        m_online.append(card);
        m_onlineLayout->addWidget(widgets.frame);
    }
    addLocalRow(QStringLiteral("手动下载的素材包"),
                QStringLiteral("从本地 zip 文件安装（文件名随意，按包内的版本信息定向）"));
}

PacksPanel::OnlineCard *PacksPanel::findOnline(const QString &targetKey) {
    for (OnlineCard &card : m_online) {
        if (card.targetDir == targetKey)
            return &card;
    }
    return nullptr;
}

void PacksPanel::startFetchRegistry() {
    if (m_fetching)
        return;
    m_fetching = true;
    renderOnline();  // 占位：「正在拉取角色包列表…」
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
    m_registryLoaded = true;
    m_registryError = error;
    m_packs = error.isEmpty() ? packs : QList<packreg::PackEntry>{};
    renderOnline();
}

void PacksPanel::startDownload(const QString &targetKey) {
    OnlineCard *card = findOnline(targetKey);
    if (card == nullptr)
        return;
    if (m_downloads.value(targetKey).running)
        return;
    DownloadState state;
    state.running = true;
    state.text = QStringLiteral("下载中…");
    m_downloads.insert(targetKey, state);
    if (card->button != nullptr) {
        card->button->setEnabled(false);
        card->button->setText(QStringLiteral("下载中…"));
    }
    card->info->setText(QStringLiteral("下载中…"));
    card->progress->hide();

    const QList<packreg::PackPart> parts = card->parts;
    const QString targetDir = card->targetDir;
    const auto alive = m_alive;
    const PartFetcher fetcher = m_partFetcher;
    spawnWorker([this, parts, targetDir, alive, fetcher]() {
        auto progress = [this, targetDir, alive](qint64 received, qint64 total) {
            if (!alive->load())
                return;
            QMetaObject::invokeMethod(this, "onDownloadProgress", Qt::QueuedConnection,
                                      Q_ARG(QString, targetDir), Q_ARG(qint64, received),
                                      Q_ARG(qint64, total));
        };
        auto finish = [this, targetDir, alive](bool ok, const QString &message) {
            if (!alive->load())
                return;
            QMetaObject::invokeMethod(this, "onDownloadDone", Qt::QueuedConnection,
                                      Q_ARG(QString, targetDir), Q_ARG(bool, ok),
                                      Q_ARG(QString, message));
        };
        if (packinst::packInstalled(targetDir, parts)) {
            finish(true, QStringLiteral("已安装，重启后生效"));
            return;
        }
        const QSet<QString> installed = packinst::installedPartNames(targetDir);
        QList<packreg::PackPart> missing;
        for (const packreg::PackPart &p : parts) {
            if (!installed.contains(p.name))
                missing.append(p);
        }
        // 磁盘不足预检：几百 MB 下到一半才发现放不下是最差的失败方式。
        QString error;
        if (!packinst::checkDiskSpace(targetDir, missing, &error)) {
            finish(false, QStringLiteral("失败：%1").arg(packreg::friendlyError(error)));
            return;
        }
        for (const packreg::PackPart &part : missing) {
            const QString archive = packinst::downloadPart(
                part, targetDir, progress, fetcher, &error,
                [alive]() { return !alive->load(); });
            if (archive.isEmpty()) {
                if (!alive->load())
                    return;  // 取消：面板正在销毁，不再回调
                finish(false, QStringLiteral("失败：%1").arg(packreg::friendlyError(error)));
                return;
            }
            if (!packinst::installPart(archive, targetDir, true, &error)) {
                if (!alive->load())
                    return;
                finish(false, QStringLiteral("失败：%1").arg(packreg::friendlyError(error)));
                return;
            }
            QFile::remove(archive);  // 装完删压缩包（旧版 archive.unlink）
        }
        finish(true, QStringLiteral("已安装，重启后生效"));
    }, alive);
}

void PacksPanel::onDownloadProgress(const QString &targetKey, qint64 received, qint64 total) {
    auto it = m_downloads.find(targetKey);
    if (it == m_downloads.end() || !it->running)
        return;
    it->hasProgress = true;
    it->got = received;
    it->total = total;
    it->text = QStringLiteral("下载中 %1/%2 MB（%3%）")
                   .arg(received / 1048576)
                   .arg(total / 1048576)
                   .arg(received * 100 / qMax<qint64>(1, total));
    OnlineCard *card = findOnline(targetKey);
    if (card == nullptr)
        return;
    card->info->setText(it->text);
    if (total > 0 && received >= 0 && received < total) {
        card->progress->setValue(
            qMin(99, static_cast<int>(received * 100 / qMax<qint64>(1, total))));
        card->progress->show();
    } else {
        card->progress->hide();
    }
}

void PacksPanel::onDownloadDone(const QString &targetKey, bool ok, const QString &message) {
    m_downloads.remove(targetKey);
    OnlineCard *card = findOnline(targetKey);
    if (card != nullptr) {
        card->progress->hide();
        card->info->setText(ok ? card->staticHint : message);
        if (card->button != nullptr) {
            card->button->setText(card->idleButtonText);
            // 失败必须保持可点（A1：此前 setEnabled(ok) 把重试按钮反手置灰）；
            // 成功先置灰，随即由重铺换成「已安装 / 使用这套」。
            card->button->setEnabled(!ok);
        }
    }
    if (ok) {
        rebuildInstalled();
        renderOnline();
        emit packsChanged();
    } else {
        qWarning().noquote() << QStringLiteral("角色包下载/安装失败：%1").arg(message);
    }
}

void PacksPanel::usePackFromButton(const QString &versionDir, QPushButton *button) {
    const bool ok = packinst::usePack(versionDir);
    if (ok) {
        const QString cid = packinst::packCharacterId(versionDir);
        const bool same = m_currentCharacter.isEmpty() || m_currentCharacter == cid;
        if (button != nullptr) {
            button->setText(same ? QStringLiteral("已选择，重启后生效")
                                 : QStringLiteral("已选择，到托盘「切换角色」切到它后生效"));
            button->setEnabled(false);
        }
        rebuildInstalled();
        renderOnline();
        emit packsChanged();
    } else {
        if (button != nullptr)
            button->setText(QStringLiteral("使用这套（core 不完整，不可激活）"));
    }
}

void PacksPanel::installLocalFile(const QString &path) {
    packinst::ArchiveIdentity ident;
    if (!packinst::archiveIdentity(path, &ident)) {
        m_localMessage = QStringLiteral(
            "认不出这个包：文件名需为 <角色>-<版本>-<变体>-<宽x高>.<分件>.zip，"
            "或包里的 part.json 带 version（例如 dafeiyu-2.0.0-base-640x360.full.zip）");
        if (m_localStatus != nullptr) {
            m_localStatus->setText(m_localMessage);
            m_localStatus->show();
        }
        return;
    }
    if (m_localInstalling)
        return;
    m_localInstalling = true;
    m_localMessage.clear();
    if (m_localButton != nullptr)
        m_localButton->setEnabled(false);
    if (m_localStatus != nullptr) {
        m_localStatus->setText(QStringLiteral("安装中…"));
        m_localStatus->show();
    }
    const QString targetDir =
        QDir(packreg::charactersRoot(m_userDataDir))
            .filePath(QStringLiteral("%1/%2").arg(ident.id, packinst::identityFolder(ident)));
    const auto alive = m_alive;
    spawnWorker([this, path, targetDir, alive]() {
        QString error;
        int clips = 0;
        const bool ok = packinst::installPart(path, targetDir, true, &error, &clips);
        if (!alive->load())
            return;
        const QString message =
            ok ? QStringLiteral("已安装 %1 段，重启后生效").arg(clips)
               : QStringLiteral("失败：%1").arg(packreg::friendlyError(error));
        QMetaObject::invokeMethod(this, "onLocalInstallDone", Qt::QueuedConnection,
                                  Q_ARG(QString, message), Q_ARG(bool, ok));
    }, alive);
}

void PacksPanel::onLocalInstallDone(const QString &message, bool ok) {
    m_localInstalling = false;
    m_localMessage = message;
    if (m_localButton != nullptr)
        m_localButton->setEnabled(true);
    if (m_localStatus != nullptr) {
        m_localStatus->setText(message);
        m_localStatus->show();
    }
    if (ok) {
        rebuildInstalled();
        renderOnline();
        emit packsChanged();
    } else {
        qWarning().noquote() << QStringLiteral("本地角色包安装失败：%1").arg(message);
    }
}

}  // namespace pet
