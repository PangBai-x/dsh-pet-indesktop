# -*- coding: utf-8 -*-
"""本地并行全量套件执行器（缩短全量墙钟时间，不改任何用例）。

为什么存在：全量 7200+ 用例单进程约 13 分钟，逐用例耗时中位数不到 0.1s——
瓶颈是「海量用例 × 逐条固定开销」，不是少数慢用例，天然适合按测试文件并行。
实测 16 逻辑核本机 8 并发可把墙钟压到 2 分钟量级；单进程仍经
``scripts/run_full_suite.py``（带看门狗）跑，CI 仍用 ``scripts/ci_shards.py``
四分片顺序跑，本脚本只做**本地提速入口**，不改变用例集合与 CI 工作流。

Windows 上整套件单进程在收集序中后段有已知原生崩溃点（access violation，
见 ``ci_shards.py`` 的说明）——本执行器不假设不崩：任务崩了就把该任务按
文件/用例对半拆开、在新进程里重跑，拆到单文件/单用例后仍崩才如实报「崩溃」
（和普通测试失败分开记账），失败用例照常红，绝不掩盖失败。

隔离：每个任务进程给一份独立的 ``APPDATA`` 临时目录（``--no-isolate-appdata``
可关），避免多个任务并发读写开发机上的真实 ``dsh-pet-standalone/config.json``。
环境与 ``run_full_suite.py`` 同口径：清空本机代理变量、默认
``QT_QPA_PLATFORM=offscreen``。

用法（在 vendor/dsh-pet-indesktop 下）::

    python scripts/run_parallel_suite.py                    # 全量，默认并发数
    python scripts/run_parallel_suite.py --jobs 4           # 指定并发
    python scripts/run_parallel_suite.py tests/test_x.py    # 只跑部分文件

在带 safe-delete 钩子的沙箱（如 CodeBuddy）里跑：脚本已对子进程强制
``CODEBUDDY_SAFE_DELETE_ENABLED=0``，无需手加前缀（同全量标准跑法）。
"""
from __future__ import annotations

import argparse
import os
import queue
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass, field
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent

#: 单任务默认目标用例数（按收集数加权）：太小则 pytest 进程启动次数多，
#: 太大则任务粒度粗、慢任务拖尾。实测 300–400 在 16 核上兼顾启动开销与均衡。
DEFAULT_CHUNK_WEIGHT = 350
#: 默认并发上限（16 逻辑核机器上实测 8 并发最优，再高收益饱和）。
DEFAULT_JOBS_CAP = 8
#: 同一（不可再拆的）选择器在新进程里最多重跑次数（只针对进程崩溃，不重试断言失败）。
MAX_CRASH_RETRIES = 1

CRASH_MARKS = ("Windows fatal exception", "Fatal Python error")

# -v 输出行：``tests/test_x.py::test_y PASSED [ 12%]`` / ``SKIPPED`` / ``FAILED`` / ``ERROR``
_OUTCOME_RE = re.compile(
    r"^(\S+?::.+?)\s+(PASSED|FAILED|SKIPPED|ERROR|XFAIL|XPASS)\b", re.MULTILINE,
)
# 汇总行：``12 passed, 1 skipped in 3.21s``
_SUMMARY_RE = re.compile(r"(\d+) (passed|failed|skipped|errors?|xfailed|xpassed)\b", re.IGNORECASE)


def default_jobs() -> int:
    cpu = os.cpu_count() or 2
    return max(2, min(DEFAULT_JOBS_CAP, cpu))


def suite_env() -> dict[str, str]:
    """与 run_full_suite.py 同口径：清空本机代理变量、无界面。

    同时强制 ``CODEBUDDY_SAFE_DELETE_ENABLED=0``：WorkBuddy 沙箱的 safe-delete
    钩子会把各 worker 清理 pytest 临时目录的删除改写成「移入回收站」（回收站
    堆积）；此开关只关闭删除改写，CI 等无钩子环境设了也无副作用。
    """
    env = {k: v for k, v in os.environ.items()
           if k.lower() not in ("http_proxy", "https_proxy", "all_proxy")}
    env.setdefault("QT_QPA_PLATFORM", "offscreen")
    env["CODEBUDDY_SAFE_DELETE_ENABLED"] = "0"
    return env


def is_crash(returncode: int, output: str) -> bool:
    """非 0/1 退出码或出现原生致命错误标记，一律当「进程崩了」处理。

    pytest 的 0=全过、1=有测试失败；2/3/4/5 与 Windows 的 0xC0000005
    （3221225477）都表示进程/收集层出问题，不是断言失败。
    """
    if returncode not in (0, 1):
        return True
    return any(mark in output for mark in CRASH_MARKS)


# ------------------------------------------------------------------ 收集与切分

def _resolve_collected_path(raw: str, selectors: list[str]) -> str:
    """把 pytest 输出的 nodeid 路径（相对其 rootdir）还原成可用的选择器路径。

    仓库内选择器（默认 ``tests/``）输出本就是仓库相对路径，原样保留；仓库外
    的临时目录/文件，pytest 的 rootdir 是那个目录、输出只有文件名，此时按
    选择器基准目录展开成绝对路径，保证任务子进程在仓库 cwd 下也能找到文件。
    """
    path = Path(raw)
    if path.is_absolute():
        return raw
    if (REPO / path).exists():
        return raw
    for selector in selectors:
        sp = Path(selector)
        if not sp.is_absolute():
            sp = (REPO / sp).resolve() if (REPO / sp).exists() else sp.resolve()
        base = sp if sp.is_dir() else sp.parent
        candidate = base / path
        if candidate.exists():
            return str(candidate)
    return raw


def collect_units(selectors: list[str], env: dict[str, str]) -> list[tuple[str, int]]:
    """收集选择器命中的测试文件及各自用例数（保持收集序）。"""
    out = subprocess.run(
        [sys.executable, "-m", "pytest", "--collect-only", "-q",
         "-p", "no:cacheprovider", *selectors],
        cwd=REPO, env=env, capture_output=True, text=True,
    )
    if out.returncode != 0:
        raise SystemExit(f"收集失败（exit {out.returncode}）：\n"
                         f"{(out.stdout + out.stderr)[-2000:]}")
    counts: dict[str, int] = {}
    for line in out.stdout.splitlines():
        line = line.strip()
        if "::" not in line:
            continue
        path = _resolve_collected_path(line.split("::", 1)[0], selectors)
        counts[path] = counts.get(path, 0) + 1
    if not counts:
        raise SystemExit("收集到 0 条用例——pytest 或选择器出了问题")
    return list(counts.items())


def chunk_units(units: list[tuple[str, int]], target_weight: int) -> list[tuple[str, ...]]:
    """按收集序把文件切成若干任务，每个任务累计用例数约 ``target_weight``。

    末尾不足半个目标块时并进上一块；不会丢文件、不会重复。
    """
    target_weight = max(1, int(target_weight))
    tasks: list[list[str]] = []
    current: list[str] = []
    weight = 0
    for path, count in units:
        if current and weight + count > target_weight:
            tasks.append(current)
            current, weight = [], 0
        current.append(path)
        weight += max(1, count)
    if current:
        if tasks and weight < target_weight // 2:
            tasks[-1].extend(current)
        else:
            tasks.append(current)
    return [tuple(t) for t in tasks]


def _split_halves_by_weight(items: list[str], weights: dict[str, int]) -> tuple[list[str], list[str]]:
    total = sum(weights.get(x, 1) for x in items)
    acc = 0
    for i, x in enumerate(items[:-1]):
        acc += weights.get(x, 1)
        if acc * 2 >= total:
            return items[:i + 1], items[i + 1:]
    return items[:1], items[1:]


def nodeids_of_file(selector: str, env: dict[str, str]) -> list[str]:
    """展开单个文件的 nodeid 列表（收集失败返回空表）。

    仓库外的文件（例如 pytest ``tmp_path`` 里的临时用例）不能直接以绝对路径
    交给 pytest：pytest 9 对 rootdir 之外的文件参数会把 nodeid 打印成
    ``::test_x``（丢掉路径），所以改在文件所在目录下按文件名收集，再把
    相对的 nodeid 路径还原成绝对路径。
    """
    path = Path(selector)
    cwd = REPO
    arg = selector
    if path.is_absolute():
        try:
            path.resolve().relative_to(REPO.resolve())
        except ValueError:
            cwd = path.parent
            arg = path.name
    out = subprocess.run(
        [sys.executable, "-m", "pytest", "--collect-only", "-q",
         "-p", "no:cacheprovider", arg],
        cwd=cwd, env=env, capture_output=True, text=True,
    )
    if out.returncode != 0:
        return []
    ids = []
    for line in out.stdout.splitlines():
        line = line.strip()
        if "::" not in line:
            continue
        raw_path, rest = line.split("::", 1)
        if not raw_path:
            # 理论上不会走到：pytest 没给出可还原的路径，宁可不拆也不造坏选择器
            continue
        ids.append(f"{_resolve_collected_path(raw_path, [selector])}::{rest}")
    return ids


def drop_completed(
    task: tuple[str, ...],
    completed_nodes: set[str],
    node_collector,
) -> tuple[str, ...]:
    """从崩溃任务里剔除「崩溃前已有结果」的用例，返回剩余选择器。

    文件级选择器会被展开成 nodeid 列表再剔除，避免已跑完的文件整份重跑
    （既省时间，也不让计数重复）。全部跑完时返回空元组。
    """
    if not completed_nodes:
        return task
    remaining: list[str] = []
    for selector in task:
        if "::" in selector:
            if selector not in completed_nodes:
                remaining.append(selector)
            continue
        nodeids = node_collector(selector)
        if not nodeids:
            remaining.append(selector)  # 收集不到就保留原选择器，交给后续决定
            continue
        remaining.extend(n for n in nodeids if n not in completed_nodes)
    return tuple(remaining)


def split_task(
    task: tuple[str, ...],
    *,
    weights: dict[str, int] | None = None,
    node_collector=None,
) -> tuple[tuple[str, ...], tuple[str, ...]] | None:
    """把崩溃任务对半拆开；拆不动（单文件单用例 / 收集失败）返回 ``None``。

    * 多个选择器：按权重对半拆（权重缺省为 1）。
    * 单文件：展开其 nodeid 列表再对半拆（崩在文件中间也能定位到用例）。
    * 单用例 / 收集不到：返回 ``None``，由调用方决定重试或报崩溃。
    """
    if len(task) > 1:
        a, b = _split_halves_by_weight(list(task), weights or {})
        if not a or not b:
            return None
        return tuple(a), tuple(b)
    selector = task[0]
    if "::" in selector or node_collector is None:
        return None
    nodeids = node_collector(selector)
    if len(nodeids) <= 1:
        return None
    mid = len(nodeids) // 2
    return tuple(nodeids[:mid]), tuple(nodeids[mid:])


# ------------------------------------------------------------------ 日志解析

def summarize_log(text: str) -> dict:
    """从 pytest -v 日志提取通过/失败/跳过计数、失败与已完成 nodeid 列表。

    有汇总行（正常跑完）时计数以汇总行为准；崩溃日志没有汇总行，退回按
    ``-v`` 逐行结果统计——这样已经通过的用例不必在拆分重跑里重复计数。
    """
    counts = {"passed": 0, "failed": 0, "skipped": 0, "errors": 0,
              "xfailed": 0, "xpassed": 0}
    summary = None
    for line in reversed(text.splitlines()):
        if _SUMMARY_RE.search(line) and " in " in line:
            summary = line
            break
    outcomes = _OUTCOME_RE.findall(text)
    if summary is not None:
        for n, kind in _SUMMARY_RE.findall(summary):
            key = kind.lower()
            if key.startswith("error"):
                key = "errors"
            if key in counts:
                counts[key] += int(n)
    else:
        for _nodeid, outcome in outcomes:
            key = {"PASSED": "passed", "FAILED": "failed", "SKIPPED": "skipped",
                   "ERROR": "errors", "XFAIL": "xfailed", "XPASS": "xpassed"}.get(outcome)
            if key:
                counts[key] += 1
    failed = [nodeid for nodeid, outcome in outcomes if outcome in ("FAILED", "ERROR")]
    completed_nodes = sorted({nodeid for nodeid, _outcome in outcomes})
    return {"counts": counts, "failed": failed, "completed_nodes": completed_nodes}


# ------------------------------------------------------------------ 任务执行

@dataclass
class TaskResult:
    ok: bool
    summary: dict = field(default_factory=dict)
    crashed: bool = False
    log_path: str = ""


def _kill_tree(proc: subprocess.Popen) -> None:
    """结束任务进程树（Windows 用 taskkill /T；其他平台 terminate→kill）。"""
    if proc.poll() is not None:
        return
    try:
        if sys.platform == "win32":
            subprocess.call(["taskkill", "/F", "/T", "/PID", str(proc.pid)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()
    except Exception:
        pass


def run_task(
    task: tuple[str, ...],
    *,
    log_dir: Path,
    task_id: int,
    timeout: float,
    faulthandler_timeout: int,
    isolate_appdata: bool,
    appdata_root: Path | None,
    base_env: dict[str, str],
) -> TaskResult:
    """在一个全新 pytest 子进程里跑一个任务，返回结果（不重试、不拆分）。"""
    env = dict(base_env)
    if isolate_appdata and appdata_root is not None:
        # 每任务一个固定子目录（由 run_parallel 在整个套件跑完后统一清理，
        # 任务内不删——避免「子进程还没读完/退出就被清掉」这类竞态）。
        appdata_dir = appdata_root / f"task-{task_id:03d}"
        appdata_dir.mkdir(parents=True, exist_ok=True)
        env["APPDATA"] = str(appdata_dir)
    log_path = log_dir / f"task-{task_id:03d}.log"
    cmd = [sys.executable, "-m", "pytest", "-v", "-p", "no:cacheprovider",
           "-o", f"faulthandler_timeout={faulthandler_timeout}", "--tb=short", *task]
    with open(log_path, "w", encoding="utf-8", errors="replace") as fh:
        proc = subprocess.Popen(cmd, cwd=REPO, env=env, stdout=fh, stderr=subprocess.STDOUT)
        try:
            rc = proc.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            _kill_tree(proc)
            rc = -9
    text = log_path.read_text(encoding="utf-8", errors="replace")
    crashed = is_crash(rc, text)
    summary = summarize_log(text)
    if crashed:
        return TaskResult(ok=False, summary=summary, crashed=True, log_path=str(log_path))
    return TaskResult(ok=rc == 0, summary=summary, crashed=False, log_path=str(log_path))


# ------------------------------------------------------------------ 调度

def run_parallel(
    units: list[tuple[str, int]],
    *,
    jobs: int,
    target_weight: int,
    timeout: float,
    limit: float,
    faulthandler_timeout: int,
    isolate_appdata: bool,
    base_env: dict[str, str],
    log_dir: Path,
    appdata_root: Path | None = None,
    on_event=None,
) -> dict:
    """动态队列 + 崩溃对半拆分重跑；返回汇总（含崩溃任务）。"""
    weights = {path: count for path, count in units}
    id_lock = threading.Lock()
    next_id = [0]
    state_lock = threading.Lock()

    def new_task_id() -> int:
        with id_lock:
            next_id[0] += 1
            return next_id[0]

    def note(msg: str) -> None:
        if on_event is not None:
            on_event(msg)

    pending: queue.Queue = queue.Queue()
    for task in chunk_units(units, target_weight):
        pending.put((task, 0))

    totals = {"passed": 0, "failed": 0, "skipped": 0, "errors": 0,
              "xfailed": 0, "xpassed": 0}
    failed_nodes: list[str] = []
    crashed: list[tuple[tuple[str, ...], str]] = []
    stats = {"split": 0, "retries": 0}
    started = time.monotonic()
    aborted = threading.Event()

    def worker() -> None:
        while True:
            try:
                item = pending.get(timeout=0.2)
            except queue.Empty:
                if pending.unfinished_tasks == 0:
                    return
                continue
            task, attempts = item
            try:
                if aborted.is_set() or time.monotonic() - started > limit:
                    aborted.set()
                    continue
                res = run_task(
                    task, log_dir=log_dir, task_id=new_task_id(), timeout=timeout,
                    faulthandler_timeout=faulthandler_timeout,
                    isolate_appdata=isolate_appdata, appdata_root=appdata_root,
                    base_env=base_env,
                )
                if not res.crashed:
                    with state_lock:
                        for key, value in res.summary["counts"].items():
                            totals[key] += value
                        failed_nodes.extend(res.summary["failed"])
                    if not res.ok:
                        note(f"  失败：{' '.join(task)[:120]}（日志 {res.log_path}）")
                    continue
                # —— 进程崩溃/超时：记账已完成的用例，对半拆分剩余部分重跑 ——
                with state_lock:
                    for key, value in res.summary["counts"].items():
                        totals[key] += value
                    failed_nodes.extend(res.summary["failed"])
                completed = set(res.summary.get("completed_nodes", ()))
                remaining = drop_completed(
                    task, completed, lambda f: nodeids_of_file(f, base_env),
                )
                if not remaining:
                    # 任务内用例都已有结果、进程仍崩（如退出/teardown 阶段）
                    with state_lock:
                        crashed.append((task, res.log_path))
                        totals["failed"] += 1
                    note(f"  崩溃（用例已跑完仍崩）：{' '.join(task)[:120]}"
                         f"（日志 {res.log_path}）")
                    continue
                if remaining != task:
                    task = remaining
                    attempts = 0  # 已有进展：剩余部分重新获得重试预算
                halves = split_task(task, weights=weights,
                                    node_collector=lambda f: nodeids_of_file(f, base_env))
                if halves is not None:
                    with state_lock:
                        stats["split"] += 1
                    note(f"  崩溃拆分：{' '.join(task)[:100]} → 重跑两半")
                    pending.put((halves[0], 0))
                    pending.put((halves[1], 0))
                    continue
                if attempts < MAX_CRASH_RETRIES:
                    with state_lock:
                        stats["retries"] += 1
                    note(f"  崩溃重试：{' '.join(task)[:100]}")
                    pending.put((task, attempts + 1))
                    continue
                with state_lock:
                    crashed.append((task, res.log_path))
                    totals["failed"] += 1
                note(f"  崩溃（重试后仍崩）：{' '.join(task)[:120]}（日志 {res.log_path}）")
            finally:
                pending.task_done()

    threads = [threading.Thread(target=worker, name=f"suite-worker-{i}", daemon=True)
               for i in range(max(1, jobs))]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    return {
        "elapsed": time.monotonic() - started,
        "tasks_split": stats["split"],
        "retries": stats["retries"],
        "totals": totals,
        "failed_nodes": failed_nodes,
        "crashed": crashed,
        "aborted": aborted.is_set(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="本地并行全量套件执行器")
    parser.add_argument("--jobs", type=int, default=default_jobs(),
                        help=f"并发 pytest 进程数（默认 {default_jobs()}）")
    parser.add_argument("--chunk-weight", type=int, default=DEFAULT_CHUNK_WEIGHT,
                        help=f"每任务目标用例数（默认 {DEFAULT_CHUNK_WEIGHT}）")
    parser.add_argument("--timeout", type=float, default=1800.0,
                        help="单任务超时秒数（默认 1800）")
    parser.add_argument("--limit", type=float, default=2700.0,
                        help="总时长上限秒数（默认 2700）")
    parser.add_argument("--faulthandler-timeout", type=int, default=1800,
                        help="单条用例挂起看门狗秒数（默认 1800）")
    parser.add_argument("--no-isolate-appdata", action="store_true",
                        help="不隔离 APPDATA（默认每任务一份临时 APPDATA）")
    parser.add_argument("selectors", nargs="*", help="测试文件/目录（默认 tests/）")
    args = parser.parse_args(argv)

    selectors = args.selectors or ["tests/"]
    base_env = suite_env()
    print(f"[并行全量] 收集：{' '.join(selectors)}", flush=True)
    units = collect_units(selectors, base_env)
    total_tests = sum(n for _, n in units)
    print(f"[并行全量] {len(units)} 个文件 / {total_tests} 条用例；"
          f"并发 {args.jobs}，任务粒度 ≈{args.chunk_weight} 条", flush=True)

    log_dir = Path(tempfile.mkdtemp(prefix="dsh-pet-parallel-suite-"))
    isolate_appdata = not args.no_isolate_appdata
    appdata_root = (Path(tempfile.mkdtemp(prefix="dsh-pet-suite-appdata-"))
                    if isolate_appdata else None)
    t0 = time.monotonic()
    summary = run_parallel(
        units, jobs=max(1, args.jobs), target_weight=args.chunk_weight,
        timeout=args.timeout, limit=args.limit,
        faulthandler_timeout=args.faulthandler_timeout,
        isolate_appdata=isolate_appdata,
        base_env=base_env, log_dir=log_dir, appdata_root=appdata_root,
        on_event=lambda msg: print(msg, flush=True),
    )
    if appdata_root is not None:
        shutil.rmtree(appdata_root, ignore_errors=True)
    elapsed = time.monotonic() - t0
    totals = summary["totals"]
    print(f"\n[并行全量] 用时 {elapsed:.1f}s（{elapsed / 60:.1f} 分钟）；"
          f"{totals['passed']} passed, {totals['failed']} failed, "
          f"{totals['skipped']} skipped, {totals['errors']} errors"
          f"{'（已中止：超过总时长上限）' if summary['aborted'] else ''}", flush=True)
    if summary["tasks_split"] or summary["retries"]:
        print(f"[并行全量] 崩溃拆分 {summary['tasks_split']} 次、重试 {summary['retries']} 次",
              flush=True)
    if summary["failed_nodes"]:
        print("[并行全量] 失败用例：", flush=True)
        for nodeid in summary["failed_nodes"]:
            print(f"  - {nodeid}", flush=True)
    if summary["crashed"]:
        print("[并行全量] 崩溃且重试无效：", flush=True)
        for task, log_path in summary["crashed"]:
            print(f"  - {' '.join(task)[:160]}（日志 {log_path}）", flush=True)
    ok = (totals["failed"] == 0 and not summary["crashed"] and not summary["aborted"])
    if ok:
        shutil.rmtree(log_dir, ignore_errors=True)
    else:
        print(f"[并行全量] 日志目录：{log_dir}", flush=True)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
