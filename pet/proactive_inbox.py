# -*- coding: utf-8 -*-
"""主动唤醒的桌宠半（R26，推翻 D7「主动搭话不做」）：把 DSH 为桌宠对话生成的主动消息送到眼前。

设计稿决策表 R26：**调度与生成都在 DSH（唯一大脑）**——到期时插件在该对话自己的会话里
让她说一句；桌宠对话的那一句进插件的「待取件」。本模块只做两件事：

* **取件**：``POST /pet/v1/proactive/claim`` 轮询。插件那边有桌宠对话开着主动唤醒时
  5s 一次，没有时 60s 一次（响应里的 ``enabled`` 决定下一轮的间隔）；取走即从插件侧
  移除，不会重复呈现；30 分钟没人取，插件自己作废。
* **呈现**：头顶气泡（徽标「主动搭话」）+ 按需朗读投喂（桌宠「念出回复」开关）。
  **聊天窗不动**（红线 6）：不写本地历史、不往开着的聊天窗里插话——重开窗时从 DSH
  拉的历史里能看到她这句（插件已把唤醒指令行滤掉）。

呈现归桌宠、配置归插件（红线 8）：哪些对话开、间隔、免打扰全在 DSH 插件设置里，
桌宠不新增任何设置项。取件请求自带 ``x-pet-client-id``，本身就是桌宠在线心跳——
插件据此判断「桌宠在线才生成」。

线程模型照 ``live_relay``：``ProactiveInbox``（QObject，住 GUI 线程）持轮询逻辑与
队列，``_ProactivePollWorker``（QThread）只做「周期调 ``poll_cycle()``」，有货时经
信号交回 GUI 线程 ``drain()``——气泡与朗读必须在主线程。``poll_cycle`` / ``drain``
可同步驱动（测试不起线程、不出网）。停机时线程若卡在一次取件请求里，不析构它、
不丢它的引用——挂到模块级名单上等它自己退出（见 ``_STUCK_WORKERS``）。
"""

from __future__ import annotations

import logging
import threading
import time
from dataclasses import dataclass
from typing import Any, Callable

from PySide6.QtCore import QObject, QThread, Signal
from PySide6.QtWidgets import QApplication

from .chat.dsh_backend import DshProvider

logger = logging.getLogger(__name__)

#: 插件那边有桌宠对话开着主动唤醒时的轮询周期（秒）：她说完到冒泡的延迟上限。
POLL_SECONDS_FAST = 5.0
#: 没开时的轮询周期（秒）：只问「开了没」，不取件。
POLL_SECONDS_SLOW = 60.0
#: 退避上限（乘数）；慢周期 × 乘数 = 20 分钟封顶。
BACKOFF_MAX_MULTIPLIER = 20.0
#: 气泡停留时长（毫秒，与 live 回复同值）。
BUBBLE_MS = 8000
#: 气泡上的来源徽标。
SOURCE_LABEL = "主动搭话"
#: 朗读队列里的来源名前缀（同源连发替换同源未播句，不碰别的来源）。
READER_SOURCE_PREFIX = "proactive:"
#: ``stop()`` 等轮询线程退出的时长（毫秒）。轮询线程按 0.2s 小片睡眠，正常停机 200ms 内
#: 返回；等不到 = 它卡在一次取件请求里（连接被黑洞时最长 ``REQUEST_TIMEOUT``）。
STOP_WAIT_MS = 3000
#: 卡在请求里、还没退出的轮询线程。``stop()`` 等不到它们时**不能** ``deleteLater()``：
#: 延后删除在事件循环的下一拍执行，析构一条还在跑的线程是 Qt 的致命断言，进程直接中止
#: （实测场景：连接被黑洞时关 DSH 开关）。也不能让引用随局部变量消失。先挂在这里撑到请求
#: 返回、线程自己退出，下一次 ``stop()`` 再收走（``_reap_stuck_workers``）。
_STUCK_WORKERS: list["_ProactivePollWorker"] = []


@dataclass(frozen=True)
class ProactiveItem:
    """一条取到的主动消息。"""

    entry: str
    slot_id: str
    text: str


def _coerce_items(raw: Any) -> list[ProactiveItem]:
    """插件回的 ``items`` → 可呈现的消息；形状不对的丢掉（宁缺勿滥，不把脏数据塞进气泡）。"""
    if not isinstance(raw, list):
        return []
    items: list[ProactiveItem] = []
    for row in raw:
        if not isinstance(row, dict):
            continue
        entry = row.get("entry")
        slot_id = row.get("slotId")
        text = row.get("text")
        if not isinstance(entry, str) or not isinstance(slot_id, str) or not isinstance(text, str):
            continue
        text = text.strip()
        if not text:
            continue
        items.append(ProactiveItem(entry=entry, slot_id=slot_id, text=text))
    return items


class _ProactivePollWorker(QThread):
    """只做周期的线程：``poll_cycle()`` 在本线程跑，有货时唤醒 GUI 线程 drain。"""

    #: 队列里有货 → 唤醒 GUI 线程 drain（跨线程 queued delivery）。
    arrived = Signal()

    def __init__(self, inbox: "ProactiveInbox") -> None:
        super().__init__()
        self._inbox = inbox
        self._stop = threading.Event()

    def stop(self) -> None:
        self._stop.set()

    def run(self) -> None:
        while not self._stop.is_set():
            started = time.monotonic()
            self._inbox.poll_cycle()
            if self._inbox.pending():
                if self._stop.is_set():
                    # 停机之后才回来的那次取件带回了消息：取件器已经在收尾，这条没机会呈现了。
                    # 插件那边已经移除，这里丢了就是真丢——留痕（红线 7）。
                    logger.warning("主动唤醒取件器已停：%d 条主动消息没来得及呈现", self._inbox.discard_pending())
                else:
                    self.arrived.emit()
            # 退避期按小片睡眠，保证 stop() 秒级响应（不卡退出）。
            deadline = started + self._inbox.next_delay()
            while not self._stop.is_set():
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    break
                time.sleep(min(0.2, remaining))


def _reap_stuck_workers() -> None:
    """收走已经自己退出的残留轮询线程；还在跑的继续留着。"""
    for worker in _STUCK_WORKERS[:]:
        if worker.isFinished():
            _STUCK_WORKERS.remove(worker)
            worker.deleteLater()


class ProactiveInbox(QObject):
    """主动唤醒取件器（AppShell 进程级单例，``chat`` 模块 ∧ DSH 启用双闸）。"""

    def __init__(
        self,
        *,
        on_items: Callable[[ProactiveItem], None],
        settings_source: Callable[[], Any] | None = None,
        provider_factory: Callable[[], Any] | None = None,
        fast_seconds: float = POLL_SECONDS_FAST,
        slow_seconds: float = POLL_SECONDS_SLOW,
        parent: QObject | None = None,
    ) -> None:
        super().__init__(parent)
        # 与 live_relay 同一条生命周期纪律：inbox 身上挂着跨线程 queued 事件
        # （worker.arrived→drain），无父子时最后一个 Python 引用清零 = shiboken 立即删
        # C++，在途排队事件转瞬悬垂。过继 QApplication（C++ 持有），释放走调用方的
        # deleteLater（DeferredDelete FIFO，时序安全）。
        app = QApplication.instance()
        if parent is None and app is not None:
            self.setParent(app)
        self._on_items = on_items
        self._settings_source = settings_source or (lambda: None)
        self._provider_factory = provider_factory  # 测试注入；None = 按 settings 建 DshProvider
        self.fast_seconds = float(fast_seconds)
        self.slow_seconds = float(slow_seconds)
        self.backoff_multiplier = 1.0
        #: 最近一次失败的原因（诊断面；成功后清空）。
        self.last_error = ""
        self._enabled = False
        # 实例属性刻意不叫 _provider（与方法重名会被属性遮蔽）。
        self._provider_instance: Any = None
        self._provider_key: tuple[str, str] | None | object = object()  # 强制首轮建
        # 轮询线程入队 / GUI 线程出队。
        self._queue: list[ProactiveItem] = []
        self._lock = threading.Lock()
        self._worker: _ProactivePollWorker | None = None

    # ------------------------------------------------------------- 生命周期
    def start(self) -> None:
        if self._worker is not None:
            return
        worker = _ProactivePollWorker(self)
        worker.arrived.connect(self.drain)  # 跨线程 queued：drain 总在 GUI 线程
        self._worker = worker
        worker.start()

    def stop(self) -> None:
        worker = self._worker
        self._worker = None
        # 已取到、还没呈现的：插件那边已经移除了，这里丢了就是真丢——必须留痕（红线 7）。
        leftover = self.discard_pending()
        if leftover:
            logger.warning("主动唤醒取件器停止：%d 条主动消息没来得及呈现", leftover)
        _reap_stuck_workers()
        if worker is None:
            return
        worker.stop()
        if not worker.wait(STOP_WAIT_MS):
            # 卡在一次取件请求里：不 deleteLater、不丢引用（见 _STUCK_WORKERS），等它自己退出。
            _STUCK_WORKERS.append(worker)
            logger.warning(
                "主动唤醒取件线程 %.1f 秒内没停下（多半卡在一次取件请求里）：先留着，等请求返回后自行退出",
                STOP_WAIT_MS / 1000,
            )
            return
        worker.deleteLater()

    def discard_pending(self) -> int:
        """丢掉队列里还没呈现的消息并返回条数（停机路径用；调用方负责留痕）。"""
        with self._lock:
            leftover = len(self._queue)
            self._queue.clear()
        return leftover

    def pending(self) -> int:
        with self._lock:
            return len(self._queue)

    def next_delay(self) -> float:
        """下一轮取件要等多久（秒）：开着 = 快周期，没开 = 慢周期；失败后乘退避系数。"""
        base = self.fast_seconds if self._enabled else self.slow_seconds
        return base * self.backoff_multiplier

    def drain(self) -> int:
        """把队列里的消息全部交给 on_items（GUI 线程）；单条失败不丢队列。返回处理条数。"""
        with self._lock:
            batch = self._queue[:]
            self._queue.clear()
        for item in batch:
            try:
                self._on_items(item)
            except Exception:
                logger.exception("主动消息呈现失败：%s", item.text[:40])
        return len(batch)

    # ------------------------------------------------------------- 轮询
    def poll_cycle(self) -> bool:
        """一轮取件（worker 线程跑）：成功 True；顶层失败留痕 + 退避 False。"""
        try:
            self._poll_once()
        except Exception as exc:
            self.backoff_multiplier = min(self.backoff_multiplier * 2.0, BACKOFF_MAX_MULTIPLIER)
            self.last_error = str(exc) or exc.__class__.__name__
            logger.error(
                "主动唤醒取件失败（%.0fs 后重试）：%s",
                self.next_delay(),
                exc,
            )
            return False
        self.backoff_multiplier = 1.0
        self.last_error = ""
        return True

    def _current_provider(self):
        """当前轮询用的 provider：配置变了就地重建（保存连接后一轮内生效）。"""
        if self._provider_factory is not None:
            return self._provider_factory()
        settings = self._settings_source()
        enabled = bool(getattr(settings, "enabled", False)) if settings is not None else False
        key = (
            (str(getattr(settings, "base_url", "")), str(getattr(settings, "token", "")))
            if enabled
            else None
        )
        if key != self._provider_key:
            self._provider_key = key
            self._provider_instance = DshProvider(settings) if enabled else None
        return self._provider_instance

    def _poll_once(self) -> None:
        provider = self._current_provider()
        if provider is None:
            return  # DSH 未启用：静默等待（门没开，不是故障）
        result = provider.claim_proactive()
        self._enabled = isinstance(result, dict) and result.get("enabled") is True
        items = _coerce_items(result.get("items")) if isinstance(result, dict) else []
        if not items:
            return
        with self._lock:
            self._queue.extend(items)
