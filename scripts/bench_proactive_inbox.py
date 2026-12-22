# -*- coding: utf-8 -*-
"""主动唤醒取件器（pet/proactive_inbox.py，R26）的性能实测。

桌宠仓库交付纪律要求「实测数字（命令 + 环境 + 样本量）」，本脚本一次量完：

  A. 入队解析与一轮空轮询的进程内开销（不出网）
  B. 真实 HTTP 往返：DshProvider.claim_proactive() 打到本机桩服务（不出本机）
  C. 线程与内存：起停一次取件器前后的操作系统线程数、队列 1000 条消息的对象内存、RSS
  D. 模块导入的自耗时（冷启动，子进程 -X importtime 取 5 次最小值）

用法（仓库根目录，宿主无界面；约 1 分钟）：
    QT_QPA_PLATFORM=offscreen python scripts/bench_proactive_inbox.py

输出一段 JSON。B 段开始前会清掉本进程的代理环境变量——``DshProvider`` 走全局
``urlopen``，遵守 ``http_proxy``，不清的话回环请求会绕道代理，量出来的不是直连数字。
不读系统钥匙串（SecretStore 换成进程内替身），不打印任何口令。
"""

from __future__ import annotations

import json
import os
import platform
import statistics
import subprocess
import sys
import threading
import time
import tracemalloc
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = str(Path(__file__).resolve().parent.parent)
sys.path.insert(0, ROOT)
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication  # noqa: E402

app = QApplication.instance() or QApplication([])

from pet import proactive_inbox as mod  # noqa: E402
from pet.chat import models as models_mod  # noqa: E402
from pet.chat.dsh_backend import DshProvider  # noqa: E402

PROXY_VARS = ("http_proxy", "https_proxy", "all_proxy", "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY")


class _MemoryStore:
    def __init__(self, *args, **kwargs):
        pass

    def get(self, ref):
        return ""

    def set(self, ref, value):
        return True

    def delete(self, ref):
        return True


def stats(samples_s: list[float]) -> dict:
    xs = sorted(samples_s)
    return {
        "n": len(xs),
        "mean_us": round(statistics.fmean(xs) * 1e6, 2),
        "p50_us": round(xs[len(xs) // 2] * 1e6, 2),
        "p99_us": round(xs[max(0, int(len(xs) * 0.99) - 1)] * 1e6, 2),
        "max_us": round(xs[-1] * 1e6, 2),
    }


def timed(fn, n: int) -> dict:
    out = []
    for _ in range(n):
        t0 = time.perf_counter()
        fn()
        out.append(time.perf_counter() - t0)
    return stats(out)


def _psutil():
    try:
        import psutil
    except Exception:
        return None
    return psutil


def rss_mb(psutil) -> float:
    return psutil.Process().memory_info().rss / (1024 * 1024) if psutil else float("nan")


def os_threads(psutil) -> int:
    """操作系统线程数。轮询线程是 QThread，``threading.active_count()`` 数不到它。"""
    return psutil.Process().num_threads() if psutil else -1


psutil = _psutil()
models_mod.SecretStore = _MemoryStore

report: dict[str, object] = {}
report["env"] = {
    "python": platform.python_version(),
    "pyside": __import__("PySide6").__version__,
    "machine": platform.machine(),
    "system": platform.system() + " " + platform.release(),
    "poll_fast_s": mod.POLL_SECONDS_FAST,
    "poll_slow_s": mod.POLL_SECONDS_SLOW,
    "backoff_cap_multiplier": mod.BACKOFF_MAX_MULTIPLIER,
}

# ── A. 进程内开销 ───────────────────────────────────────────────────────────
empty_payload = {"enabled": True, "items": []}
one_payload = {
    "enabled": True,
    "items": [{"id": "a", "entry": "pet-ai", "slotId": "default", "text": "早呀，今天也记得喝水。"}],
}
report["A"] = {
    "coerce_empty": timed(lambda: mod._coerce_items(empty_payload["items"]), 200_000),
    "coerce_one_item": timed(lambda: mod._coerce_items(one_payload["items"]), 200_000),
}


class _Fake:
    def __init__(self, payload: dict) -> None:
        self.payload = payload

    def claim_proactive(self) -> dict:
        return self.payload


seen: list = []
inbox_empty = mod.ProactiveInbox(on_items=seen.append, provider_factory=lambda: _Fake(empty_payload))
report["A"]["poll_cycle_empty"] = timed(inbox_empty.poll_cycle, 100_000)
inbox_one = mod.ProactiveInbox(on_items=seen.append, provider_factory=lambda: _Fake(one_payload))
report["A"]["poll_cycle_plus_drain_one_item"] = timed(
    lambda: (inbox_one.poll_cycle(), inbox_one.drain()), 50_000
)

# ── B. 真实 HTTP 往返（本机桩服务，清代理）──────────────────────────────────
cleared = [name for name in PROXY_VARS if os.environ.pop(name, None) is not None]
state = {"payload": {"ok": True, "enabled": True, "items": [], "time": 0}}


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_POST(self):
        length = int(self.headers.get("content-length") or 0)
        if length:
            self.rfile.read(length)
        if self.path != "/pet/v1/proactive/claim":
            self.send_response(404)
            self.end_headers()
            return
        body = json.dumps(state["payload"]).encode("utf-8")
        self.send_response(200)
        self.send_header("content-type", "application/json; charset=utf-8")
        self.send_header("content-length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)


server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
threading.Thread(target=server.serve_forever, daemon=True).start()
try:
    url = f"http://127.0.0.1:{server.server_address[1]}"
    settings = models_mod.DshSettings.from_dict({"enabled": True, "base_url": url, "token": ""})
    provider = DshProvider(settings)
    assert provider.claim_proactive() == {"enabled": True, "items": []}
    report["B"] = timed(provider.claim_proactive, 300)
finally:
    server.shutdown()
    server.server_close()
report["B"]["proxy_env_cleared"] = cleared
report["B"]["req_bytes_approx"] = len(
    b"POST /pet/v1/proactive/claim HTTP/1.1\r\nhost: 127.0.0.1:65535\r\naccept: */*\r\n"
    b"x-pet-client-id: pet\r\nx-pet-client-version: 4.4.0-whale.48\r\n"
    b"content-type: application/json\r\n\r\n{}"
)

# ── C. 线程与内存 ───────────────────────────────────────────────────────────
called = threading.Event()


class _Once:
    def claim_proactive(self) -> dict:
        called.set()
        return {"enabled": False, "items": []}


os_threads_before = os_threads(psutil)
rss_before = rss_mb(psutil)
live = mod.ProactiveInbox(on_items=lambda item: None, provider_factory=lambda: _Once())
live.start()
called.wait(10.0)  # 轮询线程已经跑过一轮，此刻它一定在
os_threads_running = os_threads(psutil)
t_stop0 = time.perf_counter()
live.stop()
stop_ms = (time.perf_counter() - t_stop0) * 1000
time.sleep(0.2)  # 等系统回收线程句柄再数
os_threads_after_stop = os_threads(psutil)

tracemalloc.start()
batch = mod.ProactiveInbox(on_items=lambda item: None, provider_factory=lambda: _Fake({
    "enabled": True,
    "items": [{"id": f"i{i}", "entry": "pet-ai", "slotId": "default",
               "text": "这是一条约四十字的主动消息，用来量每条消息在队列里占多少内存。"} for i in range(1000)],
}))
tracemalloc.reset_peak()
batch.poll_cycle()
_current, peak = tracemalloc.get_traced_memory()
tracemalloc.stop()
report["C"] = {
    "os_threads_before": os_threads_before,
    "os_threads_running": os_threads_running,
    "os_threads_after_stop": os_threads_after_stop,
    "os_threads_note": "-1 = 没装 psutil",
    "stop_ms": round(stop_ms, 2),
    "stop_note": "stop() 上限 ≈ 200ms：轮询线程按 0.2s 小片睡眠，保证退出不卡",
    "queue_1000_items_peak_bytes": peak,
    "queue_bytes_per_item": round(peak / 1000, 1),
    "queue_note": "含构造这 1000 条响应字典本身，是上界；真机上每条对话同一时刻最多 1 条待取件",
    "rss_mb_before": round(rss_before, 1),
    "rss_note": "nan = 没装 psutil",
}

# ── D. 冷启动导入自耗时 ─────────────────────────────────────────────────────
selfs = []
for _ in range(5):
    proc = subprocess.run(
        [sys.executable, "-X", "importtime", "-c", "import pet.proactive_inbox"],
        cwd=ROOT, capture_output=True, text=True, encoding="utf-8", errors="replace",
        env={**os.environ, "PYTHONPATH": ROOT},
    )
    for line in proc.stderr.splitlines():
        if line.rstrip().endswith("| pet.proactive_inbox"):
            selfs.append(int(line.split("|")[0].replace("import time:", "").strip()))
report["D"] = {
    "import_self_us_min_of_5": min(selfs) if selfs else None,
    "runs": len(selfs),
    "note": "只算模块体自身；PySide6 与 dsh_backend 桌宠启动时已加载",
}

# ── 稳态开销换算 ────────────────────────────────────────────────────────────
report["steady_state"] = {
    "requests_per_hour_when_enabled": round(3600 / mod.POLL_SECONDS_FAST),
    "requests_per_hour_when_idle": round(3600 / mod.POLL_SECONDS_SLOW),
    "backoff_cap_when_idle_s": mod.POLL_SECONDS_SLOW * mod.BACKOFF_MAX_MULTIPLIER,
    "backoff_cap_when_enabled_s": mod.POLL_SECONDS_FAST * mod.BACKOFF_MAX_MULTIPLIER,
}
print(json.dumps(report, ensure_ascii=False, indent=2))
