#pragma once

#include <QIcon>
#include <QString>

namespace pet {

/// 应用图标（4.4.195，移植旧版 `pet/application_icon.py`）：
/// 设置窗/对话框标题栏与直播捕获模式任务栏统一用 `assets/icon.ico`。
///
/// - 没有 QGuiApplication（纯逻辑单测）时返回空 `QIcon()`，不抛异常；
/// - 候选：`assetsDir/icon.ico`（显式指定时）→ 自动解析的素材目录/icon.ico
///   → 可执行文件旁 `assets/icon.ico`；都读不到返回空图标（调用方照旧 setWindowIcon）。
QIcon loadApplicationIcon(const QString &assetsDir = QString());

}  // namespace pet
