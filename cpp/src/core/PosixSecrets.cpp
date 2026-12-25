#include "core/PosixSecrets.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#include <cmath>

namespace pet::posixsecret {

QString serviceName() { return QStringLiteral("whale-pet-standalone"); }

QString keyringTarget(const QString &ref) {
    if (ref.trimmed().isEmpty())
        return {};
    return serviceName() + QStringLiteral(":") + ref.trimmed();
}

QStringList schemaAttributePairs(const QString &ref) {
    return {QStringLiteral("service"), serviceName(), QStringLiteral("ref"), ref.trimmed()};
}

bool hasSessionBus() {
    const QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    const QString address = env.value(QStringLiteral("DBUS_SESSION_BUS_ADDRESS"));
    if (!address.isEmpty())
        return true;
    const QString runtimeDir = env.value(QStringLiteral("XDG_RUNTIME_DIR"));
    if (!runtimeDir.isEmpty())
        return QFileInfo(QDir(runtimeDir).filePath(QStringLiteral("bus"))).exists();
    return false;
}

}  // namespace pet::posixsecret
