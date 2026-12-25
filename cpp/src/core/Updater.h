#pragma once

#include <QElapsedTimer>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class QNetworkReply;

namespace pet {

/// 一条最新发布信息（M4-T10-8，移植自旧 Python `pet/updater.py`）。
struct ReleaseInfo {
    QString tag;           ///< tag_name（如 v0.13.1）
    QString htmlUrl;       ///< Releases 页（归属校验后；CDN 旧清单一律回本仓库页）
    QString notes;         ///< body 摘要（前 200 字）
    QString assetName;     ///< Windows 安装包资产名
    QString assetUrl;      ///< 首选下载地址（https + 本仓库路径才放行）
    QStringList assetUrls; ///< 全部镜像地址（M4-T77：url/urls/mirrors，逐个故障转移）
    qint64 assetSize = -1; ///< <0 = 清单未提供（停止自动安装）
    QString assetSha256;   ///< 空 = 清单未提供（停止自动安装）
    bool hasAsset() const { return !assetUrl.isEmpty(); }
    bool installable() const {
        return hasAsset() && assetSize >= 0 && !assetSha256.isEmpty();
    }
};

/// 自动更新器（M4-T10-8）：GitHub API releases/latest 优先，update.json 静态
/// CDN（jsdelivr 三源）兜底；下载校验（trusted URL + size + SHA-256 齐全才
/// 自动安装，缺任一显式停机不静默）；安装 = 静默 Inno（/DIR=当前 exe 目录）
/// 后退出桌宠。
///
/// 安全口径（与 Python 版一致）：更新资产 URL 只认 `https://github.com/
/// PangBai-x/dsh-pet-indesktop/`；「打开下载页」只认本仓库 html_url——CDN
/// 旧清单里的上游地址一律回本仓库 Releases 页，防止把 fork 换回上游。
class Updater : public QObject {
    Q_OBJECT

public:
    explicit Updater(QObject *parent = nullptr);

    /// 异步检查：结果经 updateChecked（ok=false 时 message 为人话原因）。
    void checkForUpdate();
    bool isChecking() const;
    /// 「打开下载页」：归属校验后的 Releases 页。
    void openDownloadPage() const;
    /// M4-T41：优先打开归属校验过的 `release.htmlUrl`（非本仓库/非法一律回本仓库 Releases 页）。
    void openDownloadPage(const ReleaseInfo &release) const;
    /// 下载校验安装包并静默安装（临时目录 → SHA-256 校验 → Inno /VERYSILENT
    /// /DIR=当前 exe 目录 → installReady；调用方收到后退出桌宠让安装器接管）。
    /// 缺 size/SHA-256 或地址不可信：显式 checkFailed 停机，绝不静默安装。
    /// M4-T41：下载中重复调用直接拒绝；进度经 downloadProgress 回传。
    void downloadAndInstall(const ReleaseInfo &release);
    bool isDownloading() const;

    /// 版本比较：v 前缀剥离、按段转数字逐段比（旧 version_parts 口径）。
    static bool isNewer(const QString &latestTag, const QString &current);
    static bool isTrustedAssetUrl(const QString &url);
    /// 从资产对象归一出镜像候选列表（url / urls / mirrors / browser_download_url）。
    static QStringList parseAssetUrls(const QJsonObject &asset);
    /// M4-T41：发布页归属校验（https + github.com + 本仓库路径）。
    static bool isTrustedPageUrl(const QString &url);

signals:
    void updateChecked(bool ok, bool newer, const QString &message,
                       const pet::ReleaseInfo &info);
    void installReady(const QString &installerPath);
    void checkFailed(const QString &message);
    /// M4-T41：检查开始 / 下载进度（total ≤ 0 表示清单未给体积）。
    void checkStarted();
    void downloadProgress(qint64 received, qint64 total);

private:
    void fetchGithubApi();
    void fetchUpdateJson(int index);
    void finishFromPayload(const class QJsonObject &payload, bool fromStatic);
    QNetworkAccessManager m_nam;
    QList<QString> m_updateJsonUrls;
    int m_updateJsonIndex = 0;
    QPointer<QNetworkReply> m_checkReply;
    QPointer<QNetworkReply> m_downloadReply;
};

}  // namespace pet
