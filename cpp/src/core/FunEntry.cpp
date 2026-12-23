#include "core/FunEntry.h"

#include <QDir>
#include <QFileInfo>

namespace pet {
namespace funentry {

QString builtinAvatarPath(const QString &assetsDir) {
    return QDir(assetsDir).filePath(QStringLiteral("big_blue_fat_fish/ojingjing.jpg"));
}

QString resolveFunAsset(const QString &value, const QString &assetsRoot,
                        const QString &fallback) {
    const QString text = value.trimmed();
    if (text.isEmpty())
        return fallback;
    const QFileInfo info(text);
    if (info.isAbsolute())
        return info.exists() ? text : fallback;
    const QDir assets(assetsRoot);
    const QString direct = assets.filePath(text);
    if (QFileInfo::exists(direct))
        return direct;
    const QString repoRoot = QDir::cleanPath(assets.filePath(QStringLiteral("..")));
    const QString fromRepo = QDir(repoRoot).filePath(text);
    if (QFileInfo::exists(fromRepo))
        return fromRepo;
    return fallback;
}

QString resolveImageDir(const QString &value, const QString &assetsRoot) {
    const QString builtin = QDir(assetsRoot).filePath(QStringLiteral("big_blue_fat_fish"));
    const QString text = value.trimmed();
    if (text.isEmpty())
        return builtin;
    const QString resolved = resolveFunAsset(text, assetsRoot, QString());
    if (!resolved.isEmpty())
        return resolved;
    const QString byBase = QDir(assetsRoot).filePath(QFileInfo(text).fileName());
    return QFileInfo::exists(byBase) ? byBase : builtin;
}

}  // namespace funentry
}  // namespace pet
