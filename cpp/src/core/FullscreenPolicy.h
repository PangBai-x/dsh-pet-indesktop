#pragma once

namespace pet {

/// 全屏行为策略（M4-T27，移植旧版 `window_screen.on_fullscreen_changed` 口径）：
/// - autoHide（旧键 auto_hide_fullscreen）：全屏应用出现时自动隐藏桌宠（同时进入
///   免打扰等效——由调用方把 fullscreen() 转给免打扰服务）；
/// - passthrough（旧键 fullscreen_passthrough）：全屏时不隐藏而整窗鼠标穿透——
///   看得见、点不到；**隐藏优先**：两者同时开按隐藏处理，只有关掉自动隐藏时穿透
///   才生效（D50 用户口径）。
///
/// 纯状态机（不碰窗口/定时器）：调用方按 hidden()/passthrough() 应用到桌宠窗口。
class FullscreenPolicy {
public:
    FullscreenPolicy(bool autoHide = true, bool passthrough = false);

    bool fullscreen() const { return m_fullscreen; }
    bool hidden() const { return m_hidden; }
    bool passthrough() const { return m_passthrough; }
    bool autoHide() const { return m_autoHide; }
    bool passthroughEnabled() const { return m_passthroughCfg; }

    /// 全屏探测结果变化（`visible` = 桌宠当前是否可见：隐藏档只记住"确实隐藏了
    /// 可见窗口"，用户自己藏起来的桌宠不因退出全屏被重新显示）。返回是否变化。
    bool onProbe(bool hit, bool visible);

    /// 配置变更（设置保存 / 订阅开关变化）；`visible` 同上。返回是否变化。
    bool configure(bool autoHide, bool passthrough, bool visible);

private:
    bool recompute(bool visible);

    bool m_autoHide = true;
    bool m_passthroughCfg = false;
    bool m_fullscreen = false;
    bool m_hidden = false;
    bool m_passthrough = false;
};

}  // namespace pet
