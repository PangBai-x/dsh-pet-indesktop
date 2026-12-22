# -*- coding: utf-8 -*-
"""所有出声按所属档的 TTS 链（fork R24 追加）的性能实测。

桌宠仓库交付纪律要求「实测数字（命令 + 环境 + 样本量）」，本脚本一次量完这次改动
碰到的路径：

  A. 进程内开销（不出网）：合成前的缓存判定、带归属那一环的占位路径、朗读器入队
  B. 真实 HTTP 往返：``DshTtsProvider.synth`` 打到本机桩服务（不出本机）——首次
     （POST + 下载）与复用（POST，本地已有同一键的文件、不下载）
  C. 端到端：真实 ``VoiceChimeService`` + 真实合成线程 + 真实 provider + 桩服务，
     从 ``speak()`` 到起播的耗时；对照「改前的本地缓存命中快路径」（0 次请求）
  D. 线程与内存：连说 200 句前后的操作系统线程数与 RSS、缓存目录占用
  E. 模块导入自耗时（冷启动，子进程 ``-X importtime`` 取 5 次最小值）

用法（仓库根目录，宿主无界面；约 1 分钟）：
    QT_QPA_PLATFORM=offscreen python scripts/bench_tts_slot_chain.py

输出一段 JSON。B/C 段开始前会清掉本进程的代理环境变量——``DshTtsProvider`` 走全局
``urlopen``，遵守 ``http_proxy``，不清的话回环请求会绕道代理，量出来的不是直连数字。
不读系统钥匙串（SecretStore 换成进程内替身），不打印任何口令。
"""

from __future__ import annotations

import hashlib
import json
import os
import platform
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time
import tracemalloc
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

ROOT = str(Path(__file__).resolve().parent.parent)
sys.path.insert(0, ROOT)
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication  # noqa: E402

app = QApplication.instance() or QApplication([])

from pet import tts  # noqa: E402
from pet.chat import models as models_mod  # noqa: E402
from pet.chat_reply_voice import ChatReplyReader  # noqa: E402
from pet.config import Config  # noqa: E402
from pet.tts import dsh as dsh_mod  # noqa: E402
from pet.voice import chime_service as svc_mod  # noqa: E402

PROXY_VARS = ("http_proxy", "https_proxy", "all_proxy", "HTTP_PROXY", "HTTPS_PROXY", "ALL_PROXY")
#: 一句中文短回复的 mp3 大致量级（48kbps、约 4 秒）。
AUDIO_BYTES = 24_000
AUDIO = b"ID3" + bytes(range(256)) * (AUDIO_BYTES // 256)


class _MemoryStore:
    def __init__(self, *args, **kwargs):
        pass

    def get(self, ref):
        return ""

    def set(self, ref, value):
        return True

    def delete(self, ref):
        return True


models_mod.SecretStore = _MemoryStore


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


psutil = _psutil()


def rss_mb() -> float:
    return psutil.Process().memory_info().rss / (1024 * 1024) if psutil else float("nan")


def os_threads() -> int:
    """操作系统线程数。合成线程是 threading.Thread，空闲时应回到基线。"""
    return psutil.Process().num_threads() if psutil else -1


# ---------------------------------------------------------------- 本机桩服务


class _Handler(BaseHTTPRequestHandler):
    """插件 ``/pet/v1/tts`` 的替身：键 = 档的音色 + 文本，同键同音频。"""

    def log_message(self, *args):  # 静音
        pass

    def _key(self, payload: dict) -> str:
        scope = payload.get("session_id") or payload.get("entry") or ""
        return hashlib.sha1(f"v-home|{scope}|{payload.get('text', '')}".encode("utf-8")).hexdigest()[:32]

    def do_POST(self):  # noqa: N802
        length = int(self.headers.get("content-length") or 0)
        payload = json.loads(self.rfile.read(length).decode("utf-8"))
        self.server.request_bytes = length  # type: ignore[attr-defined]
        key = self._key(payload)
        body = json.dumps({"ok": True, "url": f"/pet/v1/tts/{key}.mp3", "key": key,
                           "cached": False, "ms": 1, "ring": "openai-speech"}).encode("utf-8")
        self.server.response_bytes = len(body)  # type: ignore[attr-defined]
        self.send_response(200)
        self.send_header("content-type", "application/json")
        self.send_header("content-length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):  # noqa: N802
        self.send_response(200)
        self.send_header("content-type", "audio/mpeg")
        self.send_header("content-length", str(len(AUDIO)))
        self.end_headers()
        self.wfile.write(AUDIO)


def _start_stub():
    server = ThreadingHTTPServer(("127.0.0.1", 0), _Handler)
    thread = __import__("threading").Thread(target=server.serve_forever, daemon=True)
    thread.start()
    return server, f"http://127.0.0.1:{server.server_address[1]}"


class _Dsh:
    enabled = True
    #: A 段不出网，只需要「已连接」这个判定为真；B 段开始前换成桩服务地址。
    base_url = "http://127.0.0.1:3080"
    token = "tok"
    entry = "pet-ai"


class _Settings:
    dsh = _Dsh()


class _DshConfig:
    def chat_settings(self):
        return _Settings()


class _App:
    """假 AppShell：服务只用到 config / win。"""

    def __init__(self, config) -> None:
        self.config = config

        class _Win:
            def show_bubble(self, text, duration_ms=None):
                return True

        self.win = _Win()


class _Player:
    def __init__(self) -> None:
        self.plays = 0
        self.sources: list[str] = []

    def setSource(self, url) -> None:  # noqa: N802
        self.sources.append(url.toLocalFile() if hasattr(url, "toLocalFile") else str(url))

    def play(self) -> None:
        self.plays += 1

    def stop(self) -> None:
        pass


class _Audio:
    def setVolume(self, value) -> None:  # noqa: N802
        pass


def _service(base: Path) -> svc_mod.VoiceChimeService:
    service = svc_mod.VoiceChimeService(_App(Config(base=base)))
    service._player = _Player()
    service._audio_out = _Audio()
    service._ensure_player = lambda: True
    service._terminal_statuses = ("END", "BAD")
    service.apply_config()
    return service


def _local_engines_recorded(calls: list[str]) -> None:
    """本地 edge（4.4.64 起 SAPI 已删）：一律可用，但合成被记账（这次不该被调用）。"""
    for provider in tts.providers():
        if provider.id == "dsh":
            continue
        type(provider).availability = lambda self, values: False  # type: ignore[method-assign]
        type(provider).synth = lambda self, text, plan, out_path, _id=provider.id: (  # type: ignore[method-assign]
            calls.append(_id), Path(out_path).write_bytes(b"LOCAL"), None)[-1]


report: dict[str, object] = {}
workdir = Path(tempfile.mkdtemp(prefix="bench-tts-slot-chain-"))
report["env"] = {
    "python": platform.python_version(),
    "pyside": __import__("PySide6").__version__,
    "machine": platform.machine(),
    "system": platform.system() + " " + platform.release(),
    "audio_bytes_per_utterance": AUDIO_BYTES,
}

# ---------------------------------------------------------------- A. 进程内
dsh_mod.configure(_DshConfig())
_local_engines_recorded([])  # 本地 edge 一律「可用」，链形不随本机装了什么而变
service = _service(workdir / "a")
attempts = service._usable_attempts()
paths = [service._cache_path("好呀。", attempt) for attempt in attempts]
assert attempts[0].provider == "dsh" and service._asks_output(attempts[0]), "前提：链首是 DSH"
local = next(a for a in attempts if not service._asks_output(a))
reader_a = ChatReplyReader(speak=lambda sentence: True, speak_scoped=lambda s, sid, entry: True,
                           channel_idle=lambda: True, enabled=lambda: True, schedule=lambda ms, fn: None)
reader_b = ChatReplyReader(speak=lambda sentence: True, channel_idle=lambda: True,
                           enabled=lambda: True, schedule=lambda ms, fn: None)
N = 200_000
report["A_in_process"] = {
    "cache_hit_check_asks_first_chain_us": timed(
        lambda: service._cache_hit_before_asking(attempts, paths), N),
    "cache_path_plugin_step_us": timed(lambda: service._cache_path("好呀。", attempts[0]), N),
    "cache_path_local_step_us": timed(lambda: service._cache_path("好呀。", local), N),
    "reader_feed_3_sentences_scoped_us": timed(
        lambda: reader_a.feed("第一句。第二句。第三句。", session_id="sess-home"), 50_000),
    "reader_feed_3_sentences_unscoped_us": timed(
        lambda: reader_b.feed("第一句。第二句。第三句。"), 50_000),
    "refusal_bookkeeping_us": timed(lambda: tts.TtsRefused("tts-failed", "x"), N),
}

# ---------------------------------------------------------------- B. HTTP 往返
for var in PROXY_VARS:
    os.environ.pop(var, None)
server, base_url = _start_stub()
try:
    _Dsh.base_url = base_url
    cache_dir = workdir / "b" / "voice_chime_cache"
    cache_dir.mkdir(parents=True)
    plan = {"cache_dir": str(cache_dir), "entry": "pet-ai"}
    scratch = workdir / "b" / "scratch"
    scratch.mkdir()

    first, reuse = [], []
    for index in range(300):
        text = f"第{index}句话。"
        out = scratch / f"{index}.mp3"
        t0 = time.perf_counter()
        final = dsh_mod.PROVIDER.synth(text, plan, out)
        first.append(time.perf_counter() - t0)
        assert Path(final).parent == cache_dir and Path(final).name.startswith("dsh-"), final
        out.replace(final)  # 调用方（worker）的原子换名
        out2 = scratch / f"{index}-again.mp3"
        t0 = time.perf_counter()
        again = dsh_mod.PROVIDER.synth(text, plan, out2)
        reuse.append(time.perf_counter() - t0)
        assert again == final and not out2.exists()
    report["B_http_roundtrip"] = {
        "first_post_plus_download": stats(first),
        "reuse_post_only_local_file_kept": stats(reuse),
        "request_bytes": server.request_bytes,
        "response_json_bytes": server.response_bytes,
        "audio_bytes_downloaded": AUDIO_BYTES,
        "local_file_bytes": Path(final).stat().st_size,
    }

    # ------------------------------------------------------------ C. 端到端
    calls: list[str] = []
    _local_engines_recorded(calls)
    live = _service(workdir / "c")

    def say_then_wait(text: str, count: int) -> float:
        """说一句，忙等到它起播（不 sleep：回环是毫秒级，sleep 的粒度会盖过被测值）。"""
        t0 = time.perf_counter()
        assert live.speak(text, session_id="sess-home", respect_quiet=False) is True
        while live._player.plays < count:
            app.processEvents()
        elapsed = time.perf_counter() - t0
        live._on_media_status("END")
        return elapsed

    fresh, repeated = [], []
    for index in range(150):
        fresh.append(say_then_wait(f"全新的一句第{index}号。", live._player.plays + 1))
        repeated.append(say_then_wait("好呀。", live._player.plays + 1))

    # 对照：改前的快路径——DSH 没连（纯本地链）+ 本地缓存已命中 = 0 次请求、同步起播
    dsh_mod.configure(None)
    legacy = _service(workdir / "legacy")
    legacy_attempts = legacy._usable_attempts()
    legacy._cache_dir.mkdir(parents=True, exist_ok=True)
    legacy._cache_path("好呀。", legacy_attempts[0]).write_bytes(AUDIO)

    def legacy_fast_path() -> None:
        legacy._player.plays = 0
        legacy.speak("好呀。", respect_quiet=False)  # 缓存命中：同步起播
        legacy._on_media_status("END")

    report["C_end_to_end"] = {
        "fresh_sentence_speak_to_playback": stats(fresh),
        "repeated_sentence_speak_to_playback": stats(repeated),
        "before_local_cache_hit_speak_to_playback": timed(legacy_fast_path, 2_000),
        "local_engine_calls_while_connected": len(calls),
    }
    dsh_mod.configure(_DshConfig())

    # ------------------------------------------------------------ D. 线程与内存
    threads_idle = os_threads()
    rss_before = rss_mb()
    tracemalloc.start()
    for index in range(200):
        say_then_wait(f"线程与内存第{index}句。", live._player.plays + 1)
    _, peak = tracemalloc.get_traced_memory()
    tracemalloc.stop()
    time.sleep(0.5)  # 让最后一只短命合成线程退出
    app.processEvents()
    report["D_threads_memory"] = {
        "os_threads_before": threads_idle,
        "os_threads_after_200_utterances": os_threads(),
        "rss_delta_mb_200_utterances": round(rss_mb() - rss_before, 2),
        "python_heap_peak_mb_200_utterances": round(peak / (1024 * 1024), 2),
        "cache_dir_files": len(list(live._cache_dir.glob("*.mp3"))),
        "cache_dir_mb": round(sum(p.stat().st_size for p in live._cache_dir.glob("*.mp3")) / (1024 * 1024), 2),
        "prewarmed_texts": len(live._prewarmed),
        "live_player_plays_total": live._player.plays,
    }
finally:
    dsh_mod.configure(None)
    server.shutdown()
    server.server_close()

# ---------------------------------------------------------------- E. 导入自耗时
best = None
for _ in range(5):
    proc = subprocess.run(
        [sys.executable, "-X", "importtime", "-c", "import pet.tts.dsh"],
        capture_output=True, text=True, cwd=ROOT, timeout=120,
    )
    # importtime 三列是「自身 | 累计 | 模块名」。同名行有两处：经 pet/tts/__init__.py
    # 导入的那一行（名字列带缩进）是模块体本身，自身耗时在第一列；最外层那行没有缩进、
    # 只剩一次属性绑定（十几 µs），不算。第一行数据可能还带着 "import time:" 前缀。
    selves = [
        int(match.group(1))
        for line in proc.stderr.splitlines()
        if (match := re.match(r"(?:import time:\s+)?(\d+)\s+\|\s+\d+\s+\|(\s+)\S", line))
        and match.group(2) and line.rstrip().endswith("pet.tts.dsh")
    ]
    assert selves, "没找到 pet.tts.dsh（模块体）的 importtime 行"
    value = max(selves)
    best = value if best is None else min(best, value)
report["E_import"] = {"pet.tts.dsh_self_us": best}

shutil.rmtree(workdir, ignore_errors=True)
print(json.dumps(report, ensure_ascii=False, indent=2))
