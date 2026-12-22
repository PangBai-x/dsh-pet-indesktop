#pragma once

#include <QImage>
#include <QString>

struct AVFormatContext;
struct AVCodecContext;
struct AVFrame;
struct AVPacket;
struct SwsContext;

namespace pet::media {

/// 单个动画片段的元信息（webm 透明视频：VP9 + alpha，解码后为 RGBA8888）。
struct ClipInfo {
    int width = 0;
    int height = 0;
    double fps = 24.0;
    double durationSeconds = 0.0;
    bool hasAlpha = false;
    QString codec;
};

/// WebM 视频解码器（FFmpeg libav*，同步、单线程、非 Qt 对象）。
///
/// 为什么不用 QtMultimedia 的 QMediaPlayer：Qt 的 FFmpeg 后端在 Windows 上
/// 解 VP9 alpha 时会把 alpha 丢掉（实测角落像素 alpha=1、黑色底），而角色
/// 素材是透明背景 webm；FFmpeg 的 `libvpx-vp9` 解码器能完整保留 alpha，
/// 因此这里直接调 libavformat/libavcodec/libswscale，默认选 `libvpx-vp9`。
///
/// 生命周期约束：实例只能在创建它的线程里使用（FFmpeg 上下文无线程安全）。
/// 播放由 ``ClipPlayer`` 在后台线程持有；单元测试/自检在主线程直接使用。
class WebmClip {
public:
    WebmClip();
    ~WebmClip();

    WebmClip(const WebmClip &) = delete;
    WebmClip &operator=(const WebmClip &) = delete;

    /// 打开视频文件并初始化解码器。失败返回 false（原因写 error），绝不抛异常。
    bool open(const QString &path, QString *error = nullptr);
    void close();
    bool isOpen() const { return m_fmt != nullptr; }
    const ClipInfo &info() const { return m_info; }

    /// 解码下一帧（RGBA8888，保留 alpha）；到结尾/失败返回 false。
    bool decodeNext(QImage *out);

    /// 回到开头（循环播放用）：seek 到 0 并清空解码缓冲。失败返回 false
    /// （调用方应 close + open 重开）。
    bool rewind();

private:
    bool convertFrame(QImage *out);

    AVFormatContext *m_fmt = nullptr;
    AVCodecContext *m_ctx = nullptr;
    AVFrame *m_frame = nullptr;
    AVPacket *m_packet = nullptr;
    SwsContext *m_sws = nullptr;
    int m_streamIndex = -1;
    int m_swsWidth = 0;
    int m_swsHeight = 0;
    int m_swsFormat = -1;
    bool m_draining = false;
    bool m_eof = false;
    ClipInfo m_info;
};

}  // namespace pet::media
