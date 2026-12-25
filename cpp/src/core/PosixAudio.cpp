#include "core/PosixAudio.h"

#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

#include <algorithm>
#include <climits>
#include <cstring>

namespace pet::posixaudio {
namespace {

void appendLe16(QByteArray *out, quint16 value) {
    out->append(static_cast<char>(value & 0xFF));
    out->append(static_cast<char>((value >> 8) & 0xFF));
}

void appendLe32(QByteArray *out, quint32 value) {
    out->append(static_cast<char>(value & 0xFF));
    out->append(static_cast<char>((value >> 8) & 0xFF));
    out->append(static_cast<char>((value >> 16) & 0xFF));
    out->append(static_cast<char>((value >> 24) & 0xFF));
}

}  // namespace

QByteArray wavHeader(qint64 pcmBytes, int sampleRate, int channels) {
    const int rate = std::clamp(sampleRate, 1000, 192000);
    const int ch = std::clamp(channels, 1, 8);
    const quint32 dataSize =
        static_cast<quint32>(std::clamp<qint64>(pcmBytes, 0, UINT32_MAX - 44));
    const quint32 byteRate = static_cast<quint32>(rate) * ch * 2;
    const quint16 blockAlign = static_cast<quint16>(ch * 2);

    QByteArray out;
    out.reserve(44);
    out.append("RIFF", 4);
    appendLe32(&out, 36 + dataSize);
    out.append("WAVE", 4);
    out.append("fmt ", 4);
    appendLe32(&out, 16);            // PCM fmt chunk size
    appendLe16(&out, 1);             // PCM
    appendLe16(&out, static_cast<quint16>(ch));
    appendLe32(&out, static_cast<quint32>(rate));
    appendLe32(&out, byteRate);
    appendLe16(&out, blockAlign);
    appendLe16(&out, 16);            // bits per sample
    out.append("data", 4);
    appendLe32(&out, dataSize);
    return out;
}

namespace {
quint16 le16(const char *p) {
    return static_cast<quint16>(static_cast<unsigned char>(p[0]))
           | (static_cast<quint16>(static_cast<unsigned char>(p[1])) << 8);
}
quint32 le32(const char *p) {
    return static_cast<quint32>(static_cast<unsigned char>(p[0]))
           | (static_cast<quint32>(static_cast<unsigned char>(p[1])) << 8)
           | (static_cast<quint32>(static_cast<unsigned char>(p[2])) << 16)
           | (static_cast<quint32>(static_cast<unsigned char>(p[3])) << 24);
}
}  // namespace

bool parseWavPcm(const QByteArray &wav, QByteArray *pcm, int *sampleRate, int *channels) {
    if (wav.size() < 44 || pcm == nullptr || sampleRate == nullptr || channels == nullptr)
        return false;
    if (std::memcmp(wav.constData(), "RIFF", 4) != 0
        || std::memcmp(wav.constData() + 8, "WAVE", 4) != 0)
        return false;
    // 扫描 fmt / data chunk（兼容额外元数据块）。
    int offset = 12;
    int fmtRate = 0, fmtChannels = 0, fmtBits = 0;
    int dataOffset = -1;
    quint32 dataSize = 0;
    while (offset + 8 <= wav.size()) {
        const char *id = wav.constData() + offset;
        const quint32 size = le32(wav.constData() + offset + 4);
        const int payload = offset + 8;
        if (payload + static_cast<qint64>(size) > wav.size())
            break;
        if (std::memcmp(id, "fmt ", 4) == 0 && size >= 16) {
            const quint16 fmt = le16(wav.constData() + payload);
            fmtChannels = le16(wav.constData() + payload + 2);
            fmtRate = static_cast<int>(le32(wav.constData() + payload + 4));
            fmtBits = le16(wav.constData() + payload + 14);
            if (fmt != 1)
                return false;  // 非 PCM
        } else if (std::memcmp(id, "data", 4) == 0) {
            dataOffset = payload;
            dataSize = size;
        }
        offset = payload + static_cast<int>(size) + (size % 2);
    }
    if (fmtRate <= 0 || fmtChannels <= 0 || fmtBits != 16 || dataOffset < 0)
        return false;
    *pcm = wav.mid(dataOffset, static_cast<int>(dataSize));
    *sampleRate = fmtRate;
    *channels = fmtChannels;
    return true;
}

QByteArray wrapWav(const QByteArray &pcm16, int sampleRate, int channels) {
    QByteArray out = wavHeader(pcm16.size(), sampleRate, channels);
    out.append(pcm16);
    return out;
}

QByteArray scaleVolume(const QByteArray &pcm16, int volumePercent) {
    const int vol = std::clamp(volumePercent, 0, 100);
    if (vol == 100 || pcm16.isEmpty())
        return pcm16;
    if (vol == 0)
        return QByteArray(pcm16.size(), '\0');

    QByteArray out(pcm16.size(), '\0');
    const int samples = pcm16.size() / 2;
    const qint16 *src = reinterpret_cast<const qint16 *>(pcm16.constData());
    qint16 *dst = reinterpret_cast<qint16 *>(out.data());
    for (int i = 0; i < samples; ++i) {
        const qint32 scaled = static_cast<qint32>(src[i]) * vol / 100;
        dst[i] = static_cast<qint16>(std::clamp<qint32>(scaled, SHRT_MIN, SHRT_MAX));
    }
    if (pcm16.size() % 2 != 0)
        out[out.size() - 1] = pcm16[pcm16.size() - 1];
    return out;
}

QStringList aplayPcmArgs(int sampleRate, int channels, bool fromStdin) {
    QStringList args{QStringLiteral("-q"), QStringLiteral("-f"), QStringLiteral("S16_LE"),
                     QStringLiteral("-r"), QString::number(std::clamp(sampleRate, 1000, 192000)),
                     QStringLiteral("-c"), QString::number(std::clamp(channels, 1, 8))};
    if (fromStdin)
        args.append(QStringLiteral("-"));
    return args;
}

QStringList aplayWavArgs(const QString &absolutePath) {
    return {QStringLiteral("-q"), absolutePath};
}

QStringList arecordArgs(int sampleRate, int channels) {
    return {QStringLiteral("-q"), QStringLiteral("-t"), QStringLiteral("raw"),
            QStringLiteral("-f"), QStringLiteral("S16_LE"),
            QStringLiteral("-r"), QString::number(std::clamp(sampleRate, 1000, 192000)),
            QStringLiteral("-c"), QString::number(std::clamp(channels, 1, 8))};
}

QStringList afplayArgs(const QString &absolutePath) {
    return {absolutePath};
}

QString findCommand(const QStringList &candidates) {
    for (const QString &candidate : candidates) {
        if (candidate.isEmpty())
            continue;
        const QFileInfo info(candidate);
        if (info.isAbsolute() && info.isFile() && info.isExecutable())
            return info.absoluteFilePath();
        const QStringList pathDirs =
            QProcessEnvironment::systemEnvironment().value(QStringLiteral("PATH")).split(
                QLatin1Char(':'), Qt::SkipEmptyParts);
        for (const QString &dir : pathDirs) {
            const QString full = QDir(dir).filePath(candidate);
            const QFileInfo fi(full);
            if (fi.isFile() && fi.isExecutable())
                return fi.absoluteFilePath();
        }
    }
    return {};
}

MacAudioFormat macInputFormat(int sampleRate, int channels) {
    MacAudioFormat fmt;
    fmt.sampleRate = double(std::clamp(sampleRate, 1000, 192000));
    fmt.channels = unsigned(std::clamp(channels, 1, 8));
    fmt.bytesPerFrame = fmt.channels * 2;
    fmt.bytesPerPacket = fmt.bytesPerFrame;
    return fmt;
}

bool isSupportedMacInputFormat(const MacAudioFormat &format) {
    return format.formatId == 0x6C70636Du &&
           format.formatFlags == 0x0Cu &&
           format.sampleRate >= 1000.0 && format.sampleRate <= 192000.0 &&
           format.channels >= 1 && format.channels <= 8 &&
           format.bitsPerChannel == 16 &&
           format.bytesPerFrame == format.channels * 2 &&
           format.framesPerPacket == 1 &&
           format.bytesPerPacket == format.bytesPerFrame;
}

}  // namespace pet::posixaudio
