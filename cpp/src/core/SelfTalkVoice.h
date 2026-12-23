#pragma once

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "core/EdgeTts.h"

namespace pet::selftalkvoice {

/// 当前配置下的 EdgeTts 缓存路径（与 EdgeTts::synthesize 落盘文件同源，
/// 点击朗读经 VoiceChannel → EdgeTts 回退时命中同一文件，零延迟、不走网络）。
QString edgeCachePath(const QString &cacheDir, const QString &text,
                      const EdgeTtsOptions &options);

/// 经典文本缓存路径（兼容外部产出脚本：<cacheDir>/self_talk_voice/<md5前16位>.<ext>）。
QString classicCachePath(const QString &cacheDir, const QString &text,
                         const QString &ext = QStringLiteral("wav"));

/// 是否已缓存（当前 flavor 的 edge 缓存优先，其次经典 wav/mp3 文本缓存）。
bool isCached(const QString &cacheDir, const QString &text, const EdgeTtsOptions &options);

/// 待预缓存台词名单：全局自言自语 + 所有角色点击绑定台词，去重去空后过滤已缓存项。
QStringList pendingLines(const QString &cacheDir, const QStringList &globalTexts,
                         const QJsonObject &profiles, const EdgeTtsOptions &options);

}  // namespace pet::selftalkvoice
