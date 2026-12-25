#pragma once

#include <QList>
#include <QString>

#include "core/DshProtocol.h"

namespace pet::chathistory {

/// 对话历史只读离线缓存（M4-T77，对齐旧版 SessionStore）：
/// 真相在 DSH，本地 `<dataDir>/chat-cache/<sessionHash>.json` 只缓存最近一页
/// （50 行）供 DSH 拉不到历史时降级展示；绝不回写 DSH（红线 6）。
QString cachePath(const QString &dataDir, const QString &sessionId);
bool save(const QString &dataDir, const QString &sessionId,
          const QList<dsh::HistoryRow> &rows);
QList<dsh::HistoryRow> load(const QString &dataDir, const QString &sessionId);
void clear(const QString &dataDir, const QString &sessionId);

}  // namespace pet::chathistory
