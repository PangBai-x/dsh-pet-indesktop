#pragma once

/// 会话「置顶」本地状态（M4-T67，旧版 chat/session_store.py 的 `session.pinned`）。
/// 真相在 DSH 的会话投影，置顶只存本地 `<dataDir>/chat-session-pins.json`：
/// 刷新投影 / 重启桌宠后仍按置顶优先排序，不联网、不写 DSH 会话。
#include <QSet>
#include <QString>

namespace pet::chattpins {

QString pinsPath(const QString &dataDir);
QSet<QString> load(const QString &dataDir);
bool save(const QString &dataDir, const QSet<QString> &pins);
QSet<QString> toggle(const QSet<QString> &pins, const QString &sessionId, bool pinned,
                     bool *changed = nullptr);

}  // namespace pet::chattpins
