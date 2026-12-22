# -*- coding: utf-8 -*-
"""Raw Input 隐藏窗口的 WndProc 生命周期回归（真实 Win32 窗口，非 Windows 跳过）。

背景（4.4.84，2026-12-22）：窗口类只在首次注册时写一次 ``lpfnWndProc``；修复前
每个窗口各建一个 ctypes 回调、引用只挂在 ``_RAW_WINDOW_HANDLERS[hwnd]``，销毁
窗口即释放，但窗口类的函数指针仍指向首个回调。每次重装热键（配置保存 / 外部
变更）都会 clear + 重建隐藏窗，第二次起所有窗口消息都走已释放的 thunk，最终在
主线程以 unknown 模块 0xc0000005 / 0xc000001d 原生崩溃。
"""
from __future__ import annotations

import ctypes
import gc
import sys

import pytest


pytestmark = pytest.mark.skipif(sys.platform != "win32", reason="真实 Win32 窗口只在 Windows 建")


def _class_wndproc(hwnd: int) -> int:
    """读窗口类的 lpfnWndProc 地址（GCLP_WNDPROC = -24）。"""
    u32 = ctypes.windll.user32
    if ctypes.sizeof(ctypes.c_void_p) == 8:
        fn = u32.GetClassLongPtrW
        fn.restype = ctypes.c_void_p
        fn.argtypes = [ctypes.c_void_p, ctypes.c_int]
        return int(fn(ctypes.c_void_p(hwnd), -24) or 0)
    fn = u32.GetClassLongW
    fn.restype = ctypes.c_ulong
    fn.argtypes = [ctypes.c_void_p, ctypes.c_int]
    return int(fn(ctypes.c_void_p(hwnd), -24) or 0)


def _send(hwnd: int, msg: int, wparam: int = 0, lparam: int = 0) -> int:
    u32 = ctypes.windll.user32
    u32.SendMessageW.restype = ctypes.c_ssize_t
    u32.SendMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_ssize_t]
    return int(u32.SendMessageW(ctypes.c_void_p(hwnd), msg, wparam, lparam))


def test_window_class_wndproc_is_the_stable_process_wide_callback():
    """类回调必须等于模块级永久保活的那个对象，且跨重建仍是同一个对象。"""
    from pet import platform_win

    platform_win._RAW_WINDOW_HANDLERS.clear()
    h1 = platform_win._create_raw_input_window(lambda lp: None)
    assert h1
    try:
        proc = platform_win._raw_window_wndproc()
        addr = ctypes.cast(proc, ctypes.c_void_p).value
        assert addr
        assert _class_wndproc(h1) == addr, "窗口类 lpfnWndProc 必须绑定稳定回调"
        platform_win._destroy_raw_input_window(h1)
        gc.collect()
        h2 = platform_win._create_raw_input_window(lambda lp: None)
        assert h2
        try:
            assert platform_win._raw_window_wndproc() is proc, "重建窗口不得新建/释放类回调"
            assert _class_wndproc(h2) == addr
        finally:
            platform_win._destroy_raw_input_window(h2)
    finally:
        platform_win._destroy_raw_input_window(h1)


def test_destroy_then_recreate_dispatches_only_to_the_live_window_handler():
    """销毁旧窗口并 GC 后新建窗口：WM_INPUT 必须派发到新窗口 handler，旧 handler 不再收。"""
    from pet import platform_win

    platform_win._RAW_WINDOW_HANDLERS.clear()
    old_seen: list[int] = []
    new_seen: list[int] = []

    def old_handler(lp):
        old_seen.append(int(lp))

    def new_handler(lp):
        new_seen.append(int(lp))

    h1 = platform_win._create_raw_input_window(old_handler)
    assert h1
    platform_win._destroy_raw_input_window(h1)
    gc.collect()
    assert int(h1) not in platform_win._RAW_WINDOW_HANDLERS

    h2 = platform_win._create_raw_input_window(new_handler)
    assert h2
    try:
        _send(h2, platform_win.WM_INPUT, 0, 4321)
        assert new_seen == [4321], "当前窗口的 handler 要收到 WM_INPUT"
        assert old_seen == [], "已销毁窗口的 handler 不能被再调"
        platform_win._destroy_raw_input_window(h2)
        gc.collect()
        assert int(h2) not in platform_win._RAW_WINDOW_HANDLERS
    finally:
        platform_win._destroy_raw_input_window(h2)
        platform_win._RAW_WINDOW_HANDLERS.clear()


def test_handler_exception_does_not_escape_wndproc():
    """handler 抛异常时 WndProc 必须吞掉并走 DefWindowProc——绝不把异常/坏栈扔回系统。"""
    from pet import platform_win

    def boom(lp):
        raise RuntimeError("boom")

    h = platform_win._create_raw_input_window(boom)
    assert h
    try:
        rc = _send(h, platform_win.WM_INPUT, 0, 7)
        assert rc == 0
    finally:
        platform_win._destroy_raw_input_window(h)
        platform_win._RAW_WINDOW_HANDLERS.clear()
