#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace pet {
namespace clicksound {

/// 点击音效音源包（M4-T26，旧版键 `click_sound_pack`）：
/// `kind` = builtin（内置）/ file（自定义单文件）/ folder（自定义文件夹随机）；
/// `id` = builtin 时 default / duck，否则 custom；`path` 仅自定义源使用。
struct ClickSoundPack {
    QString kind = QStringLiteral("builtin");
    QString id = QStringLiteral("default");
    QString path;

    bool operator==(const ClickSoundPack &other) const {
        return kind == other.kind && id == other.id && path == other.path;
    }
    bool operator!=(const ClickSoundPack &other) const { return !(*this == other); }
};

ClickSoundPack defaultPack();

/// 清洗（对齐旧版 `_clean_click_sound_pack`）：kind 非法 → builtin/default；
/// builtin 的 id 只认 default/duck（其余归 default）且 path 清空；自定义源 id 归 custom；
/// path 去空白、截 500。
ClickSoundPack cleanPack(ClickSoundPack pack);

ClickSoundPack packFromJson(const QJsonObject &obj);
QJsonObject packToJson(const ClickSoundPack &pack);

/// 支持的音频扩展名（小写带点；对齐旧版 SUPPORTED_AUDIO_EXTENSIONS）。
QStringList supportedAudioExtensions();

/// 解析候选音频（对齐旧版 `resolve_click_sound_candidates`）：
/// - builtin/default：`dataDir/sounds/click.wav`（用户覆盖）优先，再 `assetsDir/sounds/click.wav`；
/// - builtin/duck：`assetsDir/sounds/duck/` 下受支持音频（按名排序）；
/// - file：路径存在且扩展名受支持 → 单条；
/// - folder：目录下受支持音频（按名排序，最多 128 条）。
QStringList resolveCandidates(const ClickSoundPack &pack, const QString &assetsDir,
                              const QString &dataDir);

/// 从候选里挑一条：空列表 → 空串；单条 → 它自己；`randomIndex < 0` 用全局随机，
/// 否则取 `randomIndex % 条数`（测试可注入）。
QString pickCandidate(const QStringList &candidates, int randomIndex = -1);

/// 播放一次点击音效：候选随机一条；WAV 直放，其余（mp3/ogg/m4a…）用 FFmpeg 整段
/// 解码后内存缓存、经 `SoundPlayer::playPcm` 播放。返回是否成功；`usedPath` 回传
/// 选中的文件（失败时便于记日志）。
bool play(const ClickSoundPack &pack, const QString &assetsDir, const QString &dataDir,
          int volumePercent, QString *usedPath = nullptr);

/// 解析小黄鸭包的 press/release 成对音效（ya1 / ya2，mp3 解码为 WAV 缓存并给出
/// press 时长，秒）；非 duck 包或文件不齐返回 false（对齐旧版 resolve_click_sound_pair）。
bool resolvePair(const ClickSoundPack &pack, const QString &assetsDir,
                 const QString &dataDir, QString *pressPath, QString *releasePath,
                 double *pressDurationSec = nullptr);

/// 播放点击音效：duck 包走 press(ya1) + 在末尾前 100ms 衔接 release(ya2)，
/// 连点以代次作废旧 release；其它包退化到 play() 单条随机。
bool playPair(const ClickSoundPack &pack, const QString &assetsDir,
              const QString &dataDir, int volumePercent, QString *usedPath = nullptr);

/// 测试用：清空解码缓存。
void clearDecodeCache();

}  // namespace clicksound
}  // namespace pet
