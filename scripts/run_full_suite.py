# -*- coding: utf-8 -*-
"""全量套件启动器（带看门狗）。

为什么要有它（2026-12-13 的一次全量）：Windows 上整套件单进程会偶发原生崩溃
（见 ``scripts/ci_shards.py`` 的说明），而那一次崩溃之后 pytest 进程**没有退出**，
日志停在 ``Windows fatal exception: access violation`` / ``Fatal Python error:
Aborted``；``pytest.ini`` 里 900 秒的 faulthandler 看门狗也没能让它退出。于是一条
「跑完再回报」的命令干等了 37 分钟，直到有人来看才发现。冻住的原因没有查实
（独立的小进程无论怎样崩都立刻退出），所以不赌「进程会自己退」，在进程之外兜底：

* **崩溃后不动**：输出里出现致命错误标记后 ``--crash-grace`` 秒（默认 60）内没有
  新进展 → 结束整棵进程树，退出码 96；
* **卡死**：连续 ``--stall`` 秒（默认 2400，比单条用例的 1800 秒看门狗宽）没有新
  进展 → 退出码 97；
* **跑不完**：总时长超过 ``--limit`` 秒（默认 2700）→ 退出码 98；
* **启动器先没了**（Ctrl+C，或 agent 取消后台任务）：pytest 进程树随之结束，不留
  孤儿（Windows：放进「句柄一关就整树退出」的 Job）。

动手之前先给还活着的子进程各留一份小型转储（Windows：dbghelp，含全部线程的调用栈，
落在日志旁边），下次再冻住就有现场可查；``--no-dump`` 关掉。0–5 是 pytest 自己的
退出码，原样透传，看门狗不占用。

    python scripts/run_full_suite.py                     # 全量（约 14 分钟）
    python scripts/run_full_suite.py -- tests/test_x.py  # 只跑一部分，同样受保护

默认跑的就是 DEVELOPMENT.md §10 写明的全量标准命令（``-q -o
faulthandler_timeout=1800 --durations=20``），并清空本机代理变量、设
``QT_QPA_PLATFORM=offscreen``。pytest 的输出写到 ``%TEMP%/dsh-pet-full-suite/`` 下的
日志文件，结束时把结果行和日志路径打出来。
"""
from __future__ import annotations

import argparse
import ctypes
import locale
import os
import re
import signal
import subprocess
import sys
import tempfile
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

#: faulthandler 两种抬头的开头：出现即视为进程出过致命错误（之后还算不算崩，看进展）。
CRASH_MARKS = ("Windows fatal exception", "Fatal Python error")
#: 看门狗自己的退出码（0–5 是 pytest 的，不占用）。
EXIT_CRASHED = 96
EXIT_STALLED = 97
EXIT_OVER_LIMIT = 98
EXIT_INTERRUPTED = 130
EXIT_TEXT = {
    EXIT_CRASHED: "崩溃后不再有进展",
    EXIT_STALLED: "连续无进展",
    EXIT_OVER_LIMIT: "超过总时长上限",
    EXIT_INTERRUPTED: "被中断",
}

_TAIL_BYTES = 64 * 1024
_PERCENT = re.compile(r"\[\s*(\d+)%\]")
_TICK_S = 30.0
_MAX_DUMPS = 16


# ------------------------------------------------------------------ 环境与命令

def suite_env() -> dict[str, str]:
    """与 pytest.ini / DEVELOPMENT.md 写明的全量命令同一个环境：清空本机代理变量、无界面。

    同时强制 ``CODEBUDDY_SAFE_DELETE_ENABLED=0``：WorkBuddy 沙箱的 safe-delete
    钩子会把测试清临时目录的大量删除改写成「移入回收站」（回收站堆积）；此开关
    只关闭删除改写，CI 等无钩子环境设了也无副作用。
    """
    env = {key: value for key, value in os.environ.items()
           if key.lower() not in ("http_proxy", "https_proxy", "all_proxy")}
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    env["CODEBUDDY_SAFE_DELETE_ENABLED"] = "0"
    return env


def default_command(extra: list[str]) -> list[str]:
    """不带参数就是 DEVELOPMENT.md §10 写明的全量标准命令；``extra`` 原样接在后面。"""
    return [sys.executable, "-m", "pytest", "-q", "-o", "faulthandler_timeout=1800", "--durations=20",
            *extra]


# ------------------------------------------------------------------ 进程树

def kill_tree(proc: subprocess.Popen) -> None:
    """结束子进程整棵树并等它消失。普通 kill 只结束直接子进程，孙进程会变孤儿。"""
    try:
        if sys.platform == "win32":
            subprocess.run(["taskkill", "/T", "/F", "/PID", str(proc.pid)],
                           capture_output=True, timeout=30, check=False)
        else:
            os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
    except (OSError, subprocess.SubprocessError):
        proc.kill()
    try:
        proc.wait(timeout=15)
    except subprocess.TimeoutExpired:
        pass


def bind_job(proc: subprocess.Popen):
    """Windows：把子进程树放进「本进程一结束就整树退出」的 Job；返回句柄，失败返回 None。

    启动器自己被结束（agent 取消后台任务）时，系统替它关掉这个句柄，pytest 进程树
    随之结束——不再留下没人管的 pytest。
    """
    if sys.platform != "win32":
        return None
    try:
        import ctypes.wintypes as wintypes

        class _BasicLimits(ctypes.Structure):
            _fields_ = [("per_process_time", ctypes.c_longlong), ("per_job_time", ctypes.c_longlong),
                        ("flags", wintypes.DWORD), ("min_ws", ctypes.c_size_t), ("max_ws", ctypes.c_size_t),
                        ("active_limit", wintypes.DWORD), ("affinity", ctypes.c_size_t),
                        ("priority", wintypes.DWORD), ("scheduling", wintypes.DWORD)]

        class _IoCounters(ctypes.Structure):
            _fields_ = [(name, ctypes.c_ulonglong) for name in
                        ("reads", "writes", "other", "read_bytes", "write_bytes", "other_bytes")]

        class _ExtendedLimits(ctypes.Structure):
            _fields_ = [("basic", _BasicLimits), ("io", _IoCounters), ("process_memory", ctypes.c_size_t),
                        ("job_memory", ctypes.c_size_t), ("peak_process", ctypes.c_size_t),
                        ("peak_job", ctypes.c_size_t)]

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CreateJobObjectW.restype = wintypes.HANDLE
        kernel32.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
        kernel32.SetInformationJobObject.restype = wintypes.BOOL
        kernel32.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p,
                                                     wintypes.DWORD]
        kernel32.AssignProcessToJobObject.restype = wintypes.BOOL
        kernel32.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
        kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

        job = kernel32.CreateJobObjectW(None, None)
        if not job:
            return None
        info = _ExtendedLimits()
        info.basic.flags = 0x2000          # JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
        ok = kernel32.SetInformationJobObject(
            job, 9, ctypes.byref(info), ctypes.sizeof(info))            # JobObjectExtendedLimitInformation
        if ok:
            ok = kernel32.AssignProcessToJobObject(job, wintypes.HANDLE(int(proc._handle)))
        if not ok:
            kernel32.CloseHandle(job)
            return None
        return job
    except Exception:  # noqa: BLE001 —— 兜底能力，建不起来就按没有 Job 跑
        return None


def close_job(job) -> None:
    if job is None:
        return
    try:
        import ctypes.wintypes as wintypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
        kernel32.CloseHandle(job)
    except Exception:  # noqa: BLE001
        pass


def descendants(root_pid: int) -> list[int]:
    """``root_pid`` 的全部后代进程（Windows：Toolhelp 快照按父 PID 连线）。"""
    if sys.platform != "win32":
        return []
    try:
        import ctypes.wintypes as wintypes

        class _Entry(ctypes.Structure):
            _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD),
                        ("heap", ctypes.c_size_t), ("module", wintypes.DWORD),
                        ("threads", wintypes.DWORD), ("parent", wintypes.DWORD),
                        ("priority", wintypes.LONG), ("flags", wintypes.DWORD),
                        ("exe", wintypes.WCHAR * 260)]

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
        kernel32.Process32FirstW.argtypes = [wintypes.HANDLE, ctypes.POINTER(_Entry)]
        kernel32.Process32NextW.argtypes = [wintypes.HANDLE, ctypes.POINTER(_Entry)]
        kernel32.CloseHandle.argtypes = [wintypes.HANDLE]

        snapshot = kernel32.CreateToolhelp32Snapshot(0x2, 0)            # TH32CS_SNAPPROCESS
        if not snapshot or snapshot in (-1, 0xFFFFFFFFFFFFFFFF):
            return []
        children: dict[int, list[int]] = {}
        try:
            entry = _Entry()
            entry.size = ctypes.sizeof(_Entry)
            more = kernel32.Process32FirstW(snapshot, ctypes.byref(entry))
            while more:
                children.setdefault(entry.parent, []).append(entry.pid)
                more = kernel32.Process32NextW(snapshot, ctypes.byref(entry))
        finally:
            kernel32.CloseHandle(snapshot)
        order, stack = [], [root_pid]
        while stack:
            for child in children.get(stack.pop(), []):
                order.append(child)
                stack.append(child)
        return order
    except Exception:  # noqa: BLE001 —— 取不到后代就不留转储，不耽误收尾
        return []


def dump_process(pid: int, target: Path) -> bool:
    """给一个还活着的进程留一份小型转储（线程栈 + 模块 + 线程信息）。"""
    import msvcrt

    try:
        import ctypes.wintypes as wintypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.OpenProcess.restype = wintypes.HANDLE
        kernel32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
        kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
        dbghelp = ctypes.WinDLL("dbghelp", use_last_error=True)
        dbghelp.MiniDumpWriteDump.restype = wintypes.BOOL
        dbghelp.MiniDumpWriteDump.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.HANDLE,
                                              wintypes.DWORD, ctypes.c_void_p, ctypes.c_void_p,
                                              ctypes.c_void_p]

        handle = kernel32.OpenProcess(0x0410, False, pid)              # QUERY_INFORMATION | VM_READ
        if not handle:
            return False
        try:
            with open(target, "wb") as sink:
                flags = 0x00000020 | 0x00001000                     # WithUnloadedModules | WithThreadInfo
                ok = dbghelp.MiniDumpWriteDump(handle, pid, wintypes.HANDLE(msvcrt.get_osfhandle(sink.fileno())),
                                                flags, None, None, None)
            if not ok:
                target.unlink(missing_ok=True)
            return bool(ok)
        finally:
            kernel32.CloseHandle(handle)
    except Exception:  # noqa: BLE001 —— 留不下转储不算失败，收尾照做
        return False


def dump_tree(proc: subprocess.Popen, folder: Path) -> list[Path]:
    """结束之前给子进程树留现场；返回写成的转储文件。"""
    if sys.platform != "win32":
        return []
    folder.mkdir(parents=True, exist_ok=True)
    written: list[Path] = []
    for pid in descendants(proc.pid)[:_MAX_DUMPS]:
        target = folder / f"frozen-{pid}.dmp"
        if dump_process(pid, target):
            written.append(target)
    return written


# ------------------------------------------------------------------ 看门狗

def _size(log: Path) -> int:
    try:
        return log.stat().st_size
    except OSError:
        return 0


def _tail(log: Path) -> str:
    """日志末尾一段（致命错误标记与进度百分比都在这里）。"""
    try:
        size = log.stat().st_size
        with open(log, "rb") as handle:
            handle.seek(max(0, size - _TAIL_BYTES))
            data = handle.read()
    except OSError:
        return ""
    return data.decode(locale.getpreferredencoding(False), "replace")


def _progress(log: Path) -> str:
    found = _PERCENT.findall(_tail(log))
    return f"{found[-1]}%" if found else "启动 / 收集中"


def _clock(seconds: float) -> str:
    seconds = max(0, int(seconds))
    return f"{seconds // 60}:{seconds % 60:02d}"


def _emit(on_event, message: str) -> None:
    """报一行进度。输出端坏掉（管道被关）也不能让看门狗失去对子进程的控制。"""
    if on_event is None:
        return
    try:
        on_event(message)
    except (OSError, ValueError):
        pass


def _last_lines(log: Path, count: int) -> list[str]:
    return [line[:200] for line in _tail(log).splitlines() if line.strip()][-count:]


def _put_down(proc, log: Path, code: int, dump_dir: Path | None, on_event) -> int:
    """看门狗出手：报原因 → 留现场 → 结束整棵树。"""
    _emit(on_event, f"[看门狗] {EXIT_TEXT[code]}（{_progress(log)}），日志末尾：")
    for line in _last_lines(log, 12):
        _emit(on_event, "    " + line)
    if dump_dir is not None:
        for path in dump_tree(proc, dump_dir):
            _emit(on_event, f"[看门狗] 已留转储 {path}")
    kill_tree(proc)
    return code


def _watch(proc, log: Path, *, crash_grace: float, stall: float, limit: float, poll: float,
           began: float, dump_dir: Path | None, on_event) -> int:
    last_grew = last_tick = began
    size = _size(log)
    crashed_at = None
    while proc.poll() is None:
        try:
            proc.wait(timeout=poll)        # 子进程一结束就醒来，不多等一个轮询周期
        except subprocess.TimeoutExpired:
            pass
        now = time.monotonic()
        current = _size(log)
        if current != size:
            size, last_grew = current, now
        if crashed_at is None and any(mark in _tail(log) for mark in CRASH_MARKS):
            crashed_at = now
            _emit(on_event, f"[看门狗] 输出里出现致命错误标记——等它自己退出，"
                            f"没有新进展超过 {crash_grace:0.0f} 秒就收尾")
        idle = now - last_grew
        # 判据是「进展」（日志在长）：标记之后还在往前走的（比如某条用例的输出里
        # 带这几个字）不算崩；顺序上崩溃优先，其次卡死，最后总时长。
        if crashed_at is not None and idle > crash_grace:
            return _put_down(proc, log, EXIT_CRASHED, dump_dir, on_event)
        if idle > stall:
            return _put_down(proc, log, EXIT_STALLED, dump_dir, on_event)
        if now - began > limit:
            return _put_down(proc, log, EXIT_OVER_LIMIT, dump_dir, on_event)
        if now - last_tick >= _TICK_S:
            _emit(on_event, f"[进度] {_progress(log)} · 已用 {_clock(now - began)} · "
                            f"无进展 {_clock(idle)}")
            last_tick = now
    lines = _last_lines(log, 400)
    summary = next((line for line in reversed(lines) if " in " in line and "durations" not in line
                    and any(word in line for word in ("passed", "failed", "error", "no tests ran",
                                                       "interrupted"))), None)
    _emit(on_event, f"[pytest] {summary or (lines[-1] if lines else '(没有输出)')}")
    return proc.returncode


def supervise(argv, log: Path, *, crash_grace: float, stall: float, limit: float,
              poll: float = 2.0, cwd=None, env=None, dump_dir: Path | None = None,
              on_event=None) -> int:
    """把 ``argv`` 带到结束（或看门狗出手）；返回应当上报的退出码。"""
    log = Path(log)
    log.parent.mkdir(parents=True, exist_ok=True)
    began = time.monotonic()
    with open(log, "wb") as sink:
        proc = subprocess.Popen(list(argv), cwd=str(cwd or REPO), env=env or suite_env(),
                                stdout=sink, stderr=subprocess.STDOUT,
                                start_new_session=(os.name == "posix"))
        job = bind_job(proc)
        try:
            code = _watch(proc, log, crash_grace=crash_grace, stall=stall, limit=limit, poll=poll,
                          began=began, dump_dir=dump_dir, on_event=on_event)
        except KeyboardInterrupt:
            _emit(on_event, f"[看门狗] {EXIT_TEXT[EXIT_INTERRUPTED]}：结束 pytest 进程树")
            kill_tree(proc)
            code = EXIT_INTERRUPTED
        finally:
            close_job(job)
    meaning = EXIT_TEXT.get(code, "pytest 自己的退出码")
    _emit(on_event, f"[看门狗] 结束：退出码 {code}（{meaning}），用时 {_clock(time.monotonic() - began)}，"
                    f"看门狗自身 CPU {time.process_time():.2f}s，日志 {log}")
    return code


# ------------------------------------------------------------------ 入口

def _say(message: str) -> None:
    print(message, flush=True)


def main(argv=None, *, spawn=None) -> int:
    parser = argparse.ArgumentParser(description="带看门狗的全量套件启动器")
    parser.add_argument("--crash-grace", type=float, default=60.0,
                        help="输出里出现致命错误标记后，没有新进展多少秒就收尾（默认 60）")
    parser.add_argument("--stall", type=float, default=2400.0,
                        help="连续没有新进展多少秒就收尾（默认 2400，比单条用例的 1800 秒看门狗宽）")
    parser.add_argument("--limit", type=float, default=2700.0, help="总时长上限秒数（默认 2700）")
    parser.add_argument("--log", type=Path, default=None, help="pytest 输出的日志文件")
    parser.add_argument("--no-dump", action="store_true", help="收尾前不留转储")
    parser.add_argument("pytest_args", nargs=argparse.REMAINDER, help="-- 之后原样交给 pytest")
    args = parser.parse_args(argv)

    extra = list(args.pytest_args)
    if extra[:1] == ["--"]:
        extra = extra[1:]
    log = args.log or Path(tempfile.gettempdir()) / "dsh-pet-full-suite" / \
        time.strftime("pytest-%Y%m%d-%H%M%S.log")
    command = (spawn or default_command)(extra)
    return supervise(command, log, crash_grace=args.crash_grace, stall=args.stall, limit=args.limit,
                     dump_dir=None if args.no_dump else log.parent, on_event=_say)


if __name__ == "__main__":
    sys.exit(main())
