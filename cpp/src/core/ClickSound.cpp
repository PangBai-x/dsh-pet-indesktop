#include "core/ClickSound.h"

#include "core/AudioClip.h"
#include "platform/SoundPlayer.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QRandomGenerator>

namespace pet {
namespace clicksound {

namespace {

constexpr int kMaxFolderCandidates = 128;
constexpr int kMaxDecodedCache = 32;

bool isSupportedSuffix(const QString &path) {
    const QString suffix =
        QLatin1Char('.') + QFileInfo(path).suffix().toLower();
    return supportedAudioExtensions().contains(suffix);
}

/// 已解码音频缓存（按绝对路径；同一文件反复点击不重复解码）。GUI 线程单线程访问。
QHash<QString, PcmClip> &decodeCache() {
    static QHash<QString, PcmClip> cache;
    return cache;
}

}  // namespace

ClickSoundPack defaultPack() {
    return ClickSoundPack{};
}

ClickSoundPack cleanPack(ClickSoundPack pack) {
    const QString kind = pack.kind.trimmed().toLower();
    if (kind != QStringLiteral("builtin") && kind != QStringLiteral("file") &&
        kind != QStringLiteral("folder")) {
        return defaultPack();
    }
    pack.kind = kind;
    if (kind == QStringLiteral("builtin")) {
        const QString id = pack.id.trimmed();
        pack.id = (id == QStringLiteral("duck")) ? QStringLiteral("duck")
                                                 : QStringLiteral("default");
        pack.path.clear();
        return pack;
    }
    pack.id = QStringLiteral("custom");
    pack.path = pack.path.trimmed().left(500);
    return pack;
}

ClickSoundPack packFromJson(const QJsonObject &obj) {
    ClickSoundPack pack;
    pack.kind = obj.value(QStringLiteral("kind")).toString(pack.kind);
    pack.id = obj.value(QStringLiteral("id")).toString(pack.id);
    pack.path = obj.value(QStringLiteral("path")).toString(pack.path);
    return cleanPack(pack);
}

QJsonObject packToJson(const ClickSoundPack &pack) {
    const ClickSoundPack clean = cleanPack(pack);
    QJsonObject obj;
    obj.insert(QStringLiteral("kind"), clean.kind);
    obj.insert(QStringLiteral("id"), clean.id);
    obj.insert(QStringLiteral("path"), clean.path);
    return obj;
}

QStringList supportedAudioExtensions() {
    return {QStringLiteral(".wav"), QStringLiteral(".mp3"), QStringLiteral(".ogg"),
            QStringLiteral(".flac"), QStringLiteral(".m4a")};
}

QStringList resolveCandidates(const ClickSoundPack &pack, const QString &assetsDir,
                              const QString &dataDir) {
    const ClickSoundPack clean = cleanPack(pack);
    const QDir assets(assetsDir);
    const QDir sounds(assets.filePath(QStringLiteral("sounds")));

    if (clean.kind == QStringLiteral("builtin")) {
        if (clean.id == QStringLiteral("duck")) {
            const QDir duck(sounds.filePath(QStringLiteral("duck")));
            QStringList out;
            const QFileInfoList entries =
                duck.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
            for (const QFileInfo &info : entries) {
                if (isSupportedSuffix(info.fileName()))
                    out.append(info.absoluteFilePath());
            }
            return out;
        }
        QStringList out;
        if (!dataDir.isEmpty()) {
            const QString userClick =
                QDir(dataDir).filePath(QStringLiteral("sounds/click.wav"));
            if (QFileInfo::exists(userClick))
                out.append(userClick);
        }
        const QString builtClick = sounds.filePath(QStringLiteral("click.wav"));
        if (QFileInfo::exists(builtClick))
            out.append(builtClick);
        return out;
    }

    if (clean.kind == QStringLiteral("file")) {
        if (clean.path.isEmpty())
            return {};
        const QFileInfo info(clean.path);
        if (info.isFile() && isSupportedSuffix(clean.path))
            return {info.absoluteFilePath()};
        return {};
    }

    if (clean.kind == QStringLiteral("folder")) {
        if (clean.path.isEmpty())
            return {};
        const QDir dir(clean.path);
        if (!dir.exists())
            return {};
        QStringList out;
        const QFileInfoList entries =
            dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &info : entries) {
            if (!isSupportedSuffix(info.fileName()))
                continue;
            out.append(info.absoluteFilePath());
            if (out.size() >= kMaxFolderCandidates)
                break;
        }
        return out;
    }

    return {};
}

QString pickCandidate(const QStringList &candidates, int randomIndex) {
    if (candidates.isEmpty())
        return QString();
    if (candidates.size() == 1)
        return candidates.first();
    const int n = static_cast<int>(candidates.size());
    const int index =
        (randomIndex < 0) ? QRandomGenerator::global()->bounded(n) : (randomIndex % n);
    return candidates.at(index);
}

bool play(const ClickSoundPack &pack, const QString &assetsDir, const QString &dataDir,
          int volumePercent, QString *usedPath) {
    const QStringList candidates = resolveCandidates(pack, assetsDir, dataDir);
    const QString chosen = pickCandidate(candidates);
    if (usedPath != nullptr)
        *usedPath = chosen;
    if (chosen.isEmpty())
        return false;

    if (QFileInfo(chosen).suffix().compare(QStringLiteral("wav"), Qt::CaseInsensitive) == 0)
        return SoundPlayer::playWav(chosen, volumePercent);

    QHash<QString, PcmClip> &cache = decodeCache();
    PcmClip clip;
    const auto it = cache.constFind(chosen);
    if (it != cache.constEnd()) {
        clip = it.value();
    } else {
        QString error;
        if (!decodeAudioFile(chosen, &clip, &error)) {
            qWarning().noquote() << "点击音效解码失败：" << chosen << error;
            return false;
        }
        if (clip.isEmpty())
            return false;
        if (cache.size() >= kMaxDecodedCache)
            cache.clear();
        cache.insert(chosen, clip);
    }
    return SoundPlayer::playPcm(clip.pcm, clip.sampleRate, clip.channels, volumePercent);
}

void clearDecodeCache() {
    decodeCache().clear();
}

}  // namespace clicksound
}  // namespace pet
