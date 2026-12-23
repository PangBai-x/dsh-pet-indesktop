#include "core/CharacterLibrary.h"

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
    if (!userDataDir.isEmpty()) {
        const QString userCharDir = QDir(userDataDir)
                                        .filePath(QStringLiteral("characters/%1")
                                                      .arg(m_characterId));
        if (QDir(QDir(userCharDir).filePath(QStringLiteral("videos"))).exists())
            charDir = userCharDir;
    }
    if (charDir.isEmpty() && !assetsDir.isEmpty())
        charDir = QDir(assetsDir)
                      .filePath(QStringLiteral("characters/%1").arg(m_characterId));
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
