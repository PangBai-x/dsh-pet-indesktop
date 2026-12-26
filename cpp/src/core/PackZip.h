#pragma once

#include <QByteArray>
#include <QList>
#include <QString>

namespace pet::packzip {

inline constexpr int kMaxUnpackFiles = 200000;
inline constexpr qint64 kMaxUnpackBytes = 8LL * 1024 * 1024 * 1024;  // 8 GiB
inline constexpr qint64 kMaxMemberBytes = 64LL * 1024 * 1024;        // 单文件 64 MiB

struct ZipEntry {
    QString name;     ///< 原始条目名（POSIX / 分隔）
    qint64 size = 0;  ///< 解压后字节数
    quint32 crc32 = 0;
};

/// ZIP_STORED / ZIP_DEFLATED 结构 + 安全校验（解包前第一道防线）：
/// 文件数/总字节/单文件上限、路径组件逐个校验（绝对路径 / 盘符 / 上跳 /
/// 反斜杠 / ADS 冒号 / 尾点尾空格 / 控制字符 / Windows 保留名）、目录大小写
/// 折叠冲突、大小写折叠重名、后缀白名单 .webp/.json、符号链接拒绝、
/// 仅允许 method 0（STORED）或 8（DEFLATE，本地 zip 安装兼容标准压缩工具）。
bool inspectZip(const QString &archivePath, QList<ZipEntry> *out, QString *error = nullptr);

/// 校验并解包到 `destDir`（`destDir` 须已存在且为空）。全部逐条写盘，
/// 任一校验或 CRC32 不符则返回 false（调用方清理 staging，不落地）。
bool unpackZipStored(const QString &archivePath, const QString &destDir,
                     QString *error = nullptr);

/// 读 zip 内单个成员（STORED / DEFLATE；本地包身份识别读 `part.json` 用）：
/// 校验本地头、长度与 CRC32；成员不存在 / 压缩方式不支持 / 损坏返回 false 并写 error。
bool readZipMember(const QString &archivePath, const QString &memberName, QByteArray *out,
                   QString *error = nullptr);

/// 标准 CRC32（IEEE 802.3），供打包/校验共用。
quint32 crc32(const char *data, qint64 length);

}  // namespace pet::packzip
