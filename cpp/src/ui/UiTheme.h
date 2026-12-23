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

/// 设置页 / 对话窗底座 QSS（浅灰白整窗 + 白卡片分组 + 主题色点缀 + 圆角输入控件）。
QString dialogStyleSheet(const Theme &theme);

/// 对话窗专属附加 QSS（消息区 / 输入区 / 工具行）。
QString chatStyleSheet(const Theme &theme);

/// 用户消息气泡 HTML（右对齐浅灰蓝底 + 主色署名）。
QString userBubbleHtml(const Theme &theme, const QString &escapedBody);

/// AI 消息气泡 HTML（左对齐浅主题底 + 角色名徽标署名）。
QString assistantBubbleHtml(const Theme &theme, const QString &speakerLabel,
                            const QString &escapedBody);

}  // namespace pet::uitheme
