#pragma once

#include <QString>
#include <QStringList>

namespace pet::charroots {

/// 旧版外部角色根目录（M4-T93；旧版 `catalog.external_character_dirs()` 的数据目录部分）。
/// 顺序与 `legacy::candidatePaths` 一致：
/// 1. 旧版 fork 打包变体数据目录 `whale-pet-standalone-*/characters/`（按目录名排序）；
/// 2. 旧版源码运行共享目录 `dsh-pet-standalone/characters/`；
/// 3. 旧版上游变体目录 `dsh-pet-standalone-webm-chat/characters/`（兜底）。
/// 只返回**存在**的目录；`baseDir` 为空时用 `legacy::roamingBaseDir()`（测试可传临时目录）。
/// 旧版还扫 exe 旁 / cwd 的 `characters/`：旧 Python 的 exe 目录与 C++ 不同、cwd 对桌面
/// 应用不可靠，C++ 不扫这两处（见 PR 报告 M4-T93「与旧版的差异」）。
QStringList legacyRoots(const QString &baseDir = QString());

/// 该角色在角色根下可能使用的目录名：当前 id 在前、旧 id `shenshen` 兜底
/// （旧版 `catalog.character_dir_names`）。非 dafeiyu 角色只有当前 id。
QStringList characterDirNames(const QString &characterId);

/// 角色目录是否可用（M4-T93；旧版 `catalog.list_available_characters` 口径）：
/// `videos/` 下（递归）有 webm / gif，或任一子目录有 `character.json` 包索引。
/// `characterDir` = 角色根下的 `<id>` 目录。
bool isUsableCharacterDir(const QString &characterDir);

}  // namespace pet::charroots
