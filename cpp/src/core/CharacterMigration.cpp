#include "core/CharacterMigration.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

namespace pet::charmigration {

namespace {

constexpr const char *kLegacyId = "shenshen";
constexpr const char *kCurrentId = "dafeiyu";

void mergeDir(const QString &src, const QString &dst)
{
    const QFileInfo srcInfo(src);
    if (!srcInfo.exists() || !srcInfo.isDir() || srcInfo.isSymLink())
        return;
    QDir dstDir(dst);
    if (!dstDir.exists() && !QDir().mkpath(dst))
        return;
    QDirIterator it(src, QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System,
                    QDirIterator::NoIteratorFlags);
    while (it.hasNext()) {
        const QString entry = it.next();
        const QFileInfo info(it.fileInfo());
        if (info.isSymLink())
            continue;
        const QString target = QDir(dst).filePath(info.fileName());
        if (info.isDir()) {
            mergeDir(entry, target);
            continue;
        }
        if (QFileInfo::exists(target))
            continue;  // 冲突保留新目录内容，旧文件留在原处不删
        QFile::rename(entry, target);
    }
}

void migratePair(const QString &parent, const QString &oldName, const QString &newName)
{
    const QString src = QDir(parent).filePath(oldName);
    const QString dst = QDir(parent).filePath(newName);
    const QFileInfo srcInfo(src);
    if (!srcInfo.exists() || !srcInfo.isDir() || srcInfo.isSymLink())
        return;
    if (!QFileInfo::exists(dst)) {
        QDir(parent).rename(oldName, newName);
        return;
    }
    mergeDir(src, dst);
}

void normalizePackDoc(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return;
    QJsonParseError err{};
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    file.close();
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return;
    QJsonObject obj = doc.object();
    bool changed = false;
    const QString id = obj.value(QStringLiteral("id")).toString();
    if (id == QLatin1String(kLegacyId)) {
        obj.insert(QStringLiteral("id"), QLatin1String(kCurrentId));
        changed = true;
        if (obj.value(QStringLiteral("name")).toString().trimmed() == id.trimmed())
            obj.insert(QStringLiteral("name"), QLatin1String(kCurrentId));
    }
    const QString name = obj.value(QStringLiteral("name")).toString();
    if (name == QLatin1String(kLegacyId)) {
        obj.insert(QStringLiteral("name"), QLatin1String(kCurrentId));
        changed = true;
    }
    if (!changed)
        return;
    const QString tmp = path + QStringLiteral(".tmp");
    QFile out(tmp);
    if (!out.open(QIODevice::WriteOnly))
        return;
    out.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
    out.close();
    QFile::remove(path);
    QFile::rename(tmp, path);
}

}  // namespace

void migrateLegacyCharacterData(const QString &dataDir)
{
    if (dataDir.trimmed().isEmpty())
        return;
    const QDir root(dataDir);
    migratePair(QDir(root).filePath(QStringLiteral("characters")),
                QLatin1String(kLegacyId), QLatin1String(kCurrentId));
    const QString currentCharDir = QDir(root).filePath(
        QStringLiteral("characters/%1").arg(QLatin1String(kCurrentId)));
    for (const char *doc : {"character.json", "manifest.json"})
        normalizePackDoc(QDir(currentCharDir).filePath(QLatin1String(doc)));

    for (const QString &sessions : root.entryList(
             {QStringLiteral("sessions*")}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        migratePair(QDir(root).filePath(sessions),
                    QLatin1String(kLegacyId), QLatin1String(kCurrentId));
    }
}

}  // namespace pet::charmigration
