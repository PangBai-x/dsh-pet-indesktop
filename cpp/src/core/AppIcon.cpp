#include "core/AppIcon.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>

#include "core/Paths.h"

namespace pet {

QIcon loadApplicationIcon(const QString &assetsDir) {
    if (QGuiApplication::instance() == nullptr)
        return QIcon();
    QStringList candidates;
    const QString given = assetsDir.trimmed();
    if (!given.isEmpty())
        candidates.append(QDir::cleanPath(QDir(given).filePath(QStringLiteral("icon.ico"))));
    const QString resolved = resolveAssetsDir();
    if (!resolved.isEmpty())
        candidates.append(QDir::cleanPath(QDir(resolved).filePath(QStringLiteral("icon.ico"))));
    candidates.append(
        QDir::cleanPath(QDir(executableDir()).filePath(QStringLiteral("assets/icon.ico"))));
    candidates.removeDuplicates();
    for (const QString &candidate : candidates) {
        if (!QFileInfo::exists(candidate))
            continue;
        QIcon icon(candidate);
        if (!icon.isNull())
            return icon;
    }
    return QIcon();
}

}  // namespace pet
