#pragma once

/// 卸载清理（M4-T65，移植自旧 Python `pet/uninstall_cleanup.py`）：
/// `--uninstall-cleanup [--purge]` 由 Inno Setup 卸载段在删除 exe 之前调用。
///
/// 保留配置模式：删开机自启、移除本产品注入的 Claude hooks、在无其他实例使用时
/// 卸载 DSH 桥接插件；数据与凭据保留，方便重装后沿用。
/// 彻底清理模式（--purge）：追加删除系统钥匙串凭据、产品临时缓存、全局桥接事件
/// 目录，最后删除当前变体自己的数据目录。
///
/// 所有外部副作用（自启 / hooks / 桥 / 凭据 / 删目录 / 保护判断）都可通过 Options
/// 注入替身，单测用 QTemporaryDir 在离屏环境穷举验证，绝不碰真实用户数据。
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <map>

namespace pet::uninstall {

enum class StepState { Ok, Skipped, Failed };

struct Result {
    std::map<QString, StepState> steps;
    QStringList lines;

    bool ok() const;
};

struct Options {
    QString dataDir;
    QString tempDir;
    QString homeDir;
    bool purge = false;

    /// 只有该函数返回 true 才允许 --purge 删除 dataDir（默认仅允许 dsh-pet-cpp）。
    std::function<bool(const QString &)> dataDirGuard;

    std::function<bool()> disableAutoStart;
    std::function<bool()> uninstallClaudeHooks;
    std::function<bool()> uninstallDshBridge;
    /// agentKey = "claude" / "dsh"；true = 其他变体仍在使用，保留全局状态。
    std::function<bool(const QString &)> otherInstanceUsesAgent;
    std::function<bool(const QString &)> removeSecret;
    std::function<bool(const QString &)> removeTree;
};

/// 需要清理的凭据 ref（固定项 + 配置中动态登记的翻译供应商实例）。
QStringList credentialRefs(const QJsonObject &config);

/// 从 cpp-config.json 读出的配置对象（文件缺失/损坏返回空对象）。
QJsonObject loadConfig(const QString &dataDir);

/// 其他本地安装点是否仍开着该全局 Agent 联动。
bool otherInstanceUsesAgent(const QString &dataDir, const QString &agentKey);

/// 安全删除整棵目录：拒绝符号链接 / NTFS junction，只读文件先改权限，短暂重试。
/// guard 返回 false 时直接拒绝删除。
bool removeTree(const QString &path, const std::function<bool(const QString &)> &guard);

/// 执行清理并生成人类可读报告行（不写文件）。
Result run(const Options &opts);

/// 把结果追加进留痕文件（保留配置模式写数据目录，purge 模式写系统临时目录）。
bool writeResultRecord(const QString &logPath, const Result &result, bool purge);

/// 默认留痕路径：purge 模式在数据目录删除后只能写临时目录。
QString defaultLogPath(const QString &dataDir, const QString &tempDir, bool purge);

}  // namespace pet::uninstall
