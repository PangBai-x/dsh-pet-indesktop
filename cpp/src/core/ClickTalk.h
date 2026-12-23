#pragma once

#include <QJsonObject>
#include <QMap>
#include <QRandomGenerator>
#include <QString>
#include <QStringList>

namespace pet::clicktalk {

/// 动画 id → 台词列表；角色档案 JSON 形态与旧版一致：
/// `character_profiles: {<character_id>: {click_talk_bindings: {<action_id>: [台词...]}}}`
using Bindings = QMap<QString, QStringList>;

/// 旧角色 id 归一（shenshen → dafeiyu；未知原样返回，同旧版 catalog.canonical_character_id）。
QString canonicalCharacterId(const QString &characterId);

/// 清洗角色档案：规范角色 id、每条台词 trim/去重/≤120 字、每动画 ≤50 条、
/// 保留档案里其它未知字段（避免保存时冲掉外部扩展），返回清洗后的整份档案。
QJsonObject cleanProfiles(const QJsonObject &raw);

/// 读取某角色当前生效的点击台词绑定（已按规范 id 查找）。
Bindings bindingsFor(const QJsonObject &profiles, const QString &characterId);

/// 某点击动画绑定的台词；无绑定返回空列表。
QStringList linesFor(const QJsonObject &profiles, const QString &characterId,
                     const QString &actionId);

/// 在整份档案中设置某角色的点击台词绑定（保留该角色其它档案字段与其它角色）。
QJsonObject setBindings(const QJsonObject &profiles, const QString &characterId,
                        const Bindings &bindings);

/// 从当前角色素材目录发现点击动画名（webm/gif 文件 stem，去重排序；
/// 目录缺失时回退旧版 catalog.CLICKS 三项）。
QStringList discoverClickNames(const QString &assetsDir, const QString &characterId);

/// 点击台词选择：当前动画有绑定台词时从绑定里随机，否则回退全局自言自语随机；
/// 两者都空返回空串（调用方据此决定是否弹气泡）。
QString pickText(const QJsonObject &profiles, const QString &characterId,
                 const QString &actionId, const QStringList &globalTexts,
                 QRandomGenerator *rng = nullptr);

/// 汇总全局自言自语 + 所有角色所有点击绑定台词（trim、去重，预缓存名单口径）。
QStringList collectAllLines(const QStringList &globalTexts, const QJsonObject &profiles);

}  // namespace pet::clicktalk
