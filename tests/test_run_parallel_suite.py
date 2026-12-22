# -*- coding: utf-8 -*-
"""R27 追加：本地并行全量执行器（``scripts/run_parallel_suite.py``）。

覆盖：收集结果切任务、崩溃对半拆分、已完成用例剔除、日志计数解析，
以及调度器对「崩溃 → 拆分重跑」与「断言失败不重试」的分路。真子进程的
端到端只在末尾一条（临时目录里的小用例，不加载桌宠 conftest，秒级）。
"""
from __future__ import annotations

import importlib.util
import subprocess
import sys
import time
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
SCRIPT = REPO / "scripts" / "run_parallel_suite.py"


def _load():
    spec = importlib.util.spec_from_file_location("run_parallel_suite_for_test", SCRIPT)
    module = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = module  # dataclass 解析 __module__ 需要已登记
    spec.loader.exec_module(module)
    return module


# ---------------------------------------------------------------- 纯函数

def test_chunk_units_covers_all_files_once_and_respects_target():
    mod = _load()
    units = [(f"tests/t{i}.py", 10) for i in range(10)]
    tasks = mod.chunk_units(units, 25)
    flat = [f for t in tasks for f in t]
    assert flat == [p for p, _ in units]  # 保序、不丢、不重
    assert all(sum(dict(units)[p] for p in t) <= 25 for t in tasks)
    assert len(tasks) >= 2


def test_chunk_units_merges_tiny_tail_into_previous():
    mod = _load()
    units = [("tests/a.py", 30), ("tests/b.py", 30), ("tests/c.py", 5)]
    tasks = mod.chunk_units(units, 35)
    assert tasks == [("tests/a.py",), ("tests/b.py", "tests/c.py")]


def test_split_task_splits_multiple_selectors_by_weight():
    mod = _load()
    task = ("tests/a.py", "tests/b.py", "tests/c.py")
    halves = mod.split_task(task, weights={"tests/a.py": 100, "tests/b.py": 10, "tests/c.py": 10})
    assert halves == (("tests/a.py",), ("tests/b.py", "tests/c.py"))


def test_split_task_expands_single_file_to_nodeids():
    mod = _load()
    halves = mod.split_task(
        ("tests/a.py",),
        node_collector=lambda f: [f"{f}::t1", f"{f}::t2", f"{f}::t3", f"{f}::t4"],
    )
    assert halves == (
        ("tests/a.py::t1", "tests/a.py::t2"),
        ("tests/a.py::t3", "tests/a.py::t4"),
    )


def test_split_task_returns_none_when_unsplittable():
    mod = _load()
    assert mod.split_task(("tests/a.py::only",), node_collector=None) is None
    assert mod.split_task(("tests/a.py",), node_collector=lambda f: [f"{f}::only"]) is None
    assert mod.split_task(("tests/a.py",), node_collector=lambda f: []) is None


def test_drop_completed_expands_files_and_removes_finished_cases():
    mod = _load()
    mapping = {
        "tests/a.py": ["tests/a.py::t1", "tests/a.py::t2"],
        "tests/b.py": ["tests/b.py::t1"],
    }
    remaining = mod.drop_completed(
        ("tests/a.py", "tests/b.py", "tests/c.py::t9"),
        {"tests/a.py::t1", "tests/b.py::t1"},
        lambda f: mapping.get(f, []),
    )
    # a 剩 t2；b 全完成被剔除；collector 收集不到的 c::t9 原样保留（交给后续决定）
    assert "tests/a.py::t2" in remaining
    assert "tests/b.py" not in remaining and "tests/b.py::t1" not in remaining
    assert "tests/c.py::t9" in remaining


def test_drop_completed_noop_without_completed_nodes():
    mod = _load()
    task = ("tests/a.py", "tests/b.py")
    assert mod.drop_completed(task, set(), lambda f: []) is task


def test_summarize_log_reads_summary_and_failed_nodeids():
    mod = _load()
    text = (
        "tests/a.py::test_ok PASSED [ 50%]\n"
        "tests/a.py::test_bad FAILED [100%]\n"
        "tests/b.py::test_skip SKIPPED [100%]\n"
        "=== 1 failed, 1 passed, 1 skipped in 1.23s ===\n"
    )
    got = mod.summarize_log(text)
    assert got["counts"]["passed"] == 1
    assert got["counts"]["failed"] == 1
    assert got["counts"]["skipped"] == 1
    assert got["failed"] == ["tests/a.py::test_bad"]
    assert "tests/a.py::test_ok" in got["completed_nodes"]


def test_summarize_log_falls_back_to_outcome_lines_for_crashed_run():
    mod = _load()
    text = (
        "tests/a.py::test_ok PASSED [ 33%]\n"
        "tests/a.py::test_crash\n"
        "Windows fatal exception: access violation\n"
    )
    got = mod.summarize_log(text)
    assert got["counts"]["passed"] == 1
    assert got["failed"] == []
    assert got["completed_nodes"] == ["tests/a.py::test_ok"]


def test_is_crash_distinguishes_failures_from_process_death():
    mod = _load()
    assert mod.is_crash(0, "10 passed in 1s") is False
    assert mod.is_crash(1, "1 failed in 1s") is False
    assert mod.is_crash(3, "") is True
    assert mod.is_crash(3221225477, "") is True  # 0xC0000005 access violation
    assert mod.is_crash(0, "Windows fatal exception: access violation") is True
    assert mod.is_crash(0, "Fatal Python error: Aborted") is True


def test_suite_env_drops_proxy_vars_and_keeps_offscreen(monkeypatch):
    mod = _load()
    monkeypatch.setenv("HTTP_PROXY", "http://127.0.0.1:9")
    monkeypatch.setenv("all_proxy", "socks5://127.0.0.1:9")
    monkeypatch.setenv("QT_QPA_PLATFORM", "windows")
    monkeypatch.setenv("CODEBUDDY_SAFE_DELETE_ENABLED", "1")  # 沙箱注入值必须被覆盖
    env = mod.suite_env()
    assert "HTTP_PROXY" not in env and "all_proxy" not in env
    assert env["QT_QPA_PLATFORM"] == "windows"  # 本机已设时保持不覆盖
    assert env["CODEBUDDY_SAFE_DELETE_ENABLED"] == "0"
    monkeypatch.delenv("QT_QPA_PLATFORM")
    assert mod.suite_env()["QT_QPA_PLATFORM"] == "offscreen"


# ---------------------------------------------------------------- 调度器（假 run_task）

def _run_with_fake(monkeypatch, mod, fake, units):
    import tempfile

    monkeypatch.setattr(mod, "run_task", fake)
    with tempfile.TemporaryDirectory() as d:
        return mod.run_parallel(
            units, jobs=2, target_weight=1, timeout=5.0, limit=60.0,
            faulthandler_timeout=30, isolate_appdata=False,
            base_env={}, log_dir=Path(d), on_event=None,
        )


def test_run_parallel_splits_crashed_task_and_isolates_culprit(monkeypatch):
    mod = _load()
    calls = []
    crash_node = "tests/a.py::test_crash"

    def fake(task, **kwargs):
        calls.append(task)
        if any(sel == "tests/a.py" or crash_node in sel for sel in task):
            return mod.TaskResult(
                ok=False, crashed=True, log_path="log",
                summary={"counts": {"passed": 0, "failed": 0, "skipped": 0,
                                    "errors": 0, "xfailed": 0, "xpassed": 0},
                         "failed": [], "completed_nodes": []},
            )
        return mod.TaskResult(
            ok=True, crashed=False, log_path="log",
            summary={"counts": {"passed": len(task), "failed": 0, "skipped": 0,
                                "errors": 0, "xfailed": 0, "xpassed": 0},
                     "failed": [], "completed_nodes": []},
        )

    node_map = {"tests/a.py": ["tests/a.py::test_ok", crash_node], "tests/b.py": ["tests/b.py::test_b"]}
    monkeypatch.setattr(mod, "nodeids_of_file", lambda f, env: node_map.get(f, []))
    res = _run_with_fake(monkeypatch, mod, fake, [("tests/a.py", 2), ("tests/b.py", 1)])
    # a 被拆到单用例、崩的那个重试一次后记崩溃；b 正常通过且只跑一次
    assert sum(1 for c in calls if "tests/b.py" in c) == 1
    assert sum(1 for c in calls if c == (crash_node,)) >= 2  # 含着重试
    assert res["totals"]["failed"] == 1
    assert res["crashed"] and res["crashed"][0][0] == (crash_node,)
    assert res["totals"]["passed"] >= 1  # b（及拆出的正常用例）计入
    assert res["tasks_split"] >= 1


def test_run_parallel_failures_are_not_retried(monkeypatch):
    mod = _load()
    calls = []

    def fake(task, **kwargs):
        calls.append(task)
        return mod.TaskResult(
            ok=False, crashed=False, log_path="log",
            summary={"counts": {"passed": 0, "failed": 1, "skipped": 0,
                                "errors": 0, "xfailed": 0, "xpassed": 0},
                     "failed": ["tests/a.py::test_bad"], "completed_nodes": []},
        )

    res = _run_with_fake(monkeypatch, mod, fake, [("tests/a.py", 1)])
    assert len(calls) == 1
    assert res["totals"]["failed"] == 1
    assert res["failed_nodes"] == ["tests/a.py::test_bad"]
    assert res["tasks_split"] == 0 and res["retries"] == 0
    assert not res["crashed"]


def test_run_parallel_does_not_double_count_completed_cases_after_crash(monkeypatch):
    """崩前已出结果的用例从剩余任务里剔除，不再重跑也不重复计数。"""
    mod = _load()
    calls = []

    def fake(task, **kwargs):
        calls.append(task)
        if task == ("tests/a.py",):
            return mod.TaskResult(
                ok=False, crashed=True, log_path="log",
                summary={"counts": {"passed": 1, "failed": 0, "skipped": 0,
                                    "errors": 0, "xfailed": 0, "xpassed": 0},
                         "failed": [],
                         "completed_nodes": ["tests/a.py::test_crash"]},
            )
        return mod.TaskResult(
            ok=True, crashed=False, log_path="log",
            summary={"counts": {"passed": 1, "failed": 0, "skipped": 0,
                                "errors": 0, "xfailed": 0, "xpassed": 0},
                     "failed": [], "completed_nodes": []},
        )

    monkeypatch.setattr(
        mod, "nodeids_of_file",
        lambda f, env: ["tests/a.py::test_ok", "tests/a.py::test_crash", "tests/a.py::test_ok2"],
    )
    res = _run_with_fake(monkeypatch, mod, fake, [("tests/a.py", 3)])
    # 剩余两个正常用例各自通过 + 崩前已通过的 1 条 = 3，不重复
    assert res["totals"]["passed"] == 3
    assert res["totals"]["failed"] == 0
    assert all("tests/a.py::test_crash" not in c for c in calls[1:])  # 不再重跑已完成用例


# ---------------------------------------------------------------- 真子进程端到端

def test_end_to_end_subset_passes(tmp_path):
    d = tmp_path / "mini"
    d.mkdir()
    (d / "test_one.py").write_text(
        "def test_a():\n    assert True\n\n\ndef test_b():\n    assert 1 + 1 == 2\n",
        encoding="utf-8",
    )
    (d / "test_two.py").write_text("def test_c():\n    assert 'x'.upper() == 'X'\n",
                                   encoding="utf-8")
    env = _load().suite_env()
    env["CODEBUDDY_SAFE_DELETE_ENABLED"] = "0"
    started = time.monotonic()
    out = subprocess.run(
        [sys.executable, str(SCRIPT), "--jobs", "2", "--chunk-weight", "1", str(d)],
        cwd=REPO, env=env, capture_output=True, text=True, timeout=120,
    )
    assert out.returncode == 0, out.stdout + out.stderr
    assert "3 passed" in out.stdout
    assert "0 failed" in out.stdout
    assert time.monotonic() - started < 60
