# -*- coding: utf-8 -*-
"""聊天窗 DSH 元数据的后台预取（4.4.58）。

旧实现里开窗 / 窗口激活 / 改设置 / 发送前换档探测都在 GUI 线程直接
``urlopen``：DSH 没启动时每次拒绝连接约 2s（Windows 回环），一次开窗串行
两三个请求就会让窗口数秒到十几秒无响应；地址不可达时还要顶到 30s 超时。
这里只在后台线程发 DSH 请求，结果交给 ``_PrefetchedDshProvider`` 在原有
GUI 同步逻辑里回放——原逻辑不感知线程，行为不变，GUI 线程零网络。
"""
from __future__ import annotations

from .dsh_backend import DshBackendError


class DshPrefetch:
    """后台线程记录的一串调用结果（成功值或异常），供 GUI 线程按原键回放。"""

    def __init__(self):
        self._items = {}

    def record(self, key, call):
        try:
            value = call()
        except Exception as exc:  # noqa: BLE001 - 原样回放给 GUI 侧既有 except
            self._items[key] = ("err", exc)
            return None
        self._items[key] = ("ok", value)
        return value

    def has(self, key) -> bool:
        return key in self._items

    def succeeded(self, key) -> bool:
        item = self._items.get(key)
        return bool(item and item[0] == "ok")

    def consume(self, key):
        item = self._items.get(key)
        if item is None:
            # 未预取的调用绝不能在 GUI 线程补发网络请求：显式失败，不静默卡住
            raise DshBackendError(f"DSH 同步未预取 {key!r}（后台线程才允许联网）")
        status, value = item
        if status == "err":
            raise value
        return value


def live_session_ids(rows, allowed_entries) -> set[str]:
    """映射行 → 桌宠四入口当前存活的 sessionId 集合。"""
    live: set[str] = set()
    for row in rows or []:
        if not isinstance(row, dict):
            continue
        entry = str(row.get("entry") or "")
        session_id = str(row.get("sessionId") or "")
        if entry in allowed_entries and session_id:
            live.add(session_id)
    return live


def prefetch_sync(provider, entry: str, *, allowed_entries, page_size: int = 50) -> DshPrefetch:
    """预取开窗/刷新对齐 DSH 所需的全部调用。

    顺序对齐 ``ChatWindow._sync_from_dsh_now``：
    list_sessions → resolve(force=False) → fetch_history(bound)；
    仅当绑定会话不在存活集合里（或解析失败）才补 resolve(force=True)
    以及它对应的历史。代理回放时不会再发任何网络请求。
    """
    pf = DshPrefetch()
    rows = pf.record(("list_sessions",), provider.list_sessions)
    if not pf.succeeded(("list_sessions",)):
        return pf
    live = live_session_ids(rows, allowed_entries)
    sid = pf.record(
        ("resolve", entry, False),
        lambda: provider.resolve_session(force=False, entry=entry),
    )
    if pf.succeeded(("resolve", entry, False)) and sid:
        pf.record(
            ("history", str(sid)),
            lambda: provider.fetch_history(session_id=sid, limit=page_size),
        )
    if not sid or str(sid) not in live:
        sid2 = pf.record(
            ("resolve", entry, True),
            lambda: provider.resolve_session(force=True, entry=entry),
        )
        if pf.succeeded(("resolve", entry, True)) and sid2 and str(sid2) != str(sid):
            pf.record(
                ("history", str(sid2)),
                lambda: provider.fetch_history(session_id=sid2, limit=page_size),
            )
    return pf


def prefetch_history(provider, session_id: str, *, page_size: int = 50) -> DshPrefetch:
    """预取「切到某条会话」需要的历史（4.4.78：切会话不得在 GUI 线程联网）。"""
    pf = DshPrefetch()
    pf.record(
        ("history", str(session_id)),
        lambda: provider.fetch_history(session_id=session_id, limit=page_size),
    )
    return pf


def prefetch_slot_check(
    provider, entry: str, current_session_id: str, *, page_size: int = 50,
) -> DshPrefetch:
    """预取发送前/窗口激活时的换档探测（resolve(force=True) + 换档后的绑定与历史）。"""
    pf = DshPrefetch()
    sid = pf.record(
        ("resolve", entry, True),
        lambda: provider.resolve_session(force=True, entry=entry),
    )
    if not pf.succeeded(("resolve", entry, True)) or not sid:
        return pf
    if str(sid) == str(current_session_id or ""):
        return pf
    # 换档了：原流程会 _bind_chat_session（再 resolve(force=False) + 拉历史）
    # 并补一次会话映射投影（list_sessions）
    pf.record(
        ("resolve", entry, False),
        lambda: provider.resolve_session(force=False, entry=entry),
    )
    pf.record(
        ("history", str(sid)),
        lambda: provider.fetch_history(session_id=sid, limit=page_size),
    )
    pf.record(("list_sessions",), provider.list_sessions)
    return pf


class PrefetchedDshProvider:
    """把后台预取结果伪装成 provider（GUI 线程回放，零网络）。

    未预取的方法/键显式抛 ``DshBackendError``；读缓存与会话钉选这类无网络
    动作委托给真实 provider。
    """

    def __init__(self, real, prefetch: DshPrefetch):
        self._real = real
        self._prefetch = prefetch

    @property
    def settings(self):
        return getattr(self._real, "settings", None)

    def list_sessions(self):
        return self._prefetch.consume(("list_sessions",))

    def _entry_channel(self, entry) -> str:
        if entry is not None:
            return str(entry)
        return str(getattr(self.settings, "entry", "") or "")

    def resolve_session(self, force: bool = False, entry: str | None = None):
        channel = self._entry_channel(entry)
        key = ("resolve", channel, bool(force))
        if not self._prefetch.has(key):
            # 调用方省略 entry 时按默认入口再匹配一次（同一请求的另一种写法）
            alt = ("resolve", self._entry_channel(None), bool(force))
            if self._prefetch.has(alt):
                key = alt
        return self._prefetch.consume(key)

    def fetch_history(self, session_id=None, before: int | None = None, limit: int = 50):
        return self._prefetch.consume(("history", str(session_id or "")))

    def pin_session(self, session_id: str) -> None:
        pin = getattr(self._real, "pin_session", None)
        if callable(pin):
            pin(session_id)

    def session_title(self) -> str:
        fn = getattr(self._real, "session_title", None)
        return fn() if callable(fn) else ""

    def __getattr__(self, name):
        return getattr(self._real, name)
