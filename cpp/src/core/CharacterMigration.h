#pragma once

#include <QString>

namespace pet::charmigration {

/// 旧角色 id 磁盘数据迁移（4.4.79 / 旧版 character_migration.migrate_legacy_character_data）。
/// 幂等：把 `<dataDir>/characters/shenshen` 与 `<dataDir>/sessions*/shenshen` 合并到
/// `dafeiyu`，冲突保留新目录已有内容、不删旧冲突文件；并把迁移后包内 `character.json` /
/// `manifest.json` 的 id/name 归一为 `dafeiyu`。
void migrateLegacyCharacterData(const QString &dataDir);

}  // namespace pet::charmigration
