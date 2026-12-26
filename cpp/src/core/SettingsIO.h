#pragma once

/// 设置导出/导入纯逻辑（M4-T36，对齐旧版 `pet/settings_reset_defaults.py`）：
/// 导出 = Config::toJson() 整份 JSON；导入 = 只接受出厂默认键集中的已知键，
/// 排除 version（迁移判定归属进程自身），未知键忽略，覆盖同名项后经 Config::fromJson 清洗。
#include <QJsonObject>
#include <QSet>
#include <QString>

#include "core/Config.h"

namespace pet::settingsio {

enum class ReadStatus {
    Ok,
    FileError,
    InvalidJson,
    NotObject,
    NoKnownKeys,
};

struct ReadResult {
    ReadStatus status = ReadStatus::Ok;
    QJsonObject known;  ///< 仅已知且允许导入的键
    int ignoredKeys = 0;
};

/// 出厂默认配置的所有键（含 version 时的白名单需自行排除）。
QSet<QString> knownKeys();
/// 判断某键是否可导入（已知且非 version）。
bool isImportableKey(const QString &key);
/// 从 JSON 对象筛出可导入的键（返回可导入键数，ignoredKeys 输出被忽略键数）。
QJsonObject filterKnown(const QJsonObject &raw, int *ignoredKeys = nullptr);
/// 导出当前配置到 path（UTF-8、缩进 2 空格，导入端可直接吃回）。
bool exportConfig(const Config &cfg, const QString &path);
/// 读取并筛选导入文件。
ReadResult readImportFile(const QString &path);
/// 把筛选后的键覆盖到当前配置并经 Config::fromJson 清洗返回新配置。
Config applyImported(const Config &current, const QJsonObject &known);
/// 重置为出厂默认并写盘。
bool writeDefaults(const QString &path);

/// 重置设置时保留的身份/档案面：活跃状态、每个桌宠的台词档案与显示名别名
/// （对齐确认文案「保留：……每个桌宠的档案、活跃状态；位置回默认落位」）。
Config resetDefaultsPreservingIdentity(const Config &current);

/// 重置为出厂默认（保留 active/profiles/aliases）并写盘。
bool writeDefaults(const QString &path, const Config &current);

}  // namespace pet::settingsio
