#pragma once

/// 设置搜索匹配纯逻辑（M4-T36，对齐旧版 `pet/settings_search.py`）：
/// 关键词命中（label + hint + 卡片/页标题 + objectName，大小写不敏感）优先，
/// 口语别名命中（别名 ⊂ 查询）追加，跨源去重保序；空查询返回空表。
#include <QList>
#include <QString>
#include <QStringList>

namespace pet::settingssearch {

struct Entry {
    QString key;   ///< 控件 objectName 或自动生成标识
    QString text;  ///< 可搜索文本（控件文案 + 提示 + 卡片/页标题 + key）
    int page = 0;  ///< 所属页索引
    QString featureId;  ///< 所属功能模块 id（未激活时搜索结果重定向到该模块卡）
};

/// 口语别名 → 目标 key 表（别名 ⊂ 查询；仅收关键词覆盖不到的说法）。
const QList<QPair<QString, QStringList>> &aliases();

/// 返回命中项的 key（去重保序，关键词在前、别名在后）。
QStringList findMatches(const QList<Entry> &entries, const QString &query);

}  // namespace pet::settingssearch
