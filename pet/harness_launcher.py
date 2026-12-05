# -*- coding: utf-8 -*-
"""DSH 服务探活（**只读**）。

本模块只剩两件事，都是只读的：

1. :func:`is_running`：探测 ``127.0.0.1:port`` 有没有服务在听——agent 联动
   每轮探活用（D82 改为非阻塞 connect + 有界短窗）。
2. :func:`desktop_process_running` / :func:`desktop_processes`：DSH 桌面端进程
   是否在跑——联动端口探测全 miss 时的 online 旁路（D58）。

历史（为什么这里只剩这么点）：本模块曾是一键拉起 ``dsh web`` 的启动器——
找命令 / 拉起 / 就绪等待 / 按端口反查归属 / 停止 / 重启 / 自拉起收口，约
920 行。fork 的口径一路收窄：D51 删「随桌宠启动 dsh 服务」设置行、D78 托盘
改成「打开 DSH 界面」（只开浏览器、不拉本机服务）、D95 退役右键 harness 入口
（裁定原话：桌宠通常不跟 DSH 装在同一台机器上，本机拉起/重启 DSH 服务没有
意义）。D95 之后产品里已没有任何入口能走到启动链，D123（2026-12-05）把它
整体删除。dsh 服务由 ``scripts/start-whale.*`` / 任务计划拉起，桌宠只负责连。
"""
from __future__ import annotations

import errno
import logging
import os
import select
import socket
from pathlib import Path

# 3001 是本项目默认端口（D78，2026-12-01 用户裁定：3080→3001；与
# chat.models.DEFAULT_DSH_BASE_URL 一致）：上游 `dsh web` 原生默认 3080 常被
# DSH 桌面端/其他服务抢占（实测抢到后桌宠连接吃 405），项目默认端口另起炉灶。
# 如遇端口冲突/EACCES（Windows winnat/Hyper-V 动态保留段），用 DSH_PORT 覆盖。
DEFAULT_PORT = int(os.environ.get("DSH_PORT") or 3001)
# 单个端口探活的等待窗（D82）：非阻塞 connect + select 单轮，立得拒绝秒回，
# 本机回环丢包形态最多白等这么久。联动每轮要探 4 个候选，必须远小于监视器
# worker 停止时的 join 截止（_STOP_JOIN_TIMEOUT_S=2.0）。
_KO_PROBE_TIMEOUT_S = 0.1


def is_running(port: int = DEFAULT_PORT) -> bool:
    """探测 127.0.0.1:port 是否有服务监听。

    两步探测（D82 修复，2026-12-01）：本机 Windows 回环对**没人听**的端口不
    回 RST 而是丢包，``create_connection(timeout=0.5)`` 每次走满 500ms（栈内
    文档实测 509–512ms）。联动探活一次要探 4 个候选端口 ⇒ 单轮 ~2.0s，正好
    撞上监视器 worker 的 ``_STOP_JOIN_TIMEOUT_S=2.0``（D78 加 3001 第 4 个
    候选后稳定复现「worker 退出超时」）。这里用**非阻塞 connect + select**
    单轮等一个短窗：立得 RST（绝大多数平台/系统）瞬间给出结论，本机丢包形态
    也只白等 ``_KO_PROBE_TIMEOUT_S``（100ms），而不是 500ms。超时 = 还在
    握手中（本机丢包形态下没人听也是这个结果），与旧实现「超时即视为未监听」
    同口径；peek 到 POLLOUT 时用 connect_ex 复核（收到 RST 变成 ECONNREFUSED）。
    """
    port = int(port)
    probe = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    try:
        probe.setblocking(False)
        try:
            result = probe.connect_ex(("127.0.0.1", port))
        except OSError:
            return False  # 非预期形态：按"未监听"落
        if result == 0:
            return True
        # "仍在握手中"的平台差异：POSIX = EINPROGRESS；Windows 非阻塞 = WSAEWOULDBLOCK。
        pending = {errno.EINPROGRESS, errno.EALREADY, errno.EWOULDBLOCK}
        wsa_block = getattr(errno, "WSAEWOULDBLOCK", None)
        if wsa_block is not None:
            pending.add(wsa_block)
        if result not in pending:
            return False  # 立得拒绝（RST）：没人听，立刻收工
        # 握出结果才判：可写/异常列表任一命中 = 连接已完成或已拒绝。SO_ERROR
        # 是权威（0 = 连上；ECONNREFUSED 等 = 拒绝）。注意本机 Windows 对对端
        # 丢包的握手要等满预算，而连上则立刻可写；不能只看 getpeername——
        # Windows 在握手未完成时它也会返回目标地址（实测，不可用作判定）。
        _readable, writable, failed = select.select([], [probe], [probe], _KO_PROBE_TIMEOUT_S)
        if not writable and not failed:
            # 超时 = 仍在握手（本机回环丢包形态下没人听也是这个结果，与旧实现
            # create_connection 超时即判未监听同口径）。
            return False
        return probe.getsockopt(socket.SOL_SOCKET, socket.SO_ERROR) == 0
    finally:
        probe.close()


# ------------------------------------------------------------------ 桌面端进程检测（只读）
# D58（2026-11-29 用户裁定）：D41 的「桌面端出局」只限 **DSH 连接侧**（不作为
# 宿主、不装 pet-suite）；**agent 联动域恢复上游语义**——联动默认联动电脑版
# DSH，这里只提供**只读**的进程枚举给联动在线旁路用（agent_link._probe_online），
# 不含任何拉起/注册表逻辑。
_DESKTOP_EXE_NAME = "DeepSeek Harness.exe"


def _pid_image_path(pid: int) -> str | None:
    """进程可执行文件路径（第二重身份核验；读不到返回 None）。"""
    if pid <= 0:
        return None
    try:
        if os.name == "nt":
            import ctypes
            from ctypes import wintypes

            handle = ctypes.windll.kernel32.OpenProcess(0x1000, False, pid)
            if not handle:
                return None
            try:
                buf = ctypes.create_unicode_buffer(1024)
                size = wintypes.DWORD(1024)
                ok = ctypes.windll.kernel32.QueryFullProcessImageNameW(
                    handle, 0, buf, ctypes.byref(size)
                )
                return buf.value if ok else None
            finally:
                ctypes.windll.kernel32.CloseHandle(handle)
        return os.readlink(f"/proc/{int(pid)}/exe")
    except Exception:
        return None


def _enum_pids() -> list[int]:
    """系统进程 pid 列表（只读枚举；平台不支持/读不到返回 []）。"""
    if os.name != "nt":
        return []
    try:
        import ctypes
        from ctypes import wintypes

        arr = (wintypes.DWORD * 4096)()
        needed = wintypes.DWORD(0)
        if not ctypes.windll.psapi.EnumProcesses(
            ctypes.byref(arr), ctypes.sizeof(arr), ctypes.byref(needed),
        ):
            return []
        return [int(pid) for pid in arr[: needed.value // 4] if pid]
    except Exception:
        logging.debug("桌面端进程枚举失败", exc_info=True)
        return []


def desktop_processes() -> list[int]:
    """正在运行的 DSH 桌面端进程 pid 列表（只读；平台不支持/读不到返回 []）。"""
    pids: list[int] = []
    for pid in _enum_pids():
        image = _pid_image_path(pid)
        if image and Path(image).name.lower() == _DESKTOP_EXE_NAME.lower():
            pids.append(int(pid))
    return pids


def desktop_process_running() -> bool:
    """DSH 桌面端进程是否在跑（联动端口探测全 miss 时的 online 旁路判定）。"""
    return bool(desktop_processes())


def _wrap_cmd(command: list[str]) -> list[str]:
    """Windows 上 .cmd/.bat shim 必须经 cmd 启动（agent_link 装桥时启动 pnpm 用）。

    Popen 本身就是异步的，不需要 start /b 让 cmd 立即返回；相反
    start /b + DETACHED_PROCESS 的组合会让控制台窗口可见地弹出
    （实测复现：dsh 日志打进一个可见 cmd 窗口，用户关掉窗口即杀掉
    整棵进程树）。"""
    if os.name == "nt" and command[0].lower().endswith((".cmd", ".bat")):
        return ["cmd.exe", "/c", *command]
    return command
