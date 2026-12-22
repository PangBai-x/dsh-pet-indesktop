# -*- coding: utf-8 -*-
"""朗读清洗（``pet/chat_reply_voice.py``）每次调用的耗时对比：基线版本 vs 工作树。

4.4.72 起 ``clean_for_speech`` 多了两步——去掉括号里的动作（``strip_actions``）、
行内代码先摘出去剥完再放回。本脚本把 ``git show <基线>:pet/chat_reply_voice.py``
与工作树版各加载为一个模块，对同一组输入跑 ``timeit.repeat(split_sentences(text))``
（``split_sentences`` 内部先走 ``clean_for_speech``，是朗读器真实调用的入口），输出
每次调用的纳秒数（最小 / 中位）与差值。PR 报告里的性能数字由它产出。

用法（仓根目录；先用 .venv，禁裸 python）：
    python scripts/bench_speech_cleaning.py --baseline 43c0813
    python scripts/bench_speech_cleaning.py --baseline 43c0813 --repeat 7

``--baseline`` 是引入去括号之前的提交（4.4.71 = ``43c0813``）。只读：不写仓内文件，
基线版落盘在系统临时目录，跑完即删。
"""

from __future__ import annotations

import argparse
import importlib.util
import platform
import shutil
import statistics
import subprocess
import sys
import tempfile
import timeit
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TARGET = "pet/chat_reply_voice.py"

#: 用例 → (文本, 每轮调用次数)。前两条是真实句式（4.4.72 报告的现场样本），后四条压边界。
CASES: dict[str, tuple[str, int]] = {
    "A 典型回复·句中一处动作（39 字）": ("你、你说什么呢！看片就看片，谁要跟你生小小鲸啊……（尾巴卷起来夹住自己）", 20000),
    "B 典型回复·无括号（38 字）": ("你、你说什么呢！看片就看片，谁要跟你生小小鲸啊。", 20000),
    "C 长回复 600 字·5 处动作": ("她顿了顿（尾巴卷起来）才说，" * 20 + "（鼓腮帮子）好啦。", 2000),
    "D 病态·40 层嵌套括号": ("（" * 40 + "x" + "）" * 40, 20000),
    "E 病态·600 字不配对开括号": ("（" + "甲" * 599, 2000),
    "F 行内代码 20 段·都带括号": ("见 `a(b)` 这段代码。" * 20, 2000),
}


def _load(name: str, path: Path):
    spec = importlib.util.spec_from_file_location(name, path)
    assert spec is not None and spec.loader is not None, path
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


def _measure(module, text: str, number: int, repeat: int) -> tuple[float, float]:
    """每次调用的纳秒数：最小 / 中位（先空跑一次，排除首次加载与正则编译）。"""
    module.split_sentences(text)
    runs = timeit.repeat(lambda: module.split_sentences(text), number=number, repeat=repeat)
    return min(runs) / number * 1e9, statistics.median(runs) / number * 1e9


def main() -> int:
    parser = argparse.ArgumentParser(description="朗读清洗每次调用耗时：基线版 vs 工作树")
    parser.add_argument("--baseline", default="43c0813", help="引入去括号之前的提交（默认 43c0813 = 4.4.71）")
    parser.add_argument("--repeat", type=int, default=7, help="每条用例重复轮数（默认 7，取中位）")
    args = parser.parse_args()

    shown = subprocess.run(
        ["git", "-C", str(ROOT), "show", f"{args.baseline}:{TARGET}"],
        capture_output=True,
        check=True,
    ).stdout
    workdir = Path(tempfile.mkdtemp(prefix="bench-speech-"))
    try:
        baseline_path = workdir / "baseline_chat_reply_voice.py"
        baseline_path.write_bytes(shown)
        baseline = _load("bench_baseline_crv", baseline_path)
        current = _load("bench_current_crv", ROOT / TARGET)
    finally:
        shutil.rmtree(workdir, ignore_errors=True)

    print(f"环境: {platform.platform()} | Python {platform.python_version()} | 基线 {args.baseline} vs 工作树")
    print(f"{'用例':<30}{'基线 ns/次(min/中位)':>24}{'工作树 ns/次(min/中位)':>26}{'Δ 中位':>10}")
    for label, (text, number) in CASES.items():
        old = _measure(baseline, text, number, args.repeat)
        new = _measure(current, text, number, args.repeat)
        delta = (new[1] - old[1]) / old[1] * 100
        print(f"{label:<30}{old[0]:>11.0f}/{old[1]:<11.0f}{new[0]:>12.0f}/{new[1]:<12.0f}{delta:>+9.1f}%")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
