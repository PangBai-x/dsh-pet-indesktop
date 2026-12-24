#include "core/Elevation.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include "platform/Elevation.h"

namespace pet::elevation {

namespace {

bool hasAttemptFlag(const QStringList &argv) {
    for (int i = 1; i < argv.size(); ++i) {
        if (argv.at(i) == Elevation::kAttemptFlag)
            return true;
    }
    return false;
}

}  // namespace

bool shouldRelaunchElevated(const QString &configPath, const QStringList &argv,
                            bool admin, bool windows) {
    if (!windows || hasAttemptFlag(argv) || admin)
        return false;
    QFile file(configPath);
    if (!file.open(QIODevice::ReadOnly))
        return false;  // 首次运行无配置 = 开关默认关
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;
    return doc.object().value(QStringLiteral("run_elevated")).toBool(false);
}

int maybeRelaunchElevated(const QString &configPath, const QStringList &argv,
                          bool windows,
                          const std::function<bool()> &isAdminFn,
                          const std::function<bool(const QStringList &)> &relaunchFn) {
    const bool admin = isAdminFn ? isAdminFn() : false;
    if (!shouldRelaunchElevated(configPath, argv, admin, windows))
        return -1;  // 照常启动
    QStringList extra;
    for (int i = 1; i < argv.size(); ++i)
        extra.append(argv.at(i));
    const bool launched = relaunchFn ? relaunchFn(extra) : false;
    return launched ? 0 : 2;
}

}  // namespace pet::elevation
