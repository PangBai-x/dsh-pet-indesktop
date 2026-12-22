# -*- coding: utf-8 -*-
"""fork R3 追加：全量套件启动器（``scripts/run_full_suite.py``）的看门狗。

背景（2026-12-13）：一次全量在第 77 条用例原生崩溃之后 pytest 进程**冻住不退**，
``pytest.ini`` 里 900 秒的 faulthandler 看门狗没能让它退出，一条「跑完再回报」的
命令干等了 37 分钟。这里的用例用真实的子进程把当时的几种情形各演一遍：崩了不动、
一直不动、一直不结束、启动器自己先死。

时序纪律：阈值缩到亚秒级，断言只要求「在一个宽松的预算内发生」。
"""
from __future__ import annotations

import importlib.util
import os
import subprocess
import sys
import time
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parent.parent
SCRIPT = REPO / "scripts" / "run_full_suite.py"
IS_WIN = sys.platform == "win32"


def _load():
    spec = importlib.util.spec_from_file_location("run_full_suite_for_test", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def _alive(pid: int) -> bool:
    """进程还在不在（不看 PID 表，看进程对象有没有变成已结束）。"""
    if IS_WIN:
        import ctypes
        from ctypes import wintypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.OpenProcess.restype = wintypes.HANDLE
        handle = wintypes.HANDLE(kernel32.OpenProcess(0x00100000, False, pid))  # SYNCHRONIZE
        if not handle:
            return False
        try:
            return kernel32.WaitForSingleObject(handle, 0) != 0
        finally:
            kernel32.CloseHandle(handle)
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    return True


def _gone_within(pid: int, budget: float = 15.0) -> bool:
    deadline = time.monotonic() + budget
    while time.monotonic() < deadline:
        if not _alive(pid):
            return True
        time.sleep(0.1)
    return not _alive(pid)


def _wait_for_file(path: Path, budget: float = 15.0) -> str:
    deadline = time.monotonic() + budget
    while time.monotonic() < deadline:
        if path.exists() and path.read_text(encoding="utf-8").strip():
            return path.read_text(encoding="utf-8").strip()
        time.sleep(0.05)
    raise AssertionError(f"{path.name} 没有按时出现")


# ------------------------------------------------------------------ 透传与环境

def test_passes_the_exit_code_through(tmp_path):
    """pytest 自己的退出码原样上报（0–5 各有含义，看门狗不占用这些值）。"""
    suite = _load()
    code = suite.supervise(
        [sys.executable, "-u", "-c", "print('3 passed in 0.01s'); raise SystemExit(3)"],
        tmp_path / "out.log", crash_grace=5, stall=5, limit=60, poll=0.05)
    assert code == 3
    assert "3 passed in 0.01s" in (tmp_path / "out.log").read_text(encoding="utf-8")


def test_suite_env_matches_the_documented_command(monkeypatch):
    """清空本机代理变量、无界面、关闭 safe-delete 回收站改写：与全量命令一致。"""
    suite = _load()
    for name in ("http_proxy", "https_proxy", "all_proxy", "HTTP_PROXY"):
        monkeypatch.setenv(name, "http://127.0.0.1:9")
    monkeypatch.setenv("CODEBUDDY_SAFE_DELETE_ENABLED", "1")  # 沙箱注入值必须被覆盖

    env = suite.suite_env()

    assert not {"http_proxy", "https_proxy", "all_proxy"} & {key.lower() for key in env}
    assert env["QT_QPA_PLATFORM"] == "offscreen"
    assert env["CODEBUDDY_SAFE_DELETE_ENABLED"] == "0"


def test_default_command_is_the_documented_one(tmp_path, monkeypatch):
    """不带参数 = DEVELOPMENT.md §10 的全量标准命令；``--`` 之后原样交给 pytest。"""
    suite = _load()
    seen = {}

    def fake_supervise(argv, log, **kwargs):
        seen["argv"] = argv
        return 0

    monkeypatch.setattr(suite, "supervise", fake_supervise)
    log = str(tmp_path / "x.log")

    assert suite.main(["--log", log]) == 0
    assert seen["argv"] == [sys.executable, "-m", "pytest", "-q", "-o", "faulthandler_timeout=1800",
                            "--durations=20"]
    assert suite.main(["--log", log, "--", "tests/test_x.py", "-k", "foo"]) == 0
    assert seen["argv"][-3:] == ["tests/test_x.py", "-k", "foo"]


def test_reports_the_summary_line_even_with_a_durations_section(tmp_path):
    """标准命令带 --durations：汇总行后面还有一段耗时榜，报的得是汇总行。"""
    suite = _load()
    events = []
    code = suite.supervise(
        [sys.executable, "-u", "-c",
         "print('collected 9 items')\nprint('.........')\nprint('9 passed in 1.00s')\n"
         "print('=== slowest 20 durations ===')\nprint('0.50s call     tests/test_x.py::test_slow')"],
        tmp_path / "out.log", crash_grace=5, stall=5, limit=60, poll=0.05, on_event=events.append)
    assert code == 0
    assert "[pytest] 9 passed in 1.00s" in events


# ------------------------------------------------------------------ 看门狗出手

def test_ends_a_run_that_crashed_and_then_went_silent(tmp_path):
    """那晚的情形：致命错误的标记打出来了，进程却不再动——收尾，不留活着的进程。"""
    suite = _load()
    pid_file = tmp_path / "pid.txt"
    code = suite.supervise(
        [sys.executable, "-u", "-c",
         f"import os, time; open({str(pid_file)!r}, 'w').write(str(os.getpid()))\n"
         "print('Windows fatal exception: access violation')\n"
         "print('Fatal Python error: Aborted')\n"
         "time.sleep(300)"],
        tmp_path / "out.log", crash_grace=0.6, stall=30, limit=60, poll=0.05)

    assert code == suite.EXIT_CRASHED
    assert "Windows fatal exception" in (tmp_path / "out.log").read_text(encoding="utf-8")
    assert _gone_within(int(_wait_for_file(pid_file))), "被收尾的进程必须真的结束"


def test_a_fatal_mark_alone_does_not_end_a_run_that_keeps_moving(tmp_path):
    """标记出现后还在往前走（比如某条用例的输出里带这几个字）就不算崩——以进展为准。"""
    suite = _load()
    began = time.monotonic()
    code = suite.supervise(
        [sys.executable, "-u", "-c",
         "import time\n"
         "print('Fatal Python error: Aborted')\n"
         "for i in range(50): print('dot', i); time.sleep(0.05)\n"
         "print('done')"],
        tmp_path / "out.log", crash_grace=1.5, stall=5, limit=60, poll=0.05)

    assert code == 0
    assert time.monotonic() - began >= 2.0, "要跑完整个子进程，不是提前判死"


def test_ends_a_run_that_stopped_making_progress(tmp_path):
    """没有崩溃标记、只是不动了：超过 stall 秒收尾。"""
    suite = _load()
    began = time.monotonic()
    code = suite.supervise(
        [sys.executable, "-u", "-c", "import time; print('..'); time.sleep(300)"],
        tmp_path / "out.log", crash_grace=5, stall=0.6, limit=60, poll=0.05)

    assert code == suite.EXIT_STALLED
    assert time.monotonic() - began < 30


def test_ends_a_run_that_exceeds_the_total_limit(tmp_path):
    """一直在动但永远跑不完：超过总时长上限收尾。"""
    suite = _load()
    code = suite.supervise(
        [sys.executable, "-u", "-c",
         "import time\nwhile True: print('tick'); time.sleep(0.02)"],
        tmp_path / "out.log", crash_grace=5, stall=5, limit=0.8, poll=0.05)

    assert code == suite.EXIT_OVER_LIMIT


@pytest.mark.skipif(not IS_WIN, reason="整树结束走 Windows 的 taskkill /T")
def test_ending_a_run_takes_the_whole_process_tree(tmp_path, monkeypatch):
    """收尾要连孙进程一起：只结束直接子进程的话，孙进程会变孤儿继续跑。

    这里刻意关掉 Job（另一层保护）：Job 建不起来的时候，靠的正是整树结束本身。
    """
    suite = _load()
    monkeypatch.setattr(suite, "bind_job", lambda proc: None)
    pid_file = tmp_path / "grandchild.pid"
    own_pid_file = tmp_path / "child.pid"
    code = suite.supervise(
        [sys.executable, "-u", "-c",
         "import os, subprocess, sys, time\n"
         f"open({str(own_pid_file)!r}, 'w').write(str(os.getpid()))\n"
         "p = subprocess.Popen([sys.executable, '-c', 'import time; time.sleep(300)'])\n"
         f"open({str(pid_file)!r}, 'w').write(str(p.pid))\n"
         "print('started')\n"
         "time.sleep(300)"],
        tmp_path / "out.log", crash_grace=5, stall=1.0, limit=60, poll=0.05)

    grandchild = int(_wait_for_file(pid_file))
    try:
        assert code == suite.EXIT_STALLED
        assert _gone_within(grandchild), "孙进程也要结束"
    finally:                                    # 断言失败也不许留下睡眠进程
        for pid in (grandchild, int(_wait_for_file(own_pid_file))):
            if _alive(pid):
                subprocess.run(["taskkill", "/F", "/T", "/PID", str(pid)],
                               capture_output=True, timeout=30, check=False)


@pytest.mark.skipif(not IS_WIN, reason="Job Object 是 Windows 的")
def test_losing_the_runner_takes_the_suite_with_it(tmp_path):
    """启动器自己先被结束（agent 取消后台任务）：pytest 进程树随之结束，不留孤儿。"""
    pid_file = tmp_path / "suite.pid"
    child = (f"import os, time; open({str(pid_file)!r}, 'w').write(str(os.getpid())); "
             "time.sleep(300)")
    driver = (
        "import importlib.util, os, sys\n"
        f"spec = importlib.util.spec_from_file_location('suite', {str(SCRIPT)!r})\n"
        "module = importlib.util.module_from_spec(spec)\n"
        "spec.loader.exec_module(module)\n"
        "print(os.getpid(), flush=True)\n"
        "sys.exit(module.main(['--stall', '300', '--limit', '600', '--log', "
        f"{str(tmp_path / 'out.log')!r}], spawn=lambda extra: [sys.executable, '-c', "
        f"{child!r}] + extra))\n"
    )
    runner = subprocess.Popen([sys.executable, "-u", "-c", driver],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    suite_pid = None
    try:
        suite_pid = int(_wait_for_file(pid_file))
        runner_pid = int(runner.stdout.readline().strip())
        assert _alive(suite_pid)

        subprocess.run(["taskkill", "/F", "/PID", str(runner_pid)],
                       capture_output=True, timeout=30, check=False)

        assert _gone_within(suite_pid), "启动器没了，它带起来的进程树必须跟着结束"
    finally:
        if runner.poll() is None:
            runner.kill()
        runner.stdout.close()
        if suite_pid is not None and _alive(suite_pid):      # 断言失败也不许留下睡眠进程
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(suite_pid)],
                           capture_output=True, timeout=30, check=False)


@pytest.mark.skipif(not IS_WIN, reason="dbghelp 是 Windows 的")
def test_leaves_a_dump_of_the_frozen_processes_before_ending_them(tmp_path):
    """动手之前先留现场：小型转储（含全部线程的调用栈），下次再冻住有据可查。"""
    suite = _load()
    dumps = tmp_path / "dumps"
    code = suite.supervise(
        [sys.executable, "-u", "-c", "import os, time; print(os.getpid()); time.sleep(300)"],
        tmp_path / "out.log", crash_grace=5, stall=0.8, limit=60, poll=0.05, dump_dir=dumps)

    assert code == suite.EXIT_STALLED
    files = sorted(dumps.glob("*.dmp"))
    assert files, "至少给冻住的 python 进程留一份转储"
    assert all(path.stat().st_size > 1024 for path in files)
    assert all(path.read_bytes()[:4] == b"MDMP" for path in files), "要是能被调试器打开的转储格式"


def test_can_skip_the_dump(tmp_path):
    suite = _load()
    code = suite.supervise(
        [sys.executable, "-u", "-c", "import time; time.sleep(300)"],
        tmp_path / "out.log", crash_grace=5, stall=0.6, limit=60, poll=0.05, dump_dir=None)
    assert code == suite.EXIT_STALLED
    assert list(tmp_path.glob("*.dmp")) == []
