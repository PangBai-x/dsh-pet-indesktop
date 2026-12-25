#pragma once

/// 右键菜单图标（M4-T86，移植旧版 `pet/context_menus/icons.py`）：
/// 内置矢量图标（16 单位网格、单色描边）与本地图片图标（≤ 5 MB）。
///
/// 只画右键菜单用得到的那部分图形；旧版其余图标属于设置窗 / 聊天窗表面，不在这里。
#include <QColor>
#include <QIcon>
#include <QImage>
#include <QString>
#include <QStringList>

#include "core/MenuLayout.h"

namespace pet::menuicons {

/// 菜单图标槽位边长（旧版 modern 菜单 `icon-size: 18px`）。
constexpr int kIconSize = 18;
/// 本地图片图标上限（旧版 `CUSTOM_ICON_MAX_BYTES`）。
constexpr qint64 kCustomIconMaxBytes = 5 * 1024 * 1024;

/// 本地图片图标支持的扩展名（小写，不带点）。
QStringList customIconSuffixes();

/// 本地图片能不能当菜单图标：能 = 空串；不能 = 给用户看的原因（旧版 `custom_icon_file_error`）。
QString customIconFileError(const QString &path);

/// 本地图片 → 方形图标槽位：`contain` 完整显示 / `cover` 裁切填满（居中）。
/// 文件不合格或解码失败返回空图标。
QIcon customFileIcon(const QString &path, const QString &display, int size = kIconSize,
                     qreal dpr = 1.0);

/// 内置图标名有没有对应图形（`default` / `none` / 未知名都不算）。
bool hasGlyph(const QString &name);

/// 画一枚内置矢量图标（1.35 宽圆头描边、单色）；未知名画兜底圆圈（旧版 `else` 分支）。
QIcon vectorIcon(const QString &name, const QColor &stroke, int size = kIconSize,
                 qreal dpr = 1.0);

/// 描边色（旧版 modern 菜单固定灰）：深色底 `#d6d6d6`，浅色底 `#595959`。
QColor strokeColor(bool dark);

/// 按节点图标覆写解析最终图标（旧版 `MenuActionRegistry.icon`）：`none` → 空；
/// 本地图片失效 → 回落默认；默认 → 动作默认图标（子菜单 / 没有默认图标 = 空）。
QIcon resolveIcon(const QString &actionId, const menulayout::IconOverride &icon,
                  const QColor &stroke, qreal dpr = 1.0, int size = kIconSize);

}  // namespace pet::menuicons
