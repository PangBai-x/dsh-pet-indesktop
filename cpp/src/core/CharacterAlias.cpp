#include "core/CharacterAlias.h"

#include "core/PackRegistry.h"

namespace pet::charalias {

QHash<QString, QString> cleanAliases(const QJsonValue &raw) {
    QHash<QString, QString> out;
    if (!raw.isObject())
        return out;
    const QJsonObject obj = raw.toObject();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString cid = packreg::canonicalCharacterId(it.key().trimmed());
        if (cid.isEmpty())
            continue;
        // 规范键已存在时以规范键为准（旧键不覆盖）。
        if (out.contains(cid) && it.key() != cid)
            continue;
        QString name = it.value().toString().trimmed().left(kMaxAliasLength);
        if (name.isEmpty())
            out.remove(cid);
        else
            out.insert(cid, name);
    }
    return out;
}

QJsonObject toJson(const QHash<QString, QString> &aliases) {
    QJsonObject obj;
    for (auto it = aliases.constBegin(); it != aliases.constEnd(); ++it) {
        const QString name = it.value().trimmed().left(kMaxAliasLength);
        if (!name.isEmpty())
            obj.insert(it.key(), name);
    }
    return obj;
}

QString displayName(const QString &characterId, const QString &fallback,
                    const QHash<QString, QString> &aliases) {
    const QString alias = aliases.value(packreg::canonicalCharacterId(characterId.trimmed())).trimmed();
    return alias.isEmpty() ? fallback : alias;
}

void setAlias(QHash<QString, QString> *aliases, const QString &characterId,
              const QString &name) {
    if (aliases == nullptr)
        return;
    const QString cid = packreg::canonicalCharacterId(characterId.trimmed());
    if (cid.isEmpty())
        return;
    const QString cleaned = name.trimmed().left(kMaxAliasLength);
    if (cleaned.isEmpty())
        aliases->remove(cid);
    else
        aliases->insert(cid, cleaned);
}

}  // namespace pet::charalias
