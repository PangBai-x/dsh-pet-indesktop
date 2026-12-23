#include "core/SelfTalkVoice.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>

#include "core/ClickTalk.h"

namespace pet::selftalkvoice {

QString edgeCachePath(const QString &cacheDir, const QString &text,
                      const EdgeTtsOptions &options) {
    const QString trimmed = text.trimmed();
    if (cacheDir.isEmpty() || trimmed.isEmpty())
        return QString();
    return QDir(cacheDir).filePath(QStringLiteral("edge-%1.mp3")
                                       .arg(EdgeTts::cacheKey(trimmed, options)));
}

QString classicCachePath(const QString &cacheDir, const QString &text,
                         const QString &ext) {
    const QString trimmed = text.trimmed();
    if (cacheDir.isEmpty() || trimmed.isEmpty())
        return QString();
    const QString name = QString::fromLatin1(
        QCryptographicHash::hash(trimmed.toUtf8(), QCryptographicHash::Md5).toHex().left(16));
    return QDir(cacheDir).filePath(
        QStringLiteral("self_talk_voice/%1.%2").arg(name, ext));
}

bool isCached(const QString &cacheDir, const QString &text, const EdgeTtsOptions &options) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty())
        return false;
    const QFileInfo edge(edgeCachePath(cacheDir, trimmed, options));
    if (edge.isFile() && edge.size() > 0)
        return true;
    for (const QString &ext : {QStringLiteral("mp3"), QStringLiteral("wav")}) {
        const QFileInfo classic(classicCachePath(cacheDir, trimmed, ext));
        if (classic.isFile() && classic.size() > 0)
            return true;
    }
    return false;
}

QStringList pendingLines(const QString &cacheDir, const QStringList &globalTexts,
                         const QJsonObject &profiles, const EdgeTtsOptions &options) {
    QStringList pending;
    for (const QString &line : clicktalk::collectAllLines(globalTexts, profiles)) {
        if (!isCached(cacheDir, line, options))
            pending.append(line);
    }
    return pending;
}

}  // namespace pet::selftalkvoice
