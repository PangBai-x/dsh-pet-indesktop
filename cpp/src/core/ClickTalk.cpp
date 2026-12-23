#include "core/ClickTalk.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QSet>

#include <algorithm>

namespace pet::clicktalk {

QString canonicalCharacterId(const QString &characterId) {
    const QString id = characterId.trimmed();
    if (id == QLatin1String("shenshen"))
        return QStringLiteral("dafeiyu");
    return id;
}

QJsonObject cleanProfiles(const QJsonObject &raw) {
    QJsonObject cleaned;
    for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
        const QString cid = canonicalCharacterId(it.key());
        const QJsonValue value = it.value();
        if (!value.isObject() || cid.isEmpty() || cleaned.contains(cid))
            continue;
        QJsonObject profile = value.toObject();
        const QJsonValue bindingsValue = profile.value(QStringLiteral("click_talk_bindings"));
        QJsonObject bindings;
        if (bindingsValue.isObject()) {
            const QJsonObject bindingsObj = bindingsValue.toObject();
            for (auto bit = bindingsObj.constBegin(); bit != bindingsObj.constEnd(); ++bit) {
                if (!bit.value().isArray())
                    continue;
                QStringList lines;
                for (const QJsonValue line : bit.value().toArray()) {
                    if (!line.isString())
                        continue;
                    const QString text = line.toString().trimmed().left(120);
                    if (!text.isEmpty() && !lines.contains(text))
                        lines.append(text);
                    if (lines.size() >= 50)
                        break;
                }
                if (!lines.isEmpty()) {
                    QJsonArray arr;
                    for (const QString &line : lines)
                        arr.append(line);
                    bindings.insert(bit.key(), arr);
                }
            }
        }
        profile.insert(QStringLiteral("click_talk_bindings"), bindings);
        cleaned.insert(cid, profile);
    }
    return cleaned;
}

Bindings bindingsFor(const QJsonObject &profiles, const QString &characterId) {
    const QJsonValue profile = profiles.value(canonicalCharacterId(characterId));
    Bindings result;
    if (!profile.isObject())
        return result;
    const QJsonValue raw = profile.toObject().value(QStringLiteral("click_talk_bindings"));
    if (!raw.isObject())
        return result;
    const QJsonObject rawObj = raw.toObject();
    for (auto it = rawObj.constBegin(); it != rawObj.constEnd(); ++it) {
        if (!it.value().isArray())
            continue;
        QStringList lines;
        for (const QJsonValue line : it.value().toArray()) {
            if (line.isString() && !line.toString().trimmed().isEmpty())
                lines.append(line.toString().trimmed());
        }
        if (!lines.isEmpty())
            result.insert(it.key(), lines);
    }
    return result;
}

QStringList linesFor(const QJsonObject &profiles, const QString &characterId,
                     const QString &actionId) {
    return bindingsFor(profiles, characterId).value(actionId);
}

QJsonObject setBindings(const QJsonObject &profiles, const QString &characterId,
                        const Bindings &bindings) {
    QJsonObject out = profiles;
    const QString cid = canonicalCharacterId(characterId);
    QJsonObject profile = out.value(cid).isObject() ? out.value(cid).toObject() : QJsonObject();
    QJsonObject raw;
    for (auto it = bindings.constBegin(); it != bindings.constEnd(); ++it) {
        QJsonArray arr;
        for (const QString &line : it.value())
            arr.append(line);
        raw.insert(it.key(), arr);
    }
    profile.insert(QStringLiteral("click_talk_bindings"), raw);
    out.insert(cid, profile);
    return cleanProfiles(out);
}

QStringList discoverClickNames(const QString &assetsDir, const QString &characterId) {
    const QString cid = canonicalCharacterId(characterId);
    QSet<QString> names;
    for (const QString &dirName : {cid, QStringLiteral("shenshen")}) {
        if (dirName == QLatin1String("shenshen") && cid != QLatin1String("dafeiyu"))
            continue;
        const QDir clickDir(QDir(assetsDir).filePath(
            QStringLiteral("characters/%1/videos/click").arg(dirName)));
        for (const QFileInfo &info : clickDir.entryInfoList(
                 {QStringLiteral("*.webm"), QStringLiteral("*.gif")},
                 QDir::Files | QDir::Readable)) {
            const QString stem = info.completeBaseName();
            if (!stem.isEmpty())
                names.insert(stem);
        }
    }
    if (!names.isEmpty()) {
        QStringList sorted(names.begin(), names.end());
        std::sort(sorted.begin(), sorted.end());
        return sorted;
    }
    // 目录缺失回退旧版 catalog.CLICKS（与旧版 click_talk_dialog._discover_click_names 一致）。
    return {QStringLiteral("点击回应 - 开心跃动"),
            QStringLiteral("点击回应 - 害羞惊讶"),
            QStringLiteral("点击回应 - 傲娇生气（侧身展示）")};
}

QString pickText(const QJsonObject &profiles, const QString &characterId,
                 const QString &actionId, const QStringList &globalTexts,
                 QRandomGenerator *rng) {
    QRandomGenerator *generator = rng != nullptr ? rng : QRandomGenerator::global();
    const QStringList bound = linesFor(profiles, characterId, actionId);
    if (!bound.isEmpty())
        return bound.at(generator->bounded(static_cast<int>(bound.size())));
    QStringList global;
    for (const QString &raw : globalTexts) {
        const QString text = raw.trimmed();
        if (!text.isEmpty())
            global.append(text);
    }
    if (global.isEmpty())
        return QString();
    return global.at(generator->bounded(static_cast<int>(global.size())));
}

QStringList collectAllLines(const QStringList &globalTexts, const QJsonObject &profiles) {
    QStringList out;
    auto add = [&out](const QString &raw) {
        const QString text = raw.trimmed();
        if (!text.isEmpty() && !out.contains(text))
            out.append(text);
    };
    for (const QString &text : globalTexts)
        add(text);
    for (auto it = profiles.constBegin(); it != profiles.constEnd(); ++it) {
        const Bindings bindings = bindingsFor(profiles, it.key());
        for (auto bit = bindings.constBegin(); bit != bindings.constEnd(); ++bit)
            for (const QString &line : bit.value())
                add(line);
    }
    return out;
}

}  // namespace pet::clicktalk
