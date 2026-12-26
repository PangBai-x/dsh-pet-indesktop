#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "core/Config.h"

class QDir;

namespace pet {

/// 旧 Python 版 `config.json` 一次性导入（M4-T8）。
///
/// 背景：C++ 版数据目录 `%APPDATA%/dsh-pet-cpp`（`cpp-config.json`）与旧版分目录并存；
/// 首次启动（`cpp-config.json` 尚不存在）时把旧版配置里的**非 LLM 功能键**按同名键
/// 导入（键名与形状 M0 起就与旧 `config.json` 同形）。红线边界：
/// - 档 / 绑定 / 记忆 / 模型等 AI 配置**不导入**（记忆 owner 是 DSH，红线 1/2/8；
///   旧文件里的 `chat_memory_*` / provider 等键一律忽略）；
/// - 会话历史 / 截图缓存等数据不导入（桌宠本地历史是只读缓存，红线 6）；
/// - 只读旧文件，绝不写回旧目录；导入结果原子写盘到 `cpp-config.json`（QSaveFile）。
namespace legacy {

/// Windows Roaming 基目录（候选路径的父目录）。环境变量 `DSH_PET_LEGACY_CONFIG_DIR`
/// 可覆盖（排障 / 测试用）；非 Windows 回退 `~/.config`（旧版 `_default_base` 同口径）。
QString roamingBaseDir();

/// 按优先级排好的旧 `config.json` 候选路径（`baseDir` = Roaming 基目录，测试可传临时目录）：
/// 1. fork 打包变体目录（`whale-pet-standalone-*`，按目录名排序）；
/// 2. fork 源码运行共享目录 `dsh-pet-standalone`（DSH 时期的活跃配置）；
/// 3. 上游变体目录 `dsh-pet-standalone-webm-chat`（兜底；其 `chat.dsh` 可能缺席）。
/// 只返回**存在**的文件路径。
QStringList candidatePaths(const QString &baseDir);

/// 已知可导入键清单（= `Config::toJson` 写出的顶层键；嵌套 `chat` / `file_interpret`
/// 各算一个顶层键）。
QStringList knownKeys();

/// 旧版配置 root 预处理：展平嵌套 dict（menu_easter_egg / proactive_screen）并把
/// 旧版 0.0–1.0 的 click_sound_volume 换算为 C++ 的 0–100。幂等；C++ 自己的导出
/// （无 version 键）不会被误换算。
QJsonObject prepareImportRoot(const QJsonObject &raw);

/// 与旧 config.json 同目录的 `config-slot-0.json` 路径（不存在则返回空）。
QString slotProfilePathForConfig(const QString &configPath);

/// 用与 `cpp-config.json` 完全同一套容错解析（`Config::fromJson`）读旧 config.json：
/// 缺键保默认、脏值夹取、未知键一律忽略。`importedKeys` / `ignoredKeys` 可空，带回
/// 顶层键数统计（imported = 旧文件里出现的可导入键数；ignored = 其余顶层键数）。
Config importConfig(const QJsonObject &legacyRoot,
                    int *importedKeys = nullptr, int *ignoredKeys = nullptr);

/// 带旧版每宠档案 `config-slot-0.json` 的导入：在 legacyRoot 基础上用 slot0 的
/// 每宠偏好（含位置/朝向/角色/音量）覆盖同名键，再走同一套 Config::fromJson 清洗。
Config importConfig(const QJsonObject &legacyRoot, const QJsonObject &legacySlot0,
                    int *importedKeys = nullptr, int *ignoredKeys = nullptr);

}  // namespace legacy
}  // namespace pet
