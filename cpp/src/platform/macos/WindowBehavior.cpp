// macOS 原生窗口行为（M4-T73，移植自旧版 pet/platform_mac.py）。
// 经 objc_msgSend 直接设 NSWindow level / hidesOnDeactivate / collectionBehavior，
// 与 Qt 属性 WA_MacAlwaysShowToolWindow 并存（两条路只要一条生效即可）。
// 严格隔离 offscreen/minimal：platformName() != "cocoa" 时 winId 不是 NSView，
// 任何 ObjC 调用都会 SIGSEGV（无法被 C++ 异常捕获）。
#include "platform/WindowBehavior.h"

#include "core/MacWindowSpec.h"

#include <QGuiApplication>

#include <dlfcn.h>

namespace pet::macwindow {

namespace {

using ObjcId = void *;
using Sel = void *;
using SelRegisterName = Sel (*)(const char *);
using MsgSend = ObjcId (*)(ObjcId, Sel, ...);

bool cocoaReady(WId viewId) {
    return viewId != 0 &&
           QGuiApplication::platformName() == cocoaPlatformName() &&
           !cocoaPlatformName().isEmpty();
}

}  // namespace

void prepareToolWindow(QWidget *window) {
    if (window == nullptr || QGuiApplication::platformName() != cocoaPlatformName() ||
        cocoaPlatformName().isEmpty())
        return;
    // Qt 属性与原生 hidesOnDeactivate 并存，覆盖不同 macOS 版本差异。
    window->setAttribute(Qt::WA_MacAlwaysShowToolWindow, true);
}

void applyNativeWindowHints(WId viewId, bool onTop) {
    if (!cocoaReady(viewId))
        return;
    void *objc = dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY);
    if (objc == nullptr)
        return;
    auto selRegister = reinterpret_cast<SelRegisterName>(dlsym(objc, "sel_registerName"));
    auto msgSend = reinterpret_cast<MsgSend>(dlsym(objc, "objc_msgSend"));
    if (selRegister == nullptr || msgSend == nullptr) {
        dlclose(objc);
        return;
    }
    const Sel selWindow = selRegister("window");
    ObjcId window = msgSend(reinterpret_cast<ObjcId>(viewId), selWindow);
    if (window != nullptr) {
        const unsigned long level = levelForOnTop(onTop);
        msgSend(window, selRegister("setLevel:"), static_cast<long>(level));
        if (level > 0)
            msgSend(window, selRegister("orderFrontRegardless"));
        // ObjC BOOL 是 1 字节，按 signed char 传 0 (NO)。
        msgSend(window, selRegister("setHidesOnDeactivate:"), static_cast<signed char>(0));
        // NSWindowCollectionBehavior 是 NSUInteger（64 位），经 void* 原样回传。
        const unsigned long current = reinterpret_cast<unsigned long>(
            msgSend(window, selRegister("collectionBehavior")));
        msgSend(window, selRegister("setCollectionBehavior:"),
                nextCollectionBehavior(current));
    }
    dlclose(objc);
}

}  // namespace pet::macwindow
