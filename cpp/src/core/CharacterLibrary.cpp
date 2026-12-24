#include "core/CharacterLibrary.h"

#include "core/CharacterPack.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace pet {

namespace {

QList<CharacterClip> listWebm(const QDir &dir) {
    QList<CharacterClip> clips;
    if (!dir.exists())
        return clips;
    const QStringList files =
        dir.entryList(QStringList{QStringLiteral("*.webm")}, QDir::Files, QDir::Name);
    for (const QString &name : files) {
        const QString stem = QFileInfo(name).completeBaseName();
        clips.append(CharacterClip{stem, dir.filePath(name)});
    }
    return clips;
}

QRect boxFromJson(const QJsonObject &obj, const QString &key) {
    const QJsonValue value = obj.value(key);
    if (!value.isArray())
        return QRect();
    const QJsonArray arr = value.toArray();
    if (arr.size() != 4)
        return QRect();
    for (const QJsonValue &v : arr) {
        if (!v.isDouble())
            return QRect();
    }
    const int x = arr.at(0).toInt();
    const int y = arr.at(1).toInt();
    const int w = arr.at(2).toInt() - x;
    const int h = arr.at(3).toInt() - y;
    if (w <= 0 || h <= 0)
        return QRect();
    return QRect(x, y, w, h);
}

}  // namespace

QString CharacterLibrary::canonicalId(const QString &id) {
    const QString trimmed = id.trimmed();
    if (trimmed == QLatin1String("shenshen"))
        return QStringLiteral("dafeiyu");
    return trimmed;
}

int CharacterLibrary::totalClipCount() const {
    return m_clicks.size() + m_turns.size() + m_moves.size() + m_random.size()
           + (m_idle.path.isEmpty() ? 0 : 1) + (m_drag.path.isEmpty() ? 0 : 1);
}

bool CharacterLibrary::load(const QString &assetsDir, const QString &characterId,
                            QString *error, const QString &userDataDir) {
    *this = CharacterLibrary();
    m_characterId = canonicalId(characterId);
    if (m_characterId.isEmpty())
        m_characterId = QStringLiteral("dafeiyu");
    if (assetsDir.isEmpty() && userDataDir.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("素材目录为空");
        return false;
    }
    // 角色目录搜索顺序：用户导入包（M4-T10-7）优先，回退内置素材库。
    QString charDir;
    const QString userBase = userDataDir.isEmpty()
                                 ? QString()
                                 : QDir(userDataDir)
                                       .filePath(QStringLiteral("characters/%1")
                                                     .arg(m_characterId));
    if (!userBase.isEmpty()
        && (QDir(QDir(userBase).filePath(QStringLiteral("videos"))).exists()
            || QFileInfo::exists(QDir(userBase).filePath(charpack::kActiveName))))
        charDir = userBase;
    if (charDir.isEmpty() && !assetsDir.isEmpty())
        charDir = QDir(assetsDir)
                      .filePath(QStringLiteral("characters/%1").arg(m_characterId));
    // M4-T45：无源帧序列包优先——按活动包指针（active.json）或包根 character.json
    // 发现；命中且通过 core 闭包/采纳闸门则走帧序列播放，否则回退传统 webm 树。
    QString packDir;
    if (!userBase.isEmpty())
        packDir = charpack::activeVersionDir(userBase);
    if (packDir.isEmpty() && !charDir.isEmpty()
        && QFileInfo::exists(QDir(charDir).filePath(charpack::kIndexName)))
        packDir = charDir;
    if (!packDir.isEmpty()) {
        QString packError;
        if (loadFromPack(packDir, &packError))
            return true;
        if (error != nullptr)
            *error = packError;
        // 索引存在但不可采纳：不回退 webm（失败关闭），如实报错。
        return false;
    }
    if (charDir.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("角色 %1 的素材目录不存在").arg(m_characterId);
        return false;
    }
    m_videosDir = QDir(charDir).filePath(QStringLiteral("videos"));
    if (!QDir(m_videosDir).exists()) {
        if (error != nullptr)
            *error = QStringLiteral("角色视频目录不存在：%1").arg(m_videosDir);
        m_videosDir.clear();
        return false;
    }

    const QDir videos(m_videosDir);
    const QList<CharacterClip> idle = listWebm(QDir(videos.filePath(QStringLiteral("idle"))));
    if (!idle.isEmpty())
        m_idle = idle.first();
    m_clicks = listWebm(QDir(videos.filePath(QStringLiteral("click"))));
    const QList<CharacterClip> drag = listWebm(QDir(videos.filePath(QStringLiteral("drag"))));
    if (!drag.isEmpty())
        m_drag = drag.first();
    m_turns = listWebm(QDir(videos.filePath(QStringLiteral("turn"))));
    m_moves = listWebm(QDir(videos.filePath(QStringLiteral("move"))));
    m_random = listWebm(QDir(videos.filePath(QStringLiteral("random"))));

    if (m_idle.path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("缺少待机动画：%1/idle").arg(m_videosDir);
        return false;
    }

    // manifest.json（可选）：显示名与身体/头部框（包像素 = 640×360 画布坐标）。
    m_displayName = m_characterId;
    QFile manifestFile(QDir(m_videosDir).filePath(QStringLiteral("manifest.json")));
    if (manifestFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(manifestFile.readAll());
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
            if (!name.isEmpty())
                m_displayName = name;
            m_themeColor = obj.value(QStringLiteral("theme_color")).toString().trimmed();
            m_bodyBox = boxFromJson(obj, QStringLiteral("body_box"));
            m_headBox = boxFromJson(obj, QStringLiteral("head_box"));
        }
    }

    // move_strides.json（可选）：每移动动画的步幅与圈内逐帧位移曲线。
    // "_comment" 等非对象/无 stride 项直接忽略（与旧版库加载口径一致）。
    QFile stridesFile(QDir(m_videosDir).filePath(QStringLiteral("move_strides.json")));
    if (stridesFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(stridesFile.readAll());
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                if (!it.value().isObject())
                    continue;
                const QJsonObject entry = it.value().toObject();
                const QJsonValue strideValue = entry.value(QStringLiteral("stride"));
                if (!strideValue.isDouble() || strideValue.toDouble() <= 0.0)
                    continue;
                MoveMotion motion;
                motion.stridePx = strideValue.toDouble();
                const QJsonValue curveValue = entry.value(QStringLiteral("curve"));
                if (curveValue.isArray()) {
                    const QJsonArray arr = curveValue.toArray();
                    QVector<double> curve;
                    curve.reserve(arr.size());
                    bool allNumbers = true;
                    for (const QJsonValue &v : arr) {
                        if (!v.isDouble()) {
                            allNumbers = false;
                            break;
                        }
                        curve.append(v.toDouble());
                    }
                    if (allNumbers && curve.size() >= 2)
                        motion.curve = curve;
                }
                m_moveMotions.insert(it.key(), motion);
            }
        }
    }
    return true;
}

bool CharacterLibrary::loadFromPack(const QString &packDir, QString *error) {
    charpack::CharacterIndex index;
    QString indexError;
    if (!charpack::loadIndex(packDir, &index, &indexError)) {
        if (error != nullptr)
            *error = indexError.isEmpty()
                         ? QStringLiteral("角色包没有 character.json：%1").arg(packDir)
                         : indexError;
        return false;
    }
    // core 闭包闸门：只认可玩性闭环的包（点击/拖拽/走路等不缺）。
    const QStringList gaps = charpack::coreGaps(packDir, index);
    if (!gaps.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("角色包 core 不闭环：%1").arg(gaps.join(QStringLiteral("、")));
        return false;
    }
    m_videosDir = packDir;
    m_displayName = index.name.isEmpty() ? m_characterId : index.name;
    // 逐 clip 过采纳闸门（失败关闭：坏段不进候选池，留 warning 不掀翻整库）。
    const QDir packRoot(packDir);
    for (const charpack::ClipEntry &entry : index.clips) {
        const QString clipDir = packRoot.filePath(entry.dir);
        QFile metaFile(QDir(clipDir).filePath(QStringLiteral("meta.json")));
        QJsonObject meta;
        if (metaFile.open(QIODevice::ReadOnly)) {
            QJsonParseError parseError;
            const QJsonDocument doc = QJsonDocument::fromJson(metaFile.readAll(), &parseError);
            if (parseError.error == QJsonParseError::NoError && doc.isObject())
                meta = doc.object();
        }
        QStringList frames;
        const QFileInfoList infos = QDir(clipDir).entryInfoList(
            QStringList{QStringLiteral("f_*.webp")}, QDir::Files, QDir::Name);
        for (const QFileInfo &info : infos)
            frames.append(info.fileName());
        frames.sort();
        const auto accepted = charpack::admissible(
            entry, meta, frames, charpack::kEncoderDesc,
            index.fps, index.canvasW, index.canvasH);
        if (!accepted.first) {
            qWarning().noquote() << "角色包 clip 未通过采纳闸门：" << entry.name << accepted.second;
            continue;
        }
        const CharacterClip clip{entry.name, clipDir};
        if (entry.category == QLatin1String("idle")) {
            if (m_idle.path.isEmpty())
                m_idle = clip;
        } else if (entry.category == QLatin1String("click")) {
            m_clicks.append(clip);
        } else if (entry.category == QLatin1String("drag")) {
            if (m_drag.path.isEmpty())
                m_drag = clip;
        } else if (entry.category == QLatin1String("turn")) {
            m_turns.append(clip);
        } else if (entry.category == QLatin1String("move")) {
            m_moves.append(clip);
        } else if (entry.category == QLatin1String("random")) {
            m_random.append(clip);
        }
    }
    if (m_idle.path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("角色包缺少采纳通过的待机动画：%1").arg(packDir);
        return false;
    }
    loadPackSidecars(packDir);
    return true;
}

void CharacterLibrary::loadPackSidecars(const QString &packDir) {
    // manifest.json（可选）：主题色、身体/头部框。
    QFile manifestFile(QDir(packDir).filePath(QStringLiteral("manifest.json")));
    if (manifestFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(manifestFile.readAll());
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
            if (!name.isEmpty())
                m_displayName = name;
            m_themeColor = obj.value(QStringLiteral("theme_color")).toString().trimmed();
            m_bodyBox = boxFromJson(obj, QStringLiteral("body_box"));
            m_headBox = boxFromJson(obj, QStringLiteral("head_box"));
        }
    }
    // move_strides.json（可选）：步幅与圈内位移曲线。
    QFile stridesFile(QDir(packDir).filePath(QStringLiteral("move_strides.json")));
    if (stridesFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(stridesFile.readAll());
        if (doc.isObject()) {
            const QJsonObject obj = doc.object();
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                if (!it.value().isObject())
                    continue;
                const QJsonObject entry = it.value().toObject();
                const QJsonValue strideValue = entry.value(QStringLiteral("stride"));
                if (!strideValue.isDouble() || strideValue.toDouble() <= 0.0)
                    continue;
                MoveMotion motion;
                motion.stridePx = strideValue.toDouble();
                const QJsonValue curveValue = entry.value(QStringLiteral("curve"));
                if (curveValue.isArray()) {
                    const QJsonArray arr = curveValue.toArray();
                    QVector<double> curve;
                    curve.reserve(arr.size());
                    bool allNumbers = true;
                    for (const QJsonValue &v : arr) {
                        if (!v.isDouble()) {
                            allNumbers = false;
                            break;
                        }
                        curve.append(v.toDouble());
                    }
                    if (allNumbers && curve.size() >= 2)
                        motion.curve = curve;
                }
                m_moveMotions.insert(it.key(), motion);
            }
        }
    }
}

double CharacterLibrary::moveStride(const QString &clipName) const {
    const auto it = m_moveMotions.constFind(clipName);
    if (it != m_moveMotions.constEnd() && it.value().stridePx > 0.0)
        return it.value().stridePx;
    return 120.0;
}

QVector<double> CharacterLibrary::moveCurve(const QString &clipName) const {
    const auto it = m_moveMotions.constFind(clipName);
    if (it != m_moveMotions.constEnd())
        return it.value().curve;
    return QVector<double>();
}

}  // namespace pet
