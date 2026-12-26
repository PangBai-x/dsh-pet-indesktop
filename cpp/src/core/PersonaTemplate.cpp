#include "core/PersonaTemplate.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>

#include "core/PersonaPhrases.h"
#include "core/PersonaTemplateData.h"

namespace pet::personatemplate {

QStringList eventKeys() {
    const QJsonObject preset = persona::builtinPreset(QStringLiteral("legacy"));
    QStringList keys = preset.keys();
    keys.sort();
    return keys;
}

namespace {
QJsonObject dataObject(const char *json) {
    return QJsonDocument::fromJson(QByteArray(json)).object();
}
QStringList stringList(const QJsonObject &obj, const QString &key) {
    QStringList out;
    for (const QJsonValue &v : obj.value(key).toArray()) {
        if (v.isString())
            out.append(v.toString());
    }
    return out;
}
}  // namespace

QJsonObject buildTemplate(const QJsonObject &phrases, const QString &mode,
                          const QStringList &agentKeys) {
    const QStringList keys = eventKeys();
    const QJsonObject variables = dataObject(data::kVariablesJson);
    const QJsonObject upstreamFields = dataObject(data::kUpstreamFieldsJson);
    const QJsonObject displayHints = dataObject(data::kDisplayHintsJson);
    const QJsonObject eventSources = dataObject(data::kEventSourcesJson);
    const QJsonObject descriptions = dataObject(data::kEventDescriptionsJson);
    const QJsonObject parameters = dataObject(data::kParametersJson);
    const QJsonObject guide = dataObject(data::kExportGuideJson);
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
               QStringLiteral("Pet 全部弹窗/气泡内容模板，供 AI 依角色卡从零撰写台词（纯字段参考，当前配置不携带）。"
                              "三层覆盖链（custom 模式、按正在活动的 Agent 路由）：agents[Agent][事件] → "
                              "global(顶层 phrases)[事件] → 内置默认；留空即继承上一层。每个 entries 项的 "
                              "parameters 是该项上游方法显式注入的参数（保证可用），其余可读上游字段见顶层 "
                              "upstream（仅事件同轮可读）；条件参数上游缺失时渲染端自动隐藏，无需写回退。"));
    doc.insert(QStringLiteral("variables"), variables);
    doc.insert(QStringLiteral("upstream"), QJsonObject{
        {QStringLiteral("description"),
         QStringLiteral("模板渲染会自动合并最近一条上游事件记录的字段（审批/提问/模型访问失败/工具/失败类文案与记录同轮触发，字段可靠；状态机与本地检测触发的文案不保证有记录），并保留完整对象于 payload/data。显式别名（如 name、command）优先。")},
        {QStringLiteral("fields"), upstreamFields},
        {QStringLiteral("wildcards"),
         QJsonArray{QStringLiteral("{任意顶层字段}"), QStringLiteral("{payload.嵌套字段}"),
                    QStringLiteral("{data.嵌套字段}"), QStringLiteral("{questions[0][options][0][label]}")}},
        {QStringLiteral("privacy"),
         QStringLiteral("仅建议展示脱敏后的状态/元数据；不要把代码、命令全文或文件内容写入模板文案。")}});
    doc.insert(QStringLiteral("phrases"), global);
    QJsonArray entries;
    for (const QString &key : keys) {
        QJsonObject entry;
        entry.insert(QStringLiteral("key"), key);
        entry.insert(QStringLiteral("description"),
                     descriptions.value(key).toString(key));
        QJsonArray sources;
        for (const QString &source : stringList(eventSources, key))
            sources.append(source);
        entry.insert(QStringLiteral("sources"), sources);
        QJsonArray params;
        for (const QString &param : stringList(parameters, key))
            params.append(param);
        entry.insert(QStringLiteral("parameters"), params);
        entry.insert(QStringLiteral("displayHint"), displayHints.value(key).toString());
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
    QJsonObject out;
    out.insert(QStringLiteral("_说明"), guide);
    for (auto it = doc.constBegin(); it != doc.constEnd(); ++it)
        out.insert(it.key(), it.value());
    return out;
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
