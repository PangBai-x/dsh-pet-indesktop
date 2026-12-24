#include "core/CharacterPack.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>

#include <cmath>

namespace pet::charpack {

namespace {

const QStringList kSupportedFormats = {QStringLiteral("lossless-frame-v1")};
const QStringList kSupportedPipelines = {QStringLiteral("white-v6"),
                                         QStringLiteral("unblend-white-v6")};
const QRegularExpression kShaRe(QStringLiteral("^[0-9a-f]{64}$"));

bool asInt(const QJsonValue &v, int *out, const QString &field, QString *error) {
    if (!v.isDouble() || v.toVariant().typeId() == QMetaType::Bool) {
        if (error)
            *error = QStringLiteral("%1 必须是整数").arg(field);
        return false;
    }
    const double d = v.toDouble();
    if (!std::isfinite(d) || d < -2147483647.0 || d > 2147483647.0
        || std::floor(d) != d) {
        if (error)
            *error = QStringLiteral("%1 必须是整数").arg(field);
        return false;
    }
    *out = static_cast<int>(d);
    return true;
}

bool asStr(const QJsonValue &v, QString *out, const QString &field, QString *error) {
    if (!v.isString() || v.toString().trimmed().isEmpty()) {
        if (error)
            *error = QStringLiteral("%1 必须是非空字符串").arg(field);
        return false;
    }
    *out = v.toString().trimmed();
    return true;
}

QJsonObject readJsonObject(const QString &path, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = QStringLiteral("读不开 %1：%2").arg(path, file.errorString());
        return {};
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error)
            *error = QStringLiteral("%1 不是合法 JSON 对象").arg(path);
        return {};
    }
    return doc.object();
}

}  // namespace

QMap<QString, QStringList> CharacterIndex::categories() const {
    QMap<QString, QStringList> out;
    for (const ClipEntry &clip : clips)
        out[clip.category].append(clip.name);
    return out;
}

bool safeRelDir(const QString &value, QString *normalized) {
    QString raw = value.trimmed();
    if (raw.isEmpty())
        return false;
    raw.replace(QLatin1Char('\\'), QLatin1Char('/'));
    if (raw.startsWith(QLatin1Char('/')) || QRegularExpression(QStringLiteral("^[A-Za-z]:")).match(raw).hasMatch())
        return false;
    QStringList parts;
    for (const QString &part : raw.split(QLatin1Char('/'))) {
        if (part.isEmpty() || part == QLatin1String("."))
            continue;
        if (part == QLatin1String(".."))
            return false;
        parts.append(part);
    }
    if (parts.isEmpty())
        return false;
    if (normalized)
        *normalized = parts.join(QLatin1Char('/'));
    return true;
}

bool parseIndex(const QJsonObject &data, CharacterIndex *out, QString *error) {
    auto fail = [error](const QString &msg) {
        if (error)
            *error = msg;
        return false;
    };
    if (!out)
        return fail(QStringLiteral("输出索引为空"));
    int schema = 0;
    if (!asInt(data.value(QStringLiteral("schema")), &schema, QStringLiteral("schema"), error)
        || schema != kSchema)
        return fail(QStringLiteral("不支持的索引 schema（本版支持 %1）").arg(kSchema));

    const QJsonValue canvas = data.value(QStringLiteral("canvas"));
    if (!canvas.isArray() || canvas.toArray().size() != 2)
        return fail(QStringLiteral("canvas 必须是两个正整数"));
    int w = 0, h = 0;
    if (!asInt(canvas.toArray().at(0), &w, QStringLiteral("canvas[0]"), error)
        || !asInt(canvas.toArray().at(1), &h, QStringLiteral("canvas[1]"), error)
        || w <= 0 || h <= 0)
        return fail(QStringLiteral("canvas 必须是两个正整数"));

    const QJsonValue fpsValue = data.value(QStringLiteral("fps"));
    if (!fpsValue.isDouble() || fpsValue.toVariant().typeId() == QMetaType::Bool)
        return fail(QStringLiteral("fps 必须是有限正数"));
    const double fps = fpsValue.toDouble();
    if (!std::isfinite(fps) || fps <= 0.0)
        return fail(QStringLiteral("fps 必须是有限正数"));

    QString format, pipeline;
    if (!asStr(data.value(QStringLiteral("format")), &format, QStringLiteral("format"), error)
        || !kSupportedFormats.contains(format))
        return fail(QStringLiteral("不支持的存储格式：%1").arg(format));
    if (!asStr(data.value(QStringLiteral("pipeline")), &pipeline, QStringLiteral("pipeline"), error)
        || !kSupportedPipelines.contains(pipeline))
        return fail(QStringLiteral("不支持的处理链：%1").arg(pipeline));

    const QJsonValue partsRaw = data.value(QStringLiteral("parts"));
    QStringList parts;
    if (partsRaw.isArray() && !partsRaw.toArray().isEmpty()) {
        for (const QJsonValue &p : partsRaw.toArray()) {
            QString part;
            if (!asStr(p, &part, QStringLiteral("parts[]"), error))
                return false;
            parts.append(part);
        }
    } else {
        parts = {QStringLiteral("core"), QStringLiteral("extra")};
    }

    const QJsonValue clipsRaw = data.value(QStringLiteral("clips"));
    if (!clipsRaw.isArray() || clipsRaw.toArray().isEmpty())
        return fail(QStringLiteral("clips 必须是非空数组"));

    CharacterIndex idx;
    idx.schema = schema;
    idx.canvasW = w;
    idx.canvasH = h;
    idx.fps = fps;
    idx.format = format;
    idx.pipeline = pipeline;
    idx.parts = parts;
    QStringList seen;
    for (int i = 0; i < clipsRaw.toArray().size(); ++i) {
        const QJsonObject raw = clipsRaw.toArray().at(i).toObject();
        const QString field = QStringLiteral("clips[%1]").arg(i);
        if (raw.isEmpty())
            return fail(field + QStringLiteral(" 必须是对象"));
        ClipEntry clip;
        if (!asStr(raw.value(QStringLiteral("name")), &clip.name, field + QStringLiteral(".name"), error)
            || !asStr(raw.value(QStringLiteral("category")), &clip.category, field + QStringLiteral(".category"), error)
            || !asStr(raw.value(QStringLiteral("dir")), &clip.dir, field + QStringLiteral(".dir"), error))
            return false;
        clip.category = clip.category.toLower();
        if (seen.contains(clip.name))
            return fail(QStringLiteral("clips 名字重复：%1").arg(clip.name));
        seen.append(clip.name);
        QString normalizedDir;
        if (!safeRelDir(clip.dir, &normalizedDir))
            return fail(QStringLiteral("%1.dir 非法：%2").arg(field, clip.dir));
        clip.dir = normalizedDir;
        if (!asInt(raw.value(QStringLiteral("frames")), &clip.frames, field + QStringLiteral(".frames"), error)
            || clip.frames <= 0)
            return fail(QStringLiteral("%1.frames 必须 > 0").arg(field));
        if (!raw.value(QStringLiteral("key_every")).isUndefined()) {
            if (!asInt(raw.value(QStringLiteral("key_every")), &clip.keyEvery,
                       field + QStringLiteral(".key_every"), error)
                || clip.keyEvery < 1)
                return fail(QStringLiteral("%1.key_every 必须 >= 1").arg(field));
        }
        if (!raw.value(QStringLiteral("part")).isUndefined()) {
            if (!asStr(raw.value(QStringLiteral("part")), &clip.part, field + QStringLiteral(".part"), error)
                || !parts.contains(clip.part))
                return fail(QStringLiteral("%1.part 不在 parts 里：%2").arg(field, clip.part));
        }
        if (!asStr(raw.value(QStringLiteral("content_sha")), &clip.contentSha,
                   field + QStringLiteral(".content_sha"), error))
            return false;
        clip.contentSha = clip.contentSha.toLower();
        if (!kShaRe.match(clip.contentSha).hasMatch())
            return fail(QStringLiteral("%1.content_sha 必须是 64 位十六进制").arg(field));
        const QJsonValue bytesVal = raw.value(QStringLiteral("bytes"));
        if (!bytesVal.isUndefined() && !bytesVal.isNull()) {
            int bytes = 0;
            if (!asInt(bytesVal, &bytes, field + QStringLiteral(".bytes"), error) || bytes < 0)
                return fail(QStringLiteral("%1.bytes 非法").arg(field));
            clip.bytes = bytes;
        }
        idx.clips.append(clip);
    }
    if (!asStr(data.value(QStringLiteral("id")), &idx.id, QStringLiteral("id"), error))
        return false;
    const QString name = data.value(QStringLiteral("name")).toString().trimmed();
    idx.name = name.isEmpty() ? idx.id : name;
    *out = idx;
    return true;
}

bool loadIndex(const QString &dir, CharacterIndex *out, QString *error) {
    const QString path = QDir(dir).filePath(kIndexName);
    if (!QFileInfo::exists(path))
        return false;
    QString err;
    const QJsonObject obj = readJsonObject(path, &err);
    if (obj.isEmpty()) {
        if (error)
            *error = err;
        return false;
    }
    return parseIndex(obj, out, error);
}

QPair<bool, QString> admissible(const ClipEntry &entry, const QJsonObject &meta,
                                const QStringList &frameNames, const QString &encoder,
                                double fps, int canvasW, int canvasH) {
    if (meta.isEmpty())
        return {false, QStringLiteral("meta 不是对象")};
    const QJsonValue framesVal = meta.value(QStringLiteral("frames"));
    int frames = 0;
    if (!asInt(framesVal, &frames, QStringLiteral("meta.frames"), nullptr)
        || frames != entry.frames)
        return {false, QStringLiteral("帧数不符")};
    if (meta.value(QStringLiteral("encoder")).toString() != encoder)
        return {false, QStringLiteral("编码档不符")};
    const QJsonValue fpsVal = meta.value(QStringLiteral("fps"));
    if (!fpsVal.isDouble() || fpsVal.toVariant().typeId() == QMetaType::Bool)
        return {false, QStringLiteral("meta.fps 非法")};
    const double metaFps = fpsVal.toDouble();
    if (!std::isfinite(metaFps) || metaFps <= 0.0 || std::abs(metaFps - fps) > 0.01)
        return {false, QStringLiteral("帧率不符")};
    const QJsonValue canvas = meta.value(QStringLiteral("canvas"));
    if (!canvas.isUndefined() && !canvas.isNull()) {
        const QJsonArray arr = canvas.toArray();
        int cw = 0, ch = 0;
        if (arr.size() != 2 || !asInt(arr.at(0), &cw, QStringLiteral("canvas[0]"), nullptr)
            || !asInt(arr.at(1), &ch, QStringLiteral("canvas[1]"), nullptr)
            || cw != canvasW || ch != canvasH)
            return {false, QStringLiteral("画布不符")};
    }
    const QString declared = meta.value(QStringLiteral("content_sha")).toString().trimmed().toLower();
    if (declared.isEmpty())
        return {false, QStringLiteral("meta 缺内容摘要（无法确认磁盘帧与索引一致）")};
    if (declared != entry.contentSha)
        return {false, QStringLiteral("内容摘要与索引不符")};
    QStringList expected;
    expected.reserve(entry.frames);
    for (int i = 1; i <= entry.frames; ++i)
        expected.append(QStringLiteral("f_%1.webp").arg(i, 4, 10, QLatin1Char('0')));
    if (frameNames != expected)
        return {false, QStringLiteral("帧文件不连续或不完整")};
    return {true, QString()};
}

QStringList coreGaps(const QString &root, const CharacterIndex &index) {
    QStringList gaps;
    QList<ClipEntry> coreClips;
    for (const ClipEntry &clip : index.clips) {
        if (clip.part == QLatin1String("core"))
            coreClips.append(clip);
    }
    if (coreClips.isEmpty())
        return {QStringLiteral("（无 core 段）")};
    QStringList present;
    for (const ClipEntry &clip : coreClips)
        present.append(clip.category);
    for (const QString &category : kCoreRequiredCategories) {
        if (!present.contains(category))
            gaps.append(QStringLiteral("（缺 %1 类动作）").arg(category));
    }
    for (const ClipEntry &clip : coreClips) {
        const QString clipDir = QDir(root).filePath(clip.dir);
        if (!QDir(clipDir).exists()) {
            gaps.append(clip.name);
            continue;
        }
        const QJsonObject meta = readJsonObject(QDir(clipDir).filePath(QStringLiteral("meta.json")), nullptr);
        if (meta.isEmpty()) {
            gaps.append(clip.name);
            continue;
        }
        QStringList frames;
        const QFileInfoList entries = QDir(clipDir).entryInfoList(
            QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : entries)
            frames.append(info.fileName());
        frames.sort();
        const auto result = admissible(clip, meta, frames, kEncoderDesc,
                                       index.fps, index.canvasW, index.canvasH);
        if (!result.first)
            gaps.append(clip.name);
    }
    return gaps;
}

bool setActive(const QString &versionDir) {
    const QDir dir(versionDir);
    CharacterIndex index;
    QString error;
    if (!loadIndex(versionDir, &index, &error))
        return false;
    if (!coreGaps(versionDir, index).isEmpty())
        return false;
    // active.json 在角色根目录（versionDir 的父目录），与旧版口径一致。
    const QString rootPointer =
        QDir(QFileInfo(versionDir).absolutePath()).filePath(kActiveName);
    QSaveFile file(rootPointer);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("use"), dir.dirName()}}).toJson());
    return file.commit();
}

QString activeVersionDir(const QString &base) {
    const QString pointer = QDir(base).filePath(kActiveName);
    if (!QFileInfo::exists(pointer))
        return QString();
    const QJsonObject doc = readJsonObject(pointer, nullptr);
    const QString use = doc.value(QStringLiteral("use")).toString().trimmed();
    if (use.isEmpty() || use == QLatin1String(".") || use == QLatin1String("..")
        || use.contains(QLatin1Char('/')) || use.contains(QLatin1Char('\\')))
        return QString();
    const QString target = QDir(base).filePath(use);
    CharacterIndex index;
    if (!loadIndex(target, &index, nullptr) || !coreGaps(target, index).isEmpty())
        return QString();
    return QDir(target).absolutePath();
}

}  // namespace pet::charpack
