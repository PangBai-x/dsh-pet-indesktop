#include "core/DshBridge.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

namespace pet::dshbridge {

namespace {

QString kPatchTemplate = QStringLiteral(
    "# Your patch layer for this dsh profile, applied after every bundle layer:\n"
    "# a top-level YAML array of loader patch entries (id-targeted config\n"
    "# overrides, disables, and insert lists; `!!js` expressions allowed).\n"
    "[]\n");

QJsonObject readManifest(const QString &profileDir) {
    QFile file(QDir(profileDir).filePath(QStringLiteral("package.json")));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return {};
    return doc.object();
}

bool writeTextAtomic(const QString &path, const QString &text) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;
    if (file.write(text.toUtf8()) != text.toUtf8().size())
        return false;
    return file.commit();
}

bool writeManifest(const QString &profileDir, const QJsonObject &pkg) {
    return writeTextAtomic(
        QDir(profileDir).filePath(QStringLiteral("package.json")),
        QString::fromUtf8(QJsonDocument(pkg).toJson(QJsonDocument::Indented)) + QStringLiteral("\n"));
}

QString packageVersion(const QString &dir) {
    const QJsonObject pkg = readManifest(dir);
    return pkg.value(QStringLiteral("version")).toString().trimmed();
}

QStringList pathEntries() {
    return qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts);
}

QString findExecutable(const QStringList &names) {
    for (const QString &dir : pathEntries()) {
        for (const QString &name : names) {
            const QFileInfo info(QDir(dir).filePath(name));
            if (info.isFile() && info.isExecutable())
                return info.absoluteFilePath();
        }
    }
    return {};
}

QStringList commandForCli(const QString &cli) {
    const QFileInfo info(cli);
    if (!info.isFile())
        return {};
    const QString suffix = info.suffix().toLower();
    if (suffix == QLatin1String("js") || suffix == QLatin1String("cjs")
        || suffix == QLatin1String("mjs")) {
        const QString node = findExecutable({QStringLiteral("node.exe"), QStringLiteral("node")});
        if (node.isEmpty())
            return {};
        return {node, info.absoluteFilePath()};
    }
    if (suffix == QLatin1String("cmd") || suffix == QLatin1String("bat"))
        return {QStringLiteral("cmd.exe"), QStringLiteral("/c"), info.absoluteFilePath()};
    if (suffix == QLatin1String("ps1"))
        return {QStringLiteral("powershell.exe"), QStringLiteral("-NoProfile"),
                QStringLiteral("-ExecutionPolicy"), QStringLiteral("Bypass"),
                QStringLiteral("-File"), info.absoluteFilePath()};
    return {info.absoluteFilePath()};
}

QStringList cliCandidatesInRoot(const QString &root) {
    QStringList out;
    for (const QString &name : {QStringLiteral("pnpm.cmd"), QStringLiteral("pnpm.exe"),
                                QStringLiteral("pnpm.bat"), QStringLiteral("pnpm.ps1"),
                                QStringLiteral("pnpm")}) {
        const QFileInfo bin(QDir(root).filePath(name));
        if (bin.isFile())
            out.append(bin.absoluteFilePath());
    }
    for (const QString &sub : {QStringLiteral("node_modules/pnpm/bin"),
                               QStringLiteral("lib/node_modules/pnpm/bin")}) {
        for (const QString &name : {QStringLiteral("pnpm.mjs"), QStringLiteral("pnpm.cjs"),
                                    QStringLiteral("pnpm.js")}) {
            const QFileInfo cli(QDir(root).filePath(sub + QLatin1Char('/') + name));
            if (cli.isFile())
                out.append(cli.absoluteFilePath());
        }
    }
    return out;
}

QStringList extraRoots() {
    QStringList roots;
    for (const char *var : {"PNPM_HOME", "NVM_SYMLINK", "NVM_HOME", "NVM_DIR", "VOLTA_HOME"}) {
        const QString value = qEnvironmentVariable(var).trimmed();
        if (value.isEmpty())
            continue;
        roots.append(value);
        roots.append(QDir(value).filePath(QStringLiteral("bin")));
        if (QString(var) == QLatin1String("NVM_HOME") || QString(var) == QLatin1String("NVM_DIR")) {
            const QDir nvm(value);
            for (const QString &sub : nvm.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
                if (sub.startsWith(QLatin1Char('v')))
                    roots.append(nvm.filePath(sub));
        }
    }
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QDir home = QDir::home();
    roots.append(home.filePath(QStringLiteral("AppData/Roaming/npm")));
    roots.append(home.filePath(QStringLiteral("AppData/Local/pnpm")));
    roots.append(home.filePath(QStringLiteral(".local/share/pnpm")));
    if (!appData.isEmpty())
        roots.append(QDir(appData).filePath(QStringLiteral("npm")));
    return roots;
}

QString tailOf(const QString &text, int maxChars = 150) {
    const QString trimmed = text.trimmed();
    return trimmed.size() > maxChars ? trimmed.right(maxChars) : trimmed;
}

void pruneBackups(const QString &profileDir, int keep = 5) {
    const QDir dir(profileDir);
    const QStringList names = dir.entryList({QStringLiteral("package.json.bak-*")},
                                            QDir::Files, QDir::Name);
    for (int i = 0; i < names.size() - keep; ++i)
        QFile::remove(dir.filePath(names.at(i)));
}

void removeLinkedPluginDir(const QString &profileDir) {
    const QString link = QDir(profileDir).filePath(
        QStringLiteral("node_modules/@dsh-pet/bridge"));
    QFileInfo info(link);
    if (info.isSymLink()) {
        QFile::remove(link);
    } else if (info.isDir()) {
        // Windows pnpm 本地目录依赖通常是 junction：rmdir 只摘重解析点，不递归删目标。
        QDir().rmdir(link);
    } else if (info.exists()) {
        QFile::remove(link);
    }
}

QString pathSpecTarget(const QString &spec, const QString &profileDir) {
    // 旧版 `_path_spec_target`：pnpm 除了 `link:` / `file:`，也接受裸相对路径（./x、../x）
    // 与绝对路径，目标不存在同样会让安装失败，必须一起认。远端 / 版本型规格不是路径。
    const QString text = spec.trimmed();
    if (text.isEmpty())
        return {};
    const QString lowered = text.toLower();
    for (const char *prefix : {"http:", "https:", "git:", "git+", "github:", "gitlab:", "bitbucket:",
                               "workspace:", "npm:", "portal:", "patch:", "catalog:"}) {
        if (lowered.startsWith(QLatin1String(prefix)))
            return {};
    }
    QString raw;
    if (lowered.startsWith(QLatin1String("link:")))
        raw = text.mid(5);
    else if (lowered.startsWith(QLatin1String("file:")))
        raw = text.mid(5);
    else if (QRegularExpression(QStringLiteral("^(?:\\.{1,2}[\\\\/]|[\\\\/]{1,2}|[A-Za-z]:[\\\\/])"))
                 .match(text).hasMatch())
        raw = text;
    else
        return {};
    raw = QString::fromUtf8(QByteArray::fromPercentEncoding(raw.trimmed().toUtf8())).trimmed();
    if (raw.toLower().startsWith(QLatin1String("file://")))
        raw = raw.mid(7);
    // file:///C:/x、/C:/x → C:/x
    raw.replace(QRegularExpression(QStringLiteral("^[/\\\\]+(?=[A-Za-z]:[\\\\/])")), QString());
    raw = raw.trimmed();
    if (raw.isEmpty())
        return {};
    const QString path = QDir::isAbsolutePath(raw) ? raw : QDir(profileDir).filePath(raw);
    const QFileInfo info(path);
    // 失效路径（旧构建目录已删）也要能识别为陈旧 link，不能因 canonicalFilePath 为空而跳过。
    return info.exists() ? info.canonicalFilePath() : QDir::cleanPath(info.absoluteFilePath());
}

// ---- 依赖规格体检与修正（M4-T90）----

constexpr int kScanCap = 200;     // 有界列举：体检跑在「安装失败文案」路径上，不能被超大目录卡住
constexpr int kMaxAncestors = 5;  // 上层目录改名时往上找几层

const QRegularExpression &versionToken() {
    // 名字里的版本段：0.12.80 / 1.2.3-beta.1
    static const QRegularExpression re(QStringLiteral("(\\d+(?:\\.\\d+)*(?:-[0-9A-Za-z.]+)?)"));
    return re;
}

/// 版本排序键（旧版 `_version_key`）：名字里前 4 段数字逐段比（0.13.6 > 0.9.9），全同再按名字序。
QList<int> versionKey(const QString &name) {
    QList<int> numbers;
    auto it = QRegularExpression(QStringLiteral("\\d+")).globalMatch(name);
    while (it.hasNext() && numbers.size() < 4)
        numbers.append(it.next().captured(0).toInt());
    while (numbers.size() < 4)
        numbers.append(0);
    return numbers;
}

QString newestByVersion(const QStringList &paths) {
    QString best;
    for (const QString &path : paths) {
        if (best.isNull()) {
            best = path;
            continue;
        }
        const QList<int> key = versionKey(QFileInfo(path).fileName());
        const QList<int> bestKey = versionKey(QFileInfo(best).fileName());
        if (key > bestKey || (key == bestKey && QFileInfo(path).fileName() > QFileInfo(best).fileName()))
            best = path;
    }
    return best;
}

QFileInfoList boundedChildren(const QString &folder) {
    QDir dir(folder);
    if (!dir.exists())
        return {};
    return dir.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries | QDir::Hidden, QDir::NoSort)
        .mid(0, kScanCap);
}

/// 为不存在的路径找「疑似替代」（旧版 `_suggest_path_replacement`）。两类真实场景：
/// (1) 名字里带版本：`pkg-0.12.80.tgz` → 同目录最新的 `pkg-x.tgz`；
/// (2) 上层目录改名：`dist/<旧构建名>/.../dsh-pet-bridge` → 某层祖先下各子目录里的同一段
///     相对尾巴（取 mtime 最新的）。只做有界扫描，找不到返回空串。
QString suggestPathReplacement(const QString &missing) {
    const QFileInfo info(missing);
    const QString parentDir = info.absolutePath();
    const QString name = info.fileName();
    if (QFileInfo(parentDir).isDir()) {
        const QRegularExpressionMatch match = versionToken().match(name);
        if (match.hasMatch()) {
            const QString prefix = name.left(int(match.capturedStart()));
            const QString suffix = name.mid(int(match.capturedEnd()));
            QStringList siblings;
            for (const QFileInfo &entry : boundedChildren(parentDir)) {
                if (entry.fileName().startsWith(prefix) && entry.fileName().endsWith(suffix))
                    siblings.append(entry.absoluteFilePath());
            }
            if (!siblings.isEmpty())
                return newestByVersion(siblings);
        }
    }
    const QStringList parts =
        QDir::fromNativeSeparators(missing).split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QStringList ancestors;
    // 逐层往上的祖先路径：纯词法算（QFileInfo::absolutePath），不能要求目录存在——
    // 失效路径的中间几层本来就可能已经不在了。
    for (QString probe = QDir::cleanPath(missing);;) {
        const QString parent = QFileInfo(probe).absolutePath();
        if (parent == probe)
            break;
        ancestors.append(parent);
        probe = parent;
    }
    for (int depth = 1; depth <= qMin(kMaxAncestors, int(ancestors.size()) - 1); ++depth) {
        const QString base = ancestors.at(depth);
        if (!QFileInfo(base).isDir())
            continue;
        const QStringList tail = parts.mid(parts.size() - depth);
        QString best;
        QDateTime bestMtime;
        for (const QFileInfo &entry : boundedChildren(base)) {
            if (!entry.isDir())
                continue;
            const QFileInfo candidate(entry.absoluteFilePath() + QLatin1Char('/')
                                      + tail.join(QLatin1Char('/')));
            if (!candidate.isDir())
                continue;
            if (best.isNull() || candidate.lastModified() > bestMtime) {
                best = candidate.absoluteFilePath();
                bestMtime = candidate.lastModified();
            }
        }
        if (!best.isNull())
            return best;
    }
    return {};
}

/// 按原 spec 的写法生成修正后的 spec（保留 `link:` / `file:` 前缀及其大小写）。
QString specWithReplacement(const QString &spec, const QString &target) {
    const QString text = spec.trimmed();
    const QString lowered = text.toLower();
    for (const QString &prefix : {QStringLiteral("link:"), QStringLiteral("file:")}) {
        if (lowered.startsWith(prefix))
            return text.left(prefix.size()) + target;
    }
    return target;
}

}  // namespace

QString dshHome() {
    const QString custom = qEnvironmentVariable("DSH_HOME").trimmed();
    return custom.isEmpty() ? QDir::home().filePath(QStringLiteral(".dsh")) : custom;
}

QStringList realProfiles(const QString &home) {
    const QDir dir(QDir(home).filePath(QStringLiteral("profiles")));
    if (!dir.exists())
        return {};
    QStringList out;
    for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (QFileInfo::exists(dir.filePath(name + QStringLiteral("/package.json"))))
            out.append(dir.filePath(name));
    }
    return out;
}

bool ensureProfile(const QString &profileDir) {
    QDir dir(profileDir);
    if (!dir.mkpath(QStringLiteral(".")))
        return false;
    const QString manifest = dir.filePath(QStringLiteral("package.json"));
    if (!QFileInfo::exists(manifest)) {
        QJsonObject bundles;
        QJsonArray bundleList;
        for (const char *bundle : kWebBundles)
            bundleList.append(QString::fromLatin1(bundle));
        bundles.insert(QStringLiteral("bundles"), bundleList);
        bundles.insert(QStringLiteral("patchReload"), QStringLiteral("live"));
        QJsonObject profile;
        profile.insert(QStringLiteral("bundles"), bundles);
        QJsonObject pkg;
        pkg.insert(QStringLiteral("name"),
                   QStringLiteral("dsh-profile-") + dir.dirName());
        pkg.insert(QStringLiteral("private"), true);
        pkg.insert(QStringLiteral("dependencies"), QJsonObject());
        pkg.insert(QStringLiteral("dsh"), profile);
        if (!writeManifest(profileDir, pkg))
            return false;
    }
    const QString patch = dir.filePath(QStringLiteral("cordis.patch.yml"));
    if (!QFileInfo::exists(patch) && !writeTextAtomic(patch, kPatchTemplate))
        return false;
    const QString workspace = dir.filePath(QStringLiteral("pnpm-workspace.yaml"));
    if (!QFileInfo::exists(workspace)
        && !writeTextAtomic(workspace,
                            QStringLiteral("packages:\n  - .\n\nnodeLinker: hoisted\n")))
        return false;
    return true;
}

bool manifestHasPlugin(const QJsonObject &pkg) {
    return pkg.value(QStringLiteral("dependencies")).toObject().contains(
        QString::fromLatin1(kPluginName));
}

QJsonObject manifestSetBundle(const QJsonObject &pkg, bool present, bool *changed) {
    if (changed != nullptr)
        *changed = false;
    QJsonObject out = pkg;
    QJsonObject dsh = out.value(QStringLiteral("dsh")).toObject();
    QJsonObject profile = dsh.value(QStringLiteral("profile")).toObject();
    QJsonArray bundles = profile.value(QStringLiteral("bundles")).toArray();
    const QString name = QString::fromLatin1(kPluginName);
    int at = -1;
    for (int i = 0; i < bundles.size(); ++i) {
        if (bundles.at(i).toString() == name) {
            at = i;
            break;
        }
    }
    if (present && at < 0)
        bundles.append(name);
    else if (!present && at >= 0)
        bundles.removeAt(at);
    else
        return out;
    profile.insert(QStringLiteral("bundles"), bundles);
    dsh.insert(QStringLiteral("profile"), profile);
    out.insert(QStringLiteral("dsh"), dsh);
    if (changed != nullptr)
        *changed = true;
    return out;
}

QJsonObject manifestRemovePlugin(const QJsonObject &pkg, bool *changed) {
    if (changed != nullptr)
        *changed = false;
    QJsonObject out = pkg;
    QJsonObject deps = out.value(QStringLiteral("dependencies")).toObject();
    const bool removed = deps.contains(QString::fromLatin1(kPluginName));
    if (removed)
        deps.remove(QString::fromLatin1(kPluginName));
    if (removed)
        out.insert(QStringLiteral("dependencies"), deps);
    const QJsonObject withBundles = manifestSetBundle(out, false, nullptr);
    const bool bundleChanged = withBundles != out;
    if (changed != nullptr)
        *changed = removed || bundleChanged;
    return withBundles;
}

QStringList resolvePnpmCommand(const QString &configuredBin, QString *error) {
    const QString missingHint = QStringLiteral(
        "需要 pnpm，自动发现失败。可手动运行 npm install -g pnpm，"
        "或在 config.json 设置 pnpm_bin（也可用环境变量 DSH_PNPM_BIN）指定 pnpm 的可执行文件 / 目录 / JS 入口");
    auto tryHint = [](const QString &hint) -> QStringList {
        if (hint.trimmed().isEmpty())
            return {};
        QFileInfo info(hint.trimmed());
        if (info.isDir()) {
            for (const QString &name : {QStringLiteral("pnpm.mjs"), QStringLiteral("pnpm.cjs"),
                                        QStringLiteral("pnpm.js")}) {
                const QFileInfo cli(QDir(info.absoluteFilePath()).filePath(QStringLiteral("bin/") + name));
                if (cli.isFile())
                    return commandForCli(cli.absoluteFilePath());
            }
            return {};
        }
        return commandForCli(info.absoluteFilePath());
    };
    for (const QString &hint : {configuredBin, qEnvironmentVariable("DSH_PNPM_BIN")}) {
        const QStringList cmd = tryHint(hint);
        if (!cmd.isEmpty())
            return cmd;
    }
    QStringList roots;
    for (const QString &dir : pathEntries()) {
        const QStringList found = cliCandidatesInRoot(dir);
        if (!found.isEmpty())
            return commandForCli(found.first());
        roots.append(dir);
    }
    roots.append(extraRoots());
    for (const QString &root : roots) {
        const QStringList found = cliCandidatesInRoot(root);
        if (!found.isEmpty())
            return commandForCli(found.first());
    }
    if (error != nullptr)
        *error = missingHint;
    return {};
}

int runProcess(const QString &program, const QStringList &args,
               const QString &workDir, QString *output) {
    QProcess proc;
    proc.setWorkingDirectory(workDir);
    proc.setProcessChannelMode(QProcess::MergedChannels);
    proc.start(program, args, QIODevice::ReadOnly);
    if (!proc.waitForStarted(15000)) {
        if (output != nullptr)
            *output = proc.errorString();
        return -1;
    }
    if (!proc.waitForFinished(300000)) {
        proc.kill();
        proc.waitForFinished(5000);
        if (output != nullptr)
            *output = QStringLiteral("pnpm 执行超时（300s）");
        return -1;
    }
    if (output != nullptr)
        *output = QString::fromLocal8Bit(proc.readAll());
    return proc.exitCode();
}

Result installBridge(const QString &pluginDir, const QString &home,
                     const QString &pnpmBin, const Runner &runner) {
    if (!QFileInfo::exists(QDir(pluginDir).filePath(QStringLiteral("package.json"))))
        return {false, QStringLiteral("找不到内置桥接插件（integrations/dsh-pet-bridge）")};
    QString err;
    const QStringList cmd = resolvePnpmCommand(pnpmBin, &err);
    if (cmd.isEmpty())
        return {false, err};
    const Runner exec = runner ? runner : runProcess;
    QStringList profiles = realProfiles(home);
    if (profiles.isEmpty()) {
        if (!ensureProfile(QDir(home).filePath(QStringLiteral("profiles/web"))))
            return {false, QStringLiteral("没有可用的 dsh profile，且自动补齐默认 web profile 失败")};
        profiles = realProfiles(home);
        if (profiles.isEmpty())
            return {false, QStringLiteral("补齐默认 web profile 后仍未识别到 dsh profile")};
    }
    QStringList succeeded, failed, repairedNotes;
    for (const QString &profile : profiles) {
        const QString name = QDir(profile).dirName();
        // 失败提示的兜底：pnpm 之后 manifest 读不出来时，体检改用安装前的那份
        const QJsonObject before = readManifest(profile);
        QStringList args = cmd.mid(1);
        args.append(QStringLiteral("add"));
        args.append(pluginDir);
        const PnpmRun run = runPnpmRepairingSpecs(exec, cmd.first(), args, profile);
        if (run.exitCode != 0) {
            const QJsonObject current = readManifest(profile);
            failed.append(name + QStringLiteral(": pnpm add 失败 ") + tailOf(run.output)
                          + dependencySpecHint(profile, current.isEmpty() ? before : current));
            continue;
        }
        if (!run.repaired.isEmpty())
            repairedNotes.append(name + QStringLiteral(": ") + run.repaired.join(QStringLiteral("；")));
        QJsonObject pkg = readManifest(profile);
        if (pkg.isEmpty()) {
            failed.append(name + QStringLiteral(": 安装后 package.json 读取失败"));
            continue;
        }
        bool changed = false;
        const QJsonObject next = manifestSetBundle(pkg, true, &changed);
        if (changed && !writeManifest(profile, next)) {
            failed.append(name + QStringLiteral(": bundles 写入失败"));
            continue;
        }
        succeeded.append(name);
    }
    if (!failed.isEmpty())
        return {false, QStringLiteral("部分实例安装失败（已装成功的保持不动）——")
                           + failed.join(QStringLiteral("；"))};
    QString note;
    if (!repairedNotes.isEmpty()) {
        note = QStringLiteral("；已自动修正失效的依赖路径（原文件备份为 package.json.bak-*）：")
               + repairedNotes.join(QStringLiteral("；"));
    }
    return {true, QStringLiteral("桥接插件已安装到 %1 个 dsh 实例（%2）")
                      .arg(succeeded.size()).arg(succeeded.join(QStringLiteral("、"))) + note};
}

Result uninstallBridge(const QString &home, const QString &pnpmBin,
                       const Runner &runner, bool pureJson) {
    const QStringList cmd = pureJson ? QStringList() : resolvePnpmCommand(pnpmBin);
    const Runner exec = runner ? runner : runProcess;
    bool ok = true;
    QStringList messages;
    for (const QString &profile : realProfiles(home)) {
        const QString name = QDir(profile).dirName();
        QJsonObject pkg = readManifest(profile);
        if (pkg.isEmpty() || !manifestHasPlugin(pkg))
            continue;  // 未安装视为成功（幂等）
        bool changed = false;
        QJsonObject next;
        if (!cmd.isEmpty()) {
            QString out;
            QStringList args = cmd.mid(1);
            args.append(QStringLiteral("remove"));
            args.append(QString::fromLatin1(kPluginName));
            const int rc = exec(cmd.first(), args, profile, &out);
            if (rc != 0) {
                ok = false;
                messages.append(name + QStringLiteral(": pnpm remove 失败 ") + tailOf(out));
                continue;
            }
            next = readManifest(profile);
            if (next.isEmpty()) {
                ok = false;
                messages.append(name + QStringLiteral(": 卸载后 package.json 读取失败"));
                continue;
            }
            next = manifestSetBundle(next, false, &changed);
        } else {
            // 无 pnpm：备份后纯 JSON 卸载，绝不留下指向即将删除目录的 link: 依赖。
            const QString manifest = QDir(profile).filePath(QStringLiteral("package.json"));
            const QString backup = QDir(profile).filePath(
                QStringLiteral("package.json.bak-")
                + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
            QFile source(manifest);
            if (!source.open(QIODevice::ReadOnly) || !writeTextAtomic(
                    backup, QString::fromUtf8(source.readAll()))) {
                ok = false;
                messages.append(name + QStringLiteral(": 卸载前备份失败，保留原 package.json"));
                continue;
            }
            pruneBackups(profile);
            next = manifestRemovePlugin(pkg, &changed);
        }
        if (changed && !writeManifest(profile, next)) {
            ok = false;
            messages.append(name + QStringLiteral(": bundles 写入失败"));
            continue;
        }
        if (cmd.isEmpty())
            removeLinkedPluginDir(profile);
    }
    return {ok, ok ? QStringLiteral("桥接插件已卸载")
                   : QStringLiteral("部分实例卸载失败：") + messages.join(QStringLiteral("；"))};
}

QStringList staleLinks(const QString &pluginDir, const QString &home) {
    const QString current = QFileInfo(pluginDir).canonicalFilePath();
    if (current.isEmpty())
        return {};
    const QString bundledVersion = packageVersion(pluginDir);
    QStringList stale;
    for (const QString &profile : realProfiles(home)) {
        const QJsonObject pkg = readManifest(profile);
        if (!manifestHasPlugin(pkg))
            continue;
        const QString spec = pkg.value(QStringLiteral("dependencies")).toObject()
                                 .value(QString::fromLatin1(kPluginName)).toString();
        const QString target = pathSpecTarget(spec, profile);
        if (target.isEmpty())
            continue;  // 版本型 spec 视为用户有意为之，不动
        if (target != current) {
            stale.append(QDir(profile).dirName());
            continue;
        }
        if (bundledVersion.isEmpty())
            continue;
        const QString installed = packageVersion(
            QDir(profile).filePath(QStringLiteral("node_modules/@dsh-pet/bridge")));
        if (!installed.isEmpty() && installed != bundledVersion)
            stale.append(QDir(profile).dirName());
    }
    return stale;
}

QStringList refreshStaleLinks(const QString &pluginDir, const QString &home,
                              const QString &pnpmBin, const Runner &runner) {
    const QStringList stale = staleLinks(pluginDir, home);
    if (stale.isEmpty())
        return {};
    QString err;
    const QStringList cmd = resolvePnpmCommand(pnpmBin, &err);
    if (cmd.isEmpty())
        return {};
    const Runner exec = runner ? runner : runProcess;
    QStringList refreshed;
    for (const QString &profile : realProfiles(home)) {
        const QString name = QDir(profile).dirName();
        if (!stale.contains(name))
            continue;
        // 与安装路径同源：manifest 里可能带着指向不存在路径的依赖（旧构建目录 / 版本号
        // 变更的 tgz），裸 pnpm 会一直失败，启动自检每次都在同一处静默失败、link 永远刷不新。
        QStringList args = cmd.mid(1);
        args.append(QStringLiteral("add"));
        args.append(pluginDir);
        const PnpmRun run = runPnpmRepairingSpecs(exec, cmd.first(), args, profile);
        if (run.exitCode != 0) {
            qWarning().noquote() << "桥接 link 刷新失败" << name << "：" << tailOf(run.output, 200);
            continue;
        }
        if (!run.repaired.isEmpty()) {
            qInfo().noquote() << "桥接 link 刷新前修正依赖路径" << name << "："
                              << run.repaired.join(QStringLiteral("；"));
        }
        QJsonObject pkg = readManifest(profile);
        bool changed = false;
        const QJsonObject next = manifestSetBundle(pkg, true, &changed);
        if (!pkg.isEmpty() && (!changed || writeManifest(profile, next)))
            refreshed.append(QDir(profile).dirName());
    }
    return refreshed;
}

QString bundledPluginDir(const QString &deployDir) {
    const QStringList candidates{
        QDir(deployDir).filePath(QStringLiteral("integrations/dsh-pet-bridge")),
        QDir(deployDir).filePath(QStringLiteral("../integrations/dsh-pet-bridge")),
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("integrations/dsh-pet-bridge")),
        QDir(QCoreApplication::applicationDirPath())
            .filePath(QStringLiteral("../../../integrations/dsh-pet-bridge")),
    };
    for (const QString &dir : candidates) {
        if (QFileInfo::exists(QDir(dir).filePath(QStringLiteral("package.json"))))
            return QFileInfo(dir).absoluteFilePath();
    }
    return {};
}

// ---- 依赖规格体检与修正（M4-T90）----

QStringList missingDependencySpecs(const QString &profileDir, const QJsonObject &pkg) {
    const QJsonObject deps = pkg.value(QStringLiteral("dependencies")).toObject();
    QStringList findings;
    for (auto it = deps.constBegin(); it != deps.constEnd(); ++it) {
        const QString spec = it.value().toString();
        const QString target = pathSpecTarget(spec, profileDir);
        if (target.isEmpty() || QFileInfo::exists(target))
            continue;
        QString line = it.key() + QStringLiteral(" 指向不存在的路径：") + spec;
        const QString suggestion = suggestPathReplacement(target);
        if (!suggestion.isEmpty())
            line += QStringLiteral("（疑似应改为 %1）").arg(suggestion);
        findings.append(line);
    }
    return findings;
}

QString dependencySpecHint(const QString &profileDir, const QJsonObject &pkg, int limit) {
    const QStringList findings = missingDependencySpecs(profileDir, pkg);
    if (findings.isEmpty())
        return {};
    const QString more = findings.size() > limit
                             ? QStringLiteral("（另有 %1 条同类问题）").arg(findings.size() - limit)
                             : QString();
    return QStringLiteral("；依赖路径缺失：") + findings.mid(0, limit).join(QStringLiteral("；")) + more;
}

QStringList repairMissingDependencySpecs(const QString &profileDir, const QJsonObject &pkg) {
    const QJsonObject deps = pkg.value(QStringLiteral("dependencies")).toObject();
    struct Change {
        QString name;
        QString oldSpec;
        QString newSpec;
    };
    QList<Change> changes;
    for (auto it = deps.constBegin(); it != deps.constEnd(); ++it) {
        const QString oldSpec = it.value().toString();
        const QString target = pathSpecTarget(oldSpec, profileDir);
        if (target.isEmpty() || QFileInfo::exists(target))
            continue;
        const QString suggestion = suggestPathReplacement(target);
        if (suggestion.isEmpty())
            continue;  // 找不到替代路径的不动
        changes.append({it.key(), oldSpec, specWithReplacement(oldSpec, suggestion)});
    }
    if (changes.isEmpty())
        return {};
    // 改前先备份；备份不了就不改（原文件保留）。读句柄必须在写回之前关掉——
    // Windows 上原文件还开着读句柄时，QSaveFile 的原子替换会失败。
    const QString manifest = QDir(profileDir).filePath(QStringLiteral("package.json"));
    const QString backup = QDir(profileDir).filePath(
        QStringLiteral("package.json.bak-")
        + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    QByteArray original;
    {
        QFile source(manifest);
        if (!source.open(QIODevice::ReadOnly))
            return {};
        original = source.readAll();
    }
    if (original.isEmpty() || !writeTextAtomic(backup, QString::fromUtf8(original))) {
        qWarning().noquote() << "依赖路径修正前备份失败，放弃修正：" << profileDir;
        return {};
    }
    pruneBackups(profileDir);
    QJsonObject next = pkg;
    QJsonObject nextDeps = next.value(QStringLiteral("dependencies")).toObject();
    QStringList notes;
    for (const Change &change : changes) {
        nextDeps.insert(change.name, change.newSpec);
        notes.append(change.name + QStringLiteral(": ") + change.oldSpec + QStringLiteral(" → ")
                     + change.newSpec);
    }
    next.insert(QStringLiteral("dependencies"), nextDeps);
    if (!writeManifest(profileDir, next)) {
        qWarning().noquote() << "依赖路径修正写入失败：" << profileDir;
        return {};
    }
    return notes;
}

PnpmRun runPnpmRepairingSpecs(const Runner &runner, const QString &program,
                              const QStringList &args, const QString &profileDir) {
    PnpmRun run;
    run.exitCode = runner(program, args, profileDir, &run.output);
    if (run.exitCode == 0)
        return run;
    const QJsonObject pkg = readManifest(profileDir);
    if (pkg.isEmpty())
        return run;
    run.repaired = repairMissingDependencySpecs(profileDir, pkg);
    if (run.repaired.isEmpty())
        return run;
    qWarning().noquote() << "依赖路径已按探测结果修正并重试 pnpm" << args.join(QLatin1Char(' '))
                         << "：" << run.repaired.join(QStringLiteral("；"));
    run.exitCode = runner(program, args, profileDir, &run.output);
    return run;
}

}  // namespace pet::dshbridge
