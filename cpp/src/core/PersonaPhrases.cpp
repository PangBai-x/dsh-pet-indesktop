#include "core/PersonaPhrases.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>

namespace pet::persona {

namespace presets_data {
const char *legacyPresetJson();
const char *whaleMaidPresetJson();
}  // namespace presets_data

namespace {

constexpr int kMaxVariants = 8;
constexpr int kMaxChars = 240;

QStringList variantsFromValue(const QJsonValue &value)
{
    QStringList variants;
    if (value.isArray()) {
        for (const QJsonValue &item : value.toArray()) {
            if (!item.isString())
                continue;
            const QString text = item.toString().trimmed().left(kMaxChars);
            if (!text.isEmpty())
                variants.append(text);
            if (variants.size() >= kMaxVariants)
                break;
        }
    } else if (value.isString()) {
        const QString text = value.toString().trimmed().left(kMaxChars);
        if (!text.isEmpty())
            variants.append(text);
    }
    return variants;
}

const QJsonObject &presetCache(const QString &mode)
{
    static QHash<QString, QJsonObject> cache;
    auto it = cache.find(mode);
    if (it != cache.end())
        return it.value();
    const char *raw = nullptr;
    if (mode == QLatin1String("legacy"))
        raw = presets_data::legacyPresetJson();
    else if (mode == QLatin1String("whale_maid"))
        raw = presets_data::whaleMaidPresetJson();
    QJsonObject parsed;
    if (raw != nullptr) {
        const QJsonObject obj = QJsonDocument::fromJson(QByteArray(raw)).object();
        // 清洗成 {event: [variants]} 的规范形态（与旧版 _clean_preset_events 一致）
        for (auto it2 = obj.constBegin(); it2 != obj.constEnd(); ++it2) {
            const QString key = it2.key().trimmed();
            if (key.isEmpty())
                continue;
            const QStringList variants = variantsFromValue(it2.value());
            if (!variants.isEmpty())
                parsed.insert(key, QJsonArray::fromStringList(variants));
        }
    }
    return cache.insert(mode, parsed).value();
}

QStringList variantsFromJson(const QJsonValue &value)
{
    QStringList variants;
    if (value.isArray()) {
        for (const QJsonValue &item : value.toArray()) {
            if (!item.isString())
                continue;
            const QString text = item.toString().trimmed();
            if (!text.isEmpty())
                variants.append(text);
        }
    } else if (value.isString()) {
        const QString text = value.toString().trimmed();
        if (!text.isEmpty())
            variants.append(text);
    }
    return variants;
}

void migrateNode(QJsonObject &node)
{
    static const QList<QPair<QString, QString>> kKeyMigrations = {
        {QStringLiteral("rate_limit.one"), QStringLiteral("model_access.one")},
        {QStringLiteral("rate_limit.many"), QStringLiteral("model_access.many")},
    };
    for (const auto &migration : kKeyMigrations) {
        if (!node.contains(migration.first))
            continue;
        if (node.contains(migration.second)) {
            node.remove(migration.first);  // 新键已存在：以新配置为准
        } else {
            const QJsonValue value = node.take(migration.first);
            node.insert(migration.second, value);
        }
    }
    auto replacePlaceholders = [](QString text) {
        text.replace(QStringLiteral("{source}"), QStringLiteral("{failureType}"));
        text.replace(QStringLiteral("{errorText}"), QStringLiteral("{errorMessage}"));
        return text;
    };
    for (auto it = node.begin(); it != node.end(); ++it) {
        if (it.value().isString()) {
            it.value() = replacePlaceholders(it.value().toString());
        } else if (it.value().isArray()) {
            QJsonArray array = it.value().toArray();
            for (int i = 0; i < array.size(); ++i) {
                if (array.at(i).isString())
                    array[i] = replacePlaceholders(array.at(i).toString());
            }
            it.value() = array;
        } else if (it.value().isObject()) {
            QJsonObject child = it.value().toObject();
            migrateNode(child);
            it.value() = child;
        }
    }
}

}  // namespace

QStringList builtinModes()
{
    return {QStringLiteral("legacy"), QStringLiteral("whale_maid")};
}

QJsonObject builtinPreset(const QString &mode)
{
    return presetCache(mode.trimmed().toLower());
}

QStringList phraseKeys()
{
    QSet<QString> keys;
    for (const QString &mode : builtinModes()) {
        const QJsonObject preset = builtinPreset(mode);
        for (auto it = preset.constBegin(); it != preset.constEnd(); ++it)
            keys.insert(it.key());
    }
    QStringList list = keys.values();
    list.sort();
    return list;
}

QSet<QString> publicDialogueEvents()
{
    return {QStringLiteral("bridge.install.pending"), QStringLiteral("bridge.install.success"),
            QStringLiteral("bridge.install.failed"), QStringLiteral("bridge.uninstall.failed"),
            QStringLiteral("bridge.unknown")};
}

QJsonObject defaultPhrases()
{
    QJsonObject result;
    for (const QString &key : phraseKeys()) {
        QString first;
        for (const QString &mode : builtinModes()) {
            const QStringList variants = variantsFromJson(builtinPreset(mode).value(key));
            if (!variants.isEmpty()) {
                first = variants.first();
                break;
            }
        }
        result.insert(key, first);
    }
    return result;
}

QString cleanMode(const QString &raw)
{
    const QString mode = raw.trimmed().toLower();
    if (mode == QLatin1String("legacy") || mode == QLatin1String("whale_maid")
        || mode == QLatin1String("custom"))
        return mode;
    return QStringLiteral("legacy");
}

QJsonValue phraseForAgent(const QJsonObject &phrases, const QString &agentKey, const QString &key)
{
    const bool hasGlobal = phrases.value(QStringLiteral("global")).isObject();
    const bool hasAgents = phrases.value(QStringLiteral("agents")).isObject();
    if (hasGlobal) {
        if (!agentKey.isEmpty() && hasAgents) {
            const QJsonObject agents = phrases.value(QStringLiteral("agents")).toObject();
            const QJsonObject agentPhrases = agents.value(agentKey).toObject();
            if (agentPhrases.contains(key))
                return agentPhrases.value(key);
        }
        const QJsonObject global = phrases.value(QStringLiteral("global")).toObject();
        return global.contains(key) ? global.value(key) : QJsonValue();
    }
    if (hasAgents)
        return QJsonValue();  // 有 agents 无 global：仅有专属层时 global 为空
    // 旧扁平形状：整张表就是 global 层
    return phrases.contains(key) ? phrases.value(key) : QJsonValue();
}

QJsonObject cleanPhraseEvents(const QJsonValue &events)
{
    QJsonObject cleaned;
    if (!events.isObject())
        return cleaned;
    const QJsonObject obj = events.toObject();
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        const QString key = it.key().trimmed();
        if (key.isEmpty())
            continue;
        const QStringList variants = variantsFromValue(it.value());
        if (variants.isEmpty())
            continue;
        if (it.value().isString())
            cleaned.insert(key, variants.first());
        else
            cleaned.insert(key, QJsonArray::fromStringList(variants));
    }
    return cleaned;
}

QJsonObject normalizeDialoguePhrases(const QJsonValue &raw)
{
    if (!raw.isObject())
        return {};
    const QJsonObject obj = raw.toObject();
    if (obj.contains(QStringLiteral("global")) || obj.contains(QStringLiteral("agents"))) {
        QJsonObject preset;
        preset.insert(QStringLiteral("global"),
                      cleanPhraseEvents(obj.value(QStringLiteral("global"))));
        QJsonObject agents;
        const QJsonValue rawAgents = obj.value(QStringLiteral("agents"));
        if (rawAgents.isObject()) {
            const QJsonObject agentsObj = rawAgents.toObject();
            for (auto it = agentsObj.constBegin(); it != agentsObj.constEnd(); ++it) {
                const QString agentKey = it.key().trimmed();
                const QJsonObject cleaned = cleanPhraseEvents(it.value());
                if (!agentKey.isEmpty() && !cleaned.isEmpty())
                    agents.insert(agentKey, cleaned);
            }
        }
        preset.insert(QStringLiteral("agents"), agents);
        return preset;
    }
    return cleanPhraseEvents(raw);  // 旧单层 {event: [...]} 视为 global
}

void migrateDialoguePhrases(QJsonObject &phrases)
{
    migrateNode(phrases);
}

QString renderTemplate(const QString &templ, const QHash<QString, QString> &values,
                       const QSet<QString> &autohide)
{
    QString output;
    bool hidAny = false;
    const int length = templ.size();
    int i = 0;
    while (i < length) {
        const QChar ch = templ.at(i);
        if (ch == QLatin1Char('{')) {
            if (i + 1 < length && templ.at(i + 1) == QLatin1Char('{')) {
                output.append(QLatin1Char('{'));
                i += 2;
                continue;
            }
            const int close = templ.indexOf(QLatin1Char('}'), i + 1);
            if (close < 0) {
                output.append(templ.mid(i));
                break;
            }
            const QString rawField = templ.mid(i + 1, close - i - 1);
            i = close + 1;
            QString field = rawField;
            const int cut = field.indexOf(QRegularExpression(QStringLiteral("[!:.]")));
            // 取根名判断 autohide；字段本身优先整名查（支持传入带点的键）
            const QString root = cut > 0 ? field.left(cut) : field;
            const bool hide = autohide.contains(root);
            if (field.isEmpty()) {
                output.append(QStringLiteral("{}"));
                continue;
            }
            if (values.contains(field)) {
                const QString value = values.value(field);
                if (hide && value.isEmpty()) {
                    hidAny = true;
                    continue;
                }
                output.append(value);
                continue;
            }
            if (root != field && values.contains(root)) {
                const QString value = values.value(root);
                if (hide && value.isEmpty()) {
                    hidAny = true;
                    continue;
                }
                output.append(value);
                continue;
            }
            if (hide) {
                hidAny = true;
                continue;
            }
            // 已知字段外：原样保留占位符（旧版口径，兼容未来字段/旧自定义文案）
            output.append(QLatin1Char('{') + rawField + QLatin1Char('}'));
            continue;
        }
        if (ch == QLatin1Char('}') && i + 1 < length
            && templ.at(i + 1) == QLatin1Char('}')) {
            output.append(QLatin1Char('}'));
            i += 2;
            continue;
        }
        output.append(ch);
        ++i;
    }
    if (hidAny) {
        output.replace(QStringLiteral("``"), QString());
        output.replace(QStringLiteral("（ ）"), QString());
        output.replace(QStringLiteral("（）"), QString());
        output.replace(QStringLiteral("( )"), QString());
        output.replace(QStringLiteral("()"), QString());
        output.replace(QRegularExpression(QStringLiteral(" {2,}")), QStringLiteral(" "));
        output = output.trimmed();
    }
    return output;
}

QString PhrasePicker::pick(const QStringList &variants, const QString &key, const QString &fallback,
                           const QHash<QString, QString> &values,
                           const QSet<QString> &autohide)
{
    if (variants.isEmpty())
        return fallback;
    const int last = m_last.value(key, -1);
    const int index = (last + 1) % variants.size();
    m_last.insert(key, index);
    return renderTemplate(variants.at(index), values, autohide);
}

QString PhrasePicker::get(const QString &mode, const QString &key, const QString &fallback,
                          const QHash<QString, QString> &values,
                          const QSet<QString> &autohide)
{
    const QStringList variants = variantsFromJson(builtinPreset(mode).value(key));
    return pick(variants, key, fallback, values, autohide);
}

QString PhrasePicker::custom(const QJsonObject &phrases, const QString &key,
                             const QString &fallback, const QHash<QString, QString> &values,
                             const QSet<QString> &autohide)
{
    const QStringList variants = variantsFromJson(phraseForAgent(phrases, {}, key));
    return pick(variants, key, fallback, values, autohide);
}

QString PhrasePicker::customForAgent(const QJsonObject &phrases, const QString &routeAgent,
                                     const QString &key, const QString &fallback,
                                     const QHash<QString, QString> &values,
                                     const QSet<QString> &autohide)
{
    const QStringList variants = variantsFromJson(phraseForAgent(phrases, routeAgent, key));
    return pick(variants, key, fallback, values, autohide);
}

QString phraseForMode(PhrasePicker &picker, const QString &mode, const QJsonObject &customPhrases,
                      const QString &key, const QString &fallback,
                      const QHash<QString, QString> &values, const QSet<QString> &autohide,
                      const QString &routeAgent)
{
    const QString cleanedMode = cleanMode(mode);
    if (cleanedMode == QLatin1String("custom")) {
        const bool has = variantsFromJson(phraseForAgent(customPhrases, routeAgent, key))
                             .size() > 0;
        if (has)
            return picker.customForAgent(customPhrases, routeAgent, key, fallback, values,
                                         autohide);
        return renderTemplate(fallback, values, autohide);
    }
    const bool has = variantsFromJson(builtinPreset(cleanedMode).value(key)).size() > 0;
    if (has)
        return picker.get(cleanedMode, key, fallback, values, autohide);
    return renderTemplate(fallback, values, autohide);
}

}  // namespace pet::persona
