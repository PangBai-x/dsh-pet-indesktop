# -*- coding: utf-8 -*-
"""DeepSeek Harness 一键启动器测试。"""
from __future__ import annotations

import os
import socket
from pathlib import Path
from types import SimpleNamespace

from pet.harness_launcher import _find_launch_command, is_running


import pytest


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


def test_find_launch_command_resolves_web(monkeypatch):
    from pet import harness_launcher as hl

    monkeypatch.setattr(hl, "_which", lambda name: "dsh" if name == "dsh" else None)

    monkeypatch.setattr(hl, "_supports_no_open", lambda base: True)
    command = hl._find_launch_command()
    assert command == ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT), "--no-open"]

    monkeypatch.setattr(hl, "_supports_no_open", lambda base: False)
    command = hl._find_launch_command()
    assert command == ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT)]
    assert "--no-open" not in command


@pytest.mark.parametrize("package_installed", [True, False])
def test_find_launch_command_fallback_without_dsh(tmp_path, monkeypatch, package_installed):
    """无 dsh 命令时，按包是否存在选择 node + bin.js 或 npx。"""
    from pet import harness_launcher as hl

    root = tmp_path / "node_modules"
    bin_js = root / "@deepseek-ai" / "dsh" / "lib" / "bin.js"
    if package_installed:
        bin_js.parent.mkdir(parents=True)
        bin_js.write_text("// fixture", encoding="utf-8")
    node = str(tmp_path / "node.exe")
    # 可执行文件与包目录只取本用例输入，避免桌面增强 PATH 找到本机 DSH。
    monkeypatch.setattr(hl, "_which", {"node": node, "npx": "npx"}.get)
    monkeypatch.setattr(hl, "static_node_modules_roots", lambda: [])
    monkeypatch.setattr(hl, "global_node_modules_roots", lambda: [root])
    monkeypatch.setattr(hl, "_supports_no_open", lambda base: False)

    expected = [node, str(bin_js)] if package_installed else ["npx", "--yes", "@deepseek-ai/dsh"]
    assert hl._find_launch_command() == [
        *expected, "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT),
    ]


def test_supports_no_open_probes_help(monkeypatch, tmp_path):
    from pet import harness_launcher as hl

    hl._NO_OPEN_CACHE.clear()
    monkeypatch.setattr(hl, "_probe_cache_path", lambda: tmp_path / "nope.json")

    def fake_run(*args, **kwargs):
        return SimpleNamespace(returncode=0, stdout="--no-open  Do not open browser", stderr="")

    monkeypatch.setattr(hl.subprocess, "run", fake_run)
    assert hl._supports_no_open(["dsh"]) is True

    def fake_run_missing(*args, **kwargs):
        return SimpleNamespace(returncode=0, stdout="Usage: dsh web [options]", stderr="")

    monkeypatch.setattr(hl.subprocess, "run", fake_run_missing)
    hl._NO_OPEN_CACHE.clear()
    assert hl._supports_no_open(["dsh"]) is False


def test_supports_no_open_probe_failure_defaults_false(monkeypatch, tmp_path):
    from pet import harness_launcher as hl

    hl._NO_OPEN_CACHE.clear()
    monkeypatch.setattr(hl, "_probe_cache_path", lambda: tmp_path / "nope.json")

    def fake_run_fail(*args, **kwargs):
        raise TimeoutError("probe timeout")

    monkeypatch.setattr(hl.subprocess, "run", fake_run_fail)
    assert hl._supports_no_open(["dsh"]) is False


def test_supports_no_open_disk_cache(monkeypatch, tmp_path):
    """落盘缓存：版本匹配时直接用缓存零探测；版本变了才重新慢探测。"""
    import json as _json
    from pet import harness_launcher as hl

    cache_file = tmp_path / "cache.json"
    monkeypatch.setattr(hl, "_probe_cache_path", lambda: cache_file)
    monkeypatch.setattr(hl, "_dsh_version", lambda cmd: "0.1.1-rc.2")
    hl._NO_OPEN_CACHE.clear()

    def _explode(*args, **kwargs):
        raise AssertionError("缓存命中时不应再跑慢探测")

    # 缓存命中：probe 爆炸也不应被调用
    cache_file.write_text(_json.dumps(
        {"cmd": ["dsh"], "version": "0.1.1-rc.2", "no_open": True}), encoding="utf-8")
    monkeypatch.setattr(hl, "_probe_no_open", _explode)
    assert hl._supports_no_open(["dsh"]) is True

    # 版本变了：缓存失效，回落到慢探测
    monkeypatch.setattr(hl, "_dsh_version", lambda cmd: "0.1.2")
    hl._NO_OPEN_CACHE.clear()
    monkeypatch.setattr(hl, "_probe_no_open", lambda cmd: (False, True))
    assert hl._supports_no_open(["dsh"]) is False

    # 探测失败（probe_ok=False）不写缓存，避免把超时误判固化
    hl._NO_OPEN_CACHE.clear()
    monkeypatch.setattr(hl, "_probe_no_open", lambda cmd: (False, False))
    assert hl._supports_no_open(["dsh"]) is False
    # 缓存应保持第二段写入的 0.1.2 版本内容，未被失败探测覆盖
    assert _json.loads(cache_file.read_text(encoding="utf-8"))["version"] == "0.1.2"

    # 探测失败 + 版本不匹配的旧缓存 → 兜底沿用旧答案（开机超时不再误判）
    cache_file.write_text(_json.dumps(
        {"cmd": ["dsh"], "version": "9.9.9", "no_open": True}), encoding="utf-8")
    hl._NO_OPEN_CACHE.clear()
    assert hl._supports_no_open(["dsh"]) is True


def test_launch_harness_reuses_existing_instance_on_default_port(monkeypatch):
    """已有 dsh web 跑在项目默认端口（3001）时，直接复用打开，不再新起第二个实例。

    ``target="web"`` 显式给出：默认的 auto 已改为 service（只起服务、不开浏览器），
    本用例钉的是 web 目标「复用并打开」这条契约。
    """
    from pet import harness_launcher as hl

    opened = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))
    monkeypatch.setattr(
        hl, "is_running",
        lambda port=None: int(port or hl.DEFAULT_PORT) == hl.DEFAULT_PORT)

    def _no_spawn(command):  # 不应走到启动分支
        raise AssertionError("已有实例运行时不应再 spawn")

    monkeypatch.setattr(hl, "_spawn", _no_spawn)
    status, url = hl.launch_harness(target="web")
    assert status == "already"
    assert url == f"http://127.0.0.1:{hl.DEFAULT_PORT}"
    assert opened == [f"http://127.0.0.1:{hl.DEFAULT_PORT}"]
    assert hl.DEFAULT_PORT == 3001, "D78：项目默认端口 3001"


def test_launch_harness_ignores_foreign_3080_listener(monkeypatch):
    """D78：3080 有监听（典型 = DSH 桌面端/外部服务）不算「我们的实例」。

    不探测 3080、不复用、不开浏览器——否则会把「打开 DSH 界面」指到别人的服务上
    （实测桌面端占 3080 后桌宠 /pet/v1 吃 405）。
    """
    from pet import harness_launcher as hl

    opened: list[str] = []
    probed: list[int] = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))

    def _probe(port=None):
        probed.append(int(port or hl.DEFAULT_PORT))
        return int(port or hl.DEFAULT_PORT) == 3080  # 只有外部服务在 3080

    monkeypatch.setattr(hl, "is_running", _probe)
    monkeypatch.setattr(hl, "_find_launch_command", lambda port=None: None)
    status, url = hl.launch_harness(target="web")
    assert status == "not-found", "3080 的监听者不得被当成可复用的 dsh web"
    assert probed == [hl.DEFAULT_PORT], "只探测项目默认端口，不再探测 3080"
    assert opened == []
    assert url == f"http://127.0.0.1:{hl.DEFAULT_PORT}"


def test_launch_harness_prefers_configured_port(monkeypatch):
    """配置端口已有实例时优先复用它，不再探测 3080。"""
    from pet import harness_launcher as hl

    opened = []
    probed = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))

    def _probe(port=None):
        probed.append(int(port or hl.DEFAULT_PORT))
        return True  # 第一个候选（配置端口）即有监听

    monkeypatch.setattr(hl, "is_running", _probe)
    status, url = hl.launch_harness(port=38080, target="web")
    assert status == "already"
    assert probed == [38080]
    assert opened == ["http://127.0.0.1:38080"]


def test_launch_harness_no_browser_when_autostart(monkeypatch):
    """open_browser=False（随桌宠自启动）：只起服务，任何分支都不开浏览器。"""
    from pet import harness_launcher as hl

    opened = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))

    # 分支1：已有实例 → 直接返回，不开浏览器
    monkeypatch.setattr(hl, "is_running", lambda port=None: True)
    status, url = hl.launch_harness(open_browser=False)
    assert status == "already"
    assert opened == []

    # 分支2：新起（带 --no-open）→ 不起等待线程、不开浏览器
    monkeypatch.setattr(hl, "is_running", lambda port=None: False)
    monkeypatch.setattr(hl, "_spawn", lambda command: None)
    monkeypatch.setattr(
        hl, "_find_launch_command",
        lambda port=None: ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT), "--no-open"],
    )
    threads = []

    def fake_thread(target=None, daemon=None, **kwargs):
        threads.append(target)
        return SimpleNamespace(start=lambda: None)

    monkeypatch.setattr(hl.threading, "Thread", fake_thread)
    status, url = hl.launch_harness(open_browser=False)
    assert status == "started"
    assert opened == []
    assert threads == [], "open_browser=False 不应启动等待开浏览器的线程"



def test_launch_harness_browser_ownership(monkeypatch):
    from pet import harness_launcher as hl

    opened = []
    threads = []

    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))
    monkeypatch.setattr(hl, "is_running", lambda port=None: False)
    monkeypatch.setattr(hl, "_spawn", lambda command: None)

    def fake_thread(target=None, daemon=None, **kwargs):
        started = []

        def start():
            started.append((target, daemon))

        t = SimpleNamespace(start=start)
        threads.append((t, started))
        return t

    monkeypatch.setattr(hl.threading, "Thread", fake_thread)

    # 不带 --no-open：dsh 自己开浏览器，桌宠不重复打开
    monkeypatch.setattr(
        hl, "_find_launch_command",
        lambda port=None: ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT)],
    )
    status, url = hl.launch_harness(target="web")
    assert status == "started"
    assert opened == []
    assert threads == []

    # 带 --no-open：桌宠等待就绪后打开浏览器
    monkeypatch.setattr(
        hl, "_find_launch_command",
        lambda port=None: ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT), "--no-open"],
    )
    status, url = hl.launch_harness(target="web")
    assert status == "started"
    assert threads, "带 --no-open 时应启动等待线程"
    assert opened == []


def test_spawn_injects_augmented_path(monkeypatch):
    """子进程必须继承增强 PATH：macOS Finder 启动的 .app 原 PATH 极简，
    dsh/npx 的 shebang（/usr/bin/env node）依赖子进程环境找 node。"""
    import subprocess

    from pet import harness_launcher as hl

    captured = {}

    def fake_popen(command, **kwargs):
        captured["command"] = command
        captured["kwargs"] = kwargs
        return object()

    monkeypatch.setattr(hl.subprocess, "Popen", fake_popen)
    hl._spawn(["dsh", "web"])
    env = captured["kwargs"]["env"]
    assert env["PATH"] == hl._augmented_path()
    # 增强 PATH 是完整 PATH 的超集（前缀 + 原 PATH）
    original = hl._augmented_path()
    assert env["PATH"] == original


def test_node_runtime_augments_finder_path_with_homebrew(monkeypatch):
    """Issue #67：macOS Finder 的极简 PATH 仍能覆盖 Homebrew bin。"""
    if os.name == "nt":
        return
    from pet import node_runtime

    monkeypatch.setenv("PATH", "/usr/bin:/bin:/usr/sbin:/sbin")
    monkeypatch.setattr(
        node_runtime.Path,
        "is_dir",
        lambda path: str(path) == "/opt/homebrew/bin",
    )
    captured = {}

    def fake_which(name, path=None):
        captured["name"] = name
        captured["path"] = path
        return "/opt/homebrew/bin/node"

    monkeypatch.setattr(node_runtime.shutil, "which", fake_which)

    assert node_runtime.which("node") == "/opt/homebrew/bin/node"
    assert captured == {
        "name": "node",
        "path": "/opt/homebrew/bin:/usr/bin:/bin:/usr/sbin:/sbin",
    }


def test_npm_root_probe_skipped_when_npm_missing(monkeypatch):
    """PATH 上没有 npm 时不应执行 npm root -g（避免菜单点击卡 15 秒）。"""
    from pet import harness_launcher as hl

    calls = []

    def fake_run(*args, **kwargs):
        calls.append(args)
        raise FileNotFoundError("npm not found")

    monkeypatch.setattr(hl, "_which", lambda name: None)
    monkeypatch.setattr(hl.subprocess, "run", fake_run)
    roots = hl._npm_global_roots()
    assert calls == [], "npm 不存在时不应探测 npm root -g"
    assert any(r.name == "node_modules" for r in roots)  # 静态候选仍保留


def test_npm_root_probe_runs_when_npm_present(monkeypatch):
    from pet import harness_launcher as hl

    calls = []

    def fake_run(*args, **kwargs):
        calls.append(args)
        result = SimpleNamespace(returncode=0, stdout="/fake/global/node_modules\n")
        return result

    monkeypatch.setattr(hl, "_which", lambda name: "/fake/npm" if name == "npm" else None)
    monkeypatch.setattr(hl.subprocess, "run", fake_run)
    roots = hl._npm_global_roots()
    assert calls, "npm 存在时应执行 npm root -g"
    assert Path("/fake/global/node_modules") in roots


# ------------------------------------------------------------------ 启动目标（web / service）
def test_target_web_keeps_existing_web_command(monkeypatch):
    """① target=web：构造的启动命令与现状完全一致（web 路径行为零变化）。

    必须 ``open_browser=False``：命令带 ``--no-open`` 且要开浏览器时，产品会派生
    一个最长活 90 秒的「等就绪再开浏览器」线程，会逃出用例边界（本用例只验命令）。
    """
    from pet import harness_launcher as hl

    monkeypatch.setattr(hl, "_which", lambda name: "dsh" if name == "dsh" else None)
    monkeypatch.setattr(hl, "_supports_no_open", lambda base: True)
    monkeypatch.setattr(hl, "is_running", lambda port=None: False)
    spawned = []
    monkeypatch.setattr(hl, "_spawn", lambda command: spawned.append(command))

    status, url = hl.launch_harness(target="web", open_browser=False)
    assert status == "started"
    assert spawned == [["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT), "--no-open"]]
    assert url == f"http://127.0.0.1:{hl.DEFAULT_PORT}"


def test_auto_resolves_to_service_without_probing_desktop():
    """③ auto → service；2026-11-24 起 desktop 目标已删除，存量值回落 auto。

    语义：自启的本意是只拉起 dsh 服务，web 界面必须是显式选择。桌面端目标与
    其探测/拉起路径整体删除后，``resolve_launch_target("desktop")`` 必须像任何
    非法值一样回退 auto（= service），不留下任何桌面端分支。**但只读的桌面端
    进程检测在 D58 回归**（联动在线旁路用）——删除的只是拉起/注册表/启动目标面。
    """
    from pet import harness_launcher as hl

    assert not hasattr(hl, "DESKTOP_SUPPORTED"), "启动侧的平台常量保持删除态"
    assert not hasattr(hl, "_spawn_desktop"), "桌面端拉起路径保持删除态"
    assert hasattr(hl, "desktop_process_running"), (
        "D58：联动在线旁路需要只读的桌面端进程检测")
    assert hl.resolve_launch_target("auto") == "service"
    assert hl.resolve_launch_target("") == "service"
    assert hl.resolve_launch_target("  AUTO  ") == "service"
    assert hl.resolve_launch_target("bogus") == "service", "非法值回退 auto（= service）"
    assert hl.resolve_launch_target("service") == "service"
    assert hl.resolve_launch_target("web") == "web"
    assert hl.resolve_launch_target("desktop") == "service", "已删除的桌面端目标必须回落 service"


def test_desktop_process_detection_filters_by_image_name(monkeypatch):
    """D58 桌面端进程检测：只认映像名 ``DeepSeek Harness.exe`` 的进程（只读枚举）。

    ``desktop_processes`` = pid 枚举（`_enum_pids`，真系统调用）+ 映像名过滤
    （`_pid_image_path`）。测试把两个接缝都打掉，钉住过滤语义与只读性质；
    真系统调用不在此处验证（无进程也无妨，联动旁路只消费布尔结果）。
    """
    from pet import harness_launcher as hl

    monkeypatch.setattr(hl, "_enum_pids", lambda: [123, 456, 789])

    def fake_image(pid):
        return {
            123: r"C:\Users\me\AppData\Local\Programs\DeepSeek Harness\DeepSeek Harness.exe",
            456: r"C:\Windows\System32\cmd.exe",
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


def test_auto_launch_is_headless_service(monkeypatch):
    """③ auto 走 web 启动路径，但强制 headless：不开浏览器、不派生等待线程。

    ``open_browser`` 取默认 True——service 的定义就是「只起服务」，调用方传什么
    都改变不了这一点（自启路径靠这条保证不弹浏览器）。
    """
    from pet import harness_launcher as hl

    opened: list[str] = []
    threads: list = []
    spawned: list[list[str]] = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))
    monkeypatch.setattr(hl, "is_running", lambda port=None: False)
    monkeypatch.setattr(hl, "_spawn", lambda command: spawned.append(list(command)))
    monkeypatch.setattr(
        hl.threading, "Thread",
        lambda target=None, daemon=None, **kwargs: threads.append(target),
    )
    monkeypatch.setattr(
        hl, "_find_launch_command",
        lambda port=None: ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT), "--no-open"],
    )

    status, url = hl.launch_harness(target="auto")
    assert status == "started" and url == f"http://127.0.0.1:{hl.DEFAULT_PORT}"
    assert spawned and spawned[0][1] == "web", "auto 必须照常把 dsh web 服务拉起来"
    assert opened == [], "auto（service）不得打开浏览器"
    assert threads == [], "auto（service）不得派生「等就绪再开页面」线程"


def test_service_target_stays_headless_even_with_open_browser_true(monkeypatch):
    """显式 service 目标：即使调用方传 ``open_browser=True`` 也不开浏览器。

    与 web 目标的判别只在这一格：web + open_browser=True + --no-open 会派生
    等待线程（见 ``test_launch_harness_browser_ownership``），service 不会。
    """
    from pet import harness_launcher as hl

    opened: list[str] = []
    threads: list = []
    spawned: list[list[str]] = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))
    monkeypatch.setattr(hl, "is_running", lambda port=None: False)
    monkeypatch.setattr(hl, "_spawn", lambda command: spawned.append(list(command)))
    monkeypatch.setattr(
        hl.threading, "Thread",
        lambda target=None, daemon=None, **kwargs: threads.append(target),
    )
    monkeypatch.setattr(
        hl, "_find_launch_command",
        lambda port=None: ["dsh", "web", "--host", "127.0.0.1", "--port", str(hl.DEFAULT_PORT), "--no-open"],
    )

    status, url = hl.launch_harness(target="service", open_browser=True)
    assert status == "started"
    assert spawned, "service 必须照常起 dsh web 进程"
    assert opened == [] and threads == [], "service 目标必须强制 headless"


def test_service_target_does_not_open_browser_on_reused_instance(monkeypatch):
    """已有实例在线：service 报 already 但不开浏览器（web 目标这里会开）。"""
    from pet import harness_launcher as hl

    opened: list[str] = []
    monkeypatch.setattr(hl.webbrowser, "open", lambda url: opened.append(url))
    monkeypatch.setattr(hl, "is_running", lambda port=None: True)
    monkeypatch.setattr(
        hl, "_spawn", lambda command: (_ for _ in ()).throw(AssertionError("已有实例不得再拉起"))
    )

    status, url = hl.launch_harness(target="service", open_browser=True)
    assert status == "already" and url == f"http://127.0.0.1:{hl.DEFAULT_PORT}"
    assert opened == [], "service 复用已有实例时同样不得打开浏览器"


def test_self_launched_web_still_collected(monkeypatch):
    """对照：web 自拉起登记照旧被收口终止（原行为不破）。"""
    from pet import harness_launcher as hl

    killed = []
    def _fake_terminate(pid, proc=None):
        killed.append(pid)
        if proc is not None:
            proc.dead = True
        return True
    monkeypatch.setattr(hl, "_terminate_process_tree", _fake_terminate)
    monkeypatch.setattr(hl, "is_running_pid", lambda pid: True)
    monkeypatch.setattr(hl, "process_command_line", lambda pid: "node dsh web --port 38080")
    monkeypatch.setattr(hl, "_pid_image_path", lambda pid: "node.exe")

    class _FakeProc:
        pid = 424243
        dead = False
        def poll(self):
            # 存活直到被终止（收口链路：存活复核 → 终止 → poll 确认死亡）
            return 0 if self.dead else None

    with hl._OWNERSHIP_LOCK:
        hl._SELF_LAUNCHED_PIDS.clear()
        hl._LAUNCHED_CHILDREN.clear()
        hl._LAUNCHED_CHILDREN.append(_FakeProc())
        hl._record_self_launched(424243)
    try:
        terminated = hl.stop_self_launched_harness()
        assert 424243 in terminated, "web 自拉起登记必须照常收口"
    finally:
        with hl._OWNERSHIP_LOCK:
            hl._SELF_LAUNCHED_PIDS.clear()
            hl._LAUNCHED_CHILDREN.clear()
