#pragma once

/// 右键菜单外观（M4-T21，移植自旧版 `config.DEFAULT_CONTEXT_MENU_APPEARANCE`
/// 与 `_clean_menu_appearance`）。
///
/// 字段和旧版 `context_menu_appearance` 同名同形（便于导入旧 config.json）：
/// 主题 / 密度 / 圆角 / 字体 / 字号 / 半透明 / 不透明度 + 浅色与深色各三色
/// （背景 / 文字 / 悬停）。
///
/// `theme` 在旧版只有 `system` / `light` / `dark`；C++ 版多一个默认值
/// `theme` = 跟随角色主题色（保留 M4-T11 的二次元菜单观感）。旧版导入值
/// 原样保留；未知值回落 `theme`。
#include <QJsonObject>
#include <QJsonValue>
#include <QString>

namespace pet {

struct MenuAppearance {
    QString theme = QStringLiteral("theme");  ///< theme / system / light / dark
    QString density = QStringLiteral("standard");  ///< compact / standard / spacious
    int cornerRadius = 12;                         ///< 6..18
    QString uiFont = QStringLiteral("system");     ///< "system" 或字体族名
    int uiFontSize = 13;                           ///< 10..18
    bool translucent = true;
    double opacity = 0.94;  ///< 0.72..1.0

    QString lightBackground = QStringLiteral("#ffffff");
    QString lightForeground = QStringLiteral("#171717");
    QString lightHover = QStringLiteral("#eeeeee");
    QString darkBackground = QStringLiteral("#252525");
    QString darkForeground = QStringLiteral("#f3f3f3");
    QString darkHover = QStringLiteral("#3a3a3a");

    static MenuAppearance defaults();

    /// 清洗（对齐旧版 `_clean_menu_appearance`：范围钳制、非法颜色回落默认、
    /// 枚举值校验）。非对象值按全默认处理。
    static MenuAppearance fromJson(const QJsonValue &value);
    QJsonObject toJson() const;

    /// `#rrggbb`（7 位）合法则返回小写，否则回落 `fallback`。
    static QString cleanColor(const QString &value, const QString &fallback);
};

}  // namespace pet
