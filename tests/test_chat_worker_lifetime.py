# -*- coding: utf-8 -*-
"""ChatService worker 生命周期守卫（D68）。

背景：全量套件曾在 ``test_quick_chat::test_switch_character_*`` 的
``close()/processEvents`` 处崩原生（D54，当时用 conftest ``gc.freeze()`` 绕过）。
同族机理 = 无父子 QObject 只被 Python 引用持有，shiboken 随最后一个引用 /
循环 GC 删 C++ 对象，而 Qt 侧仍有排队事件指向它 → 派发即访问已释放内存
（``docs/PR-REPORT-QT-LIFECYCLE-CRASH-FAMILY-2026-10-04.md`` 的实锤栈）。

D68 根治：``_Worker`` 过继给 QApplication（C++ 持有，agent_link
``_adopt_to_app_for_gc`` 同款）；``finished`` 的释放改 ``_release_worker``
（discard + ``deleteLater``——DeferredDelete 排在该对象全部已排队事件之后按
FIFO 送达，销毁时序安全）。本文件用确定性时序钉住两条不变量：

1. **C++ 生死不由 Python 引用决定**：释放派发后 worker 只剩自锚环，
   ``gc.collect()`` 收走 wrapper 但 C++ 必须存活（``destroyed`` 不发）；
2. **释放时序**：业务回调（delta/finished/cleanup）先于释放派发，
   worker 经 DeferredDelete 在最后销毁（无泄漏、无悬垂）。
"""

from __future__ import annotations

import gc
import time

import pytest
import shiboken6
from PySide6.QtCore import QEvent
from PySide6.QtWidgets import QApplication

from pet.chat.service import ChatService


def _get_app():
    return QApplication.instance() or QApplication([])


def _pump_until(predicate, timeout_ms: int = 5000) -> bool:
    """推进事件循环直到 predicate 成立（禁固定 sleep 猜时序，轮询 + 宽预算）。"""
    app = _get_app()
    deadline = time.monotonic() + timeout_ms / 1000.0
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return True
        time.sleep(0.01)
    return bool(predicate())


def _flush_deferred_delete(app) -> None:
    """只冲刷 DeferredDelete（按事件类型定向，不派发其它排队事件）。"""
    app.sendPostedEvents(None, QEvent.Type.DeferredDelete)


class _InstantProvider:
    """立即吐两句就收工：产生「delta×2 → finished → 清理 → 释放」全链。"""

    def stream(self, messages, config, cancel):
        yield "第一句。"
        yield "第二句。"


def _make_sent_service(chunks_seen=None):
    """一个已 send、供各用例接手的 (service, worker)。"""
    service = ChatService(provider=_InstantProvider())
    if chunks_seen is not None:
        service.delta.connect(lambda rid, text: chunks_seen.append(text))
    rid = service.send([{"role": "user", "content": "问"}], None)
    worker = service._worker
    assert worker is not None, "send 必须创建 worker"
    return service, worker


def test_worker_cpp_lifetime_survives_gc_after_release():
    """释放（_release_worker）已派发后，GC 不得删 C++ worker；真删只走 DeferredDelete。

    实证（D68）：PySide6 的 functor 连接被 GlobalReceiver 强持
    （``lambda w=worker`` → wrapper），worker wrapper 在释放后仍经该链可达——
    修复前它既不被 GC 收也不被引用计数删，成为**僵尸永生**（每条消息漏一只
    QThread，全量套件累积成百上千只）；无父 + 无 deleteLater 意味着 C++ 生命
    周期完全悬空。修复后：C++ 归 QApplication 持有 + deleteLater 排队，真删
    只发生在 DeferredDelete 送达时（安全时点）。
    """
    app = _get_app()
    service, worker = _make_sent_service()
    destroyed: list[int] = []
    worker.destroyed.connect(lambda: destroyed.append(1))
    # 投递完全部排队事件（含 _cleanup 与 _release_worker）
    assert _pump_until(lambda: not service._workers), "worker 应经释放回调离开 _workers"
    assert service._worker is None, "_cleanup 先于释放跑（rid 匹配时清当前槽）"
    # 释放后强收两轮 GC（GlobalReceiver 持链是否断由 PySide 决定，
    # 无论哪种结果都不许 C++ 在此处死）
    gc.collect()
    gc.collect()
    assert destroyed == [], "GC 不得删 C++ worker（app 持有）；shiboken 随引用删 C++ 的旧形状被禁"
    # 正常释放路径收尾：DeferredDelete 送达 → C++ 真删（无泄漏、无僵尸）
    _flush_deferred_delete(app)
    assert destroyed == [1], "DeferredDelete 送达后 C++ worker 必须销毁（修复前僵尸永生）"


def test_worker_business_events_delivered_before_release():
    """业务回调先于释放派发；释放经 DeferredDelete 收尾（时序不变量）。"""
    app = _get_app()
    seen: list[str] = []
    service, worker = _make_sent_service(chunks_seen=seen)
    finished: list[bool] = []
    service.finished.connect(lambda rid, text: finished.append(True))
    assert _pump_until(lambda: not service._workers)
    assert seen == ["第一句。", "第二句。"], "delta 全部先于释放投递"
    assert finished == [True], "finished 先于释放投递"
    assert service._worker is None
    assert shiboken6.isValid(worker), "释放已排但 DeferredDelete 未冲刷前 C++ 仍存活"
    _flush_deferred_delete(app)
    assert not shiboken6.isValid(worker), "冲刷后 worker 必须真删（无泄漏）"


def test_worker_is_owned_by_qt_app_not_python():
    """send 出的 worker 必须有 Qt 父（QApplication）——无父子即同族风险形状。"""
    _get_app()
    from PySide6.QtCore import QObject

    service, worker = _make_sent_service()
    try:
        assert worker.parent() is not None, "D68：worker 必须过继给 QApplication（C++ 持有）"
        assert isinstance(worker.parent(), QObject)
    finally:
        _pump_until(lambda: not service._workers)
        _flush_deferred_delete(_get_app())


def test_in_flight_worker_cancel_path_still_releases():
    """stop/cancel 路径（切角色在途丢弃）同样走 释放回调 + DeferredDelete。"""
    app = _get_app()
    service, worker = _make_sent_service()
    worker.cancel_response()
    assert _pump_until(lambda: not service._workers), "取消路径的 stopped→cleanup→释放链也要走完"
    assert shiboken6.isValid(worker), "排队事件未冲刷完不许销毁"
    _flush_deferred_delete(app)
    assert not shiboken6.isValid(worker)
