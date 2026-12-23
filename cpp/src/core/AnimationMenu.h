#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

namespace pet {
namespace animmenu {

/// 随机动作清单按前缀家族分组（M4-T29，移植旧版
/// `pet/context_menus/shared.py` 的 `group_animation_entries`）。
///
/// 返回空 = 不分组（清单短于 24、整份清单挤在同一个前缀、前缀族凑不满 3 项）；
/// 不丢项：每个名字要么在某个家族，要么落在「更多」。家族按成员数降序（同数
/// 保持首次出现顺序），「更多」永远最后。
struct Group {
    QString label;
    QStringList names;
};

QVector<Group> groupRandomActions(const QStringList &names);

}  // namespace animmenu
}  // namespace pet
