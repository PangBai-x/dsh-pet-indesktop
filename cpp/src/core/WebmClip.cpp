#include "core/WebmClip.h"
#include "core/SessionGuard.h"

#include <QDebug>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace pet::media {

namespace {

QString avErrorText(int errnum) {
    char buf[AV_ERROR_MAX_STRING_SIZE] = {0};
    av_strerror(errnum, buf, sizeof(buf));
    return QString::fromUtf8(buf);
}

}  // namespace

WebmClip::WebmClip() = default;

WebmClip::~WebmClip() {
    close();
}

bool WebmClip::open(const QString &path, QString *error) {
    if (pet::session::isSessionEnding()) {
        if (error != nullptr)
            *error = QStringLiteral("会话正在结束，停止派生解码进程");
        return false;
    }
    close();
    m_info = ClipInfo{};
    m_draining = false;
    m_eof = false;

    const QByteArray utf8 = path.toUtf8();
    int ret = avformat_open_input(&m_fmt, utf8.constData(), nullptr, nullptr);
    if (ret < 0) {
        if (error != nullptr)
            *error = QStringLiteral("打开视频失败 %1：%2").arg(path, avErrorText(ret));
        return false;
    }
    ret = avformat_find_stream_info(m_fmt, nullptr);
    if (ret < 0) {
        if (error != nullptr)
            *error = QStringLiteral("读取视频流信息失败 %1：%2").arg(path, avErrorText(ret));
        close();
        return false;
    }

    const AVCodec *decoder = nullptr;
    m_streamIndex = av_find_best_stream(m_fmt, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
    if (m_streamIndex < 0 || decoder == nullptr) {
        if (error != nullptr)
            *error = QStringLiteral("未找到视频流 %1").arg(path);
        close();
        return false;
    }
    AVStream *stream = m_fmt->streams[m_streamIndex];
    m_info.codec = QString::fromLatin1(decoder->name);
    m_info.width = stream->codecpar->width;
    m_info.height = stream->codecpar->height;

    // VP9 素材必须选 libvpx-vp9：FFmpeg 原生 vp9 解码器会丢掉 WebM 的 alpha。
    if (stream->codecpar->codec_id == AV_CODEC_ID_VP9) {
        if (const AVCodec *libvpx = avcodec_find_decoder_by_name("libvpx-vp9")) {
            decoder = libvpx;
            m_info.codec = QStringLiteral("libvpx-vp9");
        } else {
            qWarning() << "FFmpeg 缺少 libvpx-vp9 解码器，透明通道可能丢失：" << path;
        }
    }

    m_ctx = avcodec_alloc_context3(decoder);
    if (m_ctx == nullptr) {
        if (error != nullptr)
            *error = QStringLiteral("分配解码上下文失败");
        close();
        return false;
    }
    ret = avcodec_parameters_to_context(m_ctx, stream->codecpar);
    if (ret < 0) {
        if (error != nullptr)
            *error = QStringLiteral("复制解码参数失败：%1").arg(avErrorText(ret));
        close();
        return false;
    }
    // 单线程解码：640×360 单帧解码量极小，多线程只白付线程池内存（与 Python 版同结论）。
    m_ctx->thread_count = 1;
    ret = avcodec_open2(m_ctx, decoder, nullptr);
    if (ret < 0) {
        if (error != nullptr)
            *error = QStringLiteral("启动解码器失败：%1").arg(avErrorText(ret));
        close();
        return false;
    }

    const AVRational fr = av_guess_frame_rate(m_fmt, stream, nullptr);
    m_info.fps = (fr.num > 0 && fr.den > 0) ? av_q2d(fr) : 24.0;
    if (m_info.fps < 1.0 || m_info.fps > 240.0)
        m_info.fps = 24.0;
    if (stream->duration != AV_NOPTS_VALUE && stream->duration > 0)
        m_info.durationSeconds = stream->duration * av_q2d(stream->time_base);
    else if (m_fmt->duration != AV_NOPTS_VALUE && m_fmt->duration > 0)
        m_info.durationSeconds = static_cast<double>(m_fmt->duration) / AV_TIME_BASE;

    m_frame = av_frame_alloc();
    m_packet = av_packet_alloc();
    if (m_frame == nullptr || m_packet == nullptr) {
        if (error != nullptr)
            *error = QStringLiteral("分配帧/包缓冲失败");
        close();
        return false;
    }
    return true;
}

void WebmClip::close() {
    if (m_sws != nullptr) {
        sws_freeContext(m_sws);
        m_sws = nullptr;
    }
    if (m_packet != nullptr) {
        av_packet_free(&m_packet);
        m_packet = nullptr;
    }
    if (m_frame != nullptr) {
        av_frame_free(&m_frame);
        m_frame = nullptr;
    }
    if (m_ctx != nullptr) {
        avcodec_free_context(&m_ctx);
        m_ctx = nullptr;
    }
    if (m_fmt != nullptr) {
        avformat_close_input(&m_fmt);
        m_fmt = nullptr;
    }
    m_streamIndex = -1;
    m_swsWidth = 0;
    m_swsHeight = 0;
    m_swsFormat = -1;
    m_draining = false;
    m_eof = false;
}

bool WebmClip::convertFrame(QImage *out) {
    if (out == nullptr || m_frame == nullptr)
        return false;
    const int w = m_frame->width;
    const int h = m_frame->height;
    if (w <= 0 || h <= 0)
        return false;
    const int srcFormat = m_frame->format;
    const AVPixelFormat pixFmt = static_cast<AVPixelFormat>(srcFormat);
    const AVPixFmtDescriptor *desc = av_pix_fmt_desc_get(pixFmt);
    if (desc != nullptr && (desc->flags & AV_PIX_FMT_FLAG_ALPHA) != 0) {
        if (!m_info.hasAlpha) {
            m_info.hasAlpha = true;
            if (m_info.width == 0) {
                m_info.width = w;
                m_info.height = h;
            }
        }
    }

    m_sws = sws_getCachedContext(m_sws, w, h, pixFmt, w, h, AV_PIX_FMT_RGBA,
                                 SWS_BILINEAR, nullptr, nullptr, nullptr);
    if (m_sws == nullptr)
        return false;
    m_swsWidth = w;
    m_swsHeight = h;
    m_swsFormat = srcFormat;

    QImage image(w, h, QImage::Format_RGBA8888);
    if (image.isNull())
        return false;
    uint8_t *dstData[4] = {image.bits(), nullptr, nullptr, nullptr};
    int dstLinesize[4] = {static_cast<int>(image.bytesPerLine()), 0, 0, 0};
    sws_scale(m_sws, m_frame->data, m_frame->linesize, 0, h, dstData, dstLinesize);
    *out = image;
    return true;
}

bool WebmClip::decodeNext(QImage *out) {
    if (pet::session::isSessionEnding())
        return false;
    if (m_ctx == nullptr || m_fmt == nullptr || out == nullptr)
        return false;

    for (;;) {
        int ret = avcodec_receive_frame(m_ctx, m_frame);
        if (ret == 0) {
            const bool ok = convertFrame(out);
            av_frame_unref(m_frame);
            if (ok)
                return true;
            continue;
        }
        if (ret == AVERROR_EOF) {
            m_eof = true;
            return false;
        }
        if (ret != AVERROR(EAGAIN)) {
            qWarning() << "解码帧失败：" << avErrorText(ret);
            m_eof = true;
            return false;
        }

        if (m_draining) {
            m_eof = true;
            return false;
        }

        // 需要更多数据：读包直到喂给解码器一包（或读到文件尾 → 冲解码器）。
        for (;;) {
            const int r = av_read_frame(m_fmt, m_packet);
            if (r < 0) {
                m_draining = true;
                avcodec_send_packet(m_ctx, nullptr);
                break;
            }
            if (m_packet->stream_index != m_streamIndex) {
                av_packet_unref(m_packet);
                continue;
            }
            const int sent = avcodec_send_packet(m_ctx, m_packet);
            av_packet_unref(m_packet);
            if (sent < 0 && sent != AVERROR(EAGAIN)) {
                if (sent == AVERROR_EOF) {
                    m_draining = true;
                    break;
                }
                qWarning() << "送入解码包失败：" << avErrorText(sent);
                continue;
            }
            break;
        }
    }
}

bool WebmClip::rewind() {
    if (m_fmt == nullptr || m_ctx == nullptr || m_streamIndex < 0)
        return false;
    int ret = av_seek_frame(m_fmt, m_streamIndex, 0, AVSEEK_FLAG_BACKWARD);
    if (ret < 0) {
        // 有些容器必须按字节/时间戳 seek：退回文件起始时间戳。
        AVStream *stream = m_fmt->streams[m_streamIndex];
        ret = av_seek_frame(m_fmt, m_streamIndex, stream->start_time != AV_NOPTS_VALUE
                                                        ? stream->start_time
                                                        : 0,
                            AVSEEK_FLAG_BACKWARD);
    }
    if (ret < 0)
        return false;
    avcodec_flush_buffers(m_ctx);
    m_draining = false;
    m_eof = false;
    return true;
}

}  // namespace pet::media
