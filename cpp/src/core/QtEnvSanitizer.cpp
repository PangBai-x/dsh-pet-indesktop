#include "core/QtEnvSanitizer.h"

#include <QtGlobal>

namespace pet {

QStringList qtPluginPathVars() {
    return {QStringLiteral("QT_PLUGIN_PATH"),
            QStringLiteral("QT_QPA_PLATFORM_PLUGIN_PATH")};
}

QStringList sanitizeQtPluginEnv() {
    QStringList removed;
    for (const QString &name : qtPluginPathVars()) {
        const QByteArray raw = name.toUtf8();
        if (!qEnvironmentVariableIsSet(raw.constData()))
            continue;
        qunsetenv(raw.constData());
        removed.append(name);
    }
    return removed;
}

}  // namespace pet
