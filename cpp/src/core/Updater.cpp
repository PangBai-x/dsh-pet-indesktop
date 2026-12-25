// 自动更新器（M4-T10-8，移植自旧 Python `pet/updater.py`）。
// 口径：GitHub API 优先 + update.json CDN 兜底；trusted URL（https + 本仓库
// 路径）；is_newer 按段数字比较；下载 SHA-256 校验；静默 Inno 安装后退出。

#include "core/Updater.h"

#include "core/ClientVersion.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QSaveFile>
#include <QUrl>

#include <memory>

#include "core/Logging.h"

namespace pet {

namespace {

const QString kUpdateRepo = QStringLiteral("PangBai-x/dsh-pet-indesktop");
const QString kUpdateRepoUrl = QStringLiteral("https://github.com/") + kUpdateRepo;
const QString kReleaseApi =
    QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(kUpdateRepo);
// C++ 变体安装包资产名优先，旧 Python 变体名兼容一版（未发布时显式「没有可用安装包」）。
const QStringList kInstallerNames = {
    QStringLiteral("whale-pet-cpp-setup.exe"),
    // M4-T77：不再兜底旧 Python 安装包名，避免把 Python 版静默装进 C++ 目录。
};
constexpr int kNotesLimit = 200;
constexpr int kDownloadTimeoutMs = 60000;

QString notesExcerpt(const QString &body) {
    QString text = body;
    text.remove(QLatin1Char('\r'));
    return text.size() > kNotesLimit ? text.left(kNotesLimit) : text;
}

/// asset 归一：{name, url/urls/mirrors, size, sha256}（旧 _asset_details 口径）。
bool parseAsset(const QJsonObject &asset, ReleaseInfo &out) {
    const QString name = asset.value(QStringLiteral("name")).toString();
    if (!kInstallerNames.contains(name))
        return false;
    const QStringList urls = Updater::parseAssetUrls(asset);
    out.assetName = name;
    out.assetUrl = urls.isEmpty() ? QString() : urls.first();
    out.assetUrls = urls;
    if (asset.value(QStringLiteral("size")).isDouble())
        out.assetSize = static_cast<qint64>(asset.value(QStringLiteral("size")).toDouble());
    QString digest = asset.value(QStringLiteral("sha256")).toString().toLower();
    if (digest.isEmpty()) {
        // GitHub API digest 字段形如 "sha256:abc..."
        const QString apiDigest =
            asset.value(QStringLiteral("digest")).toString().toLower();
        if (apiDigest.startsWith(QLatin1String("sha256:")))
            digest = apiDigest.mid(7);
    }
    out.assetSha256 = digest;
    return true;
}

}  // namespace

Updater::Updater(QObject *parent) : QObject(parent) {
    m_updateJsonUrls = {
        QStringLiteral("https://cdn.jsdelivr.net/gh/%1@main/update.json").arg(kUpdateRepo),
        QStringLiteral("https://fastly.jsdelivr.net/gh/%1@main/update.json").arg(kUpdateRepo),
        QStringLiteral("https://gcore.jsdelivr.net/gh/%1@main/update.json").arg(kUpdateRepo),
    };
}

bool Updater::isNewer(const QString &latestTag, const QString &current) {
    const auto parts = [](const QString &tag) {
        QList<int> out;
        QString clean = tag;
        if (clean.startsWith(QLatin1Char('v')) || clean.startsWith(QLatin1Char('V')))
            clean.remove(0, 1);
        for (const QString &seg : clean.split(QLatin1Char('.'))) {
            QString digits;
            for (const QChar ch : seg) {
                if (ch.isDigit())
                    digits.append(ch);
                else
                    break;
            }
            out.append(digits.isEmpty() ? 0 : digits.toInt());
        }
        return out;
    };
    return parts(latestTag) > parts(current);
}

QStringList Updater::parseAssetUrls(const QJsonObject &asset) {
    QStringList urls;
    const auto append = [&urls](const QJsonValue &value) {
        if (value.isString()) {
            const QString s = value.toString().trimmed();
            if (!s.isEmpty() && !urls.contains(s))
                urls.append(s);
        } else if (value.isArray()) {
            for (const QJsonValue &item : value.toArray()) {
                const QString s = item.toString().trimmed();
                if (!s.isEmpty() && !urls.contains(s))
                    urls.append(s);
            }
        }
    };
    append(asset.value(QStringLiteral("url")));
    append(asset.value(QStringLiteral("urls")));
    append(asset.value(QStringLiteral("mirrors")));
    append(asset.value(QStringLiteral("browser_download_url")));
    return urls;
}

bool Updater::isTrustedAssetUrl(const QString &url) {
    const QUrl parsed(url);
    if (parsed.scheme() != QLatin1String("https") || parsed.host().isEmpty())
        return false;
    const QString path = parsed.path().toLower();
    const QString prefix = QStringLiteral("/%1/").arg(kUpdateRepo.toLower());
    return parsed.host() == QLatin1String("github.com") &&
           (path.startsWith(prefix) || path == QStringLiteral("/%1").arg(kUpdateRepo));
}

bool Updater::isTrustedPageUrl(const QString &url) {
    const QUrl parsed(url);
    if (parsed.scheme() != QLatin1String("https") || parsed.host() != QLatin1String("github.com"))
        return false;
    const QString path = parsed.path().toLower();
    const QString prefix = QStringLiteral("/%1").arg(kUpdateRepo.toLower());
    return path == prefix || path.startsWith(prefix + QLatin1Char('/'));
}

bool Updater::isChecking() const {
    return !m_checkReply.isNull();
}

bool Updater::isDownloading() const {
    return !m_downloadReply.isNull();
}

void Updater::checkForUpdate() {
    if (isChecking())
        return;  // 重入防护（旧版 app.check_update 同口径）
    emit checkStarted();
    fetchGithubApi();
}

void Updater::fetchGithubApi() {
    QNetworkRequest request(kReleaseApi);
    request.setRawHeader("accept", "application/vnd.github+json");
    request.setRawHeader("user-agent", "whale-pet-cpp-updater");  // GitHub API 要求 UA
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_nam.get(request);
    m_checkReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (m_checkReply == reply)
            m_checkReply = nullptr;
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        // 404 = 更新仓库没有发布过版本（不受限流影响的「信息不可公开读取」证据）。
        if (status == 404) {
            fetchUpdateJson(0);
            return;
        }
        if (status != 200) {
            fetchUpdateJson(0);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        if (doc.isObject())
            finishFromPayload(doc.object(), false);
        else
            fetchUpdateJson(0);
    });
    connect(reply, &QNetworkReply::errorOccurred, this, [this, reply]() {
        if (reply->error() == QNetworkReply::OperationCanceledError)
            return;
    });
}

void Updater::fetchUpdateJson(int index) {
    if (index >= m_updateJsonUrls.size()) {
        emit updateChecked(false, false,
                           QStringLiteral("拿不到发布信息：更新仓库是私有的，或还没有发布过版本。"),
                           ReleaseInfo{});
        return;
    }
    m_updateJsonIndex = index;
    QNetworkRequest request(m_updateJsonUrls.at(index));
    request.setRawHeader("user-agent", "whale-pet-cpp-updater");
    request.setTransferTimeout(15000);
    QNetworkReply *reply = m_nam.get(request);
    m_checkReply = reply;
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        if (m_checkReply == reply)
            m_checkReply = nullptr;
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray raw = reply->readAll();
        if (status != 200) {
            fetchUpdateJson(m_updateJsonIndex + 1);
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        if (doc.isObject())
            finishFromPayload(doc.object(), true);
        else
            fetchUpdateJson(m_updateJsonIndex + 1);
    });
}

void Updater::finishFromPayload(const QJsonObject &payload, bool fromStatic) {
    ReleaseInfo release;
    release.tag = payload.value(QStringLiteral("tag_name")).toString();
    if (release.tag.isEmpty())
        release.tag = payload.value(QStringLiteral("version")).toString();
    if (release.tag.isEmpty()) {
        if (!fromStatic)
            fetchUpdateJson(0);
        else
            emit updateChecked(false, false,
                               QStringLiteral("拿不到发布信息：更新仓库是私有的，或还没有发布过版本。"),
                               ReleaseInfo{});
        return;
    }
    // 「打开下载页」归属校验（旧 release_page_url 口径）：只认本仓库，
    // CDN 旧清单里的上游 html_url 一律回本仓库 Releases 页。
    release.htmlUrl = kUpdateRepoUrl;
    const QString html = payload.value(QStringLiteral("html_url")).toString();
    const QUrl parsed(html);
    const QString prefix = QStringLiteral("/%1").arg(kUpdateRepo.toLower());
    if (parsed.scheme() == QLatin1String("https") && parsed.host() == QLatin1String("github.com")) {
        const QString path = parsed.path().toLower();
        if (path == prefix || path.startsWith(prefix + QLatin1Char('/')))
            release.htmlUrl = html;
    }
    release.notes = notesExcerpt(payload.value(QStringLiteral("body")).toString());

    if (fromStatic) {
        // update.json：顶层 {version, html_url, assets: [...]}
        const QJsonArray assets = payload.value(QStringLiteral("assets")).toArray();
        for (const QJsonValue &value : assets) {
            if (value.isObject() && parseAsset(value.toObject(), release))
                break;
        }
    } else {
        // GitHub API：assets 数组带 browser_download_url / size / digest
        const QJsonArray assets = payload.value(QStringLiteral("assets")).toArray();
        for (const QJsonValue &value : assets) {
            if (!value.isObject())
                continue;
            QJsonObject asset = value.toObject();
            // browser_download_url 归一到 assets.url 再走 parseAsset
            const QString download =
                asset.value(QStringLiteral("browser_download_url")).toString();
            if (!download.isEmpty() && !asset.contains(QStringLiteral("url")))
                asset.insert(QStringLiteral("url"), download);
            if (parseAsset(asset, release))
                break;
        }
    }

    const bool newer = isNewer(release.tag, PET_CPP_VERSION);
    if (!newer) {
        emit updateChecked(true, false,
                           QStringLiteral("已是最新版本（%1）。").arg(PET_CPP_VERSION), release);
        return;
    }
    if (!release.hasAsset()) {
        emit updateChecked(true, true,
                           QStringLiteral("发现新版本 %1，但发布里没有 Windows 安装包。")
                               .arg(release.tag),
                           release);
        return;
    }
    if (!isTrustedAssetUrl(release.assetUrl)) {
        emit updateChecked(false, false,
                           QStringLiteral("发现新版本 %1，但安装包地址不可信，已停止自动下载。")
                               .arg(release.tag),
                           release);
        return;
    }
    emit updateChecked(true, true, release.notes, release);
}

void Updater::openDownloadPage() const {
    // 本轮检查过的 htmlUrl 在 info 里；这里保守打开本仓库 Releases 页
    //（归属校验后的地址由调用方保存时使用）。
    QDesktopServices::openUrl(QUrl(kUpdateRepoUrl + QStringLiteral("/releases")));
}

void Updater::openDownloadPage(const ReleaseInfo &release) const {
    // M4-T41：优先打开归属校验过的 release.htmlUrl；非本仓库/空一律回本仓库 Releases 页。
    const QString url = isTrustedPageUrl(release.htmlUrl)
                            ? release.htmlUrl
                            : kUpdateRepoUrl + QStringLiteral("/releases");
    QDesktopServices::openUrl(QUrl(url));
}

void Updater::downloadAndInstall(const ReleaseInfo &release) {
    if (isDownloading()) {
        emit checkFailed(QStringLiteral("已有更新正在下载，请稍候"));
        return;
    }
    if (!release.installable()) {
        emit checkFailed(QStringLiteral("更新资产缺少 size 或 SHA-256，已停止自动安装"));
        return;
    }
    QStringList urls = release.assetUrls.isEmpty() ? QStringList{release.assetUrl}
                                                   : release.assetUrls;
    QStringList trusted;
    for (const QString &url : urls) {
        if (isTrustedAssetUrl(url))
            trusted.append(url);
    }
    if (trusted.isEmpty()) {
        emit checkFailed(QStringLiteral("untrusted URL：") + release.assetUrl);
        return;
    }
    urls = trusted;

    const QString fileName = QStringLiteral("whale-pet-cpp-update.exe");
    const QString target = QDir(QDir::temp().absoluteFilePath(QStringLiteral("whale-pet-update")))
                               .absoluteFilePath(fileName);
    QDir().mkpath(QFileInfo(target).absolutePath());
    auto failures = std::make_shared<QStringList>();
    const auto tryMirror = [this, release, urls, target, fileName, failures](int index,
                                                                             auto &&self) -> void {
        if (index >= urls.size()) {
            emit checkFailed(QStringLiteral("全部镜像下载均失败：") +
                             failures->join(QStringLiteral("；")));
            return;
        }
        const QString url = urls.at(index);
        emit downloadProgress(0, release.assetSize);
        QNetworkRequest request{QUrl(url)};
        request.setTransferTimeout(kDownloadTimeoutMs);
        auto *reply = m_nam.get(request);
        m_downloadReply = reply;
        auto *hash = new QCryptographicHash(QCryptographicHash::Sha256);
        auto *file = new QSaveFile(target, this);
        if (!file->open(QIODevice::WriteOnly)) {
            const QString error = file->errorString();
            delete hash;
            delete file;
            m_downloadReply = nullptr;
            reply->abort();
            reply->deleteLater();
            emit checkFailed(QStringLiteral("无法写入更新临时目录：") + error);
            return;
        }
        auto received = std::make_shared<qint64>(0);
        connect(reply, &QNetworkReply::downloadProgress, this,
                [this, release](qint64 got, qint64 total) {
                    emit downloadProgress(got, total > 0 ? total : release.assetSize);
                });
        connect(reply, &QNetworkReply::readyRead, this, [reply, file, hash, received]() {
            const QByteArray chunk = reply->readAll();
            hash->addData(chunk);
            file->write(chunk);
            *received += chunk.size();
        });
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, file, hash, received, release, target, fileName, urls,
                 failures, index, self]() {
                    reply->deleteLater();
                    if (m_downloadReply == reply)
                        m_downloadReply = nullptr;
                    const auto failAndNext = [&](const QString &reason) {
                        failures->append(QStringLiteral("%1: %2").arg(urls.at(index), reason));
                        file->cancelWriting();
                        delete hash;
                        file->deleteLater();
                        QFile::remove(target);
                        qWarning().noquote() << "更新镜像失败，尝试下一个：" << reason;
                        self(index + 1, self);
                    };
                    const QString error = reply->error() == QNetworkReply::NoError
                                              ? QString()
                                              : reply->errorString();
                    const bool sizeOk = release.assetSize < 0 || *received == release.assetSize;
                    if (!error.isEmpty() || !sizeOk) {
                        failAndNext(sizeOk ? error
                                           : QStringLiteral("下载体积与清单不符"));
                        return;
                    }
                    if (!file->commit()) {
                        failAndNext(QStringLiteral("写入更新文件失败：") + file->errorString());
                        return;
                    }
                    file->deleteLater();
                    const QByteArray digest = hash->result().toHex();
                    delete hash;
                    if (release.assetSha256.compare(QString::fromLatin1(digest),
                                                    Qt::CaseInsensitive) != 0) {
                        QFile::remove(target);
                        failAndNext(QStringLiteral("SHA-256 校验失败"));
                        return;
                    }
                    qInfo().noquote() << QStringLiteral("更新安装包校验通过：%1").arg(target);
                    const QString exeDir = QCoreApplication::applicationDirPath();
                    const bool started = QProcess::startDetached(
                        target, {QStringLiteral("/VERYSILENT"), QStringLiteral("/SUPPRESSMSGBOXES"),
                                 QStringLiteral("/NORESTART"), QStringLiteral("/DIR=") + exeDir});
                    if (!started) {
                        emit checkFailed(QStringLiteral("安装程序启动失败"));
                        return;
                    }
                    emit installReady(target);
                });
    };
    tryMirror(0, tryMirror);
}

}  // namespace pet
