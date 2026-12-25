#include "core/UninstallCleanup.h"

#include "core/AgentLinkMonitors.h"
#include "core/DshBridge.h"
#include "core/Paths.h"
#include "platform/AutoStart.h"
#include "platform/SecretStore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QThread>

#include <algorithm>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace pet::uninstall {
namespace {

constexpr const char *kResultLogName = "uninstall-cleanup.log";
constexpr const char *kPurgeResultLogName = "whale-pet-uninstall-cleanup.log";
constexpr const char *kOwnDataDirName = "dsh-pet-cpp";
constexpr const char *kBridgeDirName = "dsh-pet-bridge";

const QStringList &staticCredentialRefs() {
    static const QStringList refs = {
        QStringLiteral("dsh/token"),
        QStringLiteral("translate.baidu.secret"),
        QStringLiteral("translate.aliyun.secret"),
    };
    return refs;
}

const QStringList &tempCacheNames() {
    static const QStringList names = {
        QStringLiteral("dsh-pet-thumbs"),
        QStringLiteral("dsh-pet"),
        QStringLiteral("dsh-pet-updates"),
    };
    return names;
}

QString describe(StepState state) {
    switch (state) {
    case StepState::Ok:
        return QStringLiteral("ok");
    case StepState::Skipped:
        return QStringLiteral("skipped（其他实例仍在使用，保留）");
    case StepState::Failed:
        return QStringLiteral("failed");
    }
    return QStringLiteral("failed");
}

bool isLinkLike(const QString &path) {
    const QFileInfo info(path);
    if (info.isSymLink() || info.isJunction())
        return true;
#ifdef Q_OS_WIN
    const DWORD attrs =
        ::GetFileAttributesW(QDir::toNativeSeparators(path).toStdWString().c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    return false;
#endif
}

bool defaultDataDirGuard(const QString &path) {
    return QFileInfo(path).fileName() == QLatin1String(kOwnDataDirName);
}

bool readJsonObject(const QString &path, QJsonObject *out) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject())
        return false;
    *out = doc.object();
    return true;
}

bool clearReadOnly(const QString &path) {
#ifdef Q_OS_WIN
    const std::wstring native = QDir::toNativeSeparators(path).toStdWString();
    const DWORD attrs = ::GetFileAttributesW(native.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES)
        return false;
    if ((attrs & FILE_ATTRIBUTE_READONLY) != 0)
        return ::SetFileAttributesW(native.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY) == TRUE;
    return true;
#else
    return QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
#endif
}

bool removeFileWithRetry(const QString &path) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        clearReadOnly(path);
        if (QFile::remove(path))
            return true;
        QThread::msleep(150);
    }
    return !QFileInfo::exists(path);
}

}  // namespace

QStringList credentialRefs(const QJsonObject &config) {
    QStringList refs = staticCredentialRefs();
    const QJsonValue translationValue = config.value(QStringLiteral("translation"));
    if (translationValue.isObject()) {
        const QJsonValue providers = translationValue.toObject().value(QStringLiteral("providers"));
        if (providers.isArray()) {
            for (const QJsonValue &item : providers.toArray()) {
                if (!item.isObject())
                    continue;
                const QString id = item.toObject().value(QStringLiteral("id")).toString().trimmed();
                if (!id.isEmpty())
                    refs.append(QStringLiteral("translate.%1.secret").arg(id));
            }
        }
    }
    QStringList unique;
    QSet<QString> seen;
    for (const QString &ref : refs) {
        if (!ref.isEmpty() && !seen.contains(ref)) {
            seen.insert(ref);
            unique.append(ref);
        }
    }
    return unique;
}

QJsonObject loadConfig(const QString &dataDir) {
    QJsonObject obj;
    if (!dataDir.isEmpty())
        readJsonObject(QDir(dataDir).filePath(QStringLiteral("cpp-config.json")), &obj);
    return obj;
}

bool otherInstanceUsesAgent(const QString &dataDir, const QString &agentKey) {
    if (dataDir.trimmed().isEmpty() || agentKey.trimmed().isEmpty())
        return false;
    const QDir own(dataDir);
    const QString ownCanonical = QFileInfo(own.absolutePath()).canonicalFilePath();
    const QDir parent = QFileInfo(own.absolutePath()).dir();
    if (!parent.exists())
        return false;

    QStringList candidates;
    candidates.append(parent.filePath(QStringLiteral("config.json")));
    candidates.append(parent.filePath(QStringLiteral("cpp-config.json")));
    const QStringList siblingDirPatterns = {
        QStringLiteral("dsh-pet-standalone*"),
        QStringLiteral("whale-pet-standalone*"),
        QStringLiteral("dsh-pet-cpp*"),
    };
    const QDir::Filters dirFilters = QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable;
    for (const QFileInfo &sibling : parent.entryInfoList(siblingDirPatterns, dirFilters)) {
        const QString canonical = sibling.canonicalFilePath();
        if (!canonical.isEmpty() && canonical == ownCanonical)
            continue;
        const QDir siblingDir(sibling.absoluteFilePath());
        for (const QString &name : {QStringLiteral("config.json"),
                                    QStringLiteral("cpp-config.json")}) {
            if (siblingDir.exists(name))
                candidates.append(siblingDir.filePath(name));
        }
        const QFileInfoList configs =
            siblingDir.entryInfoList({QStringLiteral("config*.json")},
                                     QDir::Files | QDir::NoDotAndDotDot);
        for (const QFileInfo &config : configs)
            candidates.append(config.absoluteFilePath());
    }

    QSet<QString> seen;
    for (const QString &path : candidates) {
        if (seen.contains(path))
            continue;
        seen.insert(path);
        const QString canonical = QFileInfo(path).canonicalFilePath();
        if (!canonical.isEmpty() && canonical == ownCanonical)
            continue;
        QJsonObject obj;
        if (!readJsonObject(path, &obj))
            continue;
        const QJsonValue agentLink = obj.value(QStringLiteral("agent_link"));
        if (agentLink.isObject() && agentLink.toObject().value(agentKey).toBool(false))
            return true;
    }
    return false;
}

bool removeTreeRecursive(const QString &path) {
    if (isLinkLike(path))
        return false;
    const QFileInfo info(path);
    if (!info.isDir())
        return removeFileWithRetry(path);
    const QFileInfoList entries = QDir(path).entryInfoList(
        QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden | QDir::System);
    for (const QFileInfo &entry : entries) {
        const QString child = entry.absoluteFilePath();
        if (entry.isDir() && !isLinkLike(child)) {
            if (!removeTreeRecursive(child))
                return false;
        } else if (!removeFileWithRetry(child)) {
            return false;
        }
    }
    clearReadOnly(path);
    return QDir().rmdir(path) || !QFileInfo::exists(path);
}

bool removeTree(const QString &path, const std::function<bool(const QString &)> &guard) {
    if (path.trimmed().isEmpty())
        return true;
    const QFileInfo info(path);
    if (!info.exists() && !info.isSymLink())
        return true;
    if (guard && !guard(path))
        return false;
    if (isLinkLike(path))
        return false;

    for (int attempt = 0; attempt < 3; ++attempt) {
        if (removeTreeRecursive(path))
            return true;
        QThread::msleep(150);
    }
    return !QFileInfo::exists(path);
}

Result run(const Options &opts) {
    Options o = opts;
    if (o.tempDir.isEmpty())
        o.tempDir = QDir::tempPath();
    if (o.homeDir.isEmpty())
        o.homeDir = QDir::homePath();
    if (!o.disableAutoStart)
        o.disableAutoStart = []() { return pet::AutoStart::disable(); };
    if (!o.uninstallClaudeHooks)
        o.uninstallClaudeHooks = []() { return agentlink::ClaudeHooks::uninstallHooks(); };
    if (!o.uninstallDshBridge) {
        o.uninstallDshBridge = []() {
            return dshbridge::uninstallBridge(dshbridge::dshHome(), {}, {}, true).ok;
        };
    }
    if (!o.otherInstanceUsesAgent)
        o.otherInstanceUsesAgent = [&o](const QString &agentKey) {
            return otherInstanceUsesAgent(o.dataDir, agentKey);
        };
    if (!o.removeSecret)
        o.removeSecret = [](const QString &ref) {
            pet::secret::removeSecret(ref);
            return true;
        };
    if (!o.removeTree)
        o.removeTree = [](const QString &path) { return removeTree(path, {}); };
    if (!o.dataDirGuard)
        o.dataDirGuard = defaultDataDirGuard;

    Result result;
    const QJsonObject config = loadConfig(o.dataDir);

    auto record = [&result](const QString &key, StepState state) { result.steps[key] = state; };
    record(QStringLiteral("autostart"), o.disableAutoStart() ? StepState::Ok : StepState::Failed);

    const bool claudeProtected = o.otherInstanceUsesAgent(QStringLiteral("claude"));
    record(QStringLiteral("claude_hooks"),
           claudeProtected ? StepState::Skipped
                           : (o.uninstallClaudeHooks() ? StepState::Ok : StepState::Failed));
    const bool dshProtected = o.otherInstanceUsesAgent(QStringLiteral("dsh"));
    record(QStringLiteral("dsh_bridge"),
           dshProtected ? StepState::Skipped
                        : (o.uninstallDshBridge() ? StepState::Ok : StepState::Failed));

    if (o.purge) {
        bool credsOk = true;
        for (const QString &ref : credentialRefs(config)) {
            if (!o.removeSecret(ref))
                credsOk = false;
        }
        record(QStringLiteral("credentials"), credsOk ? StepState::Ok : StepState::Failed);

        bool cacheOk = true;
        for (const QString &name : tempCacheNames()) {
            const QString target = QDir(o.tempDir).filePath(name);
            if (!QFileInfo::exists(target))
                continue;
            if (!o.removeTree(target))
                cacheOk = false;
        }
        record(QStringLiteral("temp_cache"), cacheOk ? StepState::Ok : StepState::Failed);

        record(QStringLiteral("bridge_events"),
               (claudeProtected || dshProtected)
                   ? StepState::Skipped
                   : (o.removeTree(QDir(QFileInfo(o.dataDir).dir().absolutePath())
                                       .filePath(QLatin1String(kBridgeDirName)))
                          ? StepState::Ok
                          : StepState::Failed));

        record(QStringLiteral("config_dir"),
               o.dataDirGuard(o.dataDir) && o.removeTree(o.dataDir)
                   ? StepState::Ok
                   : StepState::Failed);
    }

    result.lines.append(QStringLiteral("whale-pet-cpp 卸载清理结果（%1）：")
                            .arg(o.purge ? QStringLiteral("彻底清理，不保留配置")
                                         : QStringLiteral("保留配置")));
    for (const auto &[key, state] : result.steps)
        result.lines.append(QStringLiteral("  %1 = %2").arg(key, describe(state)));
    const bool failed = std::any_of(result.steps.cbegin(), result.steps.cend(),
                                    [](const auto &item) { return item.second == StepState::Failed; });
    result.lines.append(failed ? QStringLiteral("  结论：有步骤失败，详情见卸载清理日志")
                               : QStringLiteral("  结论：全部完成"));
    return result;
}

bool Result::ok() const {
    return std::none_of(steps.cbegin(), steps.cend(),
                        [](const auto &item) { return item.second == StepState::Failed; });
}

QString defaultLogPath(const QString &dataDir, const QString &tempDir, bool purge) {
    const QString temp = tempDir.isEmpty() ? QDir::tempPath() : tempDir;
    if (purge)
        return QDir(temp).filePath(QLatin1String(kPurgeResultLogName));
    return QDir(dataDir).filePath(QLatin1String(kResultLogName));
}

bool writeResultRecord(const QString &logPath, const Result &result, bool purge) {
    QFileInfo info(logPath);
    if (!QDir().mkpath(info.absolutePath()))
        return false;
    QFile file(logPath);
    if (!file.open(QIODevice::Append | QIODevice::Text))
        return false;
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << QStringLiteral("[%1] pid=%2 exit=%3\n")
                  .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")))
                  .arg(qint64(QCoreApplication::applicationPid()))
                  .arg(result.ok() ? 0 : 1);
    for (const QString &line : result.lines)
        stream << line << Qt::endl;
    stream.flush();
    Q_UNUSED(purge);
    return true;
}

}  // namespace pet::uninstall
