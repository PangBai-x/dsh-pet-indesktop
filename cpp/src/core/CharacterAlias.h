#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>

namespace pet::charalias {

/// 角色显示名别名上限（旧版 24 字符）。
inline constexpr int kMaxAliasLength = 24;

/// 清洗别名表：键归一到当前 id（shenshen → dafeiyu，规范键已存在时以规范键为准）、
/// 值去首尾空白并截断 24 字符、空名删除。非对象原样空表兜底。
QHash<QString, QString> cleanAliases(const QJsonValue &raw);

/// 别名表序列化为 JSON 对象（仅非空项）。
QJsonObject toJson(const QHash<QString, QString> &aliases);

/// 角色显示名：用户别名优先，未设置回退 `fallback`（包显示名 / 角色 id）。
QString displayName(const QString &characterId, const QString &fallback,
                    const QHash<QString, QString> &aliases);

/// 设置单个角色的别名（空名 = 恢复默认）；就地修改并归一 cid。
void setAlias(QHash<QString, QString> *aliases, const QString &characterId,
              const QString &name);

}  // namespace pet::charalias
