#pragma once

#include <QWidget>

#include <cstdint>

namespace pet::macwindow {

/// 构造期调用：置 WA_MacAlwaysShowToolWindow（macOS Tool 窗失活后保持可见）。
void prepareToolWindow(QWidget *window);

/// 原生窗口就绪（showEvent）后调用：setLevel / orderFrontRegardless /
/// setHidesOnDeactivate:NO / setCollectionBehavior:CanJoinAllSpaces。
/// 非 cocoa 平台或 winId 为 0 时直接返回，绝不碰 ObjC runtime。
void applyNativeWindowHints(WId viewId, bool onTop);

}  // namespace pet::macwindow
