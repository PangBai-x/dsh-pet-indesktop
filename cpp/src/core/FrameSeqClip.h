#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

#include "core/WebmClip.h"

namespace pet::media {

/// 无损 webp 帧序列解码器（与 WebmClip 同接口，供 ClipPlayer 复用线程模型）。
///
/// 目录契约（旧版 `lossless-frame-v1` / `pet/frameseq_clip.py`）：
///   <clipDir>/meta.json         {"fps": 24.0, "frames": 241, "encoder": "...",
///                                "content_sha": "<64hex>", "canvas": [w, h]}
///   <clipDir>/f_0001.webp ...  连续帧，RGBA8888 保留 alpha
///
/// 逐帧 QImage 加载（Qt 自带 qwebp 插件，无损 webp + alpha 直通）；不物化帧表，
/// 路径按编号现推 `f_%04d.webp`。线程约束同 WebmClip：实例只在创建它的线程使用
/// （由 ClipPlayer 在 worker 线程持有；单测/自检在主线程直接使用）。
class FrameSeqClip {
public:
    FrameSeqClip() = default;

    /// 打开帧序列目录并读 meta.json 校验。失败返回 false（原因写 error）。
    bool open(const QString &clipDir, QString *error = nullptr);
    void close();
    bool isOpen() const { return m_frameCount > 0; }
    const ClipInfo &info() const { return m_info; }
    int frameCount() const { return m_frameCount; }

    /// 解码下一帧（RGBA8888，保留 alpha）；到结尾/失败返回 false。
    bool decodeNext(QImage *out);

    /// 回到开头（循环播放用）。
    bool rewind();

private:
    QString m_dir;
    QStringList m_framePaths;
    int m_frameCount = 0;
    int m_index = 0;
    ClipInfo m_info;
};

}  // namespace pet::media
