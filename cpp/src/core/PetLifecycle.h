#pragma once

#include <QJsonObject>
#include <QString>

namespace pet::lifecycle {

/// 单宠生命周期启动时决策（M4-T72，对齐旧版 4.4.56/4.4.57 与 slot0 损坏保护）。
/// 配置仍走 C++ 独立 `cpp-config.json`，绝不接管 Python `config-slot-0.json`。
struct StartupDecision {
    bool spawnPet = false;        ///< 启动是否直接出宠
    bool configCorrupt = false;   ///< 配置文件损坏（禁止覆盖原文件）
    bool needsRecovery = false;   ///< 是否需弹恢复诊断窗
    QString reason;               ///< 诊断/日志原因
    QString backupPath;           ///< 建议的损坏备份路径
};

/// 按「配置文件是否存在 + load 是否成功 + JSON 内容」判断启动行为：
/// - 损坏：needsRecovery=true、spawnPet=false、不覆盖原文件；
/// - 全新安装（无文件）：spawnPet=false（托盘生成并起名后出现）；
/// - 已有 C++ 配置且无 `pet_active` 键：兼容旧版「启动即出宠」= true；
/// - 显式 `pet_active`：按值决定是否出宠。
StartupDecision decideStartup(bool configExists, bool loadOk, const QJsonObject &obj,
                              const QString &configPath, qint64 nowMs, quint64 pid);

/// 损坏备份名 `<file>.corrupt-<ms>-<pid>`（与旧版 slot_manager.backup_corrupt_config 同形）。
QString corruptBackupPath(const QString &filePath, qint64 nowMs, quint64 pid);

/// 把损坏文件改名为备份（不覆盖任何既有备份，重复调用自动追加序号）；
/// 成功返回备份路径，失败返回空并写 error。
QString backupCorruptFile(const QString &filePath, qint64 nowMs, quint64 pid,
                          QString *error = nullptr);

/// 起名口径：已有别名直接沿用；取消返回空串；输入清洗去首尾空白并截断 24 字。
/// 空串表示沿用角色默认显示名（不写别名）。
QString resolvePetName(const QString &existingAlias, const QString &input, bool accepted);

/// 恢复诊断窗正文（明确「未覆盖原文件」与可选动作后果）。
QString recoveryMessage(const QString &filePath, const QString &error);

}  // namespace pet::lifecycle
