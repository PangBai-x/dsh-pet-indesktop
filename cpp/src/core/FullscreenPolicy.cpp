#include "core/FullscreenPolicy.h"

namespace pet {

FullscreenPolicy::FullscreenPolicy(bool autoHide, bool passthrough)
    : m_autoHide(autoHide), m_passthroughCfg(passthrough) {}

bool FullscreenPolicy::onProbe(bool hit, bool visible) {
    if (hit == m_fullscreen)
        return false;
    m_fullscreen = hit;
    return recompute(visible);
}

bool FullscreenPolicy::configure(bool autoHide, bool passthrough, bool visible) {
    if (autoHide == m_autoHide && passthrough == m_passthroughCfg)
        return false;
    m_autoHide = autoHide;
    m_passthroughCfg = passthrough;
    return recompute(visible);
}

bool FullscreenPolicy::recompute(bool visible) {
    const bool prevHidden = m_hidden;
    const bool prevPass = m_passthrough;
    if (m_fullscreen && m_autoHide) {
        // 隐藏档（两项都开时隐藏优先）：只在确实有可见窗口时记住"是我藏的"。
        if (visible || prevHidden)
            m_hidden = true;
        m_passthrough = false;
    } else if (m_fullscreen && m_passthroughCfg) {
        // 穿透档（仅当自动隐藏关）：先解除此前全屏隐藏，再置穿透。
        m_hidden = false;
        m_passthrough = true;
    } else {
        // 都不是：退出全屏或两开关都关 → 清掉自动态（旧版"关门即恢复"）。
        m_hidden = false;
        m_passthrough = false;
    }
    return prevHidden != m_hidden || prevPass != m_passthrough;
}

}  // namespace pet
