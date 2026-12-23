#pragma once

#include <QString>

class QColor;

namespace pet::uitheme {

/// 角色主题（M4-T11，用户裁定：三个界面二次元风格 + 配色自适应角色——
/// 大肥鱼蓝白、小克橙白）。颜色均为 #rrggbb / rgba() 字符串，直接进 QSS/HTML。
struct Theme {
    QString accent;      ///< 主色（按钮/标题/徽标）
    QString accentDark;  ///< 深一档（描边/选中文字/悬停）
    QString accentSoft;  ///< 浅一档（悬停底/AI 气泡底）
    QString displayName; ///< 角色显示名（气泡署名用）
};

/// 按角色取主题：manifest `theme_color` 有效（#rgb/#rrggbb）优先，否则按 id
/// 映射（dafeiyu→蓝白、xiaoke→橙白），未知角色回落内置蓝白。
Theme themeForCharacter(const QString &characterId, const QString &manifestThemeColor,
                        const QString &displayName);

/// 右键菜单 / 托盘菜单 QSS（共用一份二次元样式：白底大圆角、悬停浅主题底）。
QString menuStyleSheet(const Theme &theme);

/// 设置页底座 QSS（浅灰白整窗 + 圆角输入控件 + 主题色点缀），与分类导航/白卡片
/// 样式（settingsStyleSheet）配套使用。
QString dialogStyleSheet(const Theme &theme);

/// 设置窗分类导航 + 白卡片 QSS（M4-T11 修订：像重构前那样左侧分类 + 右侧分页）。
/// objectName 约定：settingsSidebar / settingsPages / settingsPageTitle /
/// settingsCard / settingsSectionTitle / settingHint。
QString settingsStyleSheet(const Theme &theme);

/// 对话窗专属 QSS（M4-T11 修订：真圆角 widget 气泡 + 头部状态栏 + 圆角 composer）。
/// objectName 约定：chatHeader / chatTitle / chatStatusDot / chatSessionLabel /
/// chatScroll / userBubble / assistantBubble / bubbleMeta / chatActivity /
/// chatError / chatComposer / chatInput / chatSend / chatToolButton / chatAttachChip。
QString chatStyleSheet(const Theme &theme);

/// 截图翻译结果面板 QSS（M4-T20）：无边框圆角卡片 + 主题色标题/主按钮。
/// objectName 约定：translatePanel / translateTitle / translateStatus /
/// translateSlot / translateView / translateDivider / translateCopy /
/// translateCopySecondary / translateClose / translateLang。
QString translatePanelStyleSheet(const Theme &theme);

}  // namespace pet::uitheme
