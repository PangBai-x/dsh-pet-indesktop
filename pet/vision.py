# -*- coding: utf-8 -*-
"""看看屏幕 / 截图问答 / 主动识屏共用的视觉入口：截屏 → 内存 JPEG → DSH 会话 → 回应。

D81 起视觉走 DSH（附件协议 + 会话 prompt，大脑与密钥都只有一套）；D124 起桌宠侧
的本地视觉路径整体删除——没连 DSH 时各入口显式报「还没连接 DSH」（:func:`not_connected_error`），
后台的主动识屏则跳过并留痕。

隐私约定：截图只在内存中处理，全程不落盘；图只发给主人自己连上的 DSH。
"""

from __future__ import annotations

import base64
import ctypes
import ctypes.wintypes
import logging
import sys
import threading
from pathlib import Path
from typing import Any

# 注意：不在此处顶层 import PIL —— Image/ImageGrab 只在截屏路径
# （capture_window_rect / capture_screen_bytes）用到，而本模块随 pet.window
# 顶层导入常驻进程；PIL 顶层导入会让它在启动期常驻数 MB。用到的地方在
# 函数内延迟导入（PIL 进入 sys.modules 后重复 import 代价可忽略）。
#
# 同样不在此处顶层 import pet.chat —— 无 Chat 变体打包时排除 pet.chat，
# 顶层导入会导致 pet_entry_no_chat.py 启动即 ModuleNotFoundError。
# 需要的地方（post_messages_via_dsh / dsh_vision_settings）在函数内延迟导入。

log = logging.getLogger('dsh-pet-standalone')

MAX_EDGE = 768        # 缩到最长边 768px：够看懂屏幕，token 又不贵
JPEG_QUALITY = 70


class VisionError(RuntimeError):
    pass


def foreground_window_info() -> dict | None:
    """获取前台窗口详细信息：{hwnd, pid, process, title, rect(x,y,w,h)}。
    若窗口不可见/最小化/被 cloaked 或获取失败，返回 None。"""
    if sys.platform != 'win32':
        return None
    try:
        user32 = ctypes.windll.user32
        kernel32 = ctypes.windll.kernel32
        # 显式声明签名：默认 restype=c_int 会在 64 位下截断 HWND/HANDLE
        user32.GetForegroundWindow.restype = ctypes.wintypes.HWND
        user32.IsWindowVisible.argtypes = [ctypes.wintypes.HWND]
        user32.IsIconic.argtypes = [ctypes.wintypes.HWND]
        user32.GetWindowRect.argtypes = [ctypes.wintypes.HWND, ctypes.POINTER(ctypes.wintypes.RECT)]
        user32.GetWindowTextLengthW.argtypes = [ctypes.wintypes.HWND]
        user32.GetWindowTextW.argtypes = [ctypes.wintypes.HWND, ctypes.c_wchar_p, ctypes.c_int]
        user32.GetWindowThreadProcessId.argtypes = [ctypes.wintypes.HWND, ctypes.POINTER(ctypes.c_ulong)]
        kernel32.OpenProcess.restype = ctypes.wintypes.HANDLE
        kernel32.OpenProcess.argtypes = [ctypes.c_ulong, ctypes.c_int, ctypes.c_ulong]
        kernel32.QueryFullProcessImageNameW.argtypes = [
            ctypes.wintypes.HANDLE, ctypes.c_ulong, ctypes.c_wchar_p, ctypes.POINTER(ctypes.c_ulong),
        ]
        kernel32.CloseHandle.argtypes = [ctypes.wintypes.HANDLE]
        hwnd = user32.GetForegroundWindow()
        if not hwnd:
            return None

        # 检查窗口可见性与最小化
        if not user32.IsWindowVisible(hwnd) or user32.IsIconic(hwnd):
            return None

        # 检查是否被 DWM 隐藏/幽灵（如虚拟桌面切换、UWP 挂起）
        # DWMWA_CLOAKED = 14；DWM 不可用时继续使用 User32 信息。
        dwmapi = None
        try:
            dwmapi = ctypes.windll.dwmapi
            dwmapi.DwmGetWindowAttribute.argtypes = [
                ctypes.wintypes.HWND, ctypes.c_ulong, ctypes.c_void_p, ctypes.c_ulong,
            ]
            dwmapi.DwmGetWindowAttribute.restype = ctypes.c_long
            cloaked = ctypes.c_int(0)
            if dwmapi.DwmGetWindowAttribute(
                hwnd, 14, ctypes.byref(cloaked), ctypes.sizeof(cloaked)
            ) == 0 and cloaked.value != 0:
                return None
        except (AttributeError, OSError, TypeError, RuntimeError):
            dwmapi = None

        # 获取窗口矩形边界：优先 DwmGetWindowAttribute(DWMWA_EXTENDED_FRAME_BOUNDS = 9)
        rect: tuple[int, int, int, int] | None = None
        if dwmapi is not None:
            try:
                rect_dwm = ctypes.wintypes.RECT()
                if dwmapi.DwmGetWindowAttribute(
                    hwnd, 9, ctypes.byref(rect_dwm), ctypes.sizeof(rect_dwm)
                ) == 0:
                    w = rect_dwm.right - rect_dwm.left
                    h = rect_dwm.bottom - rect_dwm.top
                    if w > 0 and h > 0:
                        rect = (rect_dwm.left, rect_dwm.top, w, h)
            except (AttributeError, OSError, TypeError, RuntimeError):
                pass

        if rect is None:
            rect_raw = ctypes.wintypes.RECT()
            if user32.GetWindowRect(hwnd, ctypes.byref(rect_raw)):
                w = rect_raw.right - rect_raw.left
                h = rect_raw.bottom - rect_raw.top
                if w > 0 and h > 0:
                    rect = (rect_raw.left, rect_raw.top, w, h)

        if rect is None:
            return None

        # 标题
        length = user32.GetWindowTextLengthW(hwnd)
        title = ''
        if length > 0:
            buf = ctypes.create_unicode_buffer(length + 1)
            user32.GetWindowTextW(hwnd, buf, length + 1)
            title = buf.value.strip()

        # PID 与 进程名
        pid = ctypes.c_ulong(0)
        user32.GetWindowThreadProcessId(hwnd, ctypes.byref(pid))
        proc = ''
        if pid.value:
            hproc = kernel32.OpenProcess(0x1000, False, pid.value)  # PROCESS_QUERY_LIMITED_INFORMATION
            if hproc:
                try:
                    pbuf = ctypes.create_unicode_buffer(260)
                    size = ctypes.c_ulong(260)
                    if kernel32.QueryFullProcessImageNameW(hproc, 0, pbuf, ctypes.byref(size)):
                        proc = Path(pbuf.value).name
                finally:
                    kernel32.CloseHandle(hproc)

        return {
            'hwnd': hwnd,
            'pid': pid.value,
            'process': proc,
            'title': title,
            'rect': rect,
        }
    except Exception:
        return None


def get_foreground_window_rect() -> tuple[int, int, int, int] | None:
    """获取前台窗口矩形 (x, y, w, h)；拿不到返回 None。"""
    info = foreground_window_info()
    return info['rect'] if info else None


def get_system_idle_seconds() -> float:
    """通过 GetLastInputInfo 获取系统键盘鼠标闲置秒数；非 Windows 恒返回 0.0。"""
    if sys.platform != 'win32':
        return 0.0
    try:
        class LASTINPUTINFO(ctypes.Structure):
            _fields_ = [
                ('cbSize', ctypes.c_uint),
                ('dwTime', ctypes.c_ulong),
            ]

        info = LASTINPUTINFO()
        info.cbSize = ctypes.sizeof(LASTINPUTINFO)
        if ctypes.windll.user32.GetLastInputInfo(ctypes.byref(info)):
            uptime_ms = ctypes.windll.kernel32.GetTickCount()
            idle_ms = uptime_ms - info.dwTime
            return max(0.0, idle_ms / 1000.0)
    except Exception:
        pass
    return 0.0


def capture_window_rect(rect: tuple[int, int, int, int] | None) -> Any:
    """抓取指定窗口区域（rect: (x, y, w, h) 屏幕全局坐标）。
    仅允许在后台 worker 线程调用！
    针对多屏负坐标：抓取全屏后按虚拟屏幕原点平移裁剪。
    """
    from PIL import ImageGrab  # 懒导入：PIL 不随模块加载常驻（见模块头注释）
    if not rect or rect[2] <= 0 or rect[3] <= 0:
        return None
    try:
        vx, vy = 0, 0
        if sys.platform == 'win32':
            # SM_XVIRTUALSCREEN = 76, SM_YVIRTUALSCREEN = 77
            user32 = ctypes.windll.user32
            vx = user32.GetSystemMetrics(76)
            vy = user32.GetSystemMetrics(77)

        # 抓取所有屏幕形成的虚拟大画布
        all_screen_img = ImageGrab.grab(all_screens=True)
        # 将屏幕全局坐标转换为相对于虚拟屏幕左上角 (vx, vy) 的局部像素坐标
        rx, ry, rw, rh = rect
        crop_left = rx - vx
        crop_top = ry - vy
        crop_right = crop_left + rw
        crop_bottom = crop_top + rh

        # 边界裁剪防越界
        im_w, im_h = all_screen_img.size
        crop_left = max(0, min(im_w, crop_left))
        crop_top = max(0, min(im_h, crop_top))
        crop_right = max(crop_left, min(im_w, crop_right))
        crop_bottom = max(crop_top, min(im_h, crop_bottom))

        if crop_right - crop_left <= 0 or crop_bottom - crop_top <= 0:
            return None

        return all_screen_img.crop((crop_left, crop_top, crop_right, crop_bottom))
    except Exception:
        return None


def foreground_app_info() -> str:
    """前台窗口「进程名 | 标题」（免费的上下文，随截图喂给模型）；拿不到返回空串。
    基于 foreground_window_info() 的薄封装，保持既有返回格式完全不变。"""
    info = foreground_window_info()
    if not info:
        return ''
    parts = [x for x in (info.get('process'), info.get('title')) if x]
    return ' | '.join(parts)


def capture_screen_bytes() -> bytes:
    """截全屏（含多显示器）→ 缩到最长边 MAX_EDGE → 内存 JPEG bytes，全程不落盘。"""
    import io
    from PIL import Image, ImageGrab  # 懒导入：PIL 不随模块加载常驻（见模块头注释）
    img = ImageGrab.grab(all_screens=True)
    w, h = img.size
    scale = MAX_EDGE / max(w, h, 1)
    if scale < 1.0:
        img = img.resize((max(1, round(w * scale)), max(1, round(h * scale))), Image.LANCZOS)
    buf = io.BytesIO()
    img.convert('RGB').save(buf, 'JPEG', quality=JPEG_QUALITY)
    return buf.getvalue()


# ── D81：视觉管线走 DSH（截图提问 / 看看屏幕） ──────────────────────────────
#
# 背景（D44 ④ 的显式后置）：视觉一直是「本地例外」，但 whale.8 删掉本地 LLM
# 配置后，本地视觉只剩一个空 API Key（实测 401 Authentication Fails）——
# 截图提问显示「发送失败」、看看屏幕显示「看不清啊…」。DSH 侧同一模型支持
# 图片输入（实测同一张图答对内容），故当 ``chat.dsh.enabled`` 时视觉改走
# DSH（附件协议 + 会话 prompt）。本地路径已于 D124 删除：未连 DSH 一律显式报错。

def build_look_user_text(app_info: str, memory_context: str = "", pet_name: str = "") -> str:
    """「看看屏幕」的默认用户文本（视觉走 DSH 的话术，D81 起）。

    默认文本是给**整屏**看的陪伴式反应；截图问答走自己的 SELECTION_PROMPT。
    自我识别提示：截图里通常也拍到了桌宠本体，不提示的话模型常把自己说成
    「桌面上的陌生动画角色」。
    """
    note = app_info or '（拿不到前台窗口信息）'
    text = (
        f'（参考元数据：主人当前前台应用为 {note}）\n'
        '这是主人当前的屏幕截图。用你的人设口吻回应一两句就好'
        '（关心、吐槽、好奇都可以）。请主要根据画面里正在发生的事情来回应；'
        '窗口标题只是参考信息，不要逐字念出，更不要只围绕标题发挥；'
        '也不要把画面内容逐条罗列出来。'
    )
    if memory_context:
        text += f'\n（陪伴记忆：{memory_context}）'
    name_part = f'「{pet_name}」' if pet_name else ''
    text += (
        '\n（身份提示：画面边缘或角落里如果有一个动漫风格的桌面宠物形象，'
        f'那就是你自己{name_part}——你在主人桌面上的化身。请以第一人称自然看待它'
        '（比如"我在你桌面上呢"），不要说成陌生软件或与己无关的角色。）'
    )
    return text


def dsh_vision_settings(settings: Any) -> Any:
    """从 ChatSettings 取 DSH 连接；未启用 → None。

    判据与 ``chat.dsh_backend.dsh_settings_if_enabled`` 同源（只有那一份实现）。
    D124 起没有本地视觉兜底：调用方拿到 None 必须显式报错——用户亲自触发的入口
    抛 :func:`not_connected_error`，后台的主动识屏跳过并留痕。
    """
    try:
        from .chat.dsh_backend import dsh_settings_if_enabled
    except ModuleNotFoundError:
        return None  # 无 Chat 变体：没有 DSH 后端可用
    return dsh_settings_if_enabled(settings)


def not_connected_message() -> str:
    """「还没连接 DSH」这句话（红线 7）：视觉各入口共用，措辞只有一份。"""
    try:
        from .chat.dsh_backend import DSH_NOT_ENABLED_MESSAGE
    except ModuleNotFoundError:
        return "还没连接 DSH：这个版本没有 DSH 后端"
    return DSH_NOT_ENABLED_MESSAGE


def not_connected_error() -> VisionError:
    """「还没连接 DSH」的显式错误：截图问答等「调用即报错」的入口用它。"""
    return VisionError(not_connected_message())


def _dsh_with_entry(dsh: Any, entry: str) -> Any:
    from dataclasses import replace

    return replace(dsh, entry=entry)


def post_messages_via_dsh(messages: list[dict[str, Any]], dsh: Any, entry: str) -> str:
    """整条 messages 交给 DSH 会话（图片走附件协议）：返回纯文本回复。

    错误显式转成 :class:`VisionError`（红线 7）——调用方原样展示给用户。
    """
    from .chat.dsh_backend import DshBackendError, DshProvider

    provider = DshProvider(_dsh_with_entry(dsh, entry))
    parts: list[str] = []
    try:
        for item in provider.stream(messages, None, threading.Event()):
            if isinstance(item, str):
                parts.append(item)
    except DshBackendError as exc:
        raise VisionError(f'DSH 视觉请求失败：{exc}') from exc
    text = ''.join(parts).strip()
    if not text:
        raise VisionError('DSH 视觉模型没说话（空回复）')
    return text


def ask_via_dsh(jpeg_bytes: bytes, *, user_text: str, dsh: Any, entry: str = 'pet-shot') -> str:
    """单轮视觉问答走 DSH：选图/截图 bytes + 文本 → DSH 会话回复。"""
    b64 = base64.b64encode(bytes(jpeg_bytes)).decode('ascii')
    messages = [{'role': 'user', 'content': [
        {'type': 'text', 'text': user_text},
        {'type': 'image_url', 'image_url': {'url': f'data:image/jpeg;base64,{b64}'}},
    ]}]
    return post_messages_via_dsh(messages, dsh, entry)


def ask_about_screen_via_dsh(
    image: bytes, app_info: str, dsh: Any, *, pet_name: str = '',
    memory_context: str = '', entry: str = 'pet-screen',
) -> str:
    """「看看屏幕」：截屏 + 默认话术 → DSH 视觉会话（``pet-screen`` 入口）。"""
    return ask_via_dsh(
        bytes(image),
        user_text=build_look_user_text(app_info, memory_context, pet_name),
        dsh=dsh,
        entry=entry,
    )
