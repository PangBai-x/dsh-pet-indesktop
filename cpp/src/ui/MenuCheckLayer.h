#pragma once

class QMenu;

namespace pet::menucheck {

/// 给菜单装「右侧勾选圈」（M4-T86，移植旧版 `ModernCheckLayer` /
/// `install_modern_check_indicators`）：原生 indicator 由 QSS 压成 1px，勾选状态
/// 画在每一行右侧的固定槽位（蓝底白勾）——图标槽位留给图标，开关状态不跟它抢地方。
///
/// 菜单显示后下一帧才显示图层（`aboutToShow` 时几何还没定），隐藏即收起；
/// 同一个菜单重复调用无效。
void install(QMenu *menu);

/// 自身 + 全部子孙菜单（右键菜单在 exec 前一次性装好）。
void installRecursive(QMenu *root);

}  // namespace pet::menucheck
