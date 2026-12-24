// macOS 音效播放（M4-T64，替代原桩）：走系统 afplay + 临时 WAV 文件，
// 无新增编译依赖；WAV 封装 / 音量缩放由 core/PosixAudio 提供并在 Windows 侧单测。
// 找不到 afplay 时显式返回 false，调用方只记日志不阻断交互。
#include "platform/SoundPlayer.h"

#include "core/PosixAudio.h"

#include <QFile>
#include <QList>
#include <QProcess>
#include <QTemporaryFile>

namespace pet {
namespace {

struct ActivePlay {
    QProcess *process = nullptr;
    QTemporaryFile *temp = nullptr;
};

QList<ActivePlay> &activePlayers() {
    static QList<ActivePlay> players;
    return players;
}

void reapPlayers() {
    auto &players = activePlayers();
    for (int i = players.size() - 1; i >= 0; --i) {
        if (players.at(i).process->state() == QProcess::NotRunning) {
            players.at(i).process->deleteLater();
            delete players.at(i).temp;
            players.removeAt(i);
        }
    }
}

bool launchWav(const QByteArray &pcm16, int sampleRate, int channels, int volumePercent) {
    if (pcm16.isEmpty() || sampleRate <= 0 || channels <= 0)
        return false;
    const QString cmd = posixaudio::findCommand({QStringLiteral("afplay")});
    if (cmd.isEmpty())
        return false;
    reapPlayers();
    auto *temp = new QTemporaryFile(QStringLiteral("dsh-pet-sfx-XXXXXX.wav"));
    if (!temp->open()) {
        delete temp;
        return false;
    }
    temp->write(posixaudio::wrapWav(
        posixaudio::scaleVolume(pcm16, volumePercent), sampleRate, channels));
    temp->close();
    auto *proc = new QProcess();
    proc->start(cmd, posixaudio::afplayArgs(temp->fileName()));
    if (!proc->waitForStarted(2000)) {
        proc->kill();
        proc->waitForFinished(1000);
        proc->deleteLater();
        delete temp;
        return false;
    }
    activePlayers().append(ActivePlay{proc, temp});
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
    return launchWav(pcm, rate, channels, volumePercent);
}

bool SoundPlayer::playPcm(const QByteArray &pcm16, int sampleRate, int channels,
                          int volumePercent) {
    return launchWav(pcm16, sampleRate, channels, volumePercent);
}

void SoundPlayer::shutdown() {
    auto &players = activePlayers();
    for (const ActivePlay &item : players) {
        if (item.process->state() != QProcess::NotRunning) {
            item.process->kill();
            item.process->waitForFinished(1000);
        }
        item.process->deleteLater();
        delete item.temp;
    }
    players.clear();
}

}  // namespace pet
