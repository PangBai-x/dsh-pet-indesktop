#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

#include "core/WebmClip.h"

namespace pet::mediacache {

/// 首帧解码 LRU 缓存（R37，移植旧版 `frame_cache.py` / `predictive_prewarm.py`
/// / `decode_fanout.py` 的进程内共享解码口径到 C++ 单宠拓扑）：
/// 进程内按路径缓存各动作首帧，按字节预算 LRU 淘汰；`experimental_shared_decode`
/// 关掉时退化为每窗独立解码（缓存禁用）。`ClipPlayer::playFile` 命中后直接以
/// 缓存首帧起播，省掉一次 FFmpeg 打开 + 首帧解码。
void configure(bool sharedDecode, int maxMb);
QImage firstFrame(const QString &path, media::ClipInfo *info = nullptr,
                  QString *error = nullptr);
void prewarm(const QStringList &paths);
void clear();

int frameCount();
qint64 bytesUsed();
int maxMb();
bool sharedDecodeEnabled();

}  // namespace pet::mediacache
