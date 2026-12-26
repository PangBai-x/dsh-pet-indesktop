#include "core/PackRegistry.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <set>

#include <QtMath>

#include "core/Updater.h"

namespace pet::packreg {

namespace {

const QString kUpdateRepo = QStringLiteral("PangBai-x/dsh-pet-indesktop");
const QStringList kTrustedHosts = {
    QStringLiteral("github.com"),
    QStringLiteral("objects.githubusercontent.com"),
    QStringLiteral("github-releases.githubusercontent.com"),
    QStringLiteral("release-assets.githubusercontent.com"),
    QStringLiteral("cdn.jsdelivr.net"),
    QStringLiteral("fastly.jsdelivr.net"),
    QStringLiteral("gcore.jsdelivr.net"),
    QStringLiteral("gh-proxy.com"),
    QStringLiteral("mirror.ghproxy.com"),
};
const QRegularExpression kShaRe(QStringLiteral("^[0-9a-f]{64}$"));
const QRegularExpression kIllegalNameChars(QStringLiteral("[<>:\"/\\\\|?*\\x00-\\x1f]"));
const QSet<QString> kReservedNames = {
    QStringLiteral("CON"), QStringLiteral("PRN"), QStringLiteral("AUX"), QStringLiteral("NUL"),
    QStringLiteral("COM1"), QStringLiteral("COM2"), QStringLiteral("COM3"), QStringLiteral("COM4"),
    QStringLiteral("COM5"), QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
    QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"), QStringLiteral("LPT3"),
    QStringLiteral("LPT4"), QStringLiteral("LPT5"), QStringLiteral("LPT6"), QStringLiteral("LPT7"),
    QStringLiteral("LPT8"), QStringLiteral("LPT9"),
};
const QHash<QString, QString> kLegacyIds = {{QStringLiteral("shenshen"), QStringLiteral("dafeiyu")}};

bool asInt(const QJsonValue &v, qint64 *out, const QString &field, QString *error) {
    if (!v.isDouble() || v.toVariant().typeId() == QMetaType::Bool) {
        if (error) *error = QStringLiteral("%1 必须是整数").arg(field);
        return false;
    }
    const double d = v.toDouble();
    if (!std::isfinite(d) || d < -9e15 || d > 9e15 || std::floor(d) != d) {
        if (error) *error = QStringLiteral("%1 必须是整数").arg(field);
        return false;
    }
    *out = static_cast<qint64>(d);
    return true;
}

bool asStr(const QJsonValue &v, QString *out, const QString &field, QString *error) {
    if (!v.isString() || v.toString().trimmed().isEmpty()) {
        if (error) *error = QStringLiteral("%1 必须是非空字符串").arg(field);
        return false;
    }
    *out = v.toString().trimmed();
    return true;
}

/// 单路径组件校验（id/variant/version 会直接拼进安装路径）。
bool safeComponent(const QString &value, const QString &field, QString *error) {
    if (value.isEmpty() || value == QLatin1String(".") || value == QLatin1String("..")) {
        if (error) *error = QStringLiteral("%1 不能为空或点号").arg(field);
        return false;
    }
    if (value.contains(QLatin1Char('/')) || value.contains(QLatin1Char('\\'))
        || value.contains(QLatin1Char(':')) || value.startsWith(QStringLiteral(".."))) {
        if (error) *error = QStringLiteral("%1 必须是单个路径组件").arg(field);
        return false;
    }
    for (const QChar ch : value) {
        if (ch.unicode() < 32) {
            if (error) *error = QStringLiteral("%1 含控制字符").arg(field);
            return false;
        }
    }
    return true;
}

}  // namespace

QStringList registryUrls() {
    const QString override = QString::fromUtf8(qgetenv(kEnvRegistry.toUtf8().constData())).trimmed();
    if (!override.isEmpty())
        return {override};
    return {
        QStringLiteral("https://cdn.jsdelivr.net/gh/%1@main/packs-index.json").arg(kUpdateRepo),
        QStringLiteral("https://fastly.jsdelivr.net/gh/%1@main/packs-index.json").arg(kUpdateRepo),
        QStringLiteral("https://gcore.jsdelivr.net/gh/%1@main/packs-index.json").arg(kUpdateRepo),
        QStringLiteral("https://github.com/%1/releases/download/assets-v1/packs-index.json")
            .arg(kUpdateRepo),
    };
}

QString charactersRoot(const QString &userDataDir) {
    const QString override = QString::fromUtf8(qgetenv("PET_PACK_DIR")).trimmed();
    if (!override.isEmpty())
        return override;
    return QDir(userDataDir).filePath(QStringLiteral("characters"));
}

bool isTrustedPackUrl(const QString &url) {
    const QUrl parsed(url);
    if (parsed.scheme() != QLatin1String("https") || parsed.host().isEmpty())
        return false;
    const QString host = parsed.host().toLower();
    if (host.endsWith(QLatin1Char('.')))
        return false;
    if (!kTrustedHosts.contains(host))
        return false;
    if (host == QLatin1String("github.com")) {
        const QString path = parsed.path().toLower();
        const QString prefix = QStringLiteral("/%1/").arg(kUpdateRepo.toLower());
        return path.startsWith(prefix) || path == QStringLiteral("/%1").arg(kUpdateRepo.toLower());
    }
    return true;
}

QString packArchiveName(const QString &raw) {
    QString text = raw.trimmed();
    const int slash = std::max(text.lastIndexOf(QLatin1Char('/')),
                               text.lastIndexOf(QLatin1Char('\\')));
    if (slash >= 0)
        text = text.mid(slash + 1);
    text.replace(kIllegalNameChars, QStringLiteral("_"));
    const int dot = text.lastIndexOf(QLatin1Char('.'));
    QString stem = dot >= 0 ? text.left(dot) : text;
    QString ext = dot >= 0 ? text.mid(dot + 1) : QString();
    stem = stem.trimmed();
    while (stem.endsWith(QLatin1Char(' ')) || stem.endsWith(QLatin1Char('.')))
        stem.chop(1);
    while (ext.endsWith(QLatin1Char(' ')) || ext.endsWith(QLatin1Char('.')))
        ext.chop(1);
    if (kReservedNames.contains(stem.toUpper()))
        stem.prepend(QLatin1Char('_'));
    const QString name = ext.isEmpty() ? stem : stem + QLatin1Char('.') + ext;
    return name.isEmpty() ? QStringLiteral("pack.zip") : name;
}

QString PackPart::archiveName() const {
    if (!file.isEmpty())
        return packArchiveName(file);
    const QString raw = name.toLower().endsWith(QLatin1String(".zip"))
                            ? name
                            : name + QStringLiteral(".zip");
    return packArchiveName(raw);
}

QString PackEntry::folderName() const {
    return QStringLiteral("%1-%2-%3x%4").arg(version, variant)
        .arg(canvasW).arg(canvasH);
}

QStringList PackEntry::labels() const {
    QStringList out;
    for (const PackPart &part : parts)
        out.append(part.name);
    return out;
}

QString canonicalCharacterId(const QString &raw) {
    const QString cid = raw.trimmed();
    return kLegacyIds.value(cid, cid);
}

QList<int> versionTuple(const QString &text) {
    QList<int> nums;
    QString body = text.trimmed();
    if (body.startsWith(QLatin1Char('v')) || body.startsWith(QLatin1Char('V')))
        body.remove(0, 1);
    for (const QString &piece : body.split(QLatin1Char('.'))) {
        bool ok = false;
        const int n = piece.toInt(&ok);
        nums.append(ok ? n : 0);
    }
    return nums;
}

bool appSupports(const QString &appMin, const QString &currentVersion) {
    const QList<int> have = versionTuple(currentVersion);
    const QList<int> want = versionTuple(appMin.isEmpty() ? QStringLiteral("0") : appMin);
    const int n = std::max(have.size(), want.size());
    for (int i = 0; i < n; ++i) {
        const int a = i < have.size() ? have.at(i) : 0;
        const int b = i < want.size() ? want.at(i) : 0;
        if (a != b)
            return a > b;
    }
    return true;
}

QString fmtMb(qint64 bytes) {
    return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

QString fmtMbRounded(qint64 bytes) {
    if (bytes <= 0)
        return QStringLiteral("—");
    return QStringLiteral("%1 MB").arg(qRound64(bytes / (1024.0 * 1024.0)));
}

QString qualityLabel(int w, int h) {
    if (w == 640 && h == 360)
        return QStringLiteral("标清");
    if (w == 1280 && h == 720)
        return QStringLiteral("高清");
    return QStringLiteral("%1×%2").arg(w).arg(h);
}

QString friendlyError(const QString &text) {
    if (text.contains(QStringLiteral("磁盘空间不足")))
        return text;
    if (text.contains(QStringLiteral("另一个下载")) || text.contains(QStringLiteral("另一个安装")))
        return QStringLiteral("另一个下载任务正在进行，请稍候");
    if (text.contains(QStringLiteral("未完成的安装事务")))
        return QStringLiteral("上次安装未收尾，请重启应用后重试");
    if (text.contains(QStringLiteral("sha256 不符")) || text.contains(QStringLiteral("校验失败")))
        return QStringLiteral("下载内容校验失败，请重试");
    if (text.contains(QStringLiteral("字节数不符"))
        || text.contains(QStringLiteral("没有可用的下载地址"))
        || text.toLower().contains(QStringLiteral("urlopen")))
        return QStringLiteral("网络连接多次中断（已保留断点），请重试");
    static const QRegularExpression urlRe(QStringLiteral("https?://\\S+"));
    QString out = text;
    out.replace(urlRe, QStringLiteral("下载源"));
    return out.left(80);
}

bool parseRegistry(const QJsonObject &data, QList<PackEntry> *out, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    if (!out)
        return fail(QStringLiteral("输出列表为空"));
    out->clear();
    qint64 schema = 0;
    if (!asInt(data.value(QStringLiteral("schema")), &schema, QStringLiteral("schema"), error)
        || schema != kSchema)
        return fail(QStringLiteral("不支持的清单 schema（本版支持 %1）").arg(kSchema));
    const QJsonValue rawPacks = data.value(QStringLiteral("packs"));
    if (!rawPacks.isArray())
        return fail(QStringLiteral("packs 必须是数组"));
    const QJsonArray packsArr = rawPacks.toArray();
    if (packsArr.isEmpty())
        return true;  // 合法状态：还没上架任何素材包。

    QSet<QString> seen;
    for (int i = 0; i < packsArr.size(); ++i) {
        const QString pf = QStringLiteral("packs[%1]").arg(i);
        const QJsonObject raw = packsArr.at(i).toObject();
        if (raw.isEmpty())
            return fail(pf + QStringLiteral(" 必须是对象"));
        const QJsonValue canvasVal = raw.value(QStringLiteral("canvas"));
        const QJsonArray canvas = canvasVal.isArray() ? canvasVal.toArray()
                                                      : raw.value(QStringLiteral("resolution")).toArray();
        qint64 cw = 0, ch = 0;
        if (canvas.size() != 2
            || !asInt(canvas.at(0), &cw, pf + QStringLiteral(".canvas[0]"), error)
            || !asInt(canvas.at(1), &ch, pf + QStringLiteral(".canvas[1]"), error)
            || cw <= 0 || ch <= 0 || cw > 100000 || ch > 100000)
            return fail(pf + QStringLiteral(".canvas 必须是两个正整数"));

        const QJsonValue rawParts = raw.value(QStringLiteral("parts"));
        if (!rawParts.isArray() || rawParts.toArray().isEmpty())
            return fail(pf + QStringLiteral(".parts 必须是非空数组"));
        QList<PackPart> parts;
        for (int j = 0; j < rawParts.toArray().size(); ++j) {
            const QString rf = QStringLiteral("%1.parts[%2]").arg(pf).arg(j);
            const QJsonObject rp = rawParts.toArray().at(j).toObject();
            if (rp.isEmpty())
                return fail(rf + QStringLiteral(" 必须是对象"));
            QJsonValue urlsVal = rp.value(QStringLiteral("urls"));
            if (!urlsVal.isArray()) {
                const QString single = rp.value(QStringLiteral("url")).toString().trimmed();
                urlsVal = single.isEmpty() ? QJsonValue() : QJsonValue(single);
            }
            QStringList urls;
            if (urlsVal.isArray()) {
                for (const QJsonValue &u : urlsVal.toArray()) {
                    QString text;
                    if (!asStr(u, &text, rf + QStringLiteral(".urls[]"), error))
                        return false;
                    urls.append(text);
                }
            } else if (urlsVal.isString()) {
                urls.append(urlsVal.toString().trimmed());
            }
            if (urls.isEmpty())
                return fail(rf + QStringLiteral(" 缺少 url"));
            for (const QString &u : urls) {
                if (!isTrustedPackUrl(u))
                    return fail(rf + QStringLiteral(" 含不受信任的地址：%1").arg(u));
            }
            qint64 size = 0;
            if (!asInt(rp.value(QStringLiteral("bytes")), &size, rf + QStringLiteral(".bytes"), error)
                || size <= 0 || size > kMaxPartBytes)
                return fail(rf + QStringLiteral(".bytes 越界"));
            QString sha;
            if (!asStr(rp.value(QStringLiteral("sha256")), &sha, rf + QStringLiteral(".sha256"), error))
                return false;
            sha = sha.toLower();
            if (!kShaRe.match(sha).hasMatch())
                return fail(rf + QStringLiteral(".sha256 非法"));
            qint64 unpacked = 0;
            if (!rp.value(QStringLiteral("unpacked_bytes")).isUndefined()) {
                if (!asInt(rp.value(QStringLiteral("unpacked_bytes")), &unpacked,
                           rf + QStringLiteral(".unpacked_bytes"), error)
                    || unpacked < 0)
                    return fail(rf + QStringLiteral(".unpacked_bytes 越界"));
            }
            qint64 clips = 0;
            if (!rp.value(QStringLiteral("clips")).isUndefined()) {
                if (!asInt(rp.value(QStringLiteral("clips")), &clips,
                           rf + QStringLiteral(".clips"), error)
                    || clips < 0)
                    return fail(rf + QStringLiteral(".clips 越界"));
            }
            const QString file = rp.value(QStringLiteral("file")).toString().trimmed();
            if (!file.isEmpty()) {
                const QString normalized = QString(file).replace(QLatin1Char('\\'), QLatin1Char('/'));
                if (QFileInfo(normalized).fileName() != normalized)
                    return fail(rf + QStringLiteral(".file 只能是文件名（不含路径）"));
            }
            QString partName;
            if (!asStr(rp.value(QStringLiteral("name")), &partName, rf + QStringLiteral(".name"), error))
                return false;
            PackPart part;
            part.name = partName;
            part.urls = urls;
            part.bytes = size;
            part.sha256 = sha;
            part.unpackedBytes = unpacked;
            part.file = file;
            part.clips = static_cast<int>(clips);
            parts.append(part);
        }

        QString id, variant, version;
        if (!asStr(raw.value(QStringLiteral("id")), &id, pf + QStringLiteral(".id"), error))
            return false;
        id = canonicalCharacterId(id);
        if (!safeComponent(id, pf + QStringLiteral(".id"), error))
            return false;
        variant = raw.value(QStringLiteral("variant")).toString().trimmed();
        if (variant.isEmpty()) variant = QStringLiteral("base");
        if (!safeComponent(variant, pf + QStringLiteral(".variant"), error))
            return false;
        if (!asStr(raw.value(QStringLiteral("version")), &version, pf + QStringLiteral(".version"), error))
            return false;
        if (!safeComponent(version, pf + QStringLiteral(".version"), error))
            return false;
        const QString key = QStringLiteral("%1|%2|%3|%4x%5")
                                .arg(id, variant, version).arg(cw).arg(ch);
        if (seen.contains(key))
            return fail(QStringLiteral("注册表里重复的包：%1").arg(key));
        seen.insert(key);

        QString name = raw.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty()) name = id;
        name = canonicalCharacterId(name);
        QString pipeline, format;
        if (!asStr(raw.value(QStringLiteral("pipeline")), &pipeline, pf + QStringLiteral(".pipeline"), error))
            return false;
        if (!asStr(raw.value(QStringLiteral("format")), &format, pf + QStringLiteral(".format"), error))
            return false;
        const QString appMin = raw.value(QStringLiteral("app_min")).toString().trimmed();

        PackEntry entry;
        entry.id = id;
        entry.name = name;
        entry.variant = variant;
        entry.version = version;
        entry.canvasW = static_cast<int>(cw);
        entry.canvasH = static_cast<int>(ch);
        entry.pipeline = pipeline;
        entry.format = format;
        entry.appMin = appMin.isEmpty() ? QStringLiteral("0") : appMin;
        entry.parts = parts;
        out->append(entry);
    }
    return true;
}

QList<QPair<PackEntry, PackPart>> flattenParts(const QList<PackEntry> &packs) {
    QList<QPair<PackEntry, PackPart>> out;
    for (const PackEntry &pack : packs) {
        for (const PackPart &part : pack.parts)
            out.append({pack, part});
    }
    return out;
}

}  // namespace pet::packreg
