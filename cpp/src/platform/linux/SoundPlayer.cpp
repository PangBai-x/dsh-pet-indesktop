// Linux 音效播放（M4-T64，替代原桩）：走系统 aplay（ALSA 命令行工具），
// 无新增编译依赖；WAV 解析 / 音量缩放 / 参数拼装由 core/PosixAudio 提供并在
// Windows 侧单测。找不到 aplay 时显式返回 false，调用方只记日志不阻断交互。
#include "platform/SoundPlayer.h"

#include "core/PosixAudio.h"

#include <QFile>
#include <QList>
#include <QProcess>

namespace pet {
namespace {

QList<QProcess *> &activePlayers() {
    static QList<QProcess *> players;
    return players;
}

void reapPlayers() {
    auto &players = activePlayers();
    for (int i = players.size() - 1; i >= 0; --i) {
        if (players.at(i)->state() == QProcess::NotRunning) {
            players.at(i)->deleteLater();
            players.removeAt(i);
        }
    }
}

bool launchPcm(const QByteArray &pcm16, int sampleRate, int channels, int volumePercent) {
    if (pcm16.isEmpty() || sampleRate <= 0 || channels <= 0)
        return false;
    const QString cmd = posixaudio::findCommand({QStringLiteral("aplay")});
    if (cmd.isEmpty())
        return false;
    reapPlayers();
    auto *proc = new QProcess();
    QObject::connect(proc, &QProcess::finished, proc, &QObject::deleteLater);
    proc->start(cmd, posixaudio::aplayPcmArgs(sampleRate, channels, true),
                QIODevice::ReadWrite);
    if (!proc->waitForStarted(2000)) {
        proc->kill();
        proc->waitForFinished(1000);
        proc->deleteLater();
        return false;
    }
    activePlayers().append(proc);
    proc->write(posixaudio::scaleVolume(pcm16, volumePercent));
    proc->closeWriteChannel();
    return true;
}

}  // namespace

bool SoundPlayer::playWav(const QString &absolutePath, int volumePercent) {
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly))
        return false;
    QByteArray pcm;
    int rate = 0, channels = 0;
    if (!posixaudio::parseWavPcm(file.readAll(), &pcm, &rate, &channels))
        return false;
    return launchPcm(pcm, rate, channels, volumePercent);
}

bool SoundPlayer::playPcm(const QByteArray &pcm16, int sampleRate, int channels,
                          int volumePercent) {
    return launchPcm(pcm16, sampleRate, channels, volumePercent);
}

void SoundPlayer::shutdown() {
    auto &players = activePlayers();
    for (QProcess *proc : players) {
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(1000);
        }
        proc->deleteLater();
    }
    players.clear();
}

}  // namespace pet
