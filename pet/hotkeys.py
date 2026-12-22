# -*- coding: utf-8 -*-
"""进程级全局快捷键服务：``RegisterHotKey`` → ``WM_HOTKEY`` → 回调。

五个动作用户可各绑一个组合键（出厂**都不绑**，行为与加这个功能之前逐位相同；
语音输入三件套的键位由用户自己选，D90 起不再预占 F9/F10/F11；4.4.64 起删除
「AI 对话」热键，右键菜单/托盘里的 AI 对话入口保留）：

===============  ============================================  ==========================
动作             落在哪个既有入口                                备注
===============  ============================================  ==========================
``look_screen``  ``OverlayShell.look_at_screen(sprite=None)``   右键「看看屏幕」；``None`` = 主宠
``screen_capture`` ``OverlayShell.on_screen_capture``           右键「截图提问」同一条
``voice_record`` ``VoiceInputController.on_record_toggle``     语音输入·录音开关（D17）
``voice_send``   ``VoiceInputController.on_send``              语音输入·发送待发送录音
``voice_capture_send`` ``VoiceInputController.on_capture_send`` 语音输入·截图并发送
===============  ============================================  ==========================

纪律：

- **Raw Input 主通道**（2026-12-22，4.4.81）：LOL 以管理员权限运行，普通权限
  进程的 ``WM_HOTKEY``／``WH_KEYBOARD_LL``／``GetAsyncKeyState`` 都会被 UIPI
  拦掉（4.4.66 的低级钩子回退实测仍无效）。改为优先用 Raw Input
  （``RIDEV_INPUTSINK``，隐藏窗口接收 ``WM_INPUT``）：走设备栈、不经过钩子链与
  窗口消息权限判定，管理员权限游戏里也能收到。**只监听、不吞键**（前台程序也会
  收到这个组合键）；Raw Input 装不上时才退回 ``RegisterHotKey`` + 低级键盘钩子。
- **不复制实现**：回调由 :class:`~pet.app.AppShell` 注入，这里只负责按键 → 动作。
- **事件通道去重**：原始输入与低级钩子（旧通道）共用 ``_hook_bindings`` 与
  ``_last_fire``；同一次按键若经多路到达，短窗口内只派发一次；按键抬起即清掉该键
  的去重时间戳，连续两次独立按键不会被误吞。
- **回调不在原生消息里直接跑**：``WM_HOTKEY`` 在事件过滤器、``WM_INPUT`` 在专属
  隐藏窗口的 WndProc 里同步到达，重活（弹窗、开会话、截图）必须在事件循环里跑，
  故统一 ``QTimer.singleShot(0, ...)``。
- **平台闸门**：非 Windows 不注册（``is_supported()`` 为假），设置页据此提示。
"""

from __future__ import annotations

import ctypes
import logging
import os
import time
from typing import Callable, Optional

from PySide6.QtCore import QAbstractNativeEventFilter, QCoreApplication, QObject, QTimer

from . import hotkey_spec
from . import platform_win

logger = logging.getLogger(__name__)

#: ``WM_HOTKEY``（winuser.h）
WM_HOTKEY = 0x0312
#: 原始输入修饰键 → 修饰位（同时覆盖左右键虚拟码）
_RAW_MOD_KEYS: tuple[tuple[frozenset[int], int], ...] = (
    (frozenset({0x11, 0xA2, 0xA3}), hotkey_spec.MOD_CONTROL),
    (frozenset({0x12, 0xA4, 0xA5}), hotkey_spec.MOD_ALT),
    (frozenset({0x10, 0xA0, 0xA1}), hotkey_spec.MOD_SHIFT),
    (frozenset({0x5B, 0x5C}), hotkey_spec.MOD_WIN),
)

#: 同一次按键「钩子已派发 → 紧随其后的 WM_HOTKEY」去重窗口（秒）。
#: 两路在同一 GUI 线程的消息泵里到达，间隔通常 <10ms；0.25s 留足余量，且不吞
#: 连续两次独立按键（每次按键的钩子事件都会自己派发一次）。
_HOOK_DEDUPE_SECONDS = 0.25

#: 动作 → 配置键。键名与设置行的 ``key`` 同名（「已修改」标记与单项重置才会自动可比）。
ACTIONS: dict[str, str] = {
    "look_screen": "hotkey_look_screen",
    "screen_capture": "hotkey_screen_capture",
    # 语音输入三件套（M3.3，D17）：出厂不绑（D90）；hotkey_spec 放行 F1..F24 裸键
    "voice_record": "hotkey_voice_record",
    "voice_send": "hotkey_voice_send",
    "voice_capture_send": "hotkey_voice_capture",
}

#: 动作的中文名（日志/提示用）
ACTION_LABELS: dict[str, str] = {
    "look_screen": "看看屏幕",
    "screen_capture": "截图提问",
    "voice_record": "语音输入·录音开关",
    "voice_send": "语音输入·发送",
    "voice_capture_send": "语音输入·截图并发送",
}

#: 注册 id 基址（进程内唯一即可；不与 Windows 预定义热键冲突）
_BASE_ID = 0xA5D0

#: 动作 → 固定注册 id 偏移：改绑后 id 不跟着位置漂移（旧键已注销、id 稳定便于排查）
_ACTION_INDEX: dict[str, int] = {action: i for i, action in enumerate(ACTIONS)}

#: 存活的服务实例（弱引用）：**热键 id 是进程级的**，两个实例会互相覆盖同一批 id。
#: 产品里只有 AppShell 一个创建点，这里加一条"出现第二个就告警"的护栏，
#: 免得将来有人顺手在别处再建一个、静默把前一个的绑定顶掉。
_LIVE_SERVICES: list = []


def is_supported() -> bool:
    """当前平台能否注册系统级热键（只有 Windows 有这条路）。"""
    return os.name == "nt"


class GlobalHotkeyService(QObject, QAbstractNativeEventFilter):
    """安装/卸载系统级热键并把按键分发给注入的回调。

    双继承不可省（与 ``session_watcher.SessionWatcher`` 同一个坑）：
    ``installNativeEventFilter`` 只接受 ``QAbstractNativeEventFilter``，普通
    ``QObject`` 子类会直接 TypeError，于是热键注册成功也收不到 ``WM_HOTKEY``。
    两个基类的 ``__init__`` 必须各自显式调用。
    """

    def __init__(self, app=None, *, user32=None, install_native_filter: bool = True,
                 supported: Optional[bool] = None, hook_api=None, raw_api=None) -> None:
        QObject.__init__(self, None)
        QAbstractNativeEventFilter.__init__(self)
        self._app = app if app is not None else QCoreApplication.instance()
        self._user32 = user32
        self._install_native_filter = bool(install_native_filter)
        self._supported = is_supported() if supported is None else bool(supported)
        self._installed = False
        #: 低级键盘钩子接缝：None = 生产（platform_win 真钩子）；测试注入替身。
        self._hook_api = hook_api
        self._hook_handle = None
        self._hook_owner = None
        self._hook_warned = False
        #: Raw Input 接缝：None = 生产（platform_win 真 Raw Input）；测试注入替身。
        self._raw_api = raw_api
        self._raw_api_used = None
        self._raw_registered = False
        self._raw_hwnd = 0
        self._raw_warned = False
        #: 原始输入按下中的键（自动重复过滤 + 自行维护修饰键状态，绕开 UIPI 下
        #: 失效的 GetAsyncKeyState）。
        self._raw_down_keys: set[int] = set()
        #: (mods, vk) → 动作名（只含注册成功的组合；Raw Input 与钩子共用）
        self._hook_bindings: dict[tuple[int, int], str] = {}
        #: 当前按下的 vk（过滤低级钩子的自动重复，等价 MOD_NOREPEAT）
        self._hook_down_vks: set[int] = set()
        #: 动作 → 最近一次经事件通道（原始输入/钩子）派发的时刻（抑制重复通道/紧随其后的 WM_HOTKEY）
        self._last_fire: dict[str, float] = {}
        #: 热键 id → 动作名
        self._id_to_action: dict[int, str] = {}
        #: 动作名 → 已注册的规范字符串（"未生效"的动作不在这里）
        self._active: dict[str, str] = {}
        self._callbacks: dict[str, Callable[[], None]] = {}

    # ------------------------------------------------------------ 状态
    @property
    def installed(self) -> bool:
        return self._installed

    @property
    def supported(self) -> bool:
        return self._supported

    def active_bindings(self) -> dict[str, str]:
        """当前**真的注册成功**的绑定（设置页/诊断读它；不含被占用而失败的）。"""
        return dict(self._active)

    # ------------------------------------------------------------ 生命周期
    def install(self) -> bool:
        """装原生事件过滤器（幂等）。返回是否真的装上了。"""
        if self._installed:
            return True
        if not self._supported:
            return False
        import weakref

        _LIVE_SERVICES[:] = [ref for ref in _LIVE_SERVICES if ref() not in (None, self)]
        if any(ref() is not None for ref in _LIVE_SERVICES):
            logger.warning("全局快捷键：进程内出现了第二个服务实例——热键 id 是进程级的，"
                           "后装的会把先装的绑定顶掉（产品应只有 AppShell 一个创建点）")
        _LIVE_SERVICES.append(weakref.ref(self))
        if self._app is None:
            return False
        if self._install_native_filter:
            try:
                self._app.installNativeEventFilter(self)
            except AttributeError:
                logger.warning("全局快捷键：应用对象没有 installNativeEventFilter（替身环境），"
                               "按键不会生效")
                return False
            except Exception:
                logger.warning("全局快捷键：安装原生事件过滤器失败，按键不会生效",
                               exc_info=True)
                return False
        self._installed = True
        return True

    def uninstall(self) -> bool:
        """注销全部热键并摘掉过滤器（退出收口；幂等）。

        过滤器表只存裸指针：对象被销毁而过滤器还挂着，下一条原生消息就会回调到
        已释放对象上——退出路径必须显式摘除（同 ``SessionWatcher``）。
        """
        self.clear()
        if not self._installed:
            return False
        self._installed = False
        app_ = self._app
        if app_ is not None:
            try:
                app_.removeNativeEventFilter(self)
            except Exception:
                logger.debug("全局快捷键：摘除原生事件过滤器失败", exc_info=True)
        return True

    # ------------------------------------------------------------ 绑定
    def apply(self, bindings: dict[str, str],
              callbacks: dict[str, Callable[[], None]]) -> list[tuple[str, str, str]]:
        """按 ``bindings`` 重设全部热键；返回失败项 ``(动作, 文本, 原因)``。

        每次都是「全量重设」：先注销旧的再按新表注册，避免"改键后旧键还活着"。
        空字符串 = 该动作不绑（不注册、不报错）。
        """
        self.clear()
        self._callbacks = dict(callbacks or {})
        if not self._supported:
            return []
        failures: list[tuple[str, str, str]] = []
        parsed_bindings: list[tuple[str, str, int, int]] = []
        for action, key in ACTIONS.items():
            text = str((bindings or {}).get(action) or "").strip()
            if not text:
                continue
            parsed = hotkey_spec.parse(text)
            if parsed is None:
                failures.append((action, text, "无法识别这个组合键"))
                continue
            modifiers, vk = parsed
            parsed_bindings.append((action, text, modifiers, vk))
        use_raw = bool(parsed_bindings) and self._install_raw_input()
        if use_raw:
            # 主通道：Raw Input 只监听、不注册系统热键表，所以"被别程序占用"不再
            # 是失败（两边都会收到这个键）；Raw Input 走设备栈，管理员权限游戏也生效。
            for action, text, modifiers, vk in parsed_bindings:
                self._hook_bindings[(modifiers & ~hotkey_spec.MOD_NOREPEAT, vk)] = action
                self._active[action] = hotkey_spec.normalize(text)
        else:
            # 旧通道（Raw Input 不可用/注册失败时兜底）：RegisterHotKey + 低级键盘钩子。
            for action, text, modifiers, vk in parsed_bindings:
                hotkey_id = _BASE_ID + _ACTION_INDEX.get(action, 0)
                ok = platform_win._register_windows_hotkey(  # noqa: SLF001 - 同包协作面
                    hotkey_id, modifiers | hotkey_spec.MOD_NOREPEAT, vk, 0, self._user32)
                if not ok:
                    failures.append((action, text, "注册失败：这个组合键可能已被其他程序占用"))
                    continue
                self._id_to_action[hotkey_id] = action
                self._active[action] = hotkey_spec.normalize(text)
                self._hook_bindings[(modifiers & ~hotkey_spec.MOD_NOREPEAT, vk)] = action
        for action, text, reason in failures:
            logger.warning("全局快捷键：%s（%s）%s",
                           ACTION_LABELS.get(action, action), text, reason)
        if self._active:
            if not use_raw:
                self._install_keyboard_hook()
            logger.info("全局快捷键已生效：%s", "，".join(
                f"{ACTION_LABELS.get(a, a)}={t}" for a, t in self._active.items()))
        return failures

    def clear(self) -> None:
        """注销全部已注册热键与事件通道（幂等；不摘过滤器）。

        注销失败（API 返回 False 或抛异常）只记日志并照旧丢弃记账：热键 id 到期
        由进程回收，硬留着记账反而会挡住后续重新注册同一个 id。
        """
        self._uninstall_raw_input()
        self._uninstall_keyboard_hook()
        self._hook_bindings.clear()
        self._hook_down_vks.clear()
        self._last_fire.clear()
        for hotkey_id in list(self._id_to_action):
            try:
                ok = platform_win._unregister_windows_hotkey(  # noqa: SLF001 - 同包协作面
                    hotkey_id, 0, self._user32)
            except Exception:
                logger.warning("全局快捷键：注销失败 id=%s", hotkey_id, exc_info=True)
                continue
            if not ok:
                logger.warning("全局快捷键：注销返回失败 id=%s（可能已被系统回收）",
                               hotkey_id)
        self._id_to_action.clear()
        self._active.clear()

    # ------------------------------------------------------------ Raw Input 主通道
    def _raw_input_api_obj(self):
        """原始输入接缝：测试注入优先；生产 = platform_win 的真实 Raw Input。"""
        if self._raw_api is not None:
            return self._raw_api
        return _PlatformRawInputApi(self._user32)

    def _install_raw_input(self) -> bool:
        """尝试以 Raw Input 接管键盘监听；成功返回 True（失败降级旧通道并告警）。"""
        api = self._raw_input_api_obj()
        try:
            available = bool(api.available())
        except Exception:
            available = False
        if not available:
            return False
        try:
            hwnd = int(api.create_target(self._on_raw_input_message))
        except Exception:
            logger.warning("全局快捷键：创建键盘原始输入窗口异常", exc_info=True)
            hwnd = 0
        if not hwnd:
            if not self._raw_warned:
                self._raw_warned = True
                logger.warning("全局快捷键：没有可用的隐藏窗口承载键盘原始输入，"
                               "退回 RegisterHotKey（管理员权限游戏里热键可能不生效）")
            return False
        try:
            ok = bool(api.register(hwnd))
        except Exception:
            logger.warning("全局快捷键：注册键盘原始输入异常", exc_info=True)
            ok = False
        if not ok:
            try:
                api.destroy_target(hwnd)
            except Exception:
                pass
            if not self._raw_warned:
                self._raw_warned = True
                logger.warning("全局快捷键：键盘原始输入注册失败，退回 RegisterHotKey"
                               "（管理员权限游戏里热键可能不生效）")
            return False
        self._raw_api_used = api
        self._raw_registered = True
        self._raw_hwnd = hwnd
        self._raw_down_keys.clear()
        self._seed_raw_modifier_state()
        logger.debug("全局快捷键：键盘原始输入通道已启用 hwnd=%s", hwnd)
        return True

    def _seed_raw_modifier_state(self) -> None:
        """把当前按住的修饰键灌进 ``_raw_down_keys``（启动时用户可能正按着）。"""
        try:
            mods = platform_win._windows_key_modifiers(self._user32)  # noqa: SLF001 - 同包协作面
        except Exception:
            return
        seed = {
            hotkey_spec.MOD_CONTROL: (0x11,), hotkey_spec.MOD_ALT: (0x12,),
            hotkey_spec.MOD_SHIFT: (0x10,), hotkey_spec.MOD_WIN: (0x5B,),
        }
        for bit, vks in seed.items():
            if mods & bit:
                self._raw_down_keys.update(vks)

    def _uninstall_raw_input(self) -> None:
        api, was, hwnd = self._raw_api_used, self._raw_registered, self._raw_hwnd
        self._raw_api_used = None
        self._raw_registered = False
        self._raw_hwnd = 0
        self._raw_down_keys.clear()
        if not was or api is None:
            return
        try:
            api.unregister()
        except Exception:
            logger.debug("全局快捷键：注销键盘原始输入失败", exc_info=True)
        try:
            api.destroy_target(hwnd)
        except Exception:
            logger.debug("全局快捷键：销毁键盘原始输入窗口失败", exc_info=True)

    def _raw_modifiers(self) -> int:
        """由原始输入自己维护的按下集合推出修饰位（不依赖被 UIPI 拦的 GetAsyncKeyState）。"""
        mods = 0
        for vks, bit in _RAW_MOD_KEYS:
            if self._raw_down_keys & vks:
                mods |= bit
        return mods

    def _on_raw_input_message(self, l_param) -> None:
        """``WM_INPUT`` 消息：解析键盘事件并交给匹配（永不吞消息）。"""
        api = self._raw_api_used
        if api is None:
            return
        try:
            parsed = api.read_keyboard(l_param)
        except Exception:
            logger.debug("全局快捷键：解析键盘原始输入失败", exc_info=True)
            return
        if not parsed:
            return
        vk, down = parsed
        self._on_raw_key(vk, down)

    def _on_raw_key(self, vk: int, down: bool) -> None:
        """原始输入键盘事件：维护按下集合（自动重复过滤 + 修饰键）→ 命中则派发。"""
        if not self._raw_registered:
            return
        vk = int(vk)
        if down:
            if vk in self._raw_down_keys:
                return  # 按住不放的自动重复：只触发一次
            self._raw_down_keys.add(vk)
            action = self._hook_bindings.get((self._raw_modifiers(), vk))
            if action is not None:
                self._fire(action)
        else:
            self._raw_down_keys.discard(vk)
            self._clear_dedupe_for_vk(vk)

    def _clear_dedupe_for_vk(self, vk: int) -> None:
        """按键抬起：清掉用到这个主键的动作去重时间戳（下一次按下不被误吞）。"""
        for (_mods, bound_vk), action in self._hook_bindings.items():
            if bound_vk == vk:
                self._last_fire.pop(action, None)

    # ------------------------------------------------------------ 低级键盘钩子回退
    def _hook_installer(self):
        """钩子接缝：测试注入优先；生产 = platform_win 的真实 WH_KEYBOARD_LL。"""
        if self._hook_api is not None:
            return self._hook_api
        user32 = self._user32
        return _PlatformHookApi(user32)

    def _install_keyboard_hook(self) -> None:
        """为已注册成功的组合挂低级键盘钩子（幂等；失败只降级并告警一次）。"""
        if not self._supported or not self._hook_bindings or self._hook_handle is not None:
            return
        owner = self._hook_installer()
        try:
            handle = owner.install(self._on_low_level_key)
        except Exception:
            logger.warning("全局快捷键：安装低级键盘钩子异常", exc_info=True)
            handle = None
        if handle is None:
            if not self._hook_warned:
                self._hook_warned = True
                logger.warning("全局快捷键：低级键盘钩子未装上——仅 RegisterHotKey 生效，"
                               "前台为管理员权限程序（如全屏游戏）时热键可能收不到")
            return
        self._hook_handle = handle
        self._hook_owner = owner

    def _uninstall_keyboard_hook(self) -> None:
        handle, owner = self._hook_handle, self._hook_owner
        self._hook_handle = None
        self._hook_owner = None
        if handle is None or owner is None:
            return
        try:
            owner.uninstall(handle)
        except Exception:
            logger.debug("全局快捷键：卸载低级键盘钩子失败", exc_info=True)

    def _on_low_level_key(self, vk: int, down: bool, mods: int) -> None:
        """低级钩子回调：匹配已绑定组合 → 派发；过滤自动重复（等价 MOD_NOREPEAT）。"""
        vk = int(vk)
        if not down:
            self._hook_down_vks.discard(vk)
            self._clear_dedupe_for_vk(vk)
            return
        if vk in self._hook_down_vks:
            return  # 按住不放的自动重复：只触发一次
        self._hook_down_vks.add(vk)
        action = self._hook_bindings.get((int(mods) & ~hotkey_spec.MOD_NOREPEAT, vk))
        if action is None:
            return
        self._fire(action)

    def _fire(self, action: str) -> None:
        """事件通道派发：同一动作短窗口内只触发一次（多通道同按去重）。"""
        now = time.monotonic()
        last = self._last_fire.get(action)
        if last is not None and (now - last) < _HOOK_DEDUPE_SECONDS:
            return
        self._last_fire[action] = now
        self._dispatch(action)

    def _dispatch(self, action: str) -> None:
        callback = self._callbacks.get(action)
        if callback is None:
            return
        # 不在原生消息里直接跑重活：弹窗/开会话/截图都要回事件循环。
        QTimer.singleShot(0, callback)

    # ------------------------------------------------------------ 原生消息
    def nativeEventFilter(self, event_type, message):  # noqa: N802 - Qt 命名
        """收 ``WM_HOTKEY`` 并派发（Raw Input 在独立原生窗口的 WndProc 里收）。

        Qt 的 ``QAbstractNativeEventFilter`` 实测收不到隐藏 Qt 窗口的 ``WM_INPUT``，
        所以原始输入走 :func:`platform_win._create_raw_input_window` 原生窗口；
        这里只保留旧通道（RegisterHotKey）的 WM_HOTKEY。返回 ``(是否吞掉, 结果)``。
        """
        try:
            if event_type not in (b"windows_generic_MSG", b"windows_dispatcher_MSG"):
                return False, 0
            msg = ctypes.cast(int(message), ctypes.POINTER(_MSG)).contents
            if msg.message != WM_HOTKEY:
                return False, 0
            action = self._id_to_action.get(int(msg.wParam))
            if action is None:
                return False, 0
            # 事件通道刚为这次按键派发过：紧随其后的 WM_HOTKEY 是同一按，丢弃防双触发。
            last = self._last_fire.get(action)
            if last is not None and (time.monotonic() - last) < _HOOK_DEDUPE_SECONDS:
                return True, 0
            if self._callbacks.get(action) is None:
                return True, 0
            self._dispatch(action)
            return True, 0
        except Exception:
            logger.debug("全局快捷键：处理原生消息失败", exc_info=True)
            return False, 0


class _PlatformRawInputApi:
    """生产原始输入接缝：把 ``platform_win`` 的 Raw Input 函数包成统一接口。"""

    def __init__(self, user32=None) -> None:
        self._user32 = user32

    def available(self) -> bool:
        return platform_win._raw_keyboard_input_available(self._user32)  # noqa: SLF001

    def create_target(self, handler) -> int:
        return platform_win._create_raw_input_window(  # noqa: SLF001 - 同包协作面
            handler)

    def destroy_target(self, hwnd: int) -> None:
        platform_win._destroy_raw_input_window(int(hwnd))  # noqa: SLF001 - 同包协作面

    def register(self, hwnd: int) -> bool:
        return platform_win._register_keyboard_raw_input(  # noqa: SLF001 - 同包协作面
            hwnd, self._user32)

    def unregister(self) -> bool:
        return platform_win._unregister_keyboard_raw_input(self._user32)  # noqa: SLF001

    def read_keyboard(self, l_param):
        return platform_win._read_raw_keyboard(l_param, self._user32)  # noqa: SLF001


class _PlatformHookApi:
    """生产钩子接缝：把 ``platform_win`` 的 WH_KEYBOARD_LL 函数包成 install/uninstall。"""

    def __init__(self, user32=None) -> None:
        self._user32 = user32

    def install(self, handler):
        return platform_win._install_windows_keyboard_hook(  # noqa: SLF001 - 同包协作面
            handler, self._user32)

    def uninstall(self, handle) -> bool:
        return platform_win._unhook_windows_keyboard_hook(  # noqa: SLF001 - 同包协作面
            handle, self._user32)


class _MSG(ctypes.Structure):
    """Win32 ``MSG``（只用到 message/wParam，其余字段按 ABI 对齐占位）。"""

    _fields_ = [
        ("hwnd", ctypes.c_void_p),
        ("message", ctypes.c_uint),
        ("wParam", ctypes.c_size_t),
        ("lParam", ctypes.c_ssize_t),
        ("time", ctypes.c_uint),
        ("pt_x", ctypes.c_long),
        ("pt_y", ctypes.c_long),
    ]
