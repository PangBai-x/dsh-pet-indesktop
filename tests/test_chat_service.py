from __future__ import annotations

import time
import threading
from PySide6.QtWidgets import QApplication
from pet.chat.dsh_backend import DSH_NOT_ENABLED_MESSAGE, DshNotEnabledProvider, DshProvider, StreamEvent
from pet.chat.models import DshSettings
from pet.chat.service import ChatService


def _get_qapp():
    return QApplication.instance() or QApplication([])


class BlockingFakeProvider:
    def __init__(self, started_event: threading.Event | None = None, block_event: threading.Event | None = None):
        self.started_event = started_event or threading.Event()
        self.block_event = block_event or threading.Event()

    def stream(self, messages, config, cancel):
        self.started_event.set()
        while not cancel.is_set() and not self.block_event.is_set():
            time.sleep(0.01)
        if cancel.is_set():
            return
        yield "response"


class FastFakeProvider:
    def stream(self, messages, config, cancel):
        yield "hello world"


def test_concurrent_send_keeps_both_workers_in_set_and_cancels_old():
    app = _get_qapp()
    p1_started = threading.Event()
    p1_block = threading.Event()
    provider1 = BlockingFakeProvider(started_event=p1_started, block_event=p1_block)

    p2_started = threading.Event()
    p2_block = threading.Event()
    provider2 = BlockingFakeProvider(started_event=p2_started, block_event=p2_block)

    service = ChatService(provider=provider1)

    rid1 = service.send([])
    assert p1_started.wait(timeout=2.0), "Worker 1 did not start"
    w1 = service._worker
    c1 = service._cancel
    assert w1 in service._workers
    assert not c1.is_set()

    # 替换 provider 并发第二个请求
    service.provider = provider2
    rid2 = service.send([])
    assert p2_started.wait(timeout=2.0), "Worker 2 did not start"
    w2 = service._worker
    c2 = service._cancel

    # a) 连续 send 两次后两个 worker 都在集合中、旧的被取消标记已置位
    assert len(service._workers) == 2
    assert w1 in service._workers
    assert w2 in service._workers
    assert c1.is_set()
    assert not c2.is_set()

    # 清理退出：shutdown 会置 cancel 并 wait(1500)，worker 收到 cancel 退出后 emit finished
    ok = service.shutdown()
    assert ok is True
    # 由于 finished 槽函数挂在 Qt.QueuedConnection 上，需 processEvents 驱动槽函数执行
    # discard；单次 processEvents 可能抢在事件投邮之前（满载 macOS CI 实测一红），
    # 宽预算轮询驱动事件循环直到集合排空（与同文件 test_worker_finished 同款）。
    deadline = time.time() + 5.0
    while len(service._workers) != 0 and time.time() < deadline:
        app.processEvents()
        time.sleep(0.01)
    assert len(service._workers) == 0


def test_worker_finished_removes_from_workers_set():
    app = _get_qapp()
    service = ChatService(provider=FastFakeProvider())

    finished_events = []
    service.finished.connect(lambda rid, text: finished_events.append(text))

    rid = service.send([])
    worker = service._worker
    assert worker in service._workers

    # 等待完成
    deadline = time.time() + 2.0
    while len(finished_events) == 0 and time.time() < deadline:
        app.processEvents()
        time.sleep(0.01)
    app.processEvents()

    # b) worker 结束后自动从集合移除
    assert len(finished_events) == 1
    assert worker not in service._workers
    assert len(service._workers) == 0


def test_shutdown_cancels_and_clears_workers_set():
    app = _get_qapp()
    p1_started = threading.Event()
    provider = BlockingFakeProvider(started_event=p1_started)

    service = ChatService(provider=provider)

    service.send([])
    assert p1_started.wait(timeout=2.0)
    assert len(service._workers) == 1

    # c) shutdown 退出，正常退出返回 True，集合靠 finished 信号或结束后清空
    ok = service.shutdown()
    assert ok is True
    # 等 finished 队列投递完成
    app.processEvents()
    assert len(service._workers) == 0


def test_shutdown_uninterruptible_worker_returns_false_and_retains_reference():
    """a) fake worker 阻塞 5 秒不可中断 → shutdown() 返回 False 且 worker 仍在 _workers 集合中（引用不丢）"""
    app = _get_qapp()

    class UninterruptibleWorker:
        def __init__(self, started_event):
            self.started_event = started_event
            self.cancel = None

        def stream(self, messages, config, cancel):
            self.started_event.set()
            # 模拟阻塞 5 秒且不响应 cancel
            time.sleep(2.0)
            yield "done"

    started = threading.Event()
    provider = UninterruptibleWorker(started)
    service = ChatService(provider=provider)

    service.send([])
    assert started.wait(timeout=2.0)
    worker = service._worker
    assert worker in service._workers

    # 临时把 worker.wait(1500) 设为短等待 50ms 加速测试
    orig_wait = worker.wait
    worker.wait = lambda msecs=1500: orig_wait(50)

    ok = service.shutdown()
    assert ok is False
    assert worker in service._workers, "未退出的 worker 必须保留在 _workers 集合中，防止引用丢失导致崩溃"

    # 清理并等待 worker 自然结束避免后台挂起
    worker.wait = orig_wait
    worker.wait(2500)
    app.processEvents()
    assert worker not in service._workers


def test_worker_cancel_closes_only_its_own_response_and_does_not_close_others():
    """加竞态测试：A 被取消、B 已建立 response、A 退出时 B 的 response 不被关闭。"""
    class MockResponse:
        def __init__(self, name):
            self.name = name
            self.closed = False

        def read(self, size=4096):
            time.sleep(0.01)
            return b""

        def close(self):
            self.closed = True

    class ConcurrentFakeProvider:
        def __init__(self):
            self.responses = []

        def stream(self, messages, config, cancel, response_holder=None):
            resp = MockResponse(name=messages[0]["content"])
            self.responses.append(resp)
            if response_holder is not None:
                response_holder.append(resp)
            while not cancel.is_set():
                time.sleep(0.01)
            yield "done"

    app = _get_qapp()
    provider = ConcurrentFakeProvider()
    service = ChatService(provider=provider)

    # 发起请求 A
    rid_a = service.send([{"role": "user", "content": "req_A"}])
    w_a = service._worker
    # 等待 worker A 启动并持有 response A
    deadline = time.time() + 2.0
    while len(provider.responses) < 1 and time.time() < deadline:
        time.sleep(0.005)
    assert len(provider.responses) == 1
    resp_a = provider.responses[0]
    assert resp_a.name == "req_A"
    assert not resp_a.closed

    # 发起请求 B（会调用 service.stop() 取消 A，并创建 worker B）
    rid_b = service.send([{"role": "user", "content": "req_B"}])
    w_b = service._worker
    assert w_b is not w_a

    # 等待 worker B 启动并持有 response B
    deadline = time.time() + 2.0
    while len(provider.responses) < 2 and time.time() < deadline:
        time.sleep(0.005)
    assert len(provider.responses) == 2
    resp_b = provider.responses[1]
    assert resp_b.name == "req_B"

    # 等待 worker A 完全退出
    w_a.wait(2000)
    app.processEvents()

    # 验证：A 已被关闭，但 B 的 response 绝对没有被 A 误关
    assert resp_a.closed is True
    assert resp_b.closed is False

    # 清理 worker B
    service.shutdown()
    app.processEvents()
    assert resp_b.closed is True


class _BlockingSseResponse:
    """卡在 read 上的 SSE 响应：只有 close()（真实网络取消路径）才解除。"""

    def __init__(self):
        self.closed = False
        self.read_called = threading.Event()

    def read(self, size=-1):
        self.read_called.set()
        while not self.closed:
            time.sleep(0.01)
        return b""

    def close(self):
        self.closed = True


class _SessionJsonResponse:
    """``/pet/v1/sessions`` 的应答：上下文管理器 + 一次性读出 JSON。"""

    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False

    def read(self, size=-1):
        return b'{"sessionId": "s-1", "title": "t"}'

    def close(self):
        pass


def test_provider_cancel_closes_blocking_response():
    """真实 DshProvider 的取消路径：经 cancel 事件驱动其真实 SSE 消费环——阻塞 read
    被 cancel_response 的 response.close() 解除，stream 循环以「用户主动停止」收尾。

    只在网络边界打桩（DshProvider 的 opener 注入缝），provider 的 stream 环全真。
    （D124 前这条打的是已删除的本地 OpenAI 兼容 provider，口径不变。）
    """
    blocking = _BlockingSseResponse()
    calls: list[str] = []

    def opener(request, timeout=None):
        calls.append(request.full_url)
        # 第 1 次 = 会话解析（JSON）；第 2 次 = 消息 SSE 流（卡住）
        return _SessionJsonResponse() if len(calls) == 1 else blocking

    app = _get_qapp()
    provider = DshProvider(DshSettings(enabled=True, base_url="http://127.0.0.1:9"), opener=opener)
    service = ChatService(provider=provider)
    stopped: list[str] = []
    service.stopped.connect(lambda rid: stopped.append(rid))

    service.send([{"role": "user", "content": "hi"}])
    assert blocking.read_called.wait(timeout=2.0), "provider 未进入阻塞 read"
    assert not blocking.closed, "cancel 前 response 不应被关闭"

    # 真实取消路径：service.stop() → worker.cancel_response() → response.close()
    service.stop()

    # finished/stopped 经 QueuedConnection 投递到 GUI 线程，需 processEvents 驱动
    deadline = time.monotonic() + 2.0
    while not stopped and time.monotonic() < deadline:
        app.processEvents()
        time.sleep(0.01)
    app.processEvents()

    assert blocking.closed is True, "取消路径必须经 response.close() 解除阻塞读"
    assert stopped, "真实 provider 的阻塞 read 未被取消路径解除（stream 循环未退出）"

    # 清理：确保 worker 线程退出，避免 QThread 运行中被 GC 崩溃
    if service._worker is not None:
        service._worker.wait(2000)
    service.shutdown()


def test_service_without_provider_fails_explicitly_with_not_connected_message():
    """D124：没给 provider 的 ChatService 没有本地模型可退——发送即显式报「还没连接 DSH」，
    不打任何网络（红线 7）。"""
    app = _get_qapp()
    service = ChatService()
    assert isinstance(service.provider, DshNotEnabledProvider)
    errors: list[str] = []
    service.error.connect(lambda rid, text: errors.append(text))
    service.finished.connect(lambda rid, text: errors.append("UNEXPECTEDFinished"))

    service.send([{"role": "user", "content": "hi"}])

    deadline = time.monotonic() + 2.0
    while not errors and time.monotonic() < deadline:
        app.processEvents()
        time.sleep(0.01)
    app.processEvents()

    assert errors == [DSH_NOT_ENABLED_MESSAGE]
    if service._worker is not None:
        service._worker.wait(2000)
    service.shutdown()


# ------------------------------------------- fork R24 追加：回复完成带上它所属的会话
class SessionCachingFakeProvider:
    """带会话缓存的 provider 替身（``DshProvider.cached_session`` 的形状）。"""

    def stream(self, messages, config, cancel):
        yield "带归属的回复"


def _pump_until(app, predicate, timeout=5.0):
    deadline = time.time() + timeout
    while not predicate() and time.time() < deadline:
        app.processEvents()
        time.sleep(0.01)
    app.processEvents()
    return predicate()


def test_finished_notifies_listeners_with_the_reply_session():
    """回复完成时带上它所属的会话：「念出回复」据此让插件按档选 TTS（fork R24 追加）。"""
    app = _get_qapp()
    provider = SessionCachingFakeProvider()
    provider.cached_session = lambda: "sess-reply"
    service = ChatService(provider=provider)
    seen: list[tuple[str, str, str]] = []

    def listener(text, *, session_id="", entry=""):
        seen.append((text, session_id, entry))

    ChatService.register_global_finished(listener)
    try:
        service.send([])
        assert _pump_until(app, lambda: bool(seen)), "回复完成通知没有送达"
    finally:
        ChatService.unregister_global_finished(listener)
        service.shutdown()
    assert seen == [("带归属的回复", "sess-reply", "")]


def test_finished_without_a_session_cache_notifies_without_a_scope():
    """provider 没有会话缓存（替身 / 旧 provider）：通知照发，只是不带归属。"""
    app = _get_qapp()
    service = ChatService(provider=FastFakeProvider())
    seen: list[tuple[str, str, str]] = []

    def listener(text, *, session_id="", entry=""):
        seen.append((text, session_id, entry))

    ChatService.register_global_finished(listener)
    try:
        service.send([])
        assert _pump_until(app, lambda: bool(seen)), "回复完成通知没有送达"
    finally:
        ChatService.unregister_global_finished(listener)
        service.shutdown()
    assert seen == [("hello world", "", "")]


def test_worker_joins_text_blocks_split_by_tool_activity_with_newline():
    """工具活动打断的正文块按 Web 的 blocksText 口径用 '\\n' 拼接。

    桌宠回复朗读 / 聊天窗朗读 / DSH Web 朗读必须送同一份文本才能命中同一条 TTS
    缓存：Web 把 assistant 的多个 text 块用 '\\n' join，桌宠此前直接首尾相接，
    带工具调用的回复两端切句不同 → 缓存全 miss（2026-12-19 用户实测）。
    """
    app = _get_qapp()

    class ToolProvider:
        def stream(self, messages, config, cancel):
            yield "我先查一下"
            yield StreamEvent("status", "🔧 调用工具 memory")
            yield "查到了。"

    class LeadingToolProvider:
        def stream(self, messages, config, cancel):
            yield StreamEvent("status", "🔧 调用工具 memory")
            yield "直接给答案"

    for provider, expected in ((ToolProvider(), "我先查一下\n查到了。"),
                               (LeadingToolProvider(), "直接给答案")):
        service = ChatService(provider=provider)
        done: list[str] = []
        service.finished.connect(lambda rid, text, bucket=done: bucket.append(text))
        service.send([])
        deadline = time.time() + 2.0
        while not done and time.time() < deadline:
            app.processEvents()
            time.sleep(0.01)
        assert done == [expected]
