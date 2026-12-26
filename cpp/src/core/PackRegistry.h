#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace pet::packreg {

/// 角色包在线清单契约（移植旧版 `pet/pack_download.py` 与
/// `pet/character_packs_page.py`）：`packs-index.json` 解析、可信 https URL
/// 白名单、清单多源地址、压缩包显示名净化、app_min 版本判定。
inline constexpr int kSchema = 1;
inline constexpr qint64 kMaxPartBytes = 4LL * 1024 * 1024 * 1024;  // 单分件 4 GiB
inline constexpr qint64 kMaxRegistryBytes = 1024 * 1024;           // 清单 1 MiB
inline const QString kEnvRegistry = QStringLiteral("PET_PACK_REGISTRY");

/// 一个可分件下载（`urls` 多镜像按序尝试，最终以 bytes + sha256 双重校验）。
struct PackPart {
    QString name;
    QStringList urls;
    qint64 bytes = 0;
    QString sha256;
    qint64 unpackedBytes = 0;
    QString file;   ///< 清单 file 字段（用户看到的压缩包显示名）
    int clips = 0;

    QString archiveName() const;
};

/// 一套角色包的清单条目（`folderName` = 安装目录名）。
struct PackEntry {
    QString id;
    QString name;
    QString variant;
    QString version;
    int canvasW = 0;
    int canvasH = 0;
    QString pipeline;
    QString format;
    QString appMin;
    QList<PackPart> parts;

    QString folderName() const;
    QStringList labels() const;
};

/// 清单地址列表（按序尝试）；`PET_PACK_REGISTRY` 覆盖时只有一条。
QStringList registryUrls();

/// 角色包安装根目录（旧版 `character_packs_page.characters_root()`）：
/// `PET_PACK_DIR` 环境变量覆盖（测试 / 自建源）→ `<userDataDir>/characters`。
QString charactersRoot(const QString &userDataDir);

/// 可信 https 地址（清单与分件共用同一信任链）：https + 白名单主机，
/// github.com 还要求路径含本仓库。对齐旧版 `updater._trusted_https_url`。
bool isTrustedPackUrl(const QString &url);

/// 把清单里的压缩包名收拾成能落盘、还能给人看的文件名（保留 Unicode，
/// 只清路径分隔符 / Windows 非法字符 / 首尾空格点 / 保留设备名）。
QString packArchiveName(const QString &raw);

/// 解析清单对象；空 `packs` 是合法状态（还没上架）。失败返回 false 并写 error。
bool parseRegistry(const QJsonObject &data, QList<PackEntry> *out, QString *error = nullptr);

/// 把 `packs` 数组摊平成 (pack, part) 便于卡片渲染；顺序保持清单序。
QList<QPair<PackEntry, PackPart>> flattenParts(const QList<PackEntry> &packs);

/// 旧角色 id 归一（shenshen → dafeiyu；未知 id 原样返回）。
QString canonicalCharacterId(const QString &raw);

/// 版本比较：`v` 前缀剥离、按 `.` 拆数字逐段比（旧版 `_version_tuple` 口径）。
QList<int> versionTuple(const QString &text);
bool appSupports(const QString &appMin, const QString &currentVersion);

/// 体积人类可读（MB，保留 1 位小数）。
QString fmtMb(qint64 bytes);

/// 体积（MB，四舍五入到整数；0 显示「—」）——卡片信息 / 按钮用的旧版 `_fmt_mb` 口径。
QString fmtMbRounded(qint64 bytes);

/// 画布 → 用户能读的画质档名（640×360 标清、1280×720 高清，其余 `W×H`）。
QString qualityLabel(int w, int h);

/// 下载 / 安装失败的人话版（旧版 `_friendly_error`：抹掉 URL 与异常细节）。
QString friendlyError(const QString &text);

}  // namespace pet::packreg
