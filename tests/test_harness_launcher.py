# -*- coding: utf-8 -*-
"""DSH 服务探活与桌面端进程检测（``pet/harness_launcher.py``，纯只读）。

D123（2026-12-05）：本模块原为「一键启动 dsh web」的启动器测试（找命令 /
拉起 / 就绪等待 / 归属收口）。启动链已随 D51/D78/D95 的口径收窄而失去全部
产品入口并整体删除，这里只剩两件仍在服役的事：

- ``is_running``：agent 联动每轮探活（D82 有界短窗）；
- ``desktop_processes`` / ``desktop_process_running``：联动端口探测全 miss
  时的桌面端进程旁路（D58，只读）。
"""
from __future__ import annotations

import socket

from pet.harness_launcher import is_running


def test_harness_port_probe():
    server = socket.socket()
    server.bind(("127.0.0.1", 0))
    server.listen(1)
    port = server.getsockname()[1]
    try:
        assert is_running(port) is True
    finally:
        server.close()
    assert is_running(port) is False

def test_closed_port_probe_is_bounded():
    """D82：关着的端口探测必须走有界短窗，不能吃满旧实现的 500ms 超时。

    背景：本机 Windows 回环对没人听的端口不回 RST 而是丢包，旧实现
    ``create_connection(timeout=0.5)`` 每次白等 500ms；联动探活一次探 4 个
    候选 = 2.0s，正好撞上监视器 worker 停止的 join 截止（``_STOP_JOIN_TIMEOUT_S``），
    全量跑稳定复现「worker 退出超时」。这条锁住单次探测的预算量级。
    """
    import time

    from pet import harness_launcher as hl

    server = socket.socket()
    server.bind(("127.0.0.1", 0))
    port = server.getsockname()[1]
    server.close()  # 端口已关闭（大概率没人听；即便被抢也只影响判定不影响预算）
    started = time.monotonic()
    hl.is_running(port)
    elapsed = time.monotonic() - started
    assert elapsed < hl._KO_PROBE_TIMEOUT_S * 3, (
        f"单端口探测耗时 {elapsed:.3f}s，超出有界短窗预算"
    )

def test_desktop_process_detection_filters_by_image_name(monkeypatch):
    """D58 桌面端进程检测：只认映像名 ``DeepSeek Harness.exe`` 的进程（只读枚举）。

    ``desktop_processes`` = pid 枚举（`_enum_pids`，真系统调用）+ 映像名过滤
    （`_pid_image_path`）。测试把两个接缝都打掉，钉住过滤语义与只读性质；
    真系统调用不在此处验证（无进程也无妨，联动旁路只消费布尔结果）。
    """
    from pet import harness_launcher as hl

    monkeypatch.setattr(hl, "_enum_pids", lambda: [123, 456, 789])

    def fake_image(pid):
        # 用正斜杠全路径：Path.name 在 Linux 与 Windows 上都按 / 取基名，既保住
        # 「从完整路径取映像名」的覆盖，又不会被 Linux 把反斜杠当普通字符而假红。
        return {
            123: "C:/Users/me/AppData/Local/Programs/DeepSeek Harness/DeepSeek Harness.exe",
            456: "C:/Windows/System32/cmd.exe",
        }.get(pid)

    monkeypatch.setattr(hl, "_pid_image_path", fake_image)
    assert hl.desktop_processes() == [123], "只认映像名 DeepSeek Harness.exe 的进程"
    assert hl.desktop_process_running() is True

    monkeypatch.setattr(hl, "_enum_pids", lambda: [456])
    assert hl.desktop_processes() == [], "没有桌面端进程时空列表"
    assert hl.desktop_process_running() is False, "旁路判定必须随之返回 False"

    monkeypatch.setattr(hl, "_pid_image_path", lambda pid: None, raising=False)
    monkeypatch.setattr(hl, "_enum_pids", lambda: [123])
    assert hl.desktop_processes() == [], "映像路径读不到的进程不误判"

def test_desktop_process_detection_is_readonly_no_launch_path():
    """恢复面只有检测：不得残留任何把桌面端拉起/安装的路径（D41 删除态保持）。"""
    import inspect

    from pet import harness_launcher as hl

    src = inspect.getsource(hl)
    assert "_spawn_desktop" not in src, "桌面端拉起已随 D41 删除，不得回归"
    assert "Uninstall" not in src, "注册表探测已随 D41 删除，不得回归"
    assert "desktop_launch" not in src
