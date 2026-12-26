#include "core/PackZip.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>

#include <cstdint>
#include <cstring>

namespace pet::packzip {

namespace {

constexpr quint32 kLocalHeaderSig = 0x04034b50;
constexpr quint32 kCentralHeaderSig = 0x02014b50;
constexpr quint32 kEocdSig = 0x06054b50;
constexpr quint32 kZip64EocdSig = 0x06064b50;
const QSet<QString> kAllowedSuffixes = {QStringLiteral(".webp"), QStringLiteral(".json")};
const QSet<QString> kWinReserved = {
    QStringLiteral("con"), QStringLiteral("prn"), QStringLiteral("aux"), QStringLiteral("nul"),
    QStringLiteral("com1"), QStringLiteral("com2"), QStringLiteral("com3"), QStringLiteral("com4"),
    QStringLiteral("com5"), QStringLiteral("com6"), QStringLiteral("com7"), QStringLiteral("com8"),
    QStringLiteral("com9"), QStringLiteral("lpt1"), QStringLiteral("lpt2"), QStringLiteral("lpt3"),
    QStringLiteral("lpt4"), QStringLiteral("lpt5"), QStringLiteral("lpt6"), QStringLiteral("lpt7"),
    QStringLiteral("lpt8"), QStringLiteral("lpt9"),
};

quint32 readU32(const QByteArray &b, int offset) {
    return static_cast<quint32>(static_cast<unsigned char>(b.at(offset)))
         | (static_cast<quint32>(static_cast<unsigned char>(b.at(offset + 1))) << 8)
         | (static_cast<quint32>(static_cast<unsigned char>(b.at(offset + 2))) << 16)
         | (static_cast<quint32>(static_cast<unsigned char>(b.at(offset + 3))) << 24);
}

quint16 readU16(const QByteArray &b, int offset) {
    return static_cast<quint16>(static_cast<unsigned char>(b.at(offset)))
         | (static_cast<quint16>(static_cast<unsigned char>(b.at(offset + 1))) << 8);
}

quint64 readU64(const QByteArray &b, int offset) {
    quint64 lo = readU32(b, offset);
    quint64 hi = readU32(b, offset + 4);
    return lo | (hi << 32);
}

const quint32 *crcTable() {
    static quint32 tbl[256];
    static bool built = false;
    if (!built) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xedb88320u ^ (c >> 1)) : (c >> 1);
            tbl[i] = c;
        }
        built = true;
    }
    return tbl;
}

struct CentralEntry {
    QString name;
    quint16 method = 0;
    quint32 crc = 0;
    quint64 compressedSize = 0;
    quint64 uncompressedSize = 0;
    quint32 externalAttr = 0;
    quint64 localOffset = 0;
};

bool parseCentralDirectory(const QByteArray &data, QList<CentralEntry> *out, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    // 从末尾回扫 EOCD（注释最长 65535 字节）。
    const int minEocd = 22;
    if (data.size() < minEocd)
        return fail(QStringLiteral("zip 文件过小"));
    int eocd = -1;
    const int maxBack = qMin(data.size(), minEocd + 65535);
    for (int p = data.size() - minEocd; p >= data.size() - maxBack; --p) {
        if (readU32(data, p) == kEocdSig) {
            const quint16 commentLen = readU16(data, p + 20);
            if (p + 22 + commentLen == data.size()) {
                eocd = p;
                break;
            }
        }
    }
    if (eocd < 0)
        return fail(QStringLiteral("找不到 zip 中央目录结尾（EOCD）"));

    quint64 cdSize = readU32(data, eocd + 12);
    quint64 cdOffset = readU32(data, eocd + 16);
    const quint16 diskNo = readU16(data, eocd + 4);
    const quint16 cdDiskNo = readU16(data, eocd + 6);
    if (cdOffset == 0xffffffffu || cdSize == 0xffffffffu || diskNo != 0 || cdDiskNo != 0) {
        // ZIP64：从 EOCD 前找 ZIP64 EOCD locator（20 字节）与 ZIP64 EOCD（56 字节）。
        const int locator = eocd - 20;
        if (locator < 0 || readU32(data, locator) != 0x07064b50u)
            return fail(QStringLiteral("不支持 ZIP64 / 多盘 zip 角色包"));
        const quint64 z64Offset = readU64(data, locator + 8);
        if (z64Offset > static_cast<quint64>(data.size()) || z64Offset + 56 > static_cast<quint64>(data.size())
            || readU32(data, static_cast<int>(z64Offset)) != kZip64EocdSig)
            return fail(QStringLiteral("ZIP64 中央目录无效"));
        cdSize = readU64(data, static_cast<int>(z64Offset) + 40);
        cdOffset = readU64(data, static_cast<int>(z64Offset) + 48);
    }
    if (cdOffset + cdSize > static_cast<quint64>(data.size()))
        return fail(QStringLiteral("zip 中央目录越界"));

    const int cdStart = static_cast<int>(cdOffset);
    const int cdEnd = static_cast<int>(cdOffset + cdSize);
    int p = cdStart;
    while (p < cdEnd) {
        if (p + 46 > cdEnd || readU32(data, p) != kCentralHeaderSig)
            return fail(QStringLiteral("zip 中央目录条目损坏"));
        CentralEntry entry;
        entry.method = readU16(data, p + 10);
        entry.crc = readU32(data, p + 16);
        entry.compressedSize = readU32(data, p + 20);
        entry.uncompressedSize = readU32(data, p + 24);
        const quint16 nameLen = readU16(data, p + 28);
        const quint16 extraLen = readU16(data, p + 30);
        const quint16 commentLen = readU16(data, p + 32);
        entry.externalAttr = readU32(data, p + 38);
        entry.localOffset = readU32(data, p + 42);
        if (p + 46 + nameLen + extraLen + commentLen > cdEnd)
            return fail(QStringLiteral("zip 中央目录条目越界"));
        entry.name = QString::fromUtf8(data.constData() + p + 46, nameLen);
        // ZIP64 条目额外字段（0x0001）。
        if (entry.uncompressedSize == 0xffffffffu || entry.compressedSize == 0xffffffffu
            || entry.localOffset == 0xffffffffu) {
            int e = p + 46 + nameLen;
            const int eEnd = e + extraLen;
            while (e + 4 <= eEnd) {
                const quint16 id = readU16(data, e);
                const quint16 sz = readU16(data, e + 2);
                if (e + 4 + sz > eEnd) break;
                if (id == 1) {
                    int q = e + 4;
                    if (entry.uncompressedSize == 0xffffffffu && q + 8 <= e + 4 + sz) {
                        entry.uncompressedSize = readU64(data, q);
                        q += 8;
                    }
                    if (entry.compressedSize == 0xffffffffu && q + 8 <= e + 4 + sz) {
                        entry.compressedSize = readU64(data, q);
                        q += 8;
                    }
                    if (entry.localOffset == 0xffffffffu && q + 8 <= e + 4 + sz)
                        entry.localOffset = readU64(data, q);
                }
                e += 4 + sz;
            }
        }
        out->append(entry);
        p += 46 + nameLen + extraLen + commentLen;
    }
    return true;
}

bool validateEntries(const QList<CentralEntry> &entries, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    if (entries.size() > kMaxUnpackFiles)
        return fail(QStringLiteral("分件文件数超限（> %1）").arg(kMaxUnpackFiles));
    qint64 total = 0;
    QSet<QString> seen;
    QHash<QString, QString> seenDirs;
    for (const CentralEntry &entry : entries) {
        const QString &name = entry.name;
        const QString check = name.endsWith(QLatin1Char('/'))
                                  ? name.chopped(1)
                                  : name;
        if (check.startsWith(QLatin1Char('/')))
            return fail(QStringLiteral("分件含绝对路径：%1").arg(name));
        if (check.size() >= 2 && check.at(1) == QLatin1Char(':')
            && check.at(0).isLetter())
            return fail(QStringLiteral("分件含盘符：%1").arg(name));
        const QStringList comps = check.split(QLatin1Char('/'));
        for (const QString &comp : comps) {
            if (comp.isEmpty() || comp == QLatin1String(".") || comp == QLatin1String(".."))
                return fail(QStringLiteral("分件含非法路径组件：%1").arg(name));
            if (comp.contains(QLatin1Char('\\')) || comp.contains(QLatin1Char(':')))
                return fail(QStringLiteral("分件含反斜杠/ADS 冒号：%1").arg(name));
            QString trimmed = comp;
            while (trimmed.endsWith(QLatin1Char(' ')) || trimmed.endsWith(QLatin1Char('.')))
                trimmed.chop(1);
            if (trimmed != comp)
                return fail(QStringLiteral("分件含尾点/尾空格路径：%1").arg(name));
            for (const QChar ch : comp) {
                if (ch.unicode() < 32)
                    return fail(QStringLiteral("分件路径含控制字符：%1").arg(name));
            }
            const int dot = comp.indexOf(QLatin1Char('.'));
            const QString stem = dot < 0 ? comp : comp.left(dot);
            if (kWinReserved.contains(stem.toLower()))
                return fail(QStringLiteral("分件含 Windows 保留名：%1").arg(name));
        }
        for (int i = 1; i < comps.size(); ++i) {
            const QString prefix = comps.mid(0, i).join(QLatin1Char('/'));
            const QString lower = prefix.toLower();
            const QString first = seenDirs.value(lower);
            if (!first.isEmpty() && first != prefix)
                return fail(QStringLiteral("分件含目录大小写冲突：%1").arg(name));
            seenDirs.insert(lower, prefix);
        }
        if (name.endsWith(QLatin1Char('/')))
            continue;  // 目录项不占预算
        if (entry.method != 0 && entry.method != 8)
            return fail(QStringLiteral("分件含不支持的压缩方式（仅 STORED/DEFLATE）：%1").arg(name));
        if ((entry.externalAttr >> 16) & 0xf000) {
            const quint32 mode = (entry.externalAttr >> 16) & 0xf000;
            if (mode == 0xa000u)
                return fail(QStringLiteral("分件含符号链接：%1").arg(name));
        }
        total += static_cast<qint64>(entry.uncompressedSize);
        if (entry.uncompressedSize > static_cast<quint64>(kMaxMemberBytes))
            return fail(QStringLiteral("分件含超大单文件：%1").arg(name));
        if (total > kMaxUnpackBytes)
            return fail(QStringLiteral("分件解包总字节超限"));
        const QString lower = name.toLower();
        if (seen.contains(lower))
            return fail(QStringLiteral("分件含重复条目：%1").arg(name));
        seen.insert(lower);
        const int dot = name.lastIndexOf(QLatin1Char('.'));
        if (dot < 0 || !kAllowedSuffixes.contains(name.mid(dot).toLower()))
            return fail(QStringLiteral("分件含不允许的文件类型：%1").arg(name));
    }
    return true;
}

}  // namespace

quint32 crc32(const char *data, qint64 length) {
    const quint32 *tbl = crcTable();
    quint32 c = 0xffffffffu;
    for (qint64 i = 0; i < length; ++i)
        c = tbl[(c ^ static_cast<unsigned char>(data[i])) & 0xff] ^ (c >> 8);
    return c ^ 0xffffffffu;
}

/// 解出并校验单个成员（STORED / DEFLATE）。Qt 自带 zlib 的 qUncompress 需要
/// 4 字节大端未压缩长度前缀，ZIP deflate 是裸流，因此补前缀后调用。
bool decodeMemberPayload(quint16 method, const QByteArray &raw, quint64 expectedSize,
                         quint32 expectedCrc, const QString &name, QByteArray *out,
                         QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    if (expectedSize > static_cast<quint64>(kMaxMemberBytes))
        return fail(QStringLiteral("zip 条目解压后超限：%1").arg(name));
    QByteArray payload;
    if (method == 0) {
        payload = raw;
    } else if (method == 8) {
        QByteArray wrapped;
        wrapped.reserve(raw.size() + 4);
        wrapped.append(static_cast<char>((expectedSize >> 24) & 0xff));
        wrapped.append(static_cast<char>((expectedSize >> 16) & 0xff));
        wrapped.append(static_cast<char>((expectedSize >> 8) & 0xff));
        wrapped.append(static_cast<char>(expectedSize & 0xff));
        wrapped.append(raw);
        payload = qUncompress(wrapped);
    } else {
        return fail(QStringLiteral("zip 成员压缩方式不支持（仅 STORED/DEFLATE）：%1").arg(name));
    }
    if (static_cast<quint64>(payload.size()) != expectedSize
        || crc32(payload.constData(), payload.size()) != expectedCrc)
        return fail(QStringLiteral("zip 条目 CRC32/长度校验失败：%1").arg(name));
    if (out)
        *out = payload;
    return true;
}

bool inspectZip(const QString &archivePath, QList<ZipEntry> *out, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    QFile file(archivePath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("读不开 zip：%1").arg(file.errorString()));
    const QByteArray data = file.readAll();
    QList<CentralEntry> entries;
    if (!parseCentralDirectory(data, &entries, error))
        return false;
    if (!validateEntries(entries, error))
        return false;
    if (out) {
        out->clear();
        for (const CentralEntry &e : entries) {
            if (e.name.endsWith(QLatin1Char('/')))
                continue;
            ZipEntry item;
            item.name = e.name;
            item.size = static_cast<qint64>(e.uncompressedSize);
            item.crc32 = e.crc;
            out->append(item);
        }
    }
    return true;
}

bool unpackZipStored(const QString &archivePath, const QString &destDir, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    QFile file(archivePath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("读不开 zip：%1").arg(file.errorString()));
    const QByteArray data = file.readAll();
    QList<CentralEntry> entries;
    if (!parseCentralDirectory(data, &entries, error))
        return false;
    if (!validateEntries(entries, error))
        return false;
    const QDir dest(destDir);
    for (const CentralEntry &entry : entries) {
        if (entry.name.endsWith(QLatin1Char('/')))
            continue;
        const quint64 lh = entry.localOffset;
        if (lh + 30 > static_cast<quint64>(data.size())
            || readU32(data, static_cast<int>(lh)) != kLocalHeaderSig)
            return fail(QStringLiteral("zip 本地头损坏：%1").arg(entry.name));
        const quint16 nameLen = readU16(data, static_cast<int>(lh) + 26);
        const quint16 extraLen = readU16(data, static_cast<int>(lh) + 28);
        const qint64 bodyStart = static_cast<qint64>(lh) + 30 + nameLen + extraLen;
        const qint64 bodySize = static_cast<qint64>(entry.compressedSize);
        if (bodyStart < 0 || bodySize < 0 || bodyStart + bodySize > data.size())
            return fail(QStringLiteral("zip 条目数据越界：%1").arg(entry.name));
        const QByteArray payload = data.mid(bodyStart, bodySize);
        QByteArray decoded;
        if (!decodeMemberPayload(entry.method, payload, entry.uncompressedSize,
                                 entry.crc, entry.name, &decoded, error))
            return false;
        const QString outPath = dest.filePath(entry.name);
        const QFileInfo outInfo(outPath);
        if (!QDir().mkpath(outInfo.absolutePath()))
            return fail(QStringLiteral("创建目录失败：%1").arg(outInfo.absolutePath()));
        QFile out(outPath);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || out.write(decoded) != decoded.size())
            return fail(QStringLiteral("写出 zip 条目失败：%1").arg(entry.name));
        out.close();
    }
    return true;
}

bool readZipMember(const QString &archivePath, const QString &memberName, QByteArray *out,
                   QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    QFile file(archivePath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("读不开 zip：%1").arg(file.errorString()));
    const QByteArray data = file.readAll();
    QList<CentralEntry> entries;
    if (!parseCentralDirectory(data, &entries, error))
        return false;
    for (const CentralEntry &entry : entries) {
        if (entry.name != memberName)
            continue;
        if (entry.method != 0 && entry.method != 8)
            return fail(QStringLiteral("zip 成员压缩方式不支持（仅 STORED/DEFLATE）：%1").arg(memberName));
        const quint64 lh = entry.localOffset;
        if (lh + 30 > static_cast<quint64>(data.size())
            || readU32(data, static_cast<int>(lh)) != kLocalHeaderSig)
            return fail(QStringLiteral("zip 本地头损坏：%1").arg(memberName));
        const quint16 nameLen = readU16(data, static_cast<int>(lh) + 26);
        const quint16 extraLen = readU16(data, static_cast<int>(lh) + 28);
        const qint64 bodyStart = static_cast<qint64>(lh) + 30 + nameLen + extraLen;
        const qint64 bodySize = static_cast<qint64>(entry.compressedSize);
        if (bodyStart < 0 || bodySize < 0 || bodyStart + bodySize > data.size())
            return fail(QStringLiteral("zip 条目数据越界：%1").arg(memberName));
        const QByteArray payload = data.mid(static_cast<int>(bodyStart), static_cast<int>(bodySize));
        return decodeMemberPayload(entry.method, payload, entry.uncompressedSize,
                                   entry.crc, memberName, out, error);
    }
    return fail(QStringLiteral("zip 里没有 %1").arg(memberName));
}

}  // namespace pet::packzip
