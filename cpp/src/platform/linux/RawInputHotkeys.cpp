// Linux 全局快捷键桩（M4-T7）：Raw Input / RegisterHotKey / 低级键盘钩子均属
// Windows；Linux 待补 X11 XGrabKey / Wayland portal 实现（TODO M4 后续）。
// 行为口径：`isSupportedPlatform()` 返回 false，`apply()` 返回空（调用方按
// 「平台不支持」显式提示），绝不静默。
#include "platform/RawInputHotkeys.h"

#include <QElapsedTimer>

namespace pet {

RawInputHotkeys::RawInputHotkeys(QObject *parent)
    : QObject(parent), m_clock(new QElapsedTimer) {
    m_clock->start();
}

RawInputHotkeys::~RawInputHotkeys() {
    clear();
    delete m_clock;
    m_clock = nullptr;
}

bool RawInputHotkeys::isSupportedPlatform() {
    return false;
}

QList<HotkeyFailure> RawInputHotkeys::apply(const QMap<QString, QString> &bindings,
                                            bool forceLegacy) {
    Q_UNUSED(bindings);
    Q_UNUSED(forceLegacy);
    clear();
    return {};
}

void RawInputHotkeys::clear() {
    m_bindings.clear();
    m_active.clear();
    m_idToAction.clear();
    m_rawDown.clear();
    m_hookDown.clear();
    m_lastFire.clear();
    m_rawActive = false;
    m_legacyActive = false;
    m_hookActive = false;
}

void RawInputHotkeys::simulateRawKey(int vk, bool down) {
    Q_UNUSED(vk);
    Q_UNUSED(down);
}

void RawInputHotkeys::simulateLegacyKey(int vk, bool down, int mods) {
    Q_UNUSED(vk);
    Q_UNUSED(down);
    Q_UNUSED(mods);
}

void RawInputHotkeys::simulateHotkeyId(int id) {
    Q_UNUSED(id);
}

}  // namespace pet
