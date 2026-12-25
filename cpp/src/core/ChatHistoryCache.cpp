#include "core/ChatHistoryCache.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace pet::chathistory {

namespace {
constexpr int kMaxRows = 50;  // 旧版 chat/widgets.py::_PAGE_SIZE
}  // namespace

QString cachePath(const QString &dataDir, const QString &sessionId) {
    const QString trimmed = sessionId.trimmed();
    if (dataDir.trimmed().isEmpty() || trimmed.isEmpty())
        return QString();
    const QString key = QString::fromLatin1(
        QCryptographicHash::hash(trimmed.toUtf8(), QCryptographicHash::Sha256).toHex().left(24));
    return QDir(dataDir).filePath(QStringLiteral("chat-cache/%1.json").arg(key));
}

bool save(const QString &dataDir, const QString &sessionId,
          const QList<dsh::HistoryRow> &rows) {
    const QString path = cachePath(dataDir, sessionId);
    if (path.isEmpty())
        return false;
    QJsonArray array;
    const int start = qMax(0, rows.size() - kMaxRows);
    for (int i = start; i < rows.size(); ++i) {
        const dsh::HistoryRow &row = rows.at(i);
        QJsonObject obj;
        obj.insert(QStringLiteral("role"), row.role);
        obj.insert(QStringLiteral("text"), row.text);
        obj.insert(QStringLiteral("time"), row.time);
        obj.insert(QStringLiteral("seq"), row.seq);
        array.append(obj);
    }
    QJsonObject root;
    root.insert(QStringLiteral("sessionId"), sessionId.trimmed());
    root.insert(QStringLiteral("rows"), array);
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return file.commit();
}

QList<dsh::HistoryRow> load(const QString &dataDir, const QString &sessionId) {
    QList<dsh::HistoryRow> out;
    const QString path = cachePath(dataDir, sessionId);
    if (path.isEmpty())
        return out;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return out;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return out;
    const QJsonArray array = doc.object().value(QStringLiteral("rows")).toArray();
    for (const QJsonValue &value : array) {
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        const QString role = obj.value(QStringLiteral("role")).toString();
        if (role != QLatin1String("user") && role != QLatin1String("assistant"))
            continue;
        dsh::HistoryRow row;
        row.role = role;
        row.text = obj.value(QStringLiteral("text")).toString();
        row.time = obj.value(QStringLiteral("time")).toVariant().toLongLong();
        row.seq = obj.value(QStringLiteral("seq")).toInt();
        out.append(row);
    }
    return out;
}

void clear(const QString &dataDir, const QString &sessionId) {
    const QString path = cachePath(dataDir, sessionId);
    if (!path.isEmpty())
        QFile::remove(path);
}

}  // namespace pet::chathistory
