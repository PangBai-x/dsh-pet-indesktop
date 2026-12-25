#pragma once

#include <QList>
#include <QString>
#include <QStringList>
#include <functional>

#include "core/PackRegistry.h"

namespace pet::packinst {

/// 下载字节流回调：给定 url 与续传起点 rangeFrom（0=从头），把响应体写入 out，
/// 返回是否成功；statusOut 回传 HTTP 状态码（206=支持 Range，200=不支持）。
/// 抽象出来便于单测注入假传输，不依赖真实网络。
using Fetcher = std::function<bool(const QString &url, qint64 rangeFrom,
                                   QIODevice *out, int *statusOut, QString *errorOut)>;

/// 进度回调（已收字节 / 总字节）。
using Progress = std::function<void(qint64 received, qint64 total)>;

/// 取消谓词（M4-T84）：返回 true = 调用方已经不要这次结果了（设置页关掉、进程要退出）。
/// 在途请求每 100ms 轮询一次，命中就中止请求、不再换源重试；取消的调用返回失败，
/// error 写 `cancelledText()`，与超时 / 网络失败区分得开。空谓词 = 不取消（行为同此前）。
using Cancel = std::function<bool()>;

/// 取消时的错误文案。
QString cancelledText();

/// 一条已安装角色包（对齐旧版 installed_packs 的 row）。
struct InstalledPack {
    QString id;
    QString name;
    QString folder;       ///< <version>-<variant>-<WxH>
    QString path;         ///< 版本目录绝对路径
    int canvasW = 0;
    int canvasH = 0;
    QString pipeline;
    int clips = 0;
    qint64 bytes = 0;
    QString archive;      ///< install-receipt.json 里的 archive 显示名
    QString packName;     ///< 显示用角色包名
    bool active = false;  ///< active.json 指针指向它
    bool inUse = false;   ///< active 且当前桌宠就是该角色
};

/// 拉清单正文（可信 URL + 1 MiB 上限），多源按序尝试，全灭写 error。
/// `cancel` 命中：在途请求中止、不再换下一个源，返回 false 且 error 为 `cancelledText()`。
bool fetchRegistry(const QStringList &urls, QList<packreg::PackEntry> *out,
                   QString *error = nullptr, const Cancel &cancel = {});

/// 计算文件 SHA-256 小写十六进制。
QString hashFile(const QString &path);

/// 下载一个分件（Range 断点续传 + 字节数/sha256 双重校验 + 多地址重试），
/// 返回已校验的正式文件路径；progress 可为 nullptr；fetcher 为空用 QNetworkAccessManager。
/// `cancel` 命中：在途请求中止、不再重试换地址，返回空串且 error 为 `cancelledText()`；
/// 已收的半成品照旧留在磁盘上，下次续传。
QString downloadPart(const packreg::PackPart &part, const QString &targetDir,
                     const Progress &progress = nullptr, const Fetcher &fetcher = nullptr,
                     QString *error = nullptr, const Cancel &cancel = {});

/// 校验 `.part` 文件字节数与 sha256，通过后原子改名为正式文件。
bool verifyAndCommit(const QString &partialPath, const QString &finalPath,
                     const packreg::PackPart &part, QString *error = nullptr);

/// 逐 clip 帧序拼接摘要（与旧版 frame_digest / build_character_pack::_clip_digest 同口径）：
/// 按文件名排序，逐帧喂入 文件名字节 + '\0' + 文件字节。
QString frameDigest(const QString &clipDir);

/// 解压一个分件到角色目录并合并索引；任一帧校验不过整个分件不落地。
/// 返回是否已安装；失败写 error 且清理暂存、不污染 targetDir。
bool installPart(const QString &archive, const QString &targetDir,
                 bool verify = true, QString *error = nullptr);

/// 启动期崩溃恢复：处理遗留 .__old__ 备份与 .install-staging 暂存。
void recoverInstalls(const QString &targetDir);

/// 扫描 `<root>/<id>/<version>-<variant>-<WxH>/character.json` 的已安装包。
QList<InstalledPack> installedPacks(const QString &root,
                                    const QString &currentCharacter = QString());

/// 该版本目录是否为所在角色的活动包（坏指针一律 false）。
bool isActive(const QString &versionDir);

/// 把已装的一套设为活动包（重启后生效；core 不闭环返回 false）。
bool usePack(const QString &versionDir);

}  // namespace pet::packinst
