#include "core/PersonaTemplate.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include "core/PersonaPhrases.h"

namespace pet::personatemplate {

QStringList eventKeys() {
    const QJsonObject preset = persona::builtinPreset(QStringLiteral("legacy"));
    QStringList keys = preset.keys();
    keys.sort();
    return keys;
}

QJsonObject buildTemplate(const QJsonObject &phrases, const QString &mode,
                          const QStringList &agentKeys) {
    const QStringList keys = eventKeys();
    // 展平当前 global 层（旧扁平或 {global, agents} 均支持）
    QJsonObject global;
    const bool layered = phrases.contains(QStringLiteral("global"))
                         || phrases.contains(QStringLiteral("agents"));
    const QJsonObject src = layered ? phrases.value(QStringLiteral("global")).toObject()
                                    : phrases;
    for (const QString &key : keys) {
        QJsonArray variants;
        const QJsonValue v = src.value(key);
        if (v.isArray()) {
            for (const QJsonValue &item : v.toArray()) {
                if (item.isString() && !item.toString().trimmed().isEmpty())
                    variants.append(item.toString().trimmed());
                if (variants.size() >= 8)
                    break;
            }
        } else if (v.isString() && !v.toString().trimmed().isEmpty()) {
            variants.append(v.toString().trimmed());
        }
        global.insert(key, variants);
    }
    QJsonObject doc;
    doc.insert(QStringLiteral("template"), QString::fromLatin1(kVersion));
    doc.insert(QStringLiteral("mode"), mode.isEmpty() ? QStringLiteral("custom") : mode);
    doc.insert(QStringLiteral("name"), QStringLiteral("我的角色台词"));
    doc.insert(QStringLiteral("description"),
               QStringLiteral("Pet 全部弹窗/气泡内容模板，供 AI 依角色卡改写台词。"
                              "三层覆盖链（custom 模式、按活动 Agent 路由）："
                              "agents[Agent][事件] → global(顶层 phrases)[事件] → 内置默认；留空即继承上一层。"));
    doc.insert(QStringLiteral("phrases"), global);
    QJsonArray entries;
    for (const QString &key : keys) {
        QJsonObject entry;
        entry.insert(QStringLiteral("key"), key);
        entry.insert(QStringLiteral("phrases"), global.value(key));
        entries.append(entry);
    }
    doc.insert(QStringLiteral("entries"), entries);
    if (!agentKeys.isEmpty()) {
        QJsonObject agents;
        for (const QString &agentKey : agentKeys) {
            if (agentKey.trimmed().isEmpty())
                continue;
            QJsonObject scaffold;
            for (const QString &key : keys)
                scaffold.insert(key, QJsonArray());
            agents.insert(agentKey.trimmed(), scaffold);
        }
        doc.insert(QStringLiteral("agents"), agents);
    }
    return doc;
}

ImportResult parseTemplate(const QString &json) {
    ImportResult result;
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8(), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        result.error = QStringLiteral("JSON 模板无效：%1").arg(error.errorString());
        return result;
    }
    const QJsonObject root = doc.object();
    const QString version = root.value(QStringLiteral("template")).toString().trimmed();
    if (!version.isEmpty() && !version.startsWith(QLatin1String("persona-phrases/"))) {
        result.error = QStringLiteral("不是兼容的 persona-phrases 模板：%1").arg(version);
        return result;
    }
    QJsonObject phrases = root.value(QStringLiteral("phrases")).toObject();
    if (phrases.isEmpty())
        phrases = root.value(QStringLiteral("dialogue_phrases")).toObject();
    const QJsonArray entries = root.value(QStringLiteral("entries")).toArray();
    if (phrases.isEmpty() && entries.isEmpty()) {
        result.error = QStringLiteral("模板缺少 phrases 对象");
        return result;
    }
    // entries[].phrases 兜底（顶层 phrases 缺失/为空的 key 用 entries 补齐）
    for (const QJsonValue &item : entries) {
        if (!item.isObject())
            continue;
        const QJsonObject entry = item.toObject();
        const QString key = entry.value(QStringLiteral("key")).toString().trimmed();
        if (key.isEmpty())
            continue;
        const QJsonValue top = phrases.value(key);
        const bool hasTop = (top.isArray() && !top.toArray().isEmpty())
                            || (top.isString() && !top.toString().trimmed().isEmpty());
        if (hasTop)
            continue;
        if (entry.contains(QStringLiteral("phrases")))
            phrases.insert(key, entry.value(QStringLiteral("phrases")));
    }
    QJsonObject normalized = persona::normalizeDialoguePhrases(phrases);
    persona::migrateDialoguePhrases(normalized);
    // agents 层保留（规范化每个 Agent 的事件表）
    const QJsonObject agents = root.value(QStringLiteral("agents")).toObject();
    if (!agents.isEmpty()) {
        QJsonObject cleanAgents;
        for (auto it = agents.constBegin(); it != agents.constEnd(); ++it) {
            const QString agentKey = it.key().trimmed();
            if (agentKey.isEmpty() || !it.value().isObject())
                continue;
            cleanAgents.insert(agentKey, persona::normalizeDialoguePhrases(it.value().toObject()));
        }
        QJsonObject merged;
        merged.insert(QStringLiteral("global"), normalized);
        merged.insert(QStringLiteral("agents"), cleanAgents);
        normalized = merged;
    }
    result.ok = true;
    result.phrases = normalized;
    return result;
}

}  // namespace pet::personatemplate
