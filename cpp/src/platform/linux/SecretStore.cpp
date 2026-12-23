// 截图翻译凭据 Linux 桩（M4-T20）：进程内内存兜底（旧版 keyring 不可用时的同款
// 退化语义）——writeSecret 恒返回 false（未持久化），设置页如实显示「仅在本次运行
// 有效」；真实系统钥匙串（libsecret / Secret Service）随 T9-3 补。

#include "platform/SecretStore.h"

#include <QHash>
#include <QString>

namespace pet::secret {
namespace {
QHash<QString, QString> &memoryStore() {
    static QHash<QString, QString> store;
    return store;
}
}  // namespace

QString secretRefFor(const QString &instanceId) {
    const QString text = instanceId.trimmed();
    if (text.isEmpty())
        return QString();
    return QStringLiteral("translate.") + text + QStringLiteral(".secret");
}

QString readSecret(const QString &ref) {
    if (ref.isEmpty())
        return QString();
    return memoryStore().value(ref);
}

bool writeSecret(const QString &ref, const QString &value) {
    if (ref.isEmpty())
        return false;
    if (value.isEmpty()) {
        removeSecret(ref);
        return false;
    }
    memoryStore().insert(ref, value);
    return false;  // 没有系统钥匙串：仅本次运行有效
}

void removeSecret(const QString &ref) {
    if (!ref.isEmpty())
        memoryStore().remove(ref);
}

bool secretPersisted(const QString &ref) {
    Q_UNUSED(ref);
    return false;
}

}  // namespace pet::secret
