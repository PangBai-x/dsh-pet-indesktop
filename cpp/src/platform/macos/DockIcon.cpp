// macOS「显示 Dock 图标」实现（M4-T53，移植自旧 Python pet/platform_mac.py）。
// 经 Objective-C runtime C API 调 [NSApplication.sharedApplication
// setActivationPolicy: 0|1]，无需 Objective-C++ 编译，与旧版 ctypes 口径一致。

#include "platform/DockIcon.h"

#include <dlfcn.h>

namespace pet::DockIcon {

namespace {

using ObjcId = void *;
using Sel = const char *;
using MsgSend = ObjcId (*)(ObjcId, Sel, ...);
using SelRegisterName = Sel (*)(const char *);
using ObjcGetClass = ObjcId (*)(const char *);

}  // namespace

void setVisible(bool visible) {
    void *objc = dlopen("/usr/lib/libobjc.A.dylib", RTLD_LAZY);
    if (objc == nullptr)
        return;
    auto selRegister = reinterpret_cast<SelRegisterName>(dlsym(objc, "sel_registerName"));
    auto getClass = reinterpret_cast<ObjcGetClass>(dlsym(objc, "objc_getClass"));
    auto msgSend = reinterpret_cast<MsgSend>(dlsym(objc, "objc_msgSend"));
    if (selRegister == nullptr || getClass == nullptr || msgSend == nullptr) {
        dlclose(objc);
        return;
    }
    ObjcId nsAppClass = getClass("NSApplication");
    if (nsAppClass != nullptr) {
        ObjcId shared = msgSend(nsAppClass, selRegister("sharedApplication"));
        if (shared != nullptr) {
            // NSApplicationActivationPolicyRegular = 0；Accessory = 1。
            msgSend(shared, selRegister("setActivationPolicy:"),
                    static_cast<long>(visible ? 0 : 1));
        }
    }
    dlclose(objc);
}

}  // namespace pet::DockIcon
