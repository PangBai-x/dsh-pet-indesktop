#include "core/SettingsIO.h"

#include "core/LegacyConfigImport.h"

#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace pet::settingsio {

QSet<QString> knownKeys()
{
    static const QSet<QString> keys = [] {
        QSet<QString> out;
        for (const QString &key : Config().toJson().keys())
            out.insert(key);
        out.remove(QStringLiteral("version"));
        return out;
    }();
    return keys;
}

bool isImportableKey(const QString &key)
{
    return key != QLatin1String("version") && knownKeys().contains(key);
}

QJsonObject filterKnown(const QJsonObject &raw, int *ignoredKeys)
{
    QJsonObject out;
    int ignored = 0;
    for (auto it = raw.constBegin(); it != raw.constEnd(); ++it) {
        if (isImportableKey(it.key()))
            out.insert(it.key(), it.value());
        else
            ++ignored;
    }
    if (ignoredKeys != nullptr)
        *ignoredKeys = ignored;
    return out;
}

bool exportConfig(const Config &cfg, const QString &path)
{
    if (path.trimmed().isEmpty())
        return false;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    file.write(QJsonDocument(cfg.toJson()).toJson(QJsonDocument::Indented));
    return file.commit();
}

ReadResult readImportFile(const QString &path)
{
    ReadResult result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        result.status = ReadStatus::FileError;
        return result;
    }
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
    file.close();
    if (error.error != QJsonParseError::NoError) {
        result.status = ReadStatus::InvalidJson;
        return result;
    }
    if (!doc.isObject()) {
        result.status = ReadStatus::NotObject;
        return result;
    }
    // 旧版嵌套 dict / 0–1 音量先按旧版口径归一（与首次启动导入共用同一实现）。
    const QJsonObject normalized = pet::legacy::prepareImportRoot(doc.object());
    result.known = filterKnown(normalized, &result.ignoredKeys);
    if (result.known.isEmpty()) {
        result.status = ReadStatus::NoKnownKeys;
        return result;
    }
    return result;
}

Config applyImported(const Config &current, const QJsonObject &known)
{
    QJsonObject merged = current.toJson();
    for (auto it = known.constBegin(); it != known.constEnd(); ++it)
        merged.insert(it.key(), it.value());
    Config out = Config::fromJson(merged);
    out.dshToken = current.dshToken;  // 口令只存钥匙串，导入设置不得清空内存口令
    return out;
}

bool writeDefaults(const QString &path)
{
    return exportConfig(Config(), path);
}

Config resetDefaultsPreservingIdentity(const Config &current)
{
    Config defaults = Config::defaults();
    defaults.petActive = current.petActive;
    defaults.characterProfiles = current.characterProfiles;
    defaults.characterAliases = current.characterAliases;
    return defaults;
}

bool writeDefaults(const QString &path, const Config &current)
{
    return exportConfig(resetDefaultsPreservingIdentity(current), path);
}

}  // namespace pet::settingsio
