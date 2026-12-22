#pragma once

#include <QString>

namespace pet {

/// 安装 Qt 消息处理器：所有 qDebug/qInfo/qWarning/qCritical 写到
/// `<dataDir>/pet-cpp-<pid>.log`（每行带时间/级别/类别/线程），同时回显到 stderr。
/// 可重复调用（先卸载旧的）。
void installLogging(const QString &dataDir);

/// 还原上一级消息处理器并关闭日志文件（退出时调，幂等）。
void uninstallLogging();

/// 当前日志文件路径（未安装时为空）。
QString logFilePath();

}  // namespace pet
