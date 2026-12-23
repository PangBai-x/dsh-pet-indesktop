#pragma once

#include <QRect>
#include <QString>

#include <optional>

namespace pet {

/// 前台窗口信息（主动识屏用，M4-T12d）：进程名 / 窗口标题 / 窗口矩形
/// （屏幕物理像素），以及系统键鼠闲置秒数。实现按平台放在
/// `platform/win|linux|macos/`，CMake 只编译当前平台目录。
namespace ForegroundWindow {

struct Info {
    quintptr hwnd = 0;  ///< 平台窗口句柄（Windows = HWND；TOCTOU 复核键）
    QString process;    ///< 进程名（带扩展名，如 chrome.exe）
    QString title;      ///< 窗口标题（可能含敏感信息，只进白名单匹配与日志判定）
    QRect rect;         ///< 窗口矩形（物理像素；抓图用）
};

/// 取当前前台窗口信息；取不到（无前台/查询失败）返回 std::nullopt。
std::optional<Info> foregroundInfo();

/// 系统键鼠闲置秒数（自最后一次键盘/鼠标输入起）；平台无实现时返回 -1。
double systemIdleSeconds();

/// 前台是否处于"真全屏"（M4-T27 auto_hide_fullscreen，移植旧版
/// `platform_win._fg_fullscreen_probe`）：前台窗口几何覆盖所在显示器完整矩形
/// 且（无标题栏或置顶），或 Windows 自报 D3D 全屏 / 演示模式；排除本进程、
/// 桌宠变体进程、覆盖层工具进程（pixpin/snipaste）、shell 类与 WS_EX_TOOLWINDOW
/// 工具窗口。非 Windows 恒 false。
bool foregroundFullscreen();

}  // namespace ForegroundWindow
}  // namespace pet
