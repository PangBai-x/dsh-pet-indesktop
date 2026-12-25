#include "platform/SoundPlayer.h"

#include <QByteArray>
#include <QDebug>
#include <QFile>
#include <QFileInfo>
#include <QtEndian>

#include <cstring>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <mmsystem.h>
#endif

namespace pet {

namespace {

#ifdef Q_OS_WIN

struct WavData {
    int channels = 0;
    int sampleRate = 0;
    int bitsPerSample = 0;
    QByteArray pcm;  // 16-bit little-endian 样本
};

quint16 readU16(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + offset));
}
quint32 readU32(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

/// 解析 RIFF/WAVE（仅 PCM 8/16-bit；8-bit 无符号转 16-bit 有符号）。失败返回 false。
bool parseWav(const QByteArray &raw, WavData *out, QString *error) {
    if (raw.size() < 12 || raw.mid(0, 4) != QByteArrayLiteral("RIFF") ||
        raw.mid(8, 4) != QByteArrayLiteral("WAVE")) {
        if (error != nullptr)
            *error = QStringLiteral("不是 RIFF/WAVE 文件");
        return false;
    }
    int pos = 12;
    bool haveFmt = false;
    while (pos + 8 <= raw.size()) {
        const QByteArray id = raw.mid(pos, 4);
        const quint32 size = readU32(raw, pos + 4);
        const int body = pos + 8;
        const int available = qMin<int>(static_cast<int>(qMin<quint32>(size, quint32(raw.size()))),
                                        raw.size() - body);
        if (available < 0)
            break;
        if (id == "fmt " && available >= 16) {
            const quint16 format = readU16(raw, body);
            if (format != 1) {  // WAVE_FORMAT_PCM
                if (error != nullptr)
                    *error = QStringLiteral("仅支持 PCM WAV（format=%1）").arg(format);
                return false;
            }
            out->channels = readU16(raw, body + 2);
            out->sampleRate = static_cast<int>(readU32(raw, body + 4));
            out->bitsPerSample = readU16(raw, body + 14);
            haveFmt = true;
        } else if (id == "data" && haveFmt) {
            if (out->channels < 1 || out->channels > 2 || out->sampleRate <= 0 ||
                (out->bitsPerSample != 16 && out->bitsPerSample != 8)) {
                if (error != nullptr)
                    *error = QStringLiteral("不支持的 WAV 格式（channels=%1 rate=%2 bits=%3）")
                                 .arg(out->channels)
                                 .arg(out->sampleRate)
                                 .arg(out->bitsPerSample);
                return false;
            }
            if (out->bitsPerSample == 16) {
                out->pcm = raw.mid(body, available - (available % 2));
            } else {
                const int frames = available;
                QByteArray converted(frames * 2, Qt::Uninitialized);
                for (int i = 0; i < frames; ++i) {
                    const int s = (static_cast<int>(static_cast<quint8>(raw.at(body + i))) - 128) * 256;
                    qToLittleEndian<qint16>(static_cast<qint16>(s),
                                            reinterpret_cast<uchar *>(converted.data() + i * 2));
                }
                out->pcm = converted;
            }
            return !out->pcm.isEmpty();
        }
        pos = body + static_cast<int>(size) + static_cast<int>(size & 1u);  // 块按偶数字节对齐
    }
    if (error != nullptr)
        *error = haveFmt ? QStringLiteral("缺少 data 块") : QStringLiteral("缺少 fmt 块");
    return false;
}

/// 按音量缩放 16-bit 样本（0 = 静音，100 = 原声）。
QByteArray scalePcm16(const QByteArray &pcm, int volumePercent) {
    const int volume = qBound(0, volumePercent, 100);
    if (volume == 100)
        return pcm;
    QByteArray out = pcm;
    const int samples = pcm.size() / 2;
    auto *dst = reinterpret_cast<uchar *>(out.data());
    for (int i = 0; i < samples; ++i) {
        const int s = qFromLittleEndian<qint16>(dst + i * 2);
        const int scaled = qBound(-32768, s * volume / 100, 32767);
        qToLittleEndian<qint16>(static_cast<qint16>(scaled), dst + i * 2);
    }
    return out;
}

/// 进程级 4 路 waveOut 池（GUI 线程调用；轮转分配槽位，连点/鸭子 press+release
/// 可叠音而不互相 reset 顶掉，对齐旧版 sound_winmm 的多路池）。
struct WaveOutState {
    HWAVEOUT device = nullptr;
    WAVEHDR header{};
    char *buffer = nullptr;
    bool prepared = false;
    int sampleRate = 0;  // 当前设备输出格式（变化时关闭重开）
    int channels = 0;

    void close() {
        if (device != nullptr) {
            ::waveOutReset(device);
            if (prepared) {
                ::waveOutUnprepareHeader(device, &header, sizeof(WAVEHDR));
                prepared = false;
            }
            ::waveOutClose(device);
            device = nullptr;
        }
        delete[] buffer;
        buffer = nullptr;
        header = WAVEHDR{};
        sampleRate = 0;
        channels = 0;
    }
};

struct WaveOutPool {
    static constexpr int kEntries = 4;
    WaveOutState entries[kEntries];  // 不能用 slots：Qt 的 slots 宏会吃掉标识符
    int next = 0;
    WaveOutState &nextSlot() { return entries[(next++) % kEntries]; }
    void closeAll() {
        for (WaveOutState &entry : entries)
            entry.close();
    }
    ~WaveOutPool() { closeAll(); }
};

WaveOutPool &waveState() {
    static WaveOutPool pool;
    return pool;
}

/// 播放一段 16-bit 小端交错 PCM（采样率/声道与设备当前格式不同会重开设备）。
bool playPcm16Win(const QByteArray &pcm, int sampleRate, int channels, int volumePercent) {
    if (pcm.isEmpty() || sampleRate <= 0 || channels < 1 || channels > 2 ||
        (pcm.size() % 2) != 0)
        return false;

    WaveOutState &state = waveState().nextSlot();
    if (state.device != nullptr &&
        (state.sampleRate != sampleRate || state.channels != channels)) {
        // 切换音源（如 内置默认包 ↔ 小黄鸭包）采样格式不同：关掉旧设备重开。
        state.close();
    }
    if (state.device == nullptr) {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = static_cast<WORD>(channels);
        format.nSamplesPerSec = static_cast<DWORD>(sampleRate);
        format.wBitsPerSample = 16;
        format.nBlockAlign = static_cast<WORD>(channels * 2);
        format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
        format.cbSize = 0;
        const MMRESULT openResult =
            ::waveOutOpen(&state.device, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL);
        if (openResult != MMSYSERR_NOERROR) {
            state.device = nullptr;
            qWarning() << "音效设备打开失败（waveOutOpen=" << openResult << "）";
            return false;
        }
        state.sampleRate = sampleRate;
        state.channels = channels;
    }

    // 顶掉上一声：reset 后再 unprepare/释放旧缓冲，避免驱动仍引用已释放内存。
    ::waveOutReset(state.device);
    if (state.prepared) {
        ::waveOutUnprepareHeader(state.device, &state.header, sizeof(WAVEHDR));
        state.prepared = false;
    }
    delete[] state.buffer;
    state.buffer = nullptr;
    state.header = WAVEHDR{};

    const QByteArray scaled = scalePcm16(pcm, volumePercent);
    state.buffer = new char[static_cast<size_t>(scaled.size())];
    memcpy(state.buffer, scaled.constData(), static_cast<size_t>(scaled.size()));
    state.header.lpData = state.buffer;
    state.header.dwBufferLength = static_cast<DWORD>(scaled.size());
    state.header.dwFlags = 0;

    MMRESULT result = ::waveOutPrepareHeader(state.device, &state.header, sizeof(WAVEHDR));
    if (result != MMSYSERR_NOERROR) {
        qWarning() << "音效缓冲准备失败（waveOutPrepareHeader=" << result << "）";
        delete[] state.buffer;
        state.buffer = nullptr;
        return false;
    }
    state.prepared = true;
    result = ::waveOutWrite(state.device, &state.header, sizeof(WAVEHDR));
    if (result != MMSYSERR_NOERROR) {
        qWarning() << "音效播放失败（waveOutWrite=" << result << "）";
        return false;
    }
    return true;
}

#endif  // Q_OS_WIN

}  // namespace

bool SoundPlayer::playWav(const QString &absolutePath, int volumePercent) {
    if (absolutePath.isEmpty() || !QFileInfo::exists(absolutePath))
        return false;
#ifdef Q_OS_WIN
    QFile file(absolutePath);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning().noquote() << "音效文件无法打开：" << absolutePath << file.errorString();
        return false;
    }
    const QByteArray raw = file.readAll();
    WavData wav;
    QString error;
    if (!parseWav(raw, &wav, &error)) {
        qWarning().noquote() << "音效格式无法播放：" << absolutePath << error;
        return false;
    }
    return playPcm16Win(wav.pcm, wav.sampleRate, wav.channels, volumePercent);
#else
    Q_UNUSED(volumePercent);
    return false;
#endif
}

bool SoundPlayer::playPcm(const QByteArray &pcm16, int sampleRate, int channels,
                          int volumePercent) {
#ifdef Q_OS_WIN
    return playPcm16Win(pcm16, sampleRate, channels, volumePercent);
#else
    Q_UNUSED(pcm16);
    Q_UNUSED(sampleRate);
    Q_UNUSED(channels);
    Q_UNUSED(volumePercent);
    return false;
#endif
}

void SoundPlayer::shutdown() {
#ifdef Q_OS_WIN
    waveState().closeAll();
#endif
}

}  // namespace pet
