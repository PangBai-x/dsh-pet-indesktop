#include "core/MenuAppearance.h"

#include <QJsonValue>

#include <cmath>

namespace pet {

namespace {

/// 类旧版 `_float_or_default`：非数字/NaN/Inf 回落默认，再夹范围。
double floatOr(const QJsonValue &value, double fallback, double low, double high)
{
    if (!value.isDouble())
        return fallback;
    double number = value.toDouble();
    if (!std::isfinite(number))
        return fallback;
    if (number < low)
        number = low;
    if (number > high)
        number = high;
    return number;
}

QString cleanFontName(const QJsonValue &value)
{
    const QString raw = value.toString().trimmed();
    if (raw.isEmpty())
        return QStringLiteral("system");
    return raw.left(80);
}

}  // namespace

MenuAppearance MenuAppearance::defaults()
{
    return MenuAppearance();
}

QString MenuAppearance::cleanColor(const QString &value, const QString &fallback)
{
    const QString trimmed = value.trimmed();
    if (trimmed.size() == 7 && trimmed.at(0) == QLatin1Char('#')) {
        bool ok = false;
        trimmed.mid(1).toUInt(&ok, 16);
        if (ok)
            return trimmed.toLower();
    }
    return fallback;
}

MenuAppearance MenuAppearance::fromJson(const QJsonValue &value)
{
    const MenuAppearance defaults;
    if (!value.isObject())
        return defaults;
    const QJsonObject obj = value.toObject();
    MenuAppearance out;
    const QString theme = obj.value(QStringLiteral("theme")).toString();
    if (theme == QLatin1String("theme") || theme == QLatin1String("system")
        || theme == QLatin1String("light") || theme == QLatin1String("dark")) {
        out.theme = theme;
    } else {
        out.theme = defaults.theme;
    }
    const QString density = obj.value(QStringLiteral("density")).toString();
    if (density == QLatin1String("compact") || density == QLatin1String("standard")
        || density == QLatin1String("spacious")) {
        out.density = density;
    } else {
        out.density = defaults.density;
    }
    out.cornerRadius = static_cast<int>(
        floatOr(obj.value(QStringLiteral("corner_radius")), 12.0, 6.0, 18.0));
    out.uiFont = cleanFontName(obj.value(QStringLiteral("ui_font")));
    out.uiFontSize =
        static_cast<int>(floatOr(obj.value(QStringLiteral("ui_font_size")), 13.0, 10.0, 18.0));
    out.translucent = obj.contains(QStringLiteral("translucent"))
                          ? obj.value(QStringLiteral("translucent")).toBool(true)
                          : true;
    out.opacity = floatOr(obj.value(QStringLiteral("opacity")), 0.94, 0.72, 1.0);
    out.lightBackground = cleanColor(
        obj.value(QStringLiteral("light_background")).toString(), defaults.lightBackground);
    out.lightForeground = cleanColor(
        obj.value(QStringLiteral("light_foreground")).toString(), defaults.lightForeground);
    out.lightHover =
        cleanColor(obj.value(QStringLiteral("light_hover")).toString(), defaults.lightHover);
    out.darkBackground = cleanColor(
        obj.value(QStringLiteral("dark_background")).toString(), defaults.darkBackground);
    out.darkForeground = cleanColor(
        obj.value(QStringLiteral("dark_foreground")).toString(), defaults.darkForeground);
    out.darkHover =
        cleanColor(obj.value(QStringLiteral("dark_hover")).toString(), defaults.darkHover);
    return out;
}

QJsonObject MenuAppearance::toJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("theme"), theme);
    obj.insert(QStringLiteral("density"), density);
    obj.insert(QStringLiteral("corner_radius"), cornerRadius);
    obj.insert(QStringLiteral("ui_font"), uiFont);
    obj.insert(QStringLiteral("ui_font_size"), uiFontSize);
    obj.insert(QStringLiteral("translucent"), translucent);
    obj.insert(QStringLiteral("opacity"), opacity);
    obj.insert(QStringLiteral("light_background"), lightBackground);
    obj.insert(QStringLiteral("light_foreground"), lightForeground);
    obj.insert(QStringLiteral("light_hover"), lightHover);
    obj.insert(QStringLiteral("dark_background"), darkBackground);
    obj.insert(QStringLiteral("dark_foreground"), darkForeground);
    obj.insert(QStringLiteral("dark_hover"), darkHover);
    return obj;
}

}  // namespace pet
