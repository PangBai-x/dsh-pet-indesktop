#include "core/ClickSound.h"

#include "core/AudioClip.h"
#include "platform/SoundPlayer.h"

#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QTimer>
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

namespace {
/// 解码结果常驻缓存（含 PCM 时长），供成对播放与随机播放共用。
const PcmClip *decodedClip(const QString &path) {
    QHash<QString, PcmClip> &cache = decodeCache();
    const auto it = cache.constFind(path);
    if (it != cache.constEnd())
        return &it.value();
    PcmClip clip;
    QString error;
    if (!decodeAudioFile(path, &clip, &error) || clip.isEmpty()) {
        qWarning().noquote() << "点击音效解码失败：" << path << error;
        return nullptr;
    }
    if (cache.size() >= kMaxDecodedCache)
        cache.clear();
    cache.insert(path, clip);
    return &cache.constFind(path).value();
}

bool playOne(const QString &path, int volumePercent) {
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().compare(QStringLiteral("wav"), Qt::CaseInsensitive) == 0)
        return SoundPlayer::playWav(path, volumePercent);
    const PcmClip *clip = decodedClip(path);
    if (clip == nullptr)
        return false;
    return SoundPlayer::playPcm(clip->pcm, clip->sampleRate, clip->channels, volumePercent);
}

int &pairGeneration() {
    static int generation = 0;
    return generation;
}
}  // namespace

bool play(const ClickSoundPack &pack, const QString &assetsDir, const QString &dataDir,
          int volumePercent, QString *usedPath) {
    const QString chosen = pickCandidate(resolveCandidates(pack, assetsDir, dataDir));
    if (usedPath != nullptr)
        *usedPath = chosen;
    return playOne(chosen, volumePercent);
}

bool resolvePair(const ClickSoundPack &pack, const QString &assetsDir,
                 const QString &dataDir, QString *pressPath, QString *releasePath,
                 double *pressDurationSec) {
    if (pressPath != nullptr)
        pressPath->clear();
    if (releasePath != nullptr)
        releasePath->clear();
    if (pressDurationSec != nullptr)
        *pressDurationSec = 0.0;
    if (pack.kind != QLatin1String("builtin") || pack.id != QLatin1String("duck"))
        return false;
    QString press, release;
    for (const QString &path : resolveCandidates(pack, assetsDir, dataDir)) {
        const QString stem = QFileInfo(path).baseName().toLower();
        if (stem == QLatin1String("ya1"))
            press = path;
        else if (stem == QLatin1String("ya2"))
            release = path;
    }
    if (press.isEmpty() || release.isEmpty())
        return false;
    if (pressDurationSec != nullptr) {
        const PcmClip *clip = decodedClip(press);
        if (clip != nullptr && clip->sampleRate > 0 && clip->channels > 0)
            *pressDurationSec = double(clip->pcm.size()) /
                                double(clip->sampleRate * clip->channels * 2);
    }
    if (pressPath != nullptr)
        *pressPath = press;
    if (releasePath != nullptr)
        *releasePath = release;
    return true;
}

bool playPair(const ClickSoundPack &pack, const QString &assetsDir,
              const QString &dataDir, int volumePercent, QString *usedPath) {
    QString press, release;
    double pressDuration = 0.0;
    if (!resolvePair(pack, assetsDir, dataDir, &press, &release, &pressDuration))
        return play(pack, assetsDir, dataDir, volumePercent, usedPath);
    if (usedPath != nullptr)
        *usedPath = press;
    const int generation = ++pairGeneration();
    if (!playOne(press, volumePercent))
        return false;
    // 末尾前 100ms 接 ya2（旧版 play_release_sound 的同款衔接），
    // 期间再次点击会递增代次并让旧 release 作废（不叠出上一轮的尾巴）。
    const int delayMs = qMax(0, static_cast<int>(qRound((pressDuration - 0.1) * 1000.0)));
    QTimer::singleShot(delayMs, [release, volumePercent, generation]() {
        if (generation == pairGeneration())
            playOne(release, volumePercent);
    });
    return true;
}

void clearDecodeCache() {
    decodeCache().clear();
}

}  // namespace clicksound
}  // namespace pet
