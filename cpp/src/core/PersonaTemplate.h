#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace pet::personatemplate {

constexpr const char *kVersion = "persona-phrases/v1";

/// 生成可移植的 persona-phrases/v1 模板（旧版 `pet/persona_template.py::build_persona_template`）。
/// ``phrases`` 为当前规范化自定义台词（支持 {global, agents} 与旧扁平形态），
/// ``agentKeys`` 为需要生成专属脚手架的 Agent 键列表。
QJsonObject buildTemplate(const QJsonObject &phrases, const QString &mode,
                          const QStringList &agentKeys);

struct ImportResult {
    bool ok = false;
    QString error;
    QJsonObject phrases;  ///< 规范化后的 {global, agents} 或扁平对象
};

/// 解析导入的 persona-phrases/v1 JSON；兼容 phrases / dialogue_phrases 与 entries[].phrases 兜底。
ImportResult parseTemplate(const QString &json);

/// 全部内置事件键（按字母序）。
QStringList eventKeys();

}  // namespace pet::personatemplate
