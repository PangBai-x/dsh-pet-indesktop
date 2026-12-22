#include "core/AudioClip.h"

#include <QtGlobal>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/error.h>
#include <libavutil/frame.h>
#include <libavutil/mem.h>
#include <libavutil/opt.h>
#include <libavutil/samplefmt.h>
#include <libswresample/swresample.h>
}

namespace pet {

namespace {

QString avErrorText(int errnum) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errnum, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

constexpr int kMaxDurationSeconds = 180;

/// 把一帧解码结果经重采样器转成 S16 交错 PCM 追加到 out。
bool appendConverted(SwrContext *swr, AVFrame *frame, int outChannels, int outRate,
                     QByteArray *out, QString *error) {
    const int inRate = frame->sample_rate > 0 ? frame->sample_rate : outRate;
    const int outCount = static_cast<int>(av_rescale_rnd(
        swr_get_delay(swr, inRate) + frame->nb_samples, outRate, inRate, AV_ROUND_UP));
    if (outCount <= 0)
        return true;
    uint8_t *buffer = nullptr;
    const int alloc = av_samples_alloc(&buffer, nullptr, outChannels, outCount, AV_SAMPLE_FMT_S16, 1);
    if (alloc < 0) {
        if (error != nullptr)
            *error = QStringLiteral("分配重采样缓冲失败：%1").arg(avErrorText(alloc));
        return false;
    }
    const int converted = swr_convert(swr, &buffer, outCount,
                                      const_cast<const uint8_t **>(frame->extended_data),
                                      frame->nb_samples);
    if (converted < 0) {
        av_freep(&buffer);
        if (error != nullptr)
            *error = QStringLiteral("音频重采样失败：%1").arg(avErrorText(converted));
        return false;
    }
    if (converted > 0)
        out->append(reinterpret_cast<const char *>(buffer), converted * outChannels * 2);
    av_freep(&buffer);
    return true;
}

}  // namespace

bool decodeAudioFile(const QString &path, PcmClip *out, QString *error) {
    if (out == nullptr)
        return false;
    *out = PcmClip{};
    AVFormatContext *fmt = nullptr;
    AVCodecContext *ctx = nullptr;
    SwrContext *swr = nullptr;
    AVFrame *frame = nullptr;
    AVPacket *packet = nullptr;
    AVChannelLayout outLayout{};
    bool ok = false;

    auto fail = [&](const QString &message) {
        if (error != nullptr)
            *error = message;
        ok = false;
    };

    const QByteArray utf8 = path.toUtf8();
    int ret = avformat_open_input(&fmt, utf8.constData(), nullptr, nullptr);
    if (ret < 0) {
        fail(QStringLiteral("打开音频失败 %1：%2").arg(path, avErrorText(ret)));
        goto cleanup;
    }
    ret = avformat_find_stream_info(fmt, nullptr);
    if (ret < 0) {
        fail(QStringLiteral("读取音频流信息失败 %1：%2").arg(path, avErrorText(ret)));
        goto cleanup;
    }
    {
        const AVCodec *decoder = nullptr;
        const int streamIndex = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, &decoder, 0);
        if (streamIndex < 0 || decoder == nullptr) {
            fail(QStringLiteral("未找到音频流 %1").arg(path));
            goto cleanup;
        }
        const AVStream *stream = fmt->streams[streamIndex];
        ctx = avcodec_alloc_context3(decoder);
        if (ctx == nullptr) {
            fail(QStringLiteral("分配音频解码上下文失败"));
            goto cleanup;
        }
        ret = avcodec_parameters_to_context(ctx, stream->codecpar);
        if (ret < 0) {
            fail(QStringLiteral("复制音频解码参数失败：%1").arg(avErrorText(ret)));
            goto cleanup;
        }
        ctx->thread_count = 1;
        ret = avcodec_open2(ctx, decoder, nullptr);
        if (ret < 0) {
            fail(QStringLiteral("启动音频解码器失败：%1").arg(avErrorText(ret)));
            goto cleanup;
        }
        if (ctx->sample_rate <= 0 || ctx->ch_layout.nb_channels <= 0) {
            fail(QStringLiteral("音频参数无效（采样率或声道数为 0）"));
            goto cleanup;
        }

        const int outChannels = ctx->ch_layout.nb_channels >= 2 ? 2 : 1;
        const int outRate = ctx->sample_rate;
        av_channel_layout_default(&outLayout, outChannels);
        ret = swr_alloc_set_opts2(&swr, &outLayout, AV_SAMPLE_FMT_S16, outRate, &ctx->ch_layout,
                                  ctx->sample_fmt, ctx->sample_rate, 0, nullptr);
        if (ret < 0 || swr == nullptr) {
            fail(QStringLiteral("创建音频重采样器失败：%1").arg(avErrorText(ret)));
            goto cleanup;
        }
        ret = swr_init(swr);
        if (ret < 0) {
            fail(QStringLiteral("初始化音频重采样器失败：%1").arg(avErrorText(ret)));
            goto cleanup;
        }

        frame = av_frame_alloc();
        packet = av_packet_alloc();
        if (frame == nullptr || packet == nullptr) {
            fail(QStringLiteral("分配音频帧/包缓冲失败"));
            goto cleanup;
        }

        const int maxBytes = outRate * outChannels * 2 * kMaxDurationSeconds;
        QByteArray pcm;
        bool eof = false;
        while (!eof) {
            ret = av_read_frame(fmt, packet);
            if (ret < 0)
                break;
            if (packet->stream_index != streamIndex) {
                av_packet_unref(packet);
                continue;
            }
            ret = avcodec_send_packet(ctx, packet);
            av_packet_unref(packet);
            if (ret < 0 && ret != AVERROR(EAGAIN)) {
                fail(QStringLiteral("音频解码失败：%1").arg(avErrorText(ret)));
                goto cleanup;
            }
            while (true) {
                ret = avcodec_receive_frame(ctx, frame);
                if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
                    break;
                if (ret < 0) {
                    fail(QStringLiteral("音频解码失败：%1").arg(avErrorText(ret)));
                    goto cleanup;
                }
                if (!appendConverted(swr, frame, outChannels, outRate, &pcm, error))
                    goto cleanup;
                av_frame_unref(frame);
                if (pcm.size() > maxBytes) {
                    fail(QStringLiteral("音频过长（超过 %1 秒），拒绝解码").arg(kMaxDurationSeconds));
                    goto cleanup;
                }
            }
            if (ret == AVERROR_EOF)
                eof = true;
        }
        // 冲刷解码器：送空包后把残留帧也取出来。
        avcodec_send_packet(ctx, nullptr);
        while (true) {
            ret = avcodec_receive_frame(ctx, frame);
            if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF)
                break;
            if (ret < 0)
                break;
            if (!appendConverted(swr, frame, outChannels, outRate, &pcm, error))
                goto cleanup;
            av_frame_unref(frame);
        }
        // 冲刷重采样器（延迟样本）。
        {
            const int remaining = swr_get_out_samples(swr, 0);
            if (remaining > 0) {
                uint8_t *buffer = nullptr;
                if (av_samples_alloc(&buffer, nullptr, outChannels, remaining, AV_SAMPLE_FMT_S16, 1) >=
                    0) {
                    const int converted = swr_convert(swr, &buffer, remaining, nullptr, 0);
                    if (converted > 0)
                        pcm.append(reinterpret_cast<const char *>(buffer), converted * outChannels * 2);
                    av_freep(&buffer);
                }
            }
        }
        if (pcm.isEmpty()) {
            fail(QStringLiteral("音频里没有可播放的采样数据"));
            goto cleanup;
        }
        out->pcm = pcm;
        out->sampleRate = outRate;
        out->channels = outChannels;
        ok = true;
    }

cleanup:
    if (packet != nullptr)
        av_packet_free(&packet);
    if (frame != nullptr)
        av_frame_free(&frame);
    if (swr != nullptr)
        swr_free(&swr);
    av_channel_layout_uninit(&outLayout);
    if (ctx != nullptr)
        avcodec_free_context(&ctx);
    if (fmt != nullptr)
        avformat_close_input(&fmt);
    if (!ok)
        *out = PcmClip{};
    return ok;
}

}  // namespace pet
