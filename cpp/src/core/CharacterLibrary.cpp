#include "core/CharacterLibrary.h"

#include "core/CharacterPack.h"
#include "core/CharacterRoots.h"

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

/// 递归收集目录下的全部 webm（角色包自带的 `events/<事件>/<片段>.webm` 可以嵌套）。
QList<CharacterClip> listWebmRecursive(const QDir &dir) {
    QList<CharacterClip> clips;
    if (!dir.exists())
        return clips;
    const QFileInfoList entries =
        dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &info : entries) {
        if (info.isDir()) {
            clips += listWebmRecursive(QDir(info.absoluteFilePath()));
        } else if (info.suffix().compare(QLatin1String("webm"), Qt::CaseInsensitive) == 0) {
            clips.append(CharacterClip{info.completeBaseName(), info.absoluteFilePath()});
        }
    }
    return clips;
}

/// 片段名命中任一关键词（不分大小写）——旧版 `_keyword_match`。
bool nameMatches(const QString &name, const QStringList &keywords) {
    const QString lowered = name.toLower();
    for (const QString &keyword : keywords) {
        if (lowered.contains(keyword, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

/// 读 `text_clips.json` 的 `no_mirror` 清单；缺文件 / 解析失败 / 类型不对都不改 ``out``。
void loadNoMirror(const QString &dir, QSet<QString> *out) {
    QFile file(QDir(dir).filePath(QStringLiteral("text_clips.json")));
    if (!file.open(QIODevice::ReadOnly))
        return;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return;
    const QJsonValue names = doc.object().value(QStringLiteral("no_mirror"));
    if (!names.isArray())
        return;
    for (const QJsonValue &value : names.toArray()) {
        if (value.isString())
            out->insert(value.toString());
    }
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
                            QString *error, const QString &userDataDir,
                            const QStringList &legacyRoots) {
    *this = CharacterLibrary();
    m_characterId = canonicalId(characterId);
    if (m_characterId.isEmpty())
        m_characterId = QStringLiteral("dafeiyu");
    if (assetsDir.isEmpty() && userDataDir.isEmpty() && legacyRoots.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("素材目录为空");
        return false;
    }
    // 角色根目录搜索顺序（M4-T93）：用户导入包（M4-T10-7）→ 旧版数据目录已装的角色 /
    // 角色包（只读发现）→ 内置素材库。用户目录与内置素材库保持原口径（包存在但不可
    // 采纳 = 失败关闭，不回退）；旧版根目录里的坏包 / 残缺素材不阻塞回退下一项（旧版
    // resolve_character_video_dir 的「外部失败回退内置」口径）。
    struct Root {
        QString charactersDir;
        bool legacy = false;
    };
    QList<Root> roots;
    if (!userDataDir.isEmpty())
        roots.append({QDir(userDataDir).filePath(QStringLiteral("characters")), false});
    for (const QString &legacyRoot : legacyRoots)
        roots.append({legacyRoot, true});
    if (!assetsDir.isEmpty())
        roots.append({QDir(assetsDir).filePath(QStringLiteral("characters")), false});

    const QStringList dirNames = charroots::characterDirNames(m_characterId);
    const QString keepId = m_characterId;
    const auto reset = [this, &keepId]() {
        *this = CharacterLibrary();
        m_characterId = keepId;
    };
    QString firstError;
    for (const Root &root : roots) {
        // 该根下该角色的目录：当前 id 在前、旧 id（shenshen）兜底（旧版 character_dir_names）。
        for (const QString &dirName : dirNames) {
            const QString base = QDir(root.charactersDir).filePath(dirName);
            if (!QDir(QDir(base).filePath(QStringLiteral("videos"))).exists()
                && !QFileInfo::exists(QDir(base).filePath(charpack::kActiveName)))
                continue;
            // M4-T45：无源帧序列包优先——按活动包指针（active.json）或包根 character.json
            // 发现；命中且通过 core 闭包/采纳闸门则走帧序列播放，否则回退传统 webm 树。
            QString packDir = charpack::activeVersionDir(base);
            if (packDir.isEmpty() && QFileInfo::exists(QDir(base).filePath(charpack::kIndexName)))
                packDir = base;
            if (!packDir.isEmpty()) {
                QString packError;
                if (loadFromPack(packDir, &packError))
                    return true;
                if (firstError.isEmpty())
                    firstError = packError;
                if (!root.legacy) {
                    // 索引存在但不可采纳：不回退 webm（失败关闭），如实报错。
                    if (error != nullptr)
                        *error = packError;
                    return false;
                }
                reset();  // 旧版根里的坏包：清掉半成品，继续下一项
                continue;
            }
            const QString videosDir = QDir(base).filePath(QStringLiteral("videos"));
            QString treeError;
            if (loadWebmTree(videosDir, &treeError))
                return true;
            if (firstError.isEmpty())
                firstError = treeError;
            if (!root.legacy) {
                if (error != nullptr)
                    *error = treeError;
                return false;
            }
            reset();
        }
    }
    if (error != nullptr) {
        *error = firstError.isEmpty()
                     ? QStringLiteral("角色 %1 的素材目录不存在").arg(m_characterId)
                     : firstError;
    }
    return false;
}

QStringList CharacterLibrary::discoverCharacterIds(const QString &assetsDir,
                                                   const QString &userDataDir,
                                                   const QStringList &legacyRoots) {
    QStringList roots;
    if (!assetsDir.isEmpty())
        roots.append(QDir(assetsDir).filePath(QStringLiteral("characters")));
    if (!userDataDir.isEmpty())
        roots.append(QDir(userDataDir).filePath(QStringLiteral("characters")));
    for (const QString &legacyRoot : legacyRoots)
        roots.append(legacyRoot);
    QStringList ids;
    QSet<QString> seen;
    for (const QString &root : roots) {
        const QDir charsDir(root);
        if (!charsDir.exists())
            continue;
        const QFileInfoList dirs =
            charsDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &dirInfo : dirs) {
            const QString id = canonicalId(dirInfo.fileName());
            if (id.isEmpty() || seen.contains(id))
                continue;
            if (!charroots::isUsableCharacterDir(dirInfo.absoluteFilePath()))
                continue;
            seen.insert(id);
            ids.append(id);
        }
    }
    return ids;
}

bool CharacterLibrary::loadWebmTree(const QString &videosDir, QString *error) {
    m_videosDir = videosDir;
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

    // 旧结构 idle_turn（待机 + 转向合并目录）：按关键词拆回待机 / 转向（旧版 build_categories）。
    const QList<CharacterClip> idleTurn =
        listWebm(QDir(videos.filePath(QStringLiteral("idle_turn"))));
    if (m_idle.path.isEmpty() && !idleTurn.isEmpty()) {
        CharacterClip pick = idleTurn.first();
        for (const CharacterClip &clip : idleTurn) {
            if (nameMatches(clip.name, {QStringLiteral("待机"), QStringLiteral("idle"),
                                         QStringLiteral("呼吸")})) {
                pick = clip;
                break;
            }
        }
        m_idle = pick;
    }
    if (m_turns.isEmpty() && !idleTurn.isEmpty()) {
        for (const CharacterClip &clip : idleTurn) {
            if (nameMatches(clip.name,
                            {QStringLiteral("转向"), QStringLiteral("转身"),
                             QStringLiteral("东张西望"), QStringLiteral("turn"),
                             QStringLiteral("回头"), QStringLiteral("转")})) {
                m_turns.append(clip);
            }
        }
        if (m_turns.isEmpty() && idleTurn.size() > 1) {
            for (const CharacterClip &clip : idleTurn) {
                if (clip.name != m_idle.name) {
                    m_turns.append(clip);
                    break;
                }
            }
        }
    }

    if (m_idle.path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("缺少待机动画：%1/idle").arg(m_videosDir);
        return false;
    }

    // 旧版 catalog.build_categories：random/ 与**未知分类目录**（含角色包自带的
    // events/*）都进随机动作池——按 videos 下一级目录名归类，目录内容递归收集。
    static const QSet<QString> knownCategories = {
        QStringLiteral("idle"),      QStringLiteral("idle_turn"),
        QStringLiteral("turn"),      QStringLiteral("move"),
        QStringLiteral("click"),     QStringLiteral("drag"),
        QStringLiteral("random")};
    const QFileInfoList subdirs =
        videos.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &sub : subdirs) {
        if (knownCategories.contains(sub.fileName().toLower()))
            continue;
        for (const CharacterClip &clip : listWebmRecursive(QDir(sub.absoluteFilePath())))
            appendRandom(clip);
    }
    // 文件名含「原地」的移动素材只播姿态、不位移（用户反馈：原地动画带着窗口跑是 bug 观感）。
    demoteInPlaceMoves();
    loadNoMirror(m_videosDir, &m_noMirror);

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
        } else {
            // 索引里的未知分类（角色包自带的 events/*）：旧版口径进随机动作池。
            appendRandom(clip);
        }
    }
    if (m_idle.path.isEmpty()) {
        if (error != nullptr)
            *error = QStringLiteral("角色包缺少采纳通过的待机动画：%1").arg(packDir);
        return false;
    }
    demoteInPlaceMoves();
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
    loadNoMirror(packDir, &m_noMirror);
}

void CharacterLibrary::appendRandom(const CharacterClip &clip) {
    for (const CharacterClip &existing : m_random) {
        if (existing.name == clip.name)
            return;
    }
    m_random.append(clip);
}

void CharacterLibrary::demoteInPlaceMoves() {
    for (int i = m_moves.size() - 1; i >= 0; --i) {
        if (!m_moves.at(i).name.contains(QStringLiteral("原地")))
            continue;
        appendRandom(m_moves.at(i));
        m_moves.removeAt(i);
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

QString CharacterLibrary::manifestDisplayName(const QString &assetsDir,
                                               const QString &userDataDir,
                                               const QString &characterId,
                                               const QStringList &legacyRoots) {
    const QString cid = canonicalId(characterId);
    if (cid.isEmpty())
        return QString();
    auto readName = [](const QString &path) -> QString {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QString();
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        if (!doc.isObject())
            return QString();
        return doc.object().value(QStringLiteral("name")).toString().trimmed();
    };
    // 名称展示只看 active.json 指向的文件夹，不要求索引/帧完全可播（避免坏包连名字都丢）。
    auto activeFolder = [](const QString &base) -> QString {
        QFile pointer(QDir(base).filePath(charpack::kActiveName));
        if (!pointer.open(QIODevice::ReadOnly))
            return QString();
        const QJsonDocument doc = QJsonDocument::fromJson(pointer.readAll());
        if (!doc.isObject())
            return QString();
        const QString use = doc.object().value(QStringLiteral("use")).toString().trimmed();
        if (use.isEmpty() || use == QLatin1String(".") || use == QLatin1String("..")
            || use.contains(QLatin1Char('/')) || use.contains(QLatin1Char('\\')))
            return QString();
        return QDir(base).filePath(use);
    };
    QStringList roots;
    if (!userDataDir.isEmpty())
        roots.append(QDir(userDataDir).filePath(QStringLiteral("characters")));
    roots.append(legacyRoots);
    if (!assetsDir.isEmpty())
        roots.append(QDir(assetsDir).filePath(QStringLiteral("characters")));
    for (const QString &root : roots) {
        for (const QString &dirName : charroots::characterDirNames(cid)) {
            const QDir base(QDir(root).filePath(dirName));
            const QString packDir = activeFolder(base.absolutePath());
            if (!packDir.isEmpty()) {
                const QString name = readName(QDir(packDir).filePath(QStringLiteral("manifest.json")));
                if (!name.isEmpty())
                    return name;
            }
            const QString videosName = readName(
                QDir(base.filePath(QStringLiteral("videos"))).filePath(QStringLiteral("manifest.json")));
            if (!videosName.isEmpty())
                return videosName;
            const QString rootName = readName(base.filePath(QStringLiteral("manifest.json")));
            if (!rootName.isEmpty())
                return rootName;
        }
    }
    return QString();
}

}  // namespace pet
