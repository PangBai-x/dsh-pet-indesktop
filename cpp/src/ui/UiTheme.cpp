// 角色主题与三处界面样式（M4-T11，用户裁定：右键菜单 / AI 对话窗 / 设置窗
// 二次元风格化 + 配色自适应角色——大肥鱼蓝白、小克橙白）。
//
// 口径：
// - manifest `theme_color` 有效（#rgb / #rrggbb）优先；否则按 id 映射
//   （dafeiyu→#4a90d9 蓝白、xiaoke→#F49B35 橙白），未知回落蓝白；
// - 深一档/浅一档由主色现算（QColor darker/lighter），不逐角色手调；
// - QMenu 圆角依赖 WA_TranslucentBackground（调用方设置，见 PetWindow::showContextMenu）；
// - 对话气泡为 widget 真圆角（QLabel + border-radius QSS），不再走 QTextDocument。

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
               "QPushButton:hover { background: #eef2f9; border: 1px solid %1;"
               "                    color: %2; }"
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

QString settingsStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 分类导航（对齐重构前：灰白侧栏 + 圆角行 + 选中浅主题底）
               // 悬停对比度修订（M4-T11R 用户反馈）：hover 与选中拉开灰度档，
               // 文字同步压深，不再贴着侧栏底色。
               "QListWidget#settingsSidebar { background: transparent; border: none;"
               "    outline: none; font-size: 13px; font-weight: 500; padding: 4px 0; }"
               "QListWidget#settingsSidebar::item { min-height: 30px; padding: 4px 12px;"
               "    margin: 2px 8px; border-radius: 9px; color: #4e5560; }"
               "QListWidget#settingsSidebar::item:hover { background: #e2e6ee;"
               "    color: #22252b; }"
               "QListWidget#settingsSidebar::item:selected { background: %3;"
               "    color: %2; font-weight: 600; border-left: 3px solid %1; }"
               "QWidget#sidebarPane { background: #f7f8fb; border: none;"
               "    border-right: 1px solid #e3e7ef; border-top-left-radius: 12px;"
               "    border-bottom-left-radius: 12px; }"
               "QLabel#sidebarBrand { color: %2; font-size: 15px; font-weight: 700;"
               "    padding: 14px 16px 4px 16px; background: transparent; }"
               "QLabel#sidebarVersion { color: #8a8f99; font-size: 11px;"
               "    padding: 2px 16px 10px 16px; background: transparent; }"
               // 页面标题与白卡片
               "QLabel#settingsPageTitle { color: #22252b; font-size: 20px;"
               "    font-weight: 600; background: transparent; }"
               "QFrame#settingsCard { background: #ffffff; border: 1px solid #e3e7ef;"
               "    border-radius: 12px; }"
               "QLabel#settingsSectionTitle { color: %2; font-size: 14px;"
               "    font-weight: 600; background: transparent; }"
               "QLabel#settingHint { color: #8a8f99; font-size: 12px;"
               "    background: transparent; }"
               "QScrollArea#settingsScroll, QScrollArea#settingsScroll > QWidget"
               "> QWidget { background: transparent; }"
               "QFrame#cardSeparator { background: #edf0f5; border: none;"
               "    max-height: 1px; }"
               // 截图翻译供应商内嵌小卡（M4-T20）
               "QFrame#translationCard { background: #fbfcfe; border: 1px solid #e7ebf3;"
               "    border-radius: 10px; }"
               "QPushButton#translationProviderAdd { background: %1; border: none;"
               "    border-radius: 8px; color: #ffffff; font-weight: 600;"
               "    padding: 5px 16px; }"
               "QPushButton#translationProviderAdd:hover { background: %2; }")
        .arg(theme.accent, theme.accentDark, theme.accentSoft);
}

QString chatStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 头部：角色徽标 + 状态点
               "QFrame#chatHeader { background: #ffffff; border: none;"
               "    border-bottom: 1px solid #edf0f5; }"
               "QLabel#chatTitle { color: #22252b; font-size: 15px; font-weight: 600;"
               "    background: transparent; }"
               "QLabel#chatSubtitle { color: %2; font-size: 11px;"
               "    background: transparent; }"
               "QLabel#chatStatusDot { color: #28a56b; font-size: 10px;"
               "    background: transparent; }"
               "QLabel#chatStatusDot[state=\"off\"] { color: #dc8a24; }"
               "QLabel#chatSessionLabel { color: #8a8f99; font-size: 11px;"
               "    background: transparent; }"
               // 左侧会话列表（M4-T11R，对齐重构前 chat 侧栏）
               "QFrame#chatSidebar { background: #f5f7fb; border: none;"
               "    border-right: 1px solid #e7eaf0; }"
               "QLabel#chatSessionTitle { color: #9299a5; font-size: 11px;"
               "    font-weight: 600; background: transparent; padding: 2px 6px; }"
               "QListWidget#chatSessionList { background: transparent; border: none;"
               "    outline: none; font-size: 13px; }"
               "QListWidget#chatSessionList::item { min-height: 30px; padding: 4px 10px;"
               "    margin: 2px 4px; border-radius: 9px; color: #343a44; }"
               "QListWidget#chatSessionList::item:hover { background: #e7ebf2; }"
               "QListWidget#chatSessionList::item:selected { background: %3;"
               "    color: %2; font-weight: 600; }"
               // 消息区与气泡（widget 真圆角，对齐重构前）
               "QScrollArea#chatScroll, QScrollArea#chatScroll > QWidget > QWidget"
               " { background: transparent; border: none; }"
               "QWidget#chatBubbleHost { background: transparent; }"
               "QLabel#userBubble { background: #eef1f7; border-radius: 12px;"
               "    padding: 8px 12px; color: #2c313a; font-size: 13px; }"
               "QLabel#assistantBubble { background: %3; border-radius: 12px;"
               "    padding: 8px 12px; color: #2c313a; font-size: 13px; }"
               "QLabel#bubbleMeta { color: %2; font-size: 10px; font-weight: 600;"
               "    background: transparent; padding: 0 2px; }"
               "QLabel#chatActivity { color: #8a8f99; font-size: 11px;"
               "    background: transparent; }"
               "QLabel#chatNotice { color: #8a8f99; font-size: 11px;"
               "    background: transparent; }"
               "QLabel#chatError { color: #b3261e; font-size: 12px;"
               "    background: #fdf1ef; border: 1px solid #f0c8c3;"
               "    border-radius: 10px; padding: 7px 11px; }"
               "QLabel#chatEmpty { color: #969da8; font-size: 14px;"
               "    background: transparent; }"
               // 附件 chip 与 composer
               "QLabel#chatAttachChip { background: #f5f7fb; border: 1px solid #dfe3e9;"
               "    border-radius: 10px; padding: 5px 10px; color: #343b45;"
               "    font-size: 11px; }"
               "QFrame#chatComposer { background: #ffffff; border: 1px solid #dfe3e9;"
               "    border-radius: 16px; }"
               "QFrame#chatComposer:focus-within { border: 1px solid %1; }"
               "QLineEdit#chatInput { background: transparent; border: none;"
               "    padding: 8px 6px 8px 14px; color: #2c313a; font-size: 13px;"
               "    selection-background-color: %3; }"
               // 圆形主题色发送按钮 + 工具小按钮
               "QPushButton#chatSend { background: %1; border: none; border-radius: 16px;"
               "    color: #ffffff; font-size: 13px; font-weight: 600; min-width: 56px;"
               "    min-height: 32px; max-height: 32px; }"
               "QPushButton#chatSend:hover { background: %2; }"
               "QPushButton#chatSend:disabled { background: #c8d2e6; color: #ffffff; }"
               "QPushButton#chatToolButton { background: transparent; border: none;"
               "    border-radius: 8px; color: #5a6070; font-size: 12px;"
               "    padding: 4px 10px; }"
               "QPushButton#chatToolButton:hover { background: #eef1f6; color: %2; }"
               "QPushButton#chatToolButton:disabled { color: #b6bcc7; }"
               "QPushButton#chatToolButton:disabled:hover { background: transparent; }"
               "QPushButton#chatStop { background: transparent; border: 1px solid %1;"
               "    border-radius: 16px; color: %2; font-size: 13px; font-weight: 600;"
               "    min-width: 56px; min-height: 30px; max-height: 30px; }"
               "QPushButton#chatStop:hover { background: %3; }"
               "QPushButton#chatStop:disabled { border-color: #d5dbe6;"
               "    color: #b6bcc7; }")
        .arg(theme.accent, theme.accentDark, theme.accentSoft);
}

QString translatePanelStyleSheet(const Theme &theme) {
    return QStringLiteral(
               // 无边框圆角卡片（WA_TranslucentBackground 下生效）
               "QFrame#translatePanel { background: rgba(255, 255, 255, 250);"
               "    border: 1px solid #dfe4ee; border-radius: 14px; }"
               "QLabel#translateTitle { color: %2; font-size: 14px; font-weight: 700;"
               "    background: transparent; }"
               "QLabel#translateStatus { color: #8a8f99; font-size: 11px;"
               "    background: transparent; }"
               "QLabel#translateSlot { color: #8a8f99; font-size: 11px; font-weight: 600;"
               "    background: transparent; }"
               "QPlainTextEdit#translateView { background: transparent; border: none;"
               "    color: #22252b; font-size: 13px;"
               "    selection-background-color: %3; }"
               "QPlainTextEdit#translateView QScrollBar:vertical { background: transparent;"
               "    width: 8px; margin: 2px; }"
               "QPlainTextEdit#translateView QScrollBar::handle:vertical {"
               "    background: #d5dbe6; border-radius: 4px; min-height: 24px; }"
               "QPlainTextEdit#translateView QScrollBar::add-line:vertical,"
               "QPlainTextEdit#translateView QScrollBar::sub-line:vertical { height: 0; }"
               "QFrame#translateDivider { background: #edf0f5; border: none;"
               "    max-height: 1px; }"
               "QPushButton#translateCopy { background: %1; border: none;"
               "    border-radius: 8px; color: #ffffff; font-size: 12px;"
               "    font-weight: 600; padding: 4px 12px; }"
               "QPushButton#translateCopy:hover { background: %2; }"
               "QPushButton#translateCopySecondary { background: #ffffff;"
               "    border: 1px solid #d9dfeb; border-radius: 8px; color: #3d4350;"
               "    font-size: 12px; padding: 4px 12px; }"
               "QPushButton#translateCopySecondary:hover { border: 1px solid %1;"
               "    color: %2; }"
               "QPushButton#translateClose { background: transparent; border: none;"
               "    color: #8a8f99; font-size: 15px; font-weight: 600; padding: 0 4px; }"
               "QPushButton#translateClose:hover { color: #22252b; }"
               "QComboBox#translateLang { background: #ffffff; border: 1px solid #d9dfeb;"
               "    border-radius: 7px; padding: 2px 10px; color: #3d4350;"
               "    font-size: 12px; }"
               "QComboBox#translateLang:hover { border: 1px solid %1; }"
               "QComboBox#translateLang QAbstractItemView { background: #ffffff;"
               "    color: #2c313a; border: 1px solid #d9dfeb; selection-background-color: %3;"
               "    selection-color: %2; }")
        .arg(theme.accent, theme.accentDark, theme.accentSoft);
}

}  // namespace pet::uitheme
