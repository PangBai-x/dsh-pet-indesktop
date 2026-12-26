#pragma once

#include <QStringList>

namespace pet {

/// Qt 插件路径变量（旧版 `pet/qt_plugin_sanitizer.py::_PLUGIN_PATH_VARS`）。
QStringList qtPluginPathVars();

/// 启动早期清除外部注入的 Qt 插件路径变量（issue #323）：`QT_PLUGIN_PATH` /
/// `QT_QPA_PLATFORM_PLUGIN_PATH` 指向不匹配的 Qt 会把平台插件加载歪。返回被
/// 清除的变量名（只记名字，不记值）；未设置的不在返回列表里。
QStringList sanitizeQtPluginEnv();

}  // namespace pet
