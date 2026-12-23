#pragma once

/// 功能模块激活层（M4-T37，移植自旧版 `pet/features.py` + `pet/feature_activation.py`）：
/// - 清单：13 个模块（8 个 pinned 恒激活，5 个可停用），硬依赖 requires；
/// - 配置块 `feature_activation: {"version": 1, "enabled": [...]}`：
///   新装默认纯核心（空集）、升级继承 MIGRATION_BASELINE、损坏保留原数据并按全基线运行；
/// - 进程级快照 `decide_and_freeze` 一次，之后 `isActive` 只读快照（重启生效），
///   未冻结时（测试/工具）恒 true；pinned 与不在清单中的 id 恒 true。
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

namespace pet::featureactivation {

struct FeatureSpec {
    QString id;
    QString name;
    QString desc;
    QString category;
    QStringList hardRequires;
    QStringList entryNames;
    bool pinned = false;
    bool needsNetwork = false;
};

const QList<FeatureSpec> &features();
/// 升级安装继承的基线（MIGRATION_BASELINE）。
QStringList baseline();
/// 归一化启用集合：合法返回 valid=true 并输出 unknown；损坏（非数组/含非字符串/非对象）valid=false。
struct Normalized {
    bool valid = false;
    QStringList enabled;
    QStringList unknown;
};
Normalized normalizeEnabled(const QJsonValue &raw);
/// 解依赖闭包：补齐 pinned 与 requires 中缺失的前置模块。
QStringList resolveDependencies(const QStringList &enabled);

/// 启动早期判定并冻结本次运行快照（不主动写盘，随下一次自然配置保存落盘）。
QStringList decideAndFreeze(const QString &dataDir, const QJsonValue &raw);
/// 本次运行该模块是否可用（快照 ∧ 硬依赖；快照未冻结恒 true）。
bool isActive(const QString &featureId);
/// 生成写入配置的 `feature_activation` 块（校验后整值提交）。
QJsonObject makeActivationBlock(const QStringList &enabled);

}  // namespace pet::featureactivation
