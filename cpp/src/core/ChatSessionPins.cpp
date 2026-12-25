#include "core/ChatSessionPins.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>

namespace pet::chattpins {

QString pinsPath(const QString &dataDir) {
    return QDir(dataDir).filePath(QStringLiteral("chat-session-pins.json"));
}

QSet<QString> load(const QString &dataDir) {
    QSet<QString> out;
    QFile file(pinsPath(dataDir));
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isArray())
        return out;
    for (const QJsonValue &value : doc.array()) {
        const QString id = value.toString().trimmed();
        if (!id.isEmpty())
            out.insert(id);
    }
    return out;
}

bool save(const QString &dataDir, const QSet<QString> &pins) {
    QJsonArray array;
    QStringList sorted = pins.values();
    sorted.sort();
    for (const QString &id : sorted) {
        if (!id.trimmed().isEmpty())
            array.append(id);
    }
    QFile file(pinsPath(dataDir));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(QJsonDocument(array).toJson(QJsonDocument::Compact)) >= 0;
}

QSet<QString> toggle(const QSet<QString> &pins, const QString &sessionId, bool pinned,
                     bool *changed) {
    QSet<QString> out = pins;
    const bool wasPinned = out.contains(sessionId);
    if (pinned)
        out.insert(sessionId);
    else
        out.remove(sessionId);
    if (changed != nullptr)
        *changed = (wasPinned != pinned);
    return out;
}

}  // namespace pet::chattpins
