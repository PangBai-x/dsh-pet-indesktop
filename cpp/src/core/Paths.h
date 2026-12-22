#pragma once

#include <QString>

namespace pet {

/// 一次启动用到的关键目录（数据目录与素材目录）。
struct LaunchPaths {
    QString dataDir;
    QString assetsDir;
};

/// 解析本程序的数据目录：显式参数 > 环境变量 DSH_PET_CPP_DATA_DIR > 平台默认。
/// Windows 默认 `%APPDATA%/dsh-pet-cpp`（与旧 Python 版 `dsh-pet-standalone` 隔离，
/// 两边可并存互不踩单实例锁/配置/日志）；其它平台走 QStandardPaths::AppDataLocation。
QString resolveDataDir(const QString &overrideDir = {});

/// 解析素材目录：显式参数 > 环境变量 DSH_PET_CPP_ASSETS > 可执行文件旁 `assets`
/// > 从可执行文件所在目录向上逐级找 `assets/characters/dafeiyu/videos/manifest.json`。
/// 找不到返回空串（调用方负责显式报错）。
QString resolveAssetsDir(const QString &overrideDir = {});

/// 可执行文件所在目录（末尾无分隔符）；用于打包后定位随包资源。
QString executableDir();

/// 日志里的人类可读平台描述（例如 "Windows 11 (x86_64) | Qt 6.12.1"）。
QString platformDescription();

}  // namespace pet
