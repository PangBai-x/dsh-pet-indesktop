#include "core/CharacterRoots.h"

#include "core/CharacterLibrary.h"
#include "core/CharacterPack.h"
#include "core/LegacyConfigImport.h"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>

namespace pet::charroots {

namespace {

/// 某旧版数据目录下的 `characters/`（存在才返回）。
QString charactersUnder(const QDir &base, const QString &dataDirName) {
    const QString candidate =
        QDir(base.filePath(dataDirName)).filePath(QStringLiteral("characters"));
    return QDir(candidate).exists() ? QDir(candidate).absolutePath() : QString();
}

}  // namespace

QStringList legacyRoots(const QString &baseDir) {
    const QString basePath = baseDir.isEmpty() ? legacy::roamingBaseDir() : baseDir;
    QStringList roots;
    const QDir base(basePath);
    if (basePath.isEmpty() || !base.exists())
        return roots;
    // 1) fork 打包变体目录（whale-pet-standalone-*，按目录名排序）。
    const QFileInfoList forkDirs =
        base.entryInfoList(QStringList{QStringLiteral("whale-pet-standalone-*")},
                           QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
    for (const QFileInfo &dir : forkDirs) {
        const QString root = charactersUnder(base, dir.fileName());
        if (!root.isEmpty())
            roots.append(root);
    }
    // 2) fork 源码运行共享目录（DSH 时期的活跃目录）。
    const QString shared = charactersUnder(base, QStringLiteral("dsh-pet-standalone"));
    if (!shared.isEmpty())
        roots.append(shared);
    // 3) 上游变体目录（兜底）。
    const QString upstream = charactersUnder(base, QStringLiteral("dsh-pet-standalone-webm-chat"));
    if (!upstream.isEmpty())
        roots.append(upstream);
    return roots;
}

QStringList characterDirNames(const QString &characterId) {
    const QString cid = CharacterLibrary::canonicalId(characterId);
    QStringList names;
    if (!cid.isEmpty())
        names.append(cid);
    // 旧 id 兜底：只有 dafeiyu 有历史 id（shenshen → dafeiyu，旧版 LEGACY_CHARACTER_IDS）。
    if (cid == QLatin1String("dafeiyu"))
        names.append(QStringLiteral("shenshen"));
    return names;
}

bool isUsableCharacterDir(const QString &characterDir) {
    const QDir dir(characterDir);
    if (!dir.exists())
        return false;
    // 传统 videos 树：递归找 webm / gif（旧版 rglob）。
    const QDir videos(dir.filePath(QStringLiteral("videos")));
    if (videos.exists()) {
        QDirIterator it(videos.absolutePath(),
                        QStringList{QStringLiteral("*.webm"), QStringLiteral("*.gif")},
                        QDir::Files, QDirIterator::Subdirectories);
        if (it.hasNext())
            return true;
    }
    // 角色包布局：`<id>/<version>-<variant>-<WxH>/character.json`。
    for (const QFileInfo &sub :
         dir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        if (QFileInfo::exists(QDir(sub.absoluteFilePath()).filePath(charpack::kIndexName)))
            return true;
    }
    return false;
}

}  // namespace pet::charroots
