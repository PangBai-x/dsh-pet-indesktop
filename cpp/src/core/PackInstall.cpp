#include "core/PackInstall.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStorageInfo>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cmath>
#include <memory>

#include "core/CharacterPack.h"
#include "core/PackLock.h"
#include "core/PackZip.h"
#include "core/Logging.h"

namespace pet::packinst {

QString cancelledText() {
    return QStringLiteral("已取消");
}

namespace {

const QString kPartSuffix = QStringLiteral(".part");
const QString kOldSuffix = QStringLiteral(".__old__");
const QString kStagePrefix = QStringLiteral(".install-");
const QString kReceiptName = QStringLiteral("install-receipt.json");
const QString kPartJson = QStringLiteral("part.json");
const QString kUserAgent = QStringLiteral("dsh-pet-pack/1");
constexpr int kTransientRetries = 10;
constexpr int kFetchTimeoutMs = 30000;
constexpr int kRegistryTimeoutMs = 20000;
constexpr int kCancelPollMs = 100;  ///< 在途请求多久看一眼取消谓词
const QRegularExpression kShaRe(QStringLiteral("^[0-9a-f]{64}$"));
const QRegularExpression kPartNameRe(QStringLiteral("^[A-Za-z0-9_-]{1,32}$"));

bool fetchOne(QNetworkAccessManager &nam, const QString &url, qint64 rangeFrom,
              QIODevice *out, int *statusOut, QString *errorOut, int timeoutMs,
              const Cancel &cancel = {}) {
    if (cancel && cancel()) {  // 进门就取消：连请求都不发
        if (errorOut) *errorOut = cancelledText();
        return false;
    }
    QNetworkRequest req{url};
    req.setHeader(QNetworkRequest::UserAgentHeader, kUserAgent);
    if (rangeFrom > 0) {
        const QByteArray range = QByteArray("bytes=") + QByteArray::number(rangeFrom) + "-";
        req.setRawHeader("Range", range);
    }
    QNetworkReply *reply = nam.get(req);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        if (reply->error() == QNetworkReply::NoError)
            out->write(reply->readAll());
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(timeoutMs);
    // 取消谓词：在途期间轮询，命中就 abort 让事件循环退出（否则要等到超时才收口）。
    QTimer cancelPoll;
    bool cancelled = false;
    if (cancel) {
        QObject::connect(&cancelPoll, &QTimer::timeout, &loop, [&] {
            if (!cancelled && cancel()) {
                cancelled = true;
                reply->abort();
            }
        });
        cancelPoll.start(kCancelPollMs);
    }
    loop.exec();
    bool ok = false;
    if (cancelled || (cancel && cancel())) {
        cancelled = true;
        if (!reply->isFinished())
            reply->abort();
        if (errorOut) *errorOut = cancelledText();
    } else if (!reply->isFinished()) {
        reply->abort();
        if (errorOut) *errorOut = QStringLiteral("下载超时");
    } else {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (statusOut) *statusOut = status;
        if (reply->error() == QNetworkReply::NoError) {
            const QByteArray rest = reply->readAll();
            if (!rest.isEmpty()) out->write(rest);
            ok = true;
        } else {
            if (errorOut) *errorOut = reply->errorString();
        }
    }
    reply->deleteLater();
    return ok;
}

Fetcher defaultFetcher(int timeoutMs, const Cancel &cancel = {}) {
    return [timeoutMs, cancel](const QString &url, qint64 rangeFrom, QIODevice *out,
                               int *statusOut, QString *errorOut) {
        QNetworkAccessManager nam;
        return fetchOne(nam, url, rangeFrom, out, statusOut, errorOut, timeoutMs, cancel);
    };
}

QByteArray readAllBytes(const QString &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

QJsonObject readJsonObject(const QString &path, QString *error = nullptr) {
    const QByteArray raw = readAllBytes(path);
    if (raw.isEmpty()) {
        if (error) *error = QStringLiteral("读不开或空文件：%1").arg(path);
        return {};
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("%1 不是合法 JSON 对象").arg(path);
        return {};
    }
    return doc.object();
}

bool writeJsonAtomic(const QString &path, const QJsonObject &obj) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool samePathPrefix(const QString &path, const QString &root) {
    const QString p = QDir(path).absolutePath();
    const QString r = QDir(root).absolutePath();
    if (p == r)
        return true;
    return p.startsWith(r.endsWith(QLatin1Char('/')) ? r : r + QLatin1Char('/'));
}

QString canonicalId(const QString &raw) {
    return packreg::canonicalCharacterId(raw.trimmed());
}

/// part.json 身份归一（旧包 shenshen → dafeiyu；sha256 固定不重打包）。
void normalizeIdentity(QJsonObject *doc) {
    const QString oldId = doc->value(QStringLiteral("id")).toString().trimmed();
    const QString newId = canonicalId(oldId);
    if (!newId.isEmpty() && newId != oldId) {
        (*doc)[QStringLiteral("id")] = newId;
        const QString name = doc->value(QStringLiteral("name")).toString().trimmed();
        if (name == oldId)
            (*doc)[QStringLiteral("name")] = newId;
    }
}

/// 与旧版 _validate_part_doc 同尺：补齐默认值后过 charpack::parseIndex。
bool validatePartDoc(QJsonObject *doc, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    if (doc->isEmpty())
        return fail(QStringLiteral("part.json 顶层必须是对象"));
    for (const QString &key : {QStringLiteral("id"), QStringLiteral("pipeline"),
                               QStringLiteral("format")}) {
        if (!doc->value(key).isString() || doc->value(key).toString().trimmed().isEmpty())
            return fail(QStringLiteral("part.json 缺 %1").arg(key));
    }
    const QJsonValue clipsVal = doc->value(QStringLiteral("clips"));
    if (!clipsVal.isArray() || clipsVal.toArray().isEmpty())
        return fail(QStringLiteral("part.json clips 必须是非空数组"));
    QSet<QString> partNames;
    for (const QJsonValue &cv : clipsVal.toArray()) {
        const QJsonObject clip = cv.toObject();
        if (clip.isEmpty())
            return fail(QStringLiteral("clips[] 必须是对象"));
        QString dir;
        if (!charpack::safeRelDir(clip.value(QStringLiteral("dir")).toString(), &dir))
            return fail(QStringLiteral("clips[].dir 非法"));
        const QJsonValue framesVal = clip.value(QStringLiteral("frames"));
        if (!framesVal.isDouble() || framesVal.toVariant().typeId() == QMetaType::Bool
            || framesVal.toDouble() < 1 || framesVal.toDouble() > 1000000
            || std::floor(framesVal.toDouble()) != framesVal.toDouble())
            return fail(QStringLiteral("clips[].frames 非法"));
        const QString sha = clip.value(QStringLiteral("content_sha")).toString().trimmed().toLower();
        if (!kShaRe.match(sha).hasMatch())
            return fail(QStringLiteral("clips[].content_sha 非法"));
        const QString part = clip.value(QStringLiteral("part")).toString(QStringLiteral("core"));
        if (!kPartNameRe.match(part).hasMatch())
            return fail(QStringLiteral("clips[].part 非法：%1").arg(part));
        partNames.insert(part);
    }
    doc->insert(QStringLiteral("schema"), 1);
    if (!doc->contains(QStringLiteral("name")) || doc->value(QStringLiteral("name")).toString().trimmed().isEmpty())
        (*doc)[QStringLiteral("name")] = doc->value(QStringLiteral("id")).toString();
    if (!doc->value(QStringLiteral("parts")).isArray() || doc->value(QStringLiteral("parts")).toArray().isEmpty()) {
        QStringList names = partNames.values();
        names.sort();
        doc->insert(QStringLiteral("parts"), QJsonArray::fromStringList(names));
    }
    charpack::CharacterIndex idx;
    QString err;
    if (!charpack::parseIndex(*doc, &idx, &err))
        return fail(QStringLiteral("part.json 过不了运行时索引解析：%1").arg(err));
    return true;
}

/// 不可变发行边界：同一版本目录只许「同一发行补装分件」。
bool checkReleaseIdentity(const QString &targetDir, const QJsonObject &partDoc, QString *error) {
    const QString indexPath = QDir(targetDir).filePath(charpack::kIndexName);
    if (!QFileInfo::exists(indexPath))
        return true;
    QJsonObject current = readJsonObject(indexPath, error);
    if (current.isEmpty()) {
        if (error && error->isEmpty()) *error = QStringLiteral("已有索引不可读，拒绝续装");
        return false;
    }
    normalizeIdentity(&current);
    for (const QString &key : {QStringLiteral("id"), QStringLiteral("canvas"),
                               QStringLiteral("fps"), QStringLiteral("pipeline"),
                               QStringLiteral("format")}) {
        if (current.value(key) != partDoc.value(key)) {
            if (error) *error = QStringLiteral("分件身份与已装发行不符（%1），拒绝混装").arg(key);
            return false;
        }
    }
    QHash<QString, QJsonObject> byName;
    QHash<QString, QString> dirOwner;
    for (const QJsonValue &v : current.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject c = v.toObject();
        byName.insert(c.value(QStringLiteral("name")).toString(), c);
        QString norm;
        if (charpack::safeRelDir(c.value(QStringLiteral("dir")).toString(), &norm))
            dirOwner.insert(norm.toLower(), c.value(QStringLiteral("name")).toString());
    }
    for (const QJsonValue &v : partDoc.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject c = v.toObject();
        const QString name = c.value(QStringLiteral("name")).toString();
        QString norm;
        if (!charpack::safeRelDir(c.value(QStringLiteral("dir")).toString(), &norm))
            continue;
        const QString owner = dirOwner.value(norm.toLower());
        if (!owner.isEmpty() && owner != name) {
            if (error) *error = QStringLiteral("目录归属冲突：%1 已属于 %2").arg(norm, owner);
            return false;
        }
        const QJsonObject old = byName.value(name);
        if (old.isEmpty()) continue;
        QString oldDir;
        charpack::safeRelDir(old.value(QStringLiteral("dir")).toString(), &oldDir);
        if (oldDir.toLower() != norm.toLower()
            || old.value(QStringLiteral("part")).toString(QStringLiteral("core"))
                   != c.value(QStringLiteral("part")).toString(QStringLiteral("core"))
            || old.value(QStringLiteral("content_sha")).toString().toLower()
                   != c.value(QStringLiteral("content_sha")).toString().toLower()) {
            if (error) *error = QStringLiteral("同名 clip 冲突（发行目录不可变）：%1").arg(name);
            return false;
        }
    }
    return true;
}

/// 安装时「能播」验证：帧连续、meta.frames 自洽、首尾帧真实可解码且画布一致。
QString verifyClipPlayable(const QString &clipDir, const QJsonObject &clip,
                           const QJsonArray &canvas) {
    const int frames = static_cast<int>(clip.value(QStringLiteral("frames")).toDouble());
    QStringList names;
    for (const QFileInfo &fi : QDir(clipDir).entryInfoList(
             QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name))
        names.append(fi.fileName());
    names.sort();
    QStringList expected;
    for (int i = 1; i <= frames; ++i)
        expected.append(QStringLiteral("f_%1.webp").arg(i, 4, 10, QLatin1Char('0')));
    if (names != expected)
        return QStringLiteral("帧文件不连续或不完整");
    const QJsonObject meta = readJsonObject(QDir(clipDir).filePath(QStringLiteral("meta.json")));
    if (meta.isEmpty() || meta.value(QStringLiteral("frames")).toDouble() != frames)
        return QStringLiteral("meta.frames 与声明不符");
    const QSize want(canvas.at(0).toInt(), canvas.at(1).toInt());
    for (const QString &probe : {names.first(), names.last()}) {
        QImageReader reader(QDir(clipDir).filePath(probe));
        QImage img = reader.read();
        if (img.isNull())
            return QStringLiteral("帧不可解码：%1").arg(probe);
        if (img.size() != want)
            return QStringLiteral("画布不符：%1").arg(probe);
    }
    return QString();
}

/// 合并 part.json 的 clips 进 character.json（幂等、原子替换，落盘前过 parseIndex）。
bool mergeIndex(const QString &targetDir, const QJsonObject &partDoc, QString *error) {
    const QString index_path = QDir(targetDir).filePath(charpack::kIndexName);
    QJsonObject current = QFileInfo::exists(index_path)
                              ? readJsonObject(index_path, nullptr)
                              : QJsonObject();
    normalizeIdentity(&current);
    if (current.isEmpty()) {
        for (const QString &key : {QStringLiteral("schema"), QStringLiteral("id"),
                                   QStringLiteral("name"), QStringLiteral("canvas"),
                                   QStringLiteral("fps"), QStringLiteral("pipeline"),
                                   QStringLiteral("format")})
            current[key] = partDoc.value(key);
        current.insert(QStringLiteral("clips"), QJsonArray());
    }
    QMap<QString, QJsonValue> byName;
    for (const QJsonValue &v : current.value(QStringLiteral("clips")).toArray())
        byName.insert(v.toObject().value(QStringLiteral("name")).toString(), v);
    for (const QJsonValue &v : partDoc.value(QStringLiteral("clips")).toArray())
        byName.insert(v.toObject().value(QStringLiteral("name")).toString(), v);
    QJsonArray merged;
    QSet<QString> partSet;
    for (auto it = byName.constBegin(); it != byName.constEnd(); ++it) {
        merged.append(it.value());
        partSet.insert(it.value().toObject().value(QStringLiteral("part")).toString(QStringLiteral("core")));
    }
    current.insert(QStringLiteral("clips"), merged);
    QStringList partList = partSet.values();
    partList.sort();
    current.insert(QStringLiteral("parts"), QJsonArray::fromStringList(partList));
    charpack::CharacterIndex idx;
    QString err;
    if (!charpack::parseIndex(current, &idx, &err)) {
        if (error) *error = QStringLiteral("合并索引不合法：%1").arg(err);
        return false;
    }
    return writeJsonAtomic(index_path, current);
}

}  // namespace

QString hashFile(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    QCryptographicHash hash(QCryptographicHash::Sha256);
    char buf[64 * 1024];
    qint64 got = 0;
    while ((got = file.read(buf, sizeof(buf))) > 0)
        hash.addData(QByteArrayView(buf, static_cast<qsizetype>(got)));
    return QString::fromLatin1(hash.result().toHex());
}

bool verifyAndCommit(const QString &partialPath, const QString &finalPath,
                     const packreg::PackPart &part, QString *error) {
    const QFileInfo info(partialPath);
    if (!info.exists() || info.size() != part.bytes) {
        if (error) *error = QStringLiteral("字节数不符：期望 %1 实收 %2")
                                .arg(part.bytes).arg(info.size());
        return false;
    }
    const QString digest = hashFile(partialPath);
    if (digest.compare(part.sha256, Qt::CaseInsensitive) != 0) {
        if (error) *error = QStringLiteral("sha256 不符：期望 %1 实得 %2").arg(part.sha256, digest);
        QFile::remove(partialPath);
        return false;
    }
    if (QFile::exists(finalPath) && !QFile::remove(finalPath)) {
        if (error) *error = QStringLiteral("无法替换已存在的分件文件");
        return false;
    }
    if (!QFile::rename(partialPath, finalPath)) {
        if (error) *error = QStringLiteral("分件改名失败");
        return false;
    }
    return true;
}

QString downloadPart(const packreg::PackPart &part, const QString &targetDir,
                     const Progress &progress, const Fetcher &fetcher, QString *error,
                     const Cancel &cancel) {
    QDir().mkpath(targetDir);
    const QString final = QDir(targetDir).filePath(part.archiveName());
    const QString partial = final + kPartSuffix;
    // 已下好（上次校验通过但没来得及换名）：直接复检。
    if (QFileInfo::exists(final) && QFileInfo(final).size() == part.bytes
        && hashFile(final).compare(part.sha256, Qt::CaseInsensitive) == 0)
        return final;
    // 取消 = 立刻收口：不换地址、不重试；半成品留给下次续传。
    const auto cancelledNow = [&]() {
        if (!cancel || !cancel())
            return false;
        if (error) *error = cancelledText();
        return true;
    };
    if (cancelledNow())
        return QString();
    // 同目录并发下载互斥（旧版 `_TargetLock`）：两个任务写同一个 `.part` 会互相踩坏。
    TargetLock lock(targetDir, 0.1,
                    QFileInfo(final).fileName() + QStringLiteral(".dl.lock"),
                    QStringLiteral("下载"));
    if (!lock.locked()) {
        if (error) *error = lock.error();
        return QString();
    }
    const Fetcher fn = fetcher ? fetcher : defaultFetcher(kFetchTimeoutMs, cancel);
    QStringList errors;
    for (const QString &url : part.urls) {
        QString lastError;
        for (int attempt = 1; attempt <= kTransientRetries; ++attempt) {
            if (cancelledNow())
                return QString();
            qint64 have = QFileInfo::exists(partial) ? QFileInfo(partial).size() : 0;
            if (have > part.bytes) {
                QFile::remove(partial);
                have = 0;
            }
            if (have == part.bytes) {
                // 上次崩在下完、rename 之前：直接交给摘要复核，别发 Range 吃 416。
                if (verifyAndCommit(partial, final, part, &lastError))
                    return final;
                break;  // sha256 不符已删半成品，换下一个地址
            }
            QFile out(partial);
            const QIODevice::OpenMode mode = have > 0
                                                 ? QIODevice::WriteOnly | QIODevice::Append
                                                 : QIODevice::WriteOnly | QIODevice::Truncate;
            if (!out.open(mode)) {
                lastError = out.errorString();
                break;
            }
            int status = 0;
            const bool ok = fn(url, have, &out, &status, &lastError);
            out.close();
            if (!ok) {
                if (cancelledNow())
                    return QString();
                continue;  // 瞬断：保留半成品，Range 续传重试
            }
            if (have > 0 && status != 206) {
                // 服务端不支持续传（回 200）：丢弃已收字节，从头下。
                out.close();
                if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)
                    || !fn(url, 0, &out, &status, &lastError))
                    continue;
                out.close();
                have = 0;
            }
            const qint64 received = QFileInfo::exists(partial) ? QFileInfo(partial).size() : 0;
            if (progress)
                progress(received, part.bytes);
            if (received != part.bytes) {
                lastError = QStringLiteral("字节数不符：期望 %1 实收 %2").arg(part.bytes).arg(received);
                continue;  // 截短：保留半成品，续传重试
            }
            if (verifyAndCommit(partial, final, part, &lastError))
                return final;
            // sha256 不符：内容不可信，verifyAndCommit 已删半成品，换下一个地址。
            break;
        }
        errors.append(QStringLiteral("%1: %2").arg(url, lastError));
    }
    if (error) *error = errors.join(QStringLiteral("；"));
    return QString();
}

bool fetchRegistry(const QStringList &urls, QList<packreg::PackEntry> *out, QString *error,
                   const Cancel &cancel) {
    QString lastError;
    QNetworkAccessManager nam;
    for (const QString &url : urls) {
        if (cancel && cancel()) {  // 取消：不换下一个源
            if (error) *error = cancelledText();
            return false;
        }
        if (!packreg::isTrustedPackUrl(url)) {
            lastError = QStringLiteral("清单地址不在可信白名单：%1").arg(url);
            continue;
        }
        int status = 0;
        QByteArray body;
        QBuffer buffer(&body);
        buffer.open(QIODevice::WriteOnly);
        const bool ok = fetchOne(nam, url, 0, &buffer, &status, &lastError, kRegistryTimeoutMs, cancel);
        buffer.close();
        if (cancel && cancel()) {
            if (error) *error = cancelledText();
            return false;
        }
        if (!ok || status != 200)
            continue;
        if (body.size() > static_cast<int>(packreg::kMaxRegistryBytes)) {
            lastError = QStringLiteral("注册表超过体积上限");
            continue;
        }
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            lastError = QStringLiteral("注册表不是合法 JSON 对象");
            continue;
        }
        QList<packreg::PackEntry> parsed;
        QString parseError;
        if (!packreg::parseRegistry(doc.object(), &parsed, &parseError)) {
            lastError = parseError;
            continue;  // 换下一个镜像
        }
        if (out) *out = parsed;
        return true;
    }
    if (error) *error = lastError.isEmpty() ? QStringLiteral("没有可用的清单地址") : lastError;
    return false;
}

QString frameDigest(const QString &clipDir) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    QStringList names;
    for (const QFileInfo &fi : QDir(clipDir).entryInfoList(
             QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name))
        names.append(fi.fileName());
    names.sort();
    for (const QString &name : names) {
        const QByteArray nameBytes = name.toUtf8();
        hash.addData(QByteArrayView(nameBytes.constData(), nameBytes.size()));
        hash.addData(QByteArrayView("\0", 1));
        const QByteArray bytes = readAllBytes(QDir(clipDir).filePath(name));
        hash.addData(QByteArrayView(bytes.constData(), bytes.size()));
    }
    return QString::fromLatin1(hash.result().toHex());
}

bool installPart(const QString &archive, const QString &targetDir, bool verify, QString *error,
                 int *clipsOut) {
    auto fail = [error](const QString &msg) {
        if (error) *error = msg;
        return false;
    };
    QDir().mkpath(targetDir);
    // 同目录并发安装互斥（旧版 `_TargetLock`）：等 120s，超时报「另一个安装正在进行」。
    TargetLock lock(targetDir, 120.0, QStringLiteral(".install.lock"), QStringLiteral("安装"));
    if (!lock.locked())
        return fail(lock.error());
    recoverInstalls(targetDir);
    const QString stage = QDir(targetDir).filePath(
        QStringLiteral("%1%2-%3").arg(kStagePrefix, QString::number(QCoreApplication::applicationPid()),
                                      QFileInfo(archive).completeBaseName()));
    if (QDir(stage).exists())
        QDir(stage).removeRecursively();
    if (!QDir().mkpath(stage))
        return fail(QStringLiteral("创建解压暂存目录失败"));

    auto cleanup = [&] { QDir(stage).removeRecursively(); };
    if (!packzip::unpackZipStored(archive, stage, error)) {
        cleanup();
        return false;
    }
    QJsonObject partDoc = readJsonObject(QDir(stage).filePath(kPartJson), error);
    if (partDoc.isEmpty()) {
        cleanup();
        return false;
    }
    normalizeIdentity(&partDoc);
    if (!validatePartDoc(&partDoc, error) || !checkReleaseIdentity(targetDir, partDoc, error)) {
        cleanup();
        return false;
    }
    const QJsonArray canvas = partDoc.value(QStringLiteral("canvas")).toArray();
    QStringList bad;
    for (const QJsonValue &v : partDoc.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject clip = v.toObject();
        QString dir;
        charpack::safeRelDir(clip.value(QStringLiteral("dir")).toString(), &dir);
        const QString clipDir = QDir(stage).filePath(dir);
        if (!QDir(clipDir).exists()) {
            bad.append(QStringLiteral("%1: 目录缺失").arg(clip.value(QStringLiteral("name")).toString()));
            continue;
        }
        if (verify) {
            if (frameDigest(clipDir).compare(clip.value(QStringLiteral("content_sha")).toString().toLower(),
                                             Qt::CaseInsensitive) != 0) {
                bad.append(QStringLiteral("%1: 内容摘要不符").arg(clip.value(QStringLiteral("name")).toString()));
                continue;
            }
            const QString problem = verifyClipPlayable(clipDir, clip, canvas);
            if (!problem.isEmpty())
                bad.append(QStringLiteral("%1: %2").arg(clip.value(QStringLiteral("name")).toString(), problem));
        }
    }
    if (!bad.isEmpty()) {
        cleanup();
        return fail(QStringLiteral("分件校验失败，未安装：%1").arg(bad.mid(0, 5).join(QStringLiteral("；"))));
    }

    // 逐 clip 事务落地（先备份旧目录为 .__old__，全部就位后再提交索引，最后清备份）。
    QStringList oldDirs;
    auto rollback = [&] {
        for (const QString &old : oldDirs) {
            const QString dst = old.left(old.size() - kOldSuffix.size());
            if (QFileInfo::exists(dst))
                QDir(dst).removeRecursively();
            if (QFileInfo::exists(old))
                QFile::rename(old, dst);
        }
        cleanup();
    };
    const QString rootAbs = QDir(targetDir).absolutePath();
    const QString stageAbs = QDir(stage).absolutePath();
    for (const QJsonValue &v : partDoc.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject clip = v.toObject();
        QString rel;
        if (!charpack::safeRelDir(clip.value(QStringLiteral("dir")).toString(), &rel)) {
            rollback();
            return fail(QStringLiteral("分件路径非法"));
        }
        const QString src = QDir(stage).filePath(rel);
        const QString dst = QDir(targetDir).filePath(rel);
        if (!samePathPrefix(src, stageAbs) || !samePathPrefix(dst, rootAbs)) {
            rollback();
            return fail(QStringLiteral("分件路径越界：%1").arg(rel));
        }
        QDir().mkpath(QFileInfo(dst).absolutePath());
        const QString old = dst + kOldSuffix;
        if (QFileInfo::exists(old))
            QDir(old).removeRecursively();
        if (QFileInfo::exists(dst)) {
            if (!QFile::rename(dst, old)) {
                rollback();
                return fail(QStringLiteral("备份旧 clip 目录失败：%1").arg(rel));
            }
            oldDirs.append(old);
        }
        if (QFileInfo::exists(dst))
            QDir(dst).removeRecursively();
        if (!QFile::rename(src, dst)) {
            rollback();
            return fail(QStringLiteral("落地新 clip 目录失败：%1").arg(rel));
        }
        if (verify) {
            // 把已校验过的内容摘要写进 meta（原子写），运行时采纳闸门据此确认磁盘帧。
            const QString metaPath = QDir(dst).filePath(QStringLiteral("meta.json"));
            QJsonObject meta = readJsonObject(metaPath, nullptr);
            if (!meta.isEmpty()) {
                meta.insert(QStringLiteral("content_sha"),
                            clip.value(QStringLiteral("content_sha")).toString().toLower());
                if (!writeJsonAtomic(metaPath, meta)) {
                    rollback();
                    return fail(QStringLiteral("写 meta 内容摘要失败：%1").arg(rel));
                }
            }
        }
    }
    // 单文件 sidecar（与 clip 同提交同回滚）。
    for (const QString &name : {QStringLiteral("manifest.json"),
                                QStringLiteral("text_clips.json"),
                                QStringLiteral("move_strides.json")}) {
        const QString src = QDir(stage).filePath(name);
        if (!QFileInfo::exists(src)) continue;
        const QString dst = QDir(targetDir).filePath(name);
        const QString old = dst + kOldSuffix;
        if (QFileInfo::exists(old)) QFile::remove(old);
        if (QFileInfo::exists(dst)) {
            QFile::rename(dst, old);
            oldDirs.append(old);
        }
        const QString tmp = dst + QStringLiteral(".tmp");
        if (!QFile::copy(src, tmp) || !QFile::rename(tmp, dst)) {
            rollback();
            return fail(QStringLiteral("落地 sidecar 失败：%1").arg(name));
        }
    }
    if (!mergeIndex(targetDir, partDoc, error)) {
        rollback();
        return false;
    }
    for (const QString &old : oldDirs) {
        if (QFileInfo(old).isDir())
            QDir(old).removeRecursively();
        else
            QFile::remove(old);
    }
    // 安装凭证（来源/摘要/时间；仅用于更新检测、已装判定与排查）。
    const QJsonObject receipt{
        {QStringLiteral("part"), QFileInfo(archive).completeBaseName()},
        {QStringLiteral("archive"), QFileInfo(archive).fileName()},
        {QStringLiteral("archive_sha256"), hashFile(archive)},
        {QStringLiteral("archive_bytes"), QFileInfo(archive).size()},
        {QStringLiteral("clips"), partDoc.value(QStringLiteral("clips")).toArray().size()},
        {QStringLiteral("installed_at"), static_cast<double>(QDateTime::currentSecsSinceEpoch())},
    };
    writeJsonAtomic(QDir(targetDir).filePath(kReceiptName), receipt);
    if (clipsOut)
        *clipsOut = partDoc.value(QStringLiteral("clips")).toArray().size();
    cleanup();
    return true;
}

void recoverInstalls(const QString &targetDir) {
    QDir root(targetDir);
    if (!root.exists())
        return;
    // 清残留暂存目录。
    for (const QString &name : root.entryList(
             QStringList{QStringLiteral(".install-*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        QDir(root.filePath(name)).removeRecursively();
    }
    // .__old__ 备份：若新版已就位且索引存在则清旧；否则把旧版放回。
    for (const QString &name : root.entryList(
             QStringList{QStringLiteral("*") + kOldSuffix},
             QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot)) {
        const QString dst = root.filePath(name.left(name.size() - kOldSuffix.size()));
        const QString old = root.filePath(name);
        if (QFileInfo::exists(dst)) {
            if (QFileInfo(old).isDir())
                QDir(old).removeRecursively();
            else
                QFile::remove(old);
        } else {
            QFile::rename(old, dst);
        }
    }
}

namespace {

QJsonObject receiptDoc(const QString &versionDir) {
    return readJsonObject(QDir(versionDir).filePath(kReceiptName));
}

/// 压缩包主干去掉结尾的尺寸段：`dafeiyu-2.0.0-640x360` → `dafeiyu-2.0.0`（旧版 `_strip_archive_size`）。
QString stripArchiveSize(const QString &stem) {
    static const QRegularExpression re(QStringLiteral("-\\d+x\\d+$"));
    QString out = stem;
    out.remove(re);
    return out;
}

}  // namespace

QString packName(const QString &versionDir, const QString &declared, const QString &characterId) {
    const QJsonObject receipt = receiptDoc(versionDir);
    const QString archive = receipt.value(QStringLiteral("archive")).toString().trimmed();
    if (!archive.isEmpty()) {
        QString stem = archive.toLower().endsWith(QStringLiteral(".zip"))
                           ? archive.left(archive.size() - 4)
                           : archive;
        const QString part = receipt.value(QStringLiteral("part")).toString().trimmed();
        if (!part.isEmpty() && stem.endsWith(QLatin1Char('.') + part))  // 老分件命名
            stem = stem.left(stem.size() - part.size() - 1);
        const QString stripped = stripArchiveSize(stem);
        return stripped.isEmpty() ? characterId : stripped;
    }
    if (!declared.isEmpty() && declared != characterId)
        return declared;
    return characterId;
}

QString packCharacterId(const QString &versionDir) {
    const QDir dir(versionDir);
    const QJsonObject index = readJsonObject(dir.filePath(charpack::kIndexName));
    QString raw = index.value(QStringLiteral("id")).toString().trimmed();
    if (raw.isEmpty())
        raw = QFileInfo(QDir::cleanPath(versionDir)).dir().dirName();
    return canonicalId(raw);
}

QSet<QString> installedPartNames(const QString &targetDir) {
    QSet<QString> out;
    const QJsonObject doc = readJsonObject(QDir(targetDir).filePath(charpack::kIndexName));
    if (doc.isEmpty())
        return out;
    const QJsonValue partsVal = doc.value(QStringLiteral("parts"));
    if (!partsVal.isArray())
        return out;
    QHash<QString, QStringList> clipParts;
    for (const QJsonValue &cv : doc.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject clip = cv.toObject();
        if (clip.isEmpty())
            continue;
        const QString part = clip.value(QStringLiteral("part")).toString(QStringLiteral("core"));
        const QJsonValue relVal = clip.value(QStringLiteral("dir"));
        if (relVal.isString())
            clipParts[part].append(relVal.toString());
    }
    const QDir target(targetDir);
    for (const QJsonValue &pv : partsVal.toArray()) {
        const QString part = pv.toString();
        const auto it = clipParts.constFind(part);
        if (it == clipParts.constEnd())
            continue;  // 索引里没有这个分件的 clip，按未装
        bool all = true;
        for (const QString &rel : it.value()) {
            if (!QDir(target.filePath(rel)).exists()) {
                all = false;
                break;
            }
        }
        if (all)
            out.insert(part);
    }
    return out;
}

bool packInstalled(const QString &targetDir, const QList<packreg::PackPart> &parts) {
    if (parts.isEmpty())
        return false;
    if (parts.size() == 1 && !parts.at(0).file.isEmpty()) {
        // 整包形态只认安装凭证（换新包 sha 变了 → 必须给下载按钮留修复入口）。
        const QString want = parts.at(0).sha256.trimmed().toLower();
        if (want.isEmpty())
            return false;
        const QJsonObject receipt = receiptDoc(targetDir);
        const QString have = receipt.value(QStringLiteral("archive_sha256")).toString().trimmed().toLower();
        return have == want;
    }
    const QSet<QString> installed = installedPartNames(targetDir);
    if (installed.isEmpty())
        return false;
    for (const packreg::PackPart &p : parts) {
        if (!installed.contains(p.name))
            return false;
    }
    return true;
}

bool checkDiskSpace(const QString &targetDir, const QList<packreg::PackPart> &parts, QString *error) {
    QString probe = QDir::cleanPath(targetDir);
    while (!QFileInfo::exists(probe)) {
        const QString parent = QFileInfo(probe).dir().absolutePath();
        if (parent == probe || parent.isEmpty())
            break;
        probe = parent;
    }
    const QStorageInfo storage(probe);
    if (!storage.isValid() || storage.bytesAvailable() < 0)
        return true;  // 拿不到容量信息：不拦，下载/安装自身仍会报错
    const qint64 free = storage.bytesAvailable();
    qint64 downloadBytes = 0;
    double unpackBytes = 0.0;
    for (const packreg::PackPart &p : parts) {
        downloadBytes += p.bytes;
        unpackBytes += static_cast<double>(p.unpackedBytes > 0 ? p.unpackedBytes : p.bytes);
    }
    const qint64 need = downloadBytes + static_cast<qint64>(unpackBytes * 1.2);
    if (free < need) {
        if (error) {
            *error = QStringLiteral("磁盘空间不足：约需 %1 MB，剩余 %2 MB")
                         .arg(need / (1024 * 1024))
                         .arg(free / (1024 * 1024));
        }
        return false;
    }
    return true;
}

bool archiveIdentity(const QString &archivePath, ArchiveIdentity *out) {
    if (out == nullptr)
        return false;
    QByteArray raw;
    if (!packzip::readZipMember(archivePath, QStringLiteral("part.json"), &raw))
        return false;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return false;
    const QJsonObject obj = doc.object();
    const QJsonValue canvasVal = obj.value(QStringLiteral("canvas"));
    if (!canvasVal.isArray() || canvasVal.toArray().size() != 2)
        return false;
    qint64 dims[2] = {0, 0};
    for (int i = 0; i < 2; ++i) {
        const QJsonValue v = canvasVal.toArray().at(i);
        if (!v.isDouble() || v.toVariant().typeId() == QMetaType::Bool || v.toDouble() <= 0
            || std::floor(v.toDouble()) != v.toDouble())
            return false;
        dims[i] = static_cast<qint64>(v.toDouble());
    }
    const qint64 w = dims[0];
    const qint64 h = dims[1];
    const QString cid = canonicalId(obj.value(QStringLiteral("id")).toString().trimmed());
    if (cid.isEmpty() || cid.contains(QLatin1Char('/')) || cid.contains(QLatin1Char('\\'))
        || cid.contains(QLatin1Char(':')) || cid.startsWith(QStringLiteral("..")))
        return false;  // id 直接拼进安装路径，必须是单段
    const QString version = obj.value(QStringLiteral("version")).toString().trimmed();
    QString variant = obj.value(QStringLiteral("variant")).toString().trimmed();
    if (variant.isEmpty())
        variant = QStringLiteral("base");
    if (!version.isEmpty()) {
        out->id = cid;
        out->version = version;
        out->variant = variant;
        out->canvasW = static_cast<int>(w);
        out->canvasH = static_cast<int>(h);
        return true;
    }
    // 老包兜底：文件名 <id>-<version>-<variant>-<WxH>.<分件>.zip。
    static const QRegularExpression nameRe(QStringLiteral(
        "^([A-Za-z0-9_-]+)-([0-9][A-Za-z0-9._-]*)-([A-Za-z0-9_-]+)-(\\d+x\\d+)"
        "\\.[A-Za-z0-9_-]+\\.zip$"));
    const QRegularExpressionMatch m = nameRe.match(QFileInfo(archivePath).fileName());
    if (!m.hasMatch())
        return false;
    const QString folder = QStringLiteral("%1-%2-%3")
                               .arg(m.captured(2), m.captured(3), m.captured(4));
    const int firstDash = folder.indexOf(QLatin1Char('-'));
    const int lastDash = folder.lastIndexOf(QLatin1Char('-'));
    if (firstDash < 0 || lastDash <= firstDash)
        return false;
    const QString versionFromName = folder.left(firstDash);
    const QString variantFromName = folder.mid(firstDash + 1, lastDash - firstDash - 1);
    const QString wh = folder.mid(lastDash + 1);
    if (canonicalId(m.captured(1)) != cid || wh != QStringLiteral("%1x%2").arg(w).arg(h))
        return false;  // 文件名与包内身份打架：不猜，直接拒
    out->id = cid;
    out->version = versionFromName;
    out->variant = variantFromName;
    out->canvasW = static_cast<int>(w);
    out->canvasH = static_cast<int>(h);
    return true;
}

QString identityFolder(const ArchiveIdentity &ident) {
    return QStringLiteral("%1-%2-%3x%4").arg(ident.version, ident.variant)
        .arg(ident.canvasW).arg(ident.canvasH);
}

QList<InstalledPack> installedPacks(const QString &root, const QString &currentCharacter) {
    QList<InstalledPack> out;
    QDir base(root);
    if (!base.exists())
        return out;
    QList<QFileInfo> indexes;
    for (const QFileInfo &idDir : base.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir idRoot(idDir.absoluteFilePath());
        for (const QFileInfo &verDir : idRoot.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
            const QFileInfo index(verDir.absoluteFilePath(), charpack::kIndexName);
            if (index.isFile())
                indexes.append(index);
        }
    }
    for (const QFileInfo &fi : indexes) {
        const QJsonObject index = readJsonObject(fi.absoluteFilePath());
        if (index.isEmpty())
            continue;
        const QString folder = fi.dir().dirName();
        const QJsonArray clips = index.value(QStringLiteral("clips")).toArray();
        QMap<QString, int> parts;
        qint64 totalBytes = 0;
        for (const QJsonValue &v : clips) {
            const QJsonObject c = v.toObject();
            parts[c.value(QStringLiteral("part")).toString(QStringLiteral("core"))]++;
            totalBytes += static_cast<qint64>(c.value(QStringLiteral("bytes")).toDouble());
        }
        const QString cid = canonicalId(index.value(QStringLiteral("id")).toString().isEmpty()
                                            ? fi.dir().path().section(QLatin1Char('/'), -1, -1)
                                            : index.value(QStringLiteral("id")).toString());
        const QString declared = canonicalId(index.value(QStringLiteral("name")).toString());
        const QString versionDir = fi.dir().absolutePath();
        const QJsonObject receipt = readJsonObject(QDir(versionDir).filePath(kReceiptName));
        const QJsonArray canvas = index.value(QStringLiteral("canvas")).toArray();
        InstalledPack p;
        p.id = cid;
        p.name = declared.isEmpty() ? cid : declared;
        p.folder = folder;
        p.path = versionDir;
        p.canvasW = canvas.size() == 2 ? canvas.at(0).toInt() : 0;
        p.canvasH = canvas.size() == 2 ? canvas.at(1).toInt() : 0;
        p.pipeline = index.value(QStringLiteral("pipeline")).toString();
        p.clips = clips.size();
        p.bytes = totalBytes;
        p.archive = receipt.value(QStringLiteral("archive")).toString();
        p.packName = packName(versionDir, declared, cid);
        p.active = isActive(versionDir);
        p.inUse = p.active && (currentCharacter.isEmpty() || cid == currentCharacter);
        out.append(p);
    }
    std::sort(out.begin(), out.end(), [](const InstalledPack &a, const InstalledPack &b) {
        if (a.id != b.id) return a.id < b.id;
        return a.folder < b.folder;
    });
    return out;
}

bool isActive(const QString &versionDir) {
    const QString pointer = QDir(QFileInfo(versionDir).absolutePath())
                                .filePath(charpack::kActiveName);
    const QJsonObject doc = readJsonObject(pointer);
    return doc.value(QStringLiteral("use")).toString().trimmed()
           == QFileInfo(versionDir).fileName();
}

bool usePack(const QString &versionDir) {
    return charpack::setActive(versionDir);
}

}  // namespace pet::packinst
