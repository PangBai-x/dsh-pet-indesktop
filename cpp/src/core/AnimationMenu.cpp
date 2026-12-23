#include "core/AnimationMenu.h"

#include <QHash>
#include <algorithm>

namespace pet {
namespace animmenu {

namespace {

constexpr int kGroupMinEntries = 24;
constexpr int kFamilyMinMembers = 3;
constexpr int kFamilyMaxKeyLen = 4;

QString residualLabel() {
    return QStringLiteral("更多");
}

/// `余额-钱袋满溢` 这类名字的分隔符前缀就是家族键。
QString dashFamilyKey(const QString &name) {
    const int dash = name.indexOf(QLatin1Char('-'));
    if (dash < 0)
        return QString();
    const QString key = name.left(dash).trimmed();
    if (key.isEmpty() || key == residualLabel())
        return QString();
    return key;
}

/// 首字族（吃*/原地*/放*）：族键取全体成员最长公共前缀（上限 4 字）。
QString prefixFamilyKey(const QString &name, const QStringList &names) {
    if (name.isEmpty())
        return QString();
    const QString head = name.left(1);
    if (head == residualLabel())
        return QString();
    QStringList family;
    for (const QString &candidate : names) {
        if (candidate.startsWith(head))
            family.append(candidate);
    }
    if (family.size() < kFamilyMinMembers)
        return QString();
    QString key = head;
    for (int length = 2; length <= kFamilyMaxKeyLen; ++length) {
        if (name.size() < length)
            break;
        const QString prefix = name.left(length);
        bool all = true;
        for (const QString &candidate : family) {
            if (!candidate.startsWith(prefix)) {
                all = false;
                break;
            }
        }
        if (!all)
            break;
        key = prefix;
    }
    return key;
}

}  // namespace

QVector<Group> groupRandomActions(const QStringList &names) {
    if (names.size() < kGroupMinEntries)
        return {};
    QStringList keys;
    keys.reserve(names.size());
    for (const QString &name : names) {
        QString key = dashFamilyKey(name);
        if (key.isEmpty())
            key = prefixFamilyKey(name, names);
        keys.append(key);
    }

    QHash<QString, int> counts;
    for (const QString &key : keys) {
        if (!key.isEmpty())
            counts[key] += 1;
    }

    QStringList order;
    QHash<QString, QStringList> families;
    QStringList residual;
    for (int i = 0; i < names.size(); ++i) {
        const QString &key = keys.at(i);
        if (key.isEmpty() || counts.value(key) < kFamilyMinMembers) {
            residual.append(names.at(i));
            continue;
        }
        if (!families.contains(key))
            order.append(key);
        families[key].append(names.at(i));
    }
    if (order.size() + (residual.isEmpty() ? 0 : 1) < 2)
        return {};

    std::stable_sort(order.begin(), order.end(), [&families](const QString &a, const QString &b) {
        return families.value(a).size() > families.value(b).size();
    });

    QVector<Group> groups;
    for (const QString &key : order)
        groups.append(Group{key, families.value(key)});
    if (!residual.isEmpty())
        groups.append(Group{residualLabel(), residual});
    return groups;
}

}  // namespace animmenu
}  // namespace pet
