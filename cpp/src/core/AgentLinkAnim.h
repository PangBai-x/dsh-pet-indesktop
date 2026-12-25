#pragma once

#include <QStringList>

namespace pet::agentlink {

/// 下一个联动动作（旧版 `_next_link_anim_rotation`）：主动作严格交替，每第 3 次
/// 插播摸鱼；精确名缺失时按语义关键词回退；角色包只有普通动作时也保证忙碌有反馈。
/// `seq` 为单调递增的轮换计数（调用方持有）。
QString nextLinkAnim(const QStringList &actNames, int *seq);

/// 从动作池按语义挑「失败/冒烟」动画（旧版 `_pick_fail_anim`）；缺素材返回空。
QString pickFailAnim(const QStringList &actNames);

}  // namespace pet::agentlink
