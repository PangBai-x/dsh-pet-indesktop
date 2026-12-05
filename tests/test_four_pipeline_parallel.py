# -*- coding: utf-8 -*-
"""D24 四窗并行压测（M3 收尾补测的自动化半）。

设计稿 D24：**四条生成管线——AI 对话（快速对话共用）/ 文件识别（独立对话）/
截图提问 / 看看屏幕——并行互不阻塞**。并行性的真实来源（本文件先探明再钉）：

* 聊天窗 / 快速对话 / 文件识别各自持有**独立 ChatService 实例**（同实例内
  新 send 取消旧请求 = 窗内串行；跨窗并行 = 实例隔离）；
* 截图提问 / 看看屏幕不走 ChatService——daemon 线程 + ``vision.py`` 经
  ``DshProvider`` 连 DSH（与 worker 池无关）。

现有测试只钉了各窗**窗内**串行（file_interpret/screen_capture/look 的 busy
互斥），没有任何跨管线并行钉——本文件补上，全部确定性事件同步（不赌时序）：

1. 聊天窗在途阻塞时，快速对话 / 文件识别 / 视觉三条照常完成（互不阻塞）；
2. 视觉管线阻塞时，聊天窗照常完成（反方向同样不阻塞）；
3. 四条管线的回复都汇入同一个「回复完成」订阅（``register_global_finished``，
   「念出回复」统一覆盖的压测版）。

生成面全部用真实组件：ChatService（真 QThread worker 池，D68 生命周期纪律）
+ FileInterpretController（service_factory 注入真 ChatService）+
``post_messages_via_dsh``（真 ``DshProvider``；只在网络边界 monkeypatch urlopen，
与 test_vision_dsh 同口径——D124 起视觉只走 DSH）。
"""

from __future__ import annotations

import json
import threading
import time
from types import SimpleNamespace

from PySide6.QtWidgets import QApplication, QWidget

from pet.chat.models import ChatSettings, DshSettings
from pet.chat.service import ChatService
from pet.chat_reply_voice import notify_reply_finished
from pet.file_interpret import CONFIRM_ALERT_ID, FileInterpretController
from pet import vision


def _get_qapp():
    return QApplication.instance() or QApplication([])


def _pump_until(predicate, timeout_s: float = 5.0) -> bool:
    """推进 GUI 事件循环直到 predicate 成立（QueuedConnection 信号需要 pump）。"""
    app = _get_qapp()
    deadline = time.monotonic() + timeout_s
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return True
        time.sleep(0.01)
    return bool(predicate())


class BlockingProvider:
    """started 后挂起直到 block_event 放行，然后吐一句带标签的回复。"""

    def __init__(self, started: threading.Event, block: threading.Event, label: str):
        self.started_event = started
        self.block_event = block
        self.label = label

    def stream(self, messages, config, cancel):
        self.started_event.set()
        while not cancel.is_set() and not self.block_event.is_set():
            time.sleep(0.01)
        if cancel.is_set():
            return
        yield self.label


class FastProvider:
    def __init__(self, label: str):
        self.label = label

    def stream(self, messages, config, cancel):
        yield self.label


def _dsh() -> DshSettings:
    # 地址不会被真连：DshProvider 的网络出口 urlopen 由各用例替换
    return DshSettings(enabled=True, base_url="http://127.0.0.1:9")


# ── 文件识别替身（test_file_interpret.py 同款最小面）────────────────────────


def _chat_settings() -> ChatSettings:
    # D124：文件识别的能力闸门只剩「连没连 DSH」（开），后端由 service_factory 注入
    return ChatSettings(dsh=DshSettings(enabled=True))


class _FakeWin(QWidget):
    """FileInterpretController 消费面的最小窗替身（DSH 开；服务经 service_factory 注入）。"""

    def __init__(self, tmp_path):
        super().__init__()
        self._data = {
            "character": "shenshen",
            "file_interpret": {"enabled": True, "progress_interval_seconds": 15.0},
        }
        self.cfg = SimpleNamespace(
            dir=tmp_path,
            instance_id="",
            get=lambda k, d=None: self._data.get(k, d),
            chat_settings=lambda: _chat_settings(),
        )
        self.alerts: list[tuple[str, dict]] = []
        self.resolved: list[str] = []
        self.bubbles: list[str] = []

    def show_alert(self, text, **kwargs):
        self.alerts.append((text, kwargs))

    def resolve_alert(self, alert_id):
        self.resolved.append(alert_id)

    def show_bubble(self, text, duration_ms=3200, subtitle=None, **kwargs):
        self.bubbles.append(str(text))


def _confirm_button(win: _FakeWin):
    _, kwargs = win.alerts[-1]
    return dict(kwargs["buttons"])["解读"]


# ── 视觉替身（真 DshProvider；只换网络出口 urlopen，与 test_vision_dsh 同口径）────
#
# DshProvider 一次视觉请求打两下：先 POST /pet/v1/sessions 解析会话（JSON），
# 再 POST …/messages 收 SSE 流。这里按 URL 分流应答；``block`` 给了就让 SSE 那一下
# 挂起（用例 2 的「视觉阻塞」方向靠事件控制，不赌时序）。

_SSE_FRAMES = (
    b'event: token\ndata: {"text": "vision-reply"}\n\n'
    b'event: done\ndata: {"reason": "completed"}\n\n'
)


class _JsonResponse:
    """会话解析的应答：上下文管理器 + 一次性读出 JSON。"""

    def __init__(self, payload):
        self._payload = payload

    def __enter__(self):
        return self

    def __exit__(self, *args):
        return False

    def read(self, *args):
        return json.dumps(self._payload).encode("utf-8")

    def close(self):
        pass


class _SseResponse:
    """消息流：第一下 read 给出全部帧，之后给空（= 流结束）。"""

    def __init__(self):
        self._sent = False

    def read(self, *args):
        if self._sent:
            return b""
        self._sent = True
        return _SSE_FRAMES

    def close(self):
        pass


def _dsh_opener(*, block: threading.Event | None = None,
                started: threading.Event | None = None):
    def opener(request, timeout=None):
        if request.full_url.endswith("/pet/v1/sessions"):
            return _JsonResponse({"sessionId": "s-vision", "title": "视觉"})
        if block is not None:
            started.set()
            while not block.is_set():
                time.sleep(0.01)
        return _SseResponse()

    return opener


def _ask_vision():
    """视觉管线真实出口：daemon 线程里经 DshProvider 发一轮截图问答。"""
    return vision.post_messages_via_dsh(
        [{"role": "user", "content": "看看屏幕"}], _dsh(), "pet-shot")


def _run_vision_thread(target, *, started: threading.Event | None = None,
                       block: threading.Event | None = None) -> threading.Thread:
    """视觉管线语义：daemon 线程跑（真实层是 daemon 线程 + urllib 直连）。"""
    result: list[str] = []
    holder = {"thread": None}

    def run():
        if block is not None:
            started.set()
            while not block.is_set():
                time.sleep(0.01)
        try:
            text = target()
            result.append(text)
            # 真实层（window/overlay/ask_dialog）在回复就绪后调用它汇入全局订阅
            notify_reply_finished(text)
        except Exception as exc:  # 留痕不静默（红线 7 的测试面）
            result.append(f"ERROR:{exc}")

    thread = threading.Thread(target=run, name="pet-vision-pipeline", daemon=True)
    holder["thread"] = thread
    thread.result = result  # type: ignore[attr-defined]
    thread.start()
    return thread


# ── 1：聊天窗阻塞，其余三条照常完成（互不阻塞） ─────────────────────────────


def test_slow_chat_window_does_not_block_other_three_pipelines(tmp_path, monkeypatch):
    _get_qapp()
    # 视觉线程不打真网（urlopen 即时 mock；阻塞方向由用例 2 用事件控制）
    monkeypatch.setattr("urllib.request.urlopen", _dsh_opener())
    started_a, block_a = threading.Event(), threading.Event()
    started_b, block_b = threading.Event(), threading.Event()
    service_a = ChatService(provider=BlockingProvider(started_a, block_a, "chat-reply"))
    service_b = ChatService(provider=BlockingProvider(started_b, block_b, "quick-reply"))
    fin_a: list[str] = []
    fin_b: list[str] = []
    service_a.finished.connect(lambda _rid, text: fin_a.append(text))
    service_b.finished.connect(lambda _rid, text: fin_b.append(text))

    service_a.send([{"role": "user", "content": "问"}])
    assert started_a.wait(timeout=2.0), "聊天窗 worker 未起跑"
    service_b.send([{"role": "user", "content": "问"}])
    assert started_b.wait(timeout=2.0), "快速对话 worker 未起跑"

    # 文件识别（管线 C）：独立 ChatService（service_factory 注入真面）
    win = _FakeWin(tmp_path)
    note = tmp_path / "note.md"
    note.write_text("文件正文", encoding="utf-8")
    controller = FileInterpretController(
        win, service_factory=lambda provider=None: ChatService(provider=FastProvider("file-reply"))
    )
    controller.offer([str(note)])
    _confirm_button(win)()

    # 视觉管线（管线 D 语义）：daemon 线程 + urllib（mock）
    vision_thread = _run_vision_thread(_ask_vision)

    # 三条「非阻塞」管线在聊天窗阻塞期间全部完成
    assert _pump_until(lambda: any("file-reply" in b for b in win.bubbles)), (
        f"文件识别被聊天窗阻塞（D24 破） bubbles={win.bubbles}")
    for _ in range(300):
        if vision_thread.result:  # type: ignore[attr-defined]
            break
        _get_qapp().processEvents()
        time.sleep(0.01)
    assert vision_thread.result == ["vision-reply"], "视觉管线被聊天窗阻塞（D24 破）"

    assert fin_a == [] and fin_b == [], "两个阻塞窗未完成 = 在途（预期）"
    assert service_a.busy and service_b.busy, "阻塞窗应仍处于忙线"

    # 放行快速对话 → 独立完成；聊天窗仍在途
    block_b.set()
    assert _pump_until(lambda: fin_b == ["quick-reply"]), "快速对话放行后未完成"
    assert fin_a == [], "快速对话完成不应顺带完成聊天窗（实例隔离）"

    # 放行聊天窗 → 最后完成
    block_a.set()
    assert _pump_until(lambda: fin_a == ["chat-reply"]), "聊天窗放行后未完成"

    # 收尾：cancel 路径已走完（BlockingProvider 尊重 cancel），排空 worker 集
    assert service_a.shutdown() and service_b.shutdown()
    assert _pump_until(lambda: not service_a._workers and not service_b._workers)
    assert _pump_until(lambda: not controller._service.has_running_workers())
    vision_thread.join(timeout=5.0)


# ── 2：视觉管线阻塞，聊天窗照常完成（反方向） ───────────────────────────────


def test_slow_vision_pipeline_does_not_block_chat_window(monkeypatch):
    _get_qapp()
    started_v, block_v = threading.Event(), threading.Event()

    monkeypatch.setattr(
        "urllib.request.urlopen", _dsh_opener(block=block_v, started=started_v))

    fin: list[str] = []
    service = ChatService(provider=FastProvider("chat-reply"))
    service.finished.connect(lambda _rid, text: fin.append(text))
    service.send([{"role": "user", "content": "问"}])

    vision_thread = _run_vision_thread(_ask_vision, started=started_v)
    assert started_v.wait(timeout=2.0), "视觉线程未起跑"

    # 视觉挂起期间聊天窗独立完成
    assert _pump_until(lambda: fin == ["chat-reply"]), "聊天窗被视觉管线阻塞（D24 破）"
    assert vision_thread.result == []  # type: ignore[attr-defined]

    block_v.set()
    for _ in range(300):
        if vision_thread.result:  # type: ignore[attr-defined]
            break
        time.sleep(0.01)
    assert vision_thread.result == ["vision-reply"], "视觉放行后未完成"
    vision_thread.join(timeout=5.0)
    assert service.has_running_workers() is False or _pump_until(
        lambda: not service.has_running_workers())


# ── 3：四条管线的回复汇入同一「回复完成」订阅 ───────────────────────────────


def test_all_pipeline_replies_reach_global_finished_subscription(tmp_path, monkeypatch):
    _get_qapp()
    seen: list[str] = []
    ChatService.register_global_finished(seen.append)
    try:
        # 聊天窗 + 快速对话（两条真实 ChatService：完成自动进订阅）
        service_a = ChatService(provider=FastProvider("chat-reply"))
        service_b = ChatService(provider=FastProvider("quick-reply"))
        service_a.send([{"role": "user", "content": "问"}])
        service_b.send([{"role": "user", "content": "问"}])

        # 文件识别（真实 ChatService，经 controller）
        win = _FakeWin(tmp_path)
        note = tmp_path / "note.md"
        note.write_text("文件正文", encoding="utf-8")
        controller = FileInterpretController(
            win, service_factory=lambda provider=None: ChatService(provider=FastProvider("file-reply"))
        )
        controller.offer([str(note)])
        _confirm_button(win)()

        # 视觉（urlopen 即时 mock + 真实层的 notify_reply_finished 汇入点）
        monkeypatch.setattr("urllib.request.urlopen", _dsh_opener())
        vision_thread = _run_vision_thread(_ask_vision)

        assert _pump_until(lambda: "chat-reply" in seen and "quick-reply" in seen), (
            "聊天窗/快速对话回复未进全局订阅")
        assert _pump_until(lambda: any("file-reply" in b for b in win.bubbles) and "file-reply" in seen), (
            "文件识别回复未进全局订阅")
        for _ in range(300):
            if vision_thread.result:  # type: ignore[attr-defined]
                break
            _get_qapp().processEvents()
            time.sleep(0.01)
        assert vision_thread.result == ["vision-reply"]  # type: ignore[attr-defined]
        assert "vision-reply" in seen, "视觉回复未进全局订阅（notify_reply_finished 汇入点破）"
        assert seen.count("vision-reply") == 1, "视觉回复重复进订阅"

        assert _pump_until(lambda: not service_a.has_running_workers()
                           and not service_b.has_running_workers())
        assert _pump_until(lambda: not controller._service.has_running_workers())
        vision_thread.join(timeout=5.0)
    finally:
        ChatService.unregister_global_finished(seen.append)
