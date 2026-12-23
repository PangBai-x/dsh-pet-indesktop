// 角色主题与三处界面样式（M4-T11，用户裁定：右键菜单 / AI 对话窗 / 设置窗
// 二次元风格化 + 配色自适应角色——大肥鱼蓝白、小克橙白）。
//
// 口径：
// - manifest `theme_color` 有效（#rgb / #rrggbb）优先；否则按 id 映射
//   （dafeiyu→#4a90d9 蓝白、xiaoke→#F49B35 橙白），未知回落蓝白；
// - 深一档/浅一档由主色现算（QColor darker/lighter），不逐角色手调；
// - QMenu 圆角依赖 WA_TranslucentBackground（调用方设置，见 PetWindow::showContextMenu）；
// - 气泡 HTML 走 QTextDocument 支持的子集（background-color / 表格对齐，
//   不用 border-radius——Qt 富文本不支持）。

#include "ui/UiTheme.h"

#include <QColor>

namespace pet::uitheme {

namespace {

const Theme kDafeiyuTheme = {
    QStringLiteral("#4a90d9"),   // 蓝白：大肥鱼
    QStringLiteral("#2f6fb5"),
    QStringLiteral("#e7f0fb"),
    QStringLiteral("大肥鱼"),
};
const Theme kXiaokeTheme = {
    QStringLiteral("#F49B35"),   // 橙白：小克
    QStringLiteral("#c97718"),
    QStringLiteral("#fdf1e3"),
    QStringLiteral("小克"),
};
const Theme kFallbackTheme = kDafeiyuTheme;

bool isValidHexColor(const QString &value) {
    const QString trimmed = value.trimmed();
    if (!trimmed.startsWith(QLatin1Char('#')))
        return false;
    const int len = trimmed.size() - 1;
    if (len != 3 && len != 6)
        return false;
    for (const QChar ch : trimmed.mid(1)) {
        if (!ch.isLetterOrNumber())
            return false;
        const ushort code = ch.toUpper().unicode();
        if (!((code >= '0' && code <= '9') || (code >= 'A' && code <= 'F')))
            return false;
    }
    return true;
}

Theme derivedTheme(const QString &accent, const QString &displayName) {
    Theme theme = kFallbackTheme;
    theme.accent = accent;
    const QColor base(accent);
    theme.accentDark = base.darker(125).name();
    theme.accentSoft = base.lighter(172).name();
    theme.displayName = displayName;
    return theme;
}

}  // namespace

Theme themeForCharacter(const QString &characterId, const QString &manifestThemeColor,
                        const QString &displayName) {
    if (isValidHexColor(manifestThemeColor))
        return derivedTheme(manifestThemeColor.trimmed(), displayName);
    if (characterId == QLatin1String("xiaoke"))
        return kXiaokeTheme;
    return kFallbackTheme;  // dafeiyu / 未知角色 → 蓝白
}

QString menuStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 二次元菜单：白底大圆角卡片 + 悬停浅主题底 + 主色描边
               "QMenu { background: #ffffff; border: 1px solid %1; border-radius: 12px;"
               "        padding: 6px 4px; }"
               "QMenu::item { padding: 7px 26px 7px 18px; border-radius: 8px;"
               "              margin: 1px 4px; color: #3d4350; font-size: 13px; }"
               "QMenu::item:selected { background: %2; color: %3; }"
               "QMenu::item:disabled { color: #b6bcc7; }"
               "QMenu::separator { height: 1px; background: #e8ecf3; margin: 5px 10px; }"
               "QMenu::icon { padding-left: 6px; }")
        .arg(theme.accent, theme.accentSoft, theme.accentDark);
}

QString dialogStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 底座：浅灰白整窗 + 白卡片分组 + 主题色点缀
               "QDialog, QWidget#chatRoot { background: #f4f6fb; }"
               "QGroupBox { background: #ffffff; border: 1px solid #e3e8f1;"
               "            border-radius: 12px; margin-top: 12px; padding: 14px 12px 10px 12px;"
               "            font-size: 13px; font-weight: 600; color: %2; }"
               "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 6px;"
               "                   color: %2; }"
               "QLabel { color: #3d4350; font-size: 13px; }"
               "QLineEdit, QPlainTextEdit, QSpinBox, QDoubleSpinBox, QComboBox {"
               "    background: #ffffff; border: 1px solid #d9dfeb; border-radius: 8px;"
               "    padding: 4px 8px; color: #2c313a; selection-background-color: %2; }"
               "QLineEdit:focus, QPlainTextEdit:focus, QSpinBox:focus,"
               "QDoubleSpinBox:focus, QComboBox:focus { border: 1px solid %1; }"
               "QComboBox::drop-down { border: none; width: 22px; }"
               "QComboBox QAbstractItemView { background: #ffffff;"
               "    border: 1px solid #d9dfeb; selection-background-color: %2;"
               "    selection-color: #ffffff; }"
               "QPushButton { background: #ffffff; border: 1px solid #d9dfeb;"
               "              border-radius: 8px; padding: 5px 14px; color: #3d4350;"
               "              font-size: 13px; }"
               "QPushButton:hover { border: 1px solid %1; color: %2; }"
               "QPushButton:pressed { background: %3; }"
               "QCheckBox { color: #3d4350; spacing: 6px; }"
               "QCheckBox::indicator { width: 16px; height: 16px; }"
               "QScrollBar:vertical { background: transparent; width: 8px; margin: 2px; }"
               "QScrollBar::handle:vertical { background: #cfd6e4; border-radius: 4px;"
               "                              min-height: 30px; }"
               "QScrollBar::handle:vertical:hover { background: %1; }"
               "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }")
        .arg(theme.accent, theme.accentDark, theme.accentSoft);
}

QString chatStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 对话窗：消息区白底圆角卡片 + 输入区聚焦主色描边
               "QTextEdit#chatInput { background: #ffffff; border: 1px solid #d9dfeb;"
               "                      border-radius: 10px; padding: 6px 10px;"
               "                      selection-background-color: %2; }"
               "QTextEdit#chatInput:focus { border: 1px solid %1; }"
               "QTextBrowser#chatView { background: #ffffff; border: 1px solid #e3e8f1;"
               "                        border-radius: 12px; padding: 8px; }")
        .arg(theme.accent, theme.accentDark);
}

QString userBubbleHtml(const Theme &theme, const QString &escapedBody) {
    // 用户消息：右对齐 + 浅灰蓝底色块（QTextDocument 不支持圆角，用色块 + 署名行）
    return QStringLiteral(
               "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\"><tr>"
               "<td style=\"background-color:#eef1f7;\">"
               "<span style=\"color:%1;\"><b>你：</b></span>%2</td></tr></table>")
        .arg(theme.accentDark, escapedBody);
}

QString assistantBubbleHtml(const Theme &theme, const QString &speakerLabel,
                            const QString &escapedBody) {
    // AI 消息：左对齐 + 浅主题底色块 + 角色名徽标
    return QStringLiteral(
               "<table width=\"100%\" cellspacing=\"0\" cellpadding=\"0\"><tr>"
               "<td style=\"background-color:%1;\">"
               "<span style=\"color:%2;\"><b>%3：</b></span>%4</td></tr></table>")
        .arg(theme.accentSoft, theme.accentDark, speakerLabel, escapedBody);
}

}  // namespace pet::uitheme
