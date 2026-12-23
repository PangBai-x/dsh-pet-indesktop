#pragma once

/// 表达风格台词渲染（M4-T22，移植自旧版 `pet/persona_phrases.py`）。
///
/// - 内置两种风格 `legacy`（默认）/`whale_maid`（鲸鱼娘女仆模式）的文案外置在
///   旧版 `pet/persona_presets/*.json`（嵌入 `PersonaPresetData.cpp`）；
/// - `custom` 模式的台词来自用户配置 `dialogue_phrases`（统一预设双层
///   `{global: {event: [...]}, agents: {agentKey: {event: [...]}}}`，兼容旧扁平
///   `{event: [...]}`）；
/// - 模板占位符 `{field}`：已知字段替换，未知/缺失原样保留；`autohide` 字段
///   缺失或为空时整体隐藏并做最小清理（旧版 render_template 语义）；
/// - `PhrasePicker` 同事件变体轮换，避免连续重复同一句。
#include <QHash>
#include <QJsonObject>
#include <QJsonValue>
#include <QSet>
#include <QString>
#include <QStringList>

namespace pet::persona {

/// 内置风格清单（legacy / whale_maid）。
QStringList builtinModes();
/// 某内置风格的预设（`{event: [variants...]}`；未知/缺失 → 空对象）。
QJsonObject builtinPreset(const QString &mode);
/// 事件词表 = 全部内置预设文案键的并集（按字母序，28 个）。
QStringList phraseKeys();
/// 桌宠/桥接级「公共事件」（不随具体 Agent 归属）。
QSet<QString> publicDialogueEvents();
/// 每个事件的默认模板文案（内置 legacy 首个变体，缺则 whale_maid；再缺空串）。
QJsonObject defaultPhrases();
/// 风格名规范化：legacy / whale_maid / custom 以外一律回落 legacy。
QString cleanMode(const QString &raw);

/// 在统一预设里解析某事件（agents[agentKey][key] → global[key] → 旧扁平 key）。
/// 找不到返回 QJsonValue()（Undefined）。agentKey 为空只查 global 层。
QJsonValue phraseForAgent(const QJsonObject &phrases, const QString &agentKey, const QString &key);

/// 清洗单层事件映射（值 ≤ 8 条、每条 ≤ 240 字；空项丢弃）。
QJsonObject cleanPhraseEvents(const QJsonValue &events);
/// 归一 `dialogue_phrases`（对齐旧版 `_normalize_pet_settings`）：双层形状
/// → `{global: {...}, agents: {agentKey: {...}}}`；旧单层 → 扁平清洗结果。
QJsonObject normalizeDialoguePhrases(const QJsonValue &raw);
/// 旧键/旧占位符迁移（幂等）：rate_limit.one/many → model_access.one/many；
/// `{source}` → `{failureType}`、`{errorText}` → `{errorMessage}`。
void migrateDialoguePhrases(QJsonObject &phrases);

/// 模板渲染。`values` 平铺字段；`autohide` 里的字段缺失/为空时隐藏并做最小清理。
QString renderTemplate(const QString &templ, const QHash<QString, QString> &values,
                       const QSet<QString> &autohide = {});

/// 台词选择器：按事件轮换变体（不连续重复）。
class PhrasePicker {
public:
    /// 内置风格：命中预设即渲染；预设缺该 key / 未知风格 → 原样返回 fallback。
    QString get(const QString &mode, const QString &key, const QString &fallback,
                const QHash<QString, QString> &values = {},
                const QSet<QString> &autohide = {});
    /// 自定义台词（只读 global 层，兼容旧扁平）。
    QString custom(const QJsonObject &phrases, const QString &key, const QString &fallback,
                   const QHash<QString, QString> &values = {},
                   const QSet<QString> &autohide = {});
    /// 自定义台词（按 agent 路由：agents[routeAgent][key] → global[key]）。
    QString customForAgent(const QJsonObject &phrases, const QString &routeAgent,
                           const QString &key, const QString &fallback,
                           const QHash<QString, QString> &values = {},
                           const QSet<QString> &autohide = {});

private:
    QString pick(const QStringList &variants, const QString &key, const QString &fallback,
                 const QHash<QString, QString> &values, const QSet<QString> &autohide);
    QHash<QString, int> m_last;
};

/// 按配置渲染（旧版 `app._persona_text` 的 C++ 等价物）：custom → 自定义台词
/// （没命中回落 fallback）；legacy/whale_maid → 内置预设（没命中回落 fallback）。
QString phraseForMode(PhrasePicker &picker, const QString &mode, const QJsonObject &customPhrases,
                      const QString &key, const QString &fallback,
                      const QHash<QString, QString> &values = {},
                      const QSet<QString> &autohide = {}, const QString &routeAgent = {});

}  // namespace pet::persona
