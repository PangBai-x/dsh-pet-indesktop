# -*- coding: utf-8 -*-
"""live 桌宠半表达侧（D67）：把 DSH 三窗 live 会话的新回复送到桌宠眼前。

设计稿 §14.3 item5 D67 小节的落地。分工：

* **大脑侧**（DSH 插件 live row，M6/D66）：弹幕→生成→回复落会话（`live:<房>:p0/p1/p2`）。
* **本模块**（桌宠侧）：3s 增量轮询三窗（seq 游标，只吃 assistant 行）→ 优先级仲裁
  （礼物 P0 > 主人 P1 > 弹幕 P2，同级 FIFO）→ 头顶气泡（来源徽标 + 分源配色）+
  朗读投喂（``ChatReplyReader`` 优先级队列）。

三条硬口径：

* **轮询即在线心跳**：轮询请求自带 ``x-pet-client-id``，插件在线门 ``clients(30)``
  因此恒非空 → live row 恢复生成；轮询停 30s 后在线门自动关闭 = 暂停生成，
  同一机制双向成立（§14.3 item5 裁定 2），桌宠不需要额外心跳端点。
* **聊天窗不动**（红线 6）：桌宠聊天窗只做"当前会话"，live 回复只走头顶气泡，
  绝不写进任何本地历史（本地零回写）。
* **呈现归桌宠、配置归插件**：是否朗读由插件 live 配置 ``speak`` 决定
  （``GET /pet/v1/live/status`` 每轮顺带取，fail-soft 保持上次值）；分源样式
  三套出厂配色写死本模块（样式配置面后置）。

线程模型：``LiveRelay``（QObject，住 GUI 线程）持有轮询逻辑与仲裁器；
``_LivePollWorker``（QThread）只做「周期调 ``poll_cycle()``」，产出经
``LiveArbiter``（锁保护的堆）交接，GUI 线程 ``drain()`` 消费——气泡与朗读
必须在主线程，仲裁顺序在消费侧成立。
"""

from __future__ import annotations

import heapq
import logging
import threading
import time
from dataclasses import dataclass
from typing import Any, Callable

from PySide6.QtCore import QObject, QThread, Signal

from .chat.dsh_backend import DshBackendError, DshProvider

logger = logging.getLogger(__name__)

#: 三窗 → 优先级与来源徽标（§14.3 item5：礼物 P0 > 主人 P1 > 弹幕 P2）。
PRIORITY_BY_WINDOW = {"p0": 0, "p1": 1, "p2": 2}
SOURCE_LABEL_BY_WINDOW = {"p0": "礼物·谢礼", "p1": "主人弹幕", "p2": "弹幕·回复"}
#: 三套出厂分源配色（写死桌宠；hex 直接进气泡边框/徽标样式，样式配置面后置）。
ACCENT_BY_WINDOW = {"p0": "#e8a33d", "p1": "#6fb7ff", "p2": "#8fd07a"}

#: 轮询周期（秒）。设计裁定 3s：比弹幕节奏快、比"在线门 30s"富余一个数量级。
POLL_SECONDS = 3.0
#: 单次拉历史页大小（与 DshProvider.fetch_history 上限同源）。
PAGE_LIMIT = 50
#: 积压深翻上限：一轮最多再补多少页（防异常会话把轮询线程拖死）。
GAP_FILL_MAX_PAGES = 5
#: 退避上限（乘数）；基础周期 × 乘数，封顶 10 分钟。
BACKOFF_MAX_MULTIPLIER = 200.0


def window_of(entry: str) -> str | None:
    """``live:<房>:<窗>`` → 窗段（p0/p1/p2）；非 live 入口 / 未知窗段 → None。"""
    parts = str(entry or "").split(":")
    if len(parts) != 3 or parts[0] != "live":
        return None
    window = parts[2]
    return window if window in PRIORITY_BY_WINDOW else None


@dataclass(frozen=True)
class LiveReplyEvent:
    """一条待呈现的 live 回复（仲裁队列的元素）。"""

    entry: str
    session_id: str
    text: str
    seq: int
    priority: int
    source_label: str
    #: 插件 live 配置 `speak` 快照（True = 可投喂朗读；气泡不受它影响）。
    speak: bool = True


class LiveArbiter:
    """P0>P1>P2、同级 FIFO 的出队器（§14.3 item5 输出仲裁器的消费侧）。

    线程安全：轮询线程 submit、GUI 线程 pop。忙线抑制不在这里——那是
    插件生成侧的事（设计稿 line 623：桌宠只排队）。
    """

    def __init__(self) -> None:
        self._heap: list[tuple[int, int, LiveReplyEvent]] = []
        self._lock = threading.Lock()
        self._seq = 0

    def submit(self, event: LiveReplyEvent) -> None:
        with self._lock:
            # seq 保证堆元组前两项唯一次序（同优先级 FIFO），event 永不参与比较。
            heapq.heappush(self._heap, (event.priority, self._seq, event))
            self._seq += 1

    def pop_next(self) -> LiveReplyEvent | None:
        with self._lock:
            if not self._heap:
                return None
            return heapq.heappop(self._heap)[2]

    def pending(self) -> int:
        with self._lock:
            return len(self._heap)


class _LivePollWorker(QThread):
    """只做周期的线程：``poll_cycle()`` 在本线程跑，产出经仲裁器交接。"""

    #: 有新事件入队 → 唤醒 GUI 线程 drain（跨线程 queued delivery）。
    arrived = Signal()

    def __init__(self, relay: "LiveRelay") -> None:
        super().__init__()
        self._relay = relay
        self._stop = threading.Event()

    def stop(self) -> None:
        self._stop.set()

    def run(self) -> None:
        while not self._stop.is_set():
            started = time.monotonic()
            self._relay.poll_cycle()
            if self._relay._arbiter.pending():
                self.arrived.emit()
            # 退避期按小片睡眠，保证 stop() 秒级响应（不卡退出）。
            delay = self._relay.poll_seconds * self._relay.backoff_multiplier
            deadline = started + delay
            while not self._stop.is_set():
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    break
                time.sleep(min(0.2, remaining))


class LiveRelay(QObject):
    """live 三窗轮询器 + 仲裁器（AppShell 进程级单例，功能门 + DSH 门双闸）。"""

    def __init__(
        self,
        *,
        on_reply: Callable[[LiveReplyEvent], None],
        settings_source: Callable[[], Any] | None = None,
        provider_factory: Callable[[], Any] | None = None,
        poll_seconds: float = POLL_SECONDS,
        page_limit: int = PAGE_LIMIT,
        parent: QObject | None = None,
    ) -> None:
        super().__init__(parent)
        self._on_reply = on_reply
        self._settings_source = settings_source or (lambda: None)
        self._provider_factory = provider_factory  # 测试注入；None = 按 settings 建 DshProvider
        self.poll_seconds = float(poll_seconds)
        self.page_limit = int(page_limit)
        self.backoff_multiplier = 1.0
        self._arbiter = LiveArbiter()
        # 实例属性刻意不叫 _provider（与方法重名会被属性遮蔽）。
        self._provider_instance: Any = None
        self._provider_key: tuple[str, str] | None | object = object()  # 强制首轮建
        self._cursors: dict[str, int] = {}
        self._speak = True
        self._worker: _LivePollWorker | None = None

    # ------------------------------------------------------------- 生命周期
    def start(self) -> None:
        if self._worker is not None:
            return
        worker = _LivePollWorker(self)
        worker.arrived.connect(self.drain)  # 跨线程 queued：drain 总在 GUI 线程
        self._worker = worker
        worker.start()

    def stop(self) -> None:
        worker = self._worker
        self._worker = None
        if worker is None:
            return
        worker.stop()
        worker.wait(3000)
        worker.deleteLater()

    def drain(self) -> int:
        """消费仲裁队列直到空（GUI 线程）：每条交给 on_reply，单条失败不丢队列。"""
        count = 0
        while True:
            event = self._arbiter.pop_next()
            if event is None:
                break
            count += 1
            try:
                self._on_reply(event)
            except Exception:
                logger.exception("live 回复呈现失败：%s", event.text[:40])
        return count

    # ------------------------------------------------------------- 轮询
    def poll_cycle(self) -> bool:
        """一轮轮询（worker 线程跑）：成功 True；顶层失败留痕 + 退避 False。"""
        try:
            self._poll_once()
        except Exception as exc:
            self.backoff_multiplier = min(self.backoff_multiplier * 2.0, BACKOFF_MAX_MULTIPLIER)
            logger.error("live 轮询失败（%.0fs 后重试）：%s", self.poll_seconds * self.backoff_multiplier, exc)
            return False
        self.backoff_multiplier = 1.0
        return True

    def _current_provider(self):
        """当前轮询用的 provider：配置变了就地重建（保存连接后 3s 内生效）。"""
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
            # 连接目标可能换了数据根：游标全部重置（新目标首轮重新定位，不回放）
            self._cursors.clear()
        return self._provider_instance

    def _poll_once(self) -> None:
        provider = self._current_provider()
        if provider is None:
            return  # DSH 未启用：静默等待（门没开，不是故障）
        sessions = provider.list_sessions()
        self._refresh_speak(provider)
        for row in sessions:
            entry = str(row.get("entry") or "")
            window = window_of(entry)
            session_id = str(row.get("sessionId") or "")
            if window is None or not session_id:
                continue
            try:
                self._poll_window(provider, entry, session_id, window)
            except DshBackendError as exc:
                # 单窗失败不拖垮别的窗：留痕续轮（顶层退避只对"枚举都拿不到"负责）
                logger.warning("live 窗 %s 拉取失败：%s", entry, exc)

    def _poll_window(self, provider, entry: str, session_id: str, window: str) -> None:
        rows = self._fetch_pages(provider, session_id)
        cursor = self._cursors.get(session_id)
        if cursor is None:
            # 首轮只定位尾部（历史里最大 seq，含 user 行），绝不回放旧回复。
            self._cursors[session_id] = max((int(r.get("seq") or 0) for r in rows), default=0)
            return
        new_cursor = cursor
        for row in sorted(rows, key=lambda r: int(r.get("seq") or 0)):
            seq = int(row.get("seq") or 0)
            if seq <= new_cursor:
                continue
            new_cursor = seq
            if row.get("role") != "assistant":
                continue  # 弹幕 user 行：不出气泡不朗读（游标照推）
            text = str(row.get("text") or "").strip()
            if not text:
                continue
            self._arbiter.submit(LiveReplyEvent(
                entry=entry,
                session_id=session_id,
                text=text,
                seq=seq,
                priority=PRIORITY_BY_WINDOW[window],
                source_label=SOURCE_LABEL_BY_WINDOW[window],
                speak=self._speak,
            ))
        self._cursors[session_id] = new_cursor

    def _fetch_pages(self, provider, session_id: str) -> list[dict]:
        """最新页起步；页满且最旧行高出游标一格以上时向更旧翻页补齐（有界）。"""
        rows = provider.fetch_history(session_id=session_id, before=None, limit=self.page_limit)
        if not rows:
            return []
        all_rows = list(rows)
        cursor = self._cursors.get(session_id)
        if cursor is None:
            return all_rows
        for _ in range(GAP_FILL_MAX_PAGES):
            if len(rows) < self.page_limit:
                break  # 没满页 = 这页就是全量历史，中间不可能有洞
            oldest = min(int(r.get("seq") or 0) for r in rows)
            if oldest <= cursor + 1:
                break  # 与游标接上了
            rows = provider.fetch_history(session_id=session_id, before=oldest, limit=self.page_limit)
            if not rows:
                break
            all_rows.extend(rows)
        return all_rows

    def _refresh_speak(self, provider) -> None:
        """插件 live 配置 speak 快照（fail-soft：读不到保持上次值——偏好不是数据）。"""
        live_status = getattr(provider, "live_status", None)
        if not callable(live_status):
            return
        try:
            status = live_status()
        except Exception:
            return
        if not isinstance(status, dict):
            return
        speak = status.get("speak")
        if isinstance(speak, bool):
            self._speak = speak
