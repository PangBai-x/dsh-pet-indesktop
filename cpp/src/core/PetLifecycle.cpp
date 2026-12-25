#include "core/PetLifecycle.h"

#include "core/CharacterAlias.h"

#include <QFile>
#include <QFileInfo>

namespace pet::lifecycle {

QString corruptBackupPath(const QString &filePath, qint64 nowMs, quint64 pid) {
    if (filePath.trimmed().isEmpty())
        return {};
    return QStringLiteral("%1.corrupt-%2-%3")
        .arg(filePath)
        .arg(nowMs)
        .arg(pid);
}

QString backupCorruptFile(const QString &filePath, qint64 nowMs, quint64 pid,
                          QString *error) {
    if (error != nullptr)
        error->clear();
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        if (error != nullptr)
            *error = QStringLiteral("损坏配置文件不存在或不是普通文件：%1").arg(filePath);
        return {};
    }
    QString target = corruptBackupPath(filePath, nowMs, pid);
    for (int suffix = 1; QFileInfo::exists(target) && suffix <= 99; ++suffix)
        target = QStringLiteral("%1-%2").arg(corruptBackupPath(filePath, nowMs, pid)).arg(suffix);
    if (QFileInfo::exists(target)) {
        if (error != nullptr)
            *error = QStringLiteral("备份文件名冲突，已保留原文件：%1").arg(filePath);
        return {};
    }
    QFile file(filePath);
    if (!file.rename(target)) {
        if (error != nullptr)
            *error = QStringLiteral("备份损坏配置失败（原文件保持不变）：%1").arg(file.errorString());
        return {};
    }
    return target;
}

StartupDecision decideStartup(bool configExists, bool loadOk, const QJsonObject &obj,
                              const QString &configPath, qint64 nowMs, quint64 pid) {
    StartupDecision decision;
    if (!loadOk) {
        decision.configCorrupt = true;
        decision.needsRecovery = true;
        decision.spawnPet = false;
        decision.backupPath = corruptBackupPath(configPath, nowMs, pid);
        decision.reason = QStringLiteral("配置文件损坏或无法读取，未覆盖原文件：%1").arg(configPath);
        return decision;
    }
    if (!configExists) {
        decision.spawnPet = false;
        decision.reason = QStringLiteral("全新安装默认无桌宠（托盘「生成 / 恢复桌宠」起名后出现）");
        return decision;
    }
    // 已有 C++ 配置且无 pet_active 键 = 升级自旧版「启动即出宠」，保持老用户行为。
    decision.spawnPet = obj.contains(QStringLiteral("pet_active"))
                            ? obj.value(QStringLiteral("pet_active")).toBool(false)
                            : true;
    decision.reason = decision.spawnPet
                          ? QStringLiteral("已保存的桌宠活跃状态为「有宠」，自动恢复")
                          : QStringLiteral("已保存的桌宠活跃状态为「无宠」，仅显示托盘");
    return decision;
}

QString resolvePetName(const QString &existingAlias, const QString &input, bool accepted) {
    if (!accepted)
        return {};
    const QString old = existingAlias.trimmed().left(charalias::kMaxAliasLength);
    if (!old.isEmpty())
        return old;
    return input.trimmed().left(charalias::kMaxAliasLength);
}

QString recoveryMessage(const QString &filePath, const QString &error) {
    return QStringLiteral(
               "桌宠配置文件损坏，尚未覆盖原文件：\n%1\n\n%2\n\n"
               "「备份并重新开始」会把原文件改名为 .corrupt-<时间>-<进程号> 备份，"
               "然后从空配置启动（仅托盘，无桌宠）；\n"
               "「退出并保留原文件」不改动任何文件，直接退出。")
        .arg(filePath, error.isEmpty() ? QStringLiteral("无法解析为合法 JSON 对象") : error);
}

}  // namespace pet::lifecycle
