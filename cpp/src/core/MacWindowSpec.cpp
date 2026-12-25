#include "core/MacWindowSpec.h"

#include <QGuiApplication>

namespace pet::macwindow {

Qt::WindowType noShadowFlag() {
#ifdef Q_OS_APPLE
    return Qt::NoDropShadowWindowHint;
#else
    return Qt::WindowType(0);
#endif
}

unsigned long levelForOnTop(bool onTop) { return onTop ? kFloatingLevel : kNormalLevel; }

unsigned long nextCollectionBehavior(unsigned long current) {
    return (current & ~kMoveToActiveSpace) | kCanJoinAllSpaces;
}

QString cocoaPlatformName() {
#ifdef Q_OS_APPLE
    return QStringLiteral("cocoa");
#else
    return QString();
#endif
}

}  // namespace pet::macwindow
