from __future__ import annotations
import threading, uuid
from typing import Any
from PySide6.QtCore import QObject, Qt, QThread, Signal
from PySide6.QtWidgets import QApplication
from .dsh_backend import DshNotEnabledProvider, StreamEvent

class _Worker(QThread):
    delta_received=Signal(str); completed=Signal(str); failed=Signal(str); stopped_by_user=Signal()
    # 非正文事件：(kind, text)，kind 为 'reasoning'（思考过程）或 'status'（工具活动）
    activity_received=Signal(str,str)
    def __init__(self,provider,messages,config,cancel,parent=None):
        super().__init__(parent)
        self.provider=provider; self.messages=messages; self.config=config; self.cancel=cancel; self.parts=[]
        self._responses = []
        self._pending_block_break = False
    def cancel_response(self):
        self.cancel.set()
        for resp in list(self._responses):
            try: resp.close()
            except Exception: pass
    def run(self):
        try:
            stream_kwargs = {}
            import inspect
            sig = inspect.signature(self.provider.stream)
            if 'response_holder' in sig.parameters:
                stream_kwargs['response_holder'] = self._responses
            for text in self.provider.stream(self.messages,self.config,self.cancel,**stream_kwargs):
                if self.cancel.is_set(): self.stopped_by_user.emit(); return
                if isinstance(text,StreamEvent):
                    if text.text: self.activity_received.emit(text.kind,text.text)
                    # 正文被工具活动打断 = Web 侧的两个 text 块；Web 朗读按块 join('\n')，
                    # 这里补同一个换行，两端文本才能逐字一致（同文同键命中同一份 TTS 缓存）。
                    if self.parts: self._pending_block_break = True
                    continue
                if self._pending_block_break:
                    self._pending_block_break = False
                    text = "\n" + text
                self.parts.append(text); self.delta_received.emit(text)
            if self.cancel.is_set(): self.stopped_by_user.emit()
            else:
                result = ''.join(self.parts)
                if result.strip():
                    self.completed.emit(result)
                else:
                    self.failed.emit('模型未返回任何内容，请稍后重试或检查模型配置。')
        except Exception as exc:
            self.stopped_by_user.emit() if self.cancel.is_set() else self.failed.emit(str(exc))
class ChatService(QObject):
    started=Signal(str); delta=Signal(str,str); finished=Signal(str,str); error=Signal(str,str); stopped=Signal(str)
    # (request_id, kind, text)：kind='reasoning' 思考过程增量 / 'status' 工具活动进度
    activity=Signal(str,str,str)
    # 进程级「回复完成」订阅（念出回复等）：AppShell 注册一次，
    # 回调总在 GUI 线程执行（worker→本对象的链路全是 QueuedConnection）。
    _global_finished_listeners: list = []

    @classmethod
    def register_global_finished(cls, callback):
        if callback not in cls._global_finished_listeners:
            cls._global_finished_listeners.append(callback)

    @classmethod
    def unregister_global_finished(cls, callback):
        if callback in cls._global_finished_listeners:
            cls._global_finished_listeners.remove(callback)

    @classmethod
    def notify_global_finished(cls, text, *, session_id: str = '', entry: str = ''):
        """把一条**不经本对象**产出的 AI 回复送进同一个「回复完成」订阅。

        识屏问答 / 看看屏幕这类回复走的是视觉管线（``pet/vision.py``）而不是
        ``send()``，但用户看到的就是「AI 回复」——「念出回复」等进程级消费者必须
        一视同仁，否则开关只对聊天窗有效。调用方须在 GUI 线程调用。

        ``session_id`` / ``entry`` 是这条回复的**归属**（fork R24 追加：所有出声按
        所属档的 TTS 链）——订阅者据此让插件按那个档的配置念。收不收归属在订阅者
        的签名上判定（``_takes_scope``），只收一个参数的旧订阅者照旧只拿文本。
        """
        for cb in list(cls._global_finished_listeners):
            scoped = bool(session_id or entry) and cls._takes_scope(cb)
            try:
                cb(text, session_id=session_id, entry=entry) if scoped else cb(text)
            except Exception:
                pass

    @staticmethod
    def _takes_scope(callback) -> bool:
        """订阅者能不能收归属：有关键字参数 ``session_id`` / ``entry``，或收 ``**kwargs``。"""
        import inspect
        try:
            params = inspect.signature(callback).parameters.values()
        except (TypeError, ValueError):
            return False
        for param in params:
            if param.kind is inspect.Parameter.VAR_KEYWORD:
                return True
            if param.kind is inspect.Parameter.KEYWORD_ONLY and param.name in ('session_id', 'entry'):
                return True
        return False

    def __init__(self,provider=None,parent=None):
        super().__init__(parent)
        # 没给 provider = 没有可用后端：显式报「还没连接 DSH」（D124 之前这里默认
        # 落到上游的本地 provider；桌宠侧的本地路径已整体删除）
        self.provider=provider or DshNotEnabledProvider(); self._request_id=None; self._cancel=None; self._worker=None; self._workers=set()
        self._detached=False
        # 退出时先取消并短等在飞 worker，避免 QThread 运行中被销毁导致崩溃
        app = QApplication.instance()
        if app is not None:
            app.aboutToQuit.connect(self.shutdown)

    def shutdown(self) -> bool:
        # QThread 并非 daemon 线程，若在运行中被 Python GC 丢弃会触发 'QThread: Destroyed while running' 崩溃。
        # 因此取消并有界等待后，超时未退出的 worker 仍保留在 self._workers 集合中（不强行 clear/置空），
        # 等其 run() 结束后由 finished 信号自行 discard 回收引用。
        self.stop()
        for worker in list(self._workers):
            if hasattr(worker, "cancel_response") and callable(worker.cancel_response):
                try: worker.cancel_response()
                except Exception: pass
            elif hasattr(worker, "cancel") and worker.cancel is not None:
                worker.cancel.set()
            if worker.isRunning():
                worker.wait(1500)
        # 返回 True 表示全部退出，False 表示仍有 worker 在运行（供调用方参考）
        return not any(worker.isRunning() for worker in self._workers)
    @property
    def busy(self): return self._worker is not None and self._worker.isRunning()
    def has_running_workers(self) -> bool:
        """还有没有没退出的 worker（含已 stop、线程仍在校尾的）。

        关窗即销毁的路径靠它决定「现在删还是等 worker 退了再删」：QThread 运行中
        被销毁会直接崩进程。``busy`` 只看当前那一只，会被上一轮的收尾线程漏掉。
        """
        return any(worker.isRunning() for worker in list(self._workers))
    def detach(self) -> None:
        """销毁前摘线：worker 已发出但尚未投递的排队信号不许再进本对象。

        关窗即销毁（``pet/chat/lifecycle.py``）之后，worker 的排队回调可能落在
        本对象已删之后——那时 ``self.stopped.emit`` 会抛
        "Signal source has been deleted"。置位后 ``_current`` 恒 False，全部
        排队回调第一行就返回（含 ``_cleanup``，不碰任何 Qt 对象）。
        """
        self._detached = True
        self.stop()
    def send(self,messages:list[dict[str,Any]],config=None,request_id=None):
        """``config`` 是 provider 契约里的第三个入参位（DshProvider 不读它；
        测试替身可以放任意对象），D124 起产品调用方一律传 ``None``。"""
        self.stop(); rid=request_id or uuid.uuid4().hex; cancel=threading.Event()
        # D68：worker **过继给 QApplication**（C++ 持有，agent_link 的
        # _adopt_to_app_for_gc 同款）。它身上挂着 6 条 queued 回调、还有一条
        # 刚收尾的线程——无父子时 shiboken 会随最后一个 Python 引用直接删
        # C++ QThread，指向它的排队 QMetaCallEvent 转瞬悬垂（全量套件在
        # quick_chat close/processEvents 处崩原生的同族根因，台账 D68）。
        worker=_Worker(self.provider,messages,config,cancel,parent=QApplication.instance()); self._request_id=rid; self._cancel=cancel; self._worker=worker
        self._workers.add(worker)
        # 全部显式 QueuedConnection：worker 线程 emit 的信号若直连 lambda
        # 会在 worker 线程执行 _delta/_cleanup 等，与 GUI 线程的 busy()/
        # _request_id 读写构成数据竞态。队列投递保证回调只在 GUI 线程跑。
        worker.delta_received.connect(lambda text,rid=rid:self._delta(rid,text), Qt.QueuedConnection)
        worker.activity_received.connect(lambda kind,text,rid=rid:self._activity(rid,kind,text), Qt.QueuedConnection)
        worker.completed.connect(lambda text,rid=rid:self._finished(rid,text), Qt.QueuedConnection)
        worker.failed.connect(lambda text,rid=rid:self._error(rid,text), Qt.QueuedConnection)
        worker.stopped_by_user.connect(lambda rid=rid:self._stopped(rid), Qt.QueuedConnection)
        worker.finished.connect(lambda rid=rid:self._cleanup(rid), Qt.QueuedConnection)
        worker.finished.connect(lambda w=worker: self._release_worker(w), Qt.QueuedConnection)
        self.started.emit(rid); worker.start(); return rid
    def _release_worker(self, worker) -> None:
        """worker 收尾后的引用释放（D68）：先摘 set，再 deleteLater。

        deleteLater 的 DeferredDelete 排在该对象**全部已排队事件之后**按 FIFO
        送达——delta/completed/stopped/_cleanup 都先于销毁投递，绝不会把排队
        事件派发给已删对象。旧写法直接 discard：最后一个 Python 引用在 discard
        的派发栈内清零，无父 worker 被立即删 C++，同源排队事件随之悬垂。
        """
        if worker.isRunning():
            # finished 已发、线程仍在收尾的微小窗口：有界等一次；等不完就留在
            # _workers 里交给 shutdown()/退出兜底——绝不销毁还在运行的 QThread。
            worker.wait(300)
            if worker.isRunning():
                return
        self._workers.discard(worker)
        worker.deleteLater()
    def stop(self):
        if self._worker is not None:
            if hasattr(self._worker, "cancel_response") and callable(self._worker.cancel_response):
                try: self._worker.cancel_response()
                except Exception: pass
            elif hasattr(self._worker, "cancel") and self._worker.cancel is not None:
                self._worker.cancel.set()
        elif self._cancel is not None:
            self._cancel.set()
    def _current(self,rid): return (not self._detached) and rid==self._request_id
    def _delta(self,rid,text):
        if self._current(rid): self.delta.emit(rid,text)
    def _activity(self,rid,kind,text):
        if self._current(rid): self.activity.emit(rid,kind,text)
    def _finished(self,rid,text):
        if self._current(rid):
            self.finished.emit(rid,text)
            type(self).notify_global_finished(text,session_id=self._reply_session())
    def _reply_session(self) -> str:
        """刚完成这条回复所属的会话 id（「念出回复」据此按档选 TTS）；取不到给空串。

        只读 provider 身上**已经解析过**的缓存：不联网、不新建会话。回复刚在这里
        完成，它用的就是 provider 缓存的那一个会话。
        """
        cached=getattr(getattr(self,'provider',None),'cached_session',None)
        if not callable(cached): return ''
        try: return str(cached() or '')
        except Exception: return ''
    def _error(self,rid,text):
        if self._current(rid): self.error.emit(rid,text)
    def _stopped(self,rid):
        if self._current(rid): self.stopped.emit(rid)
    def _cleanup(self,rid):
        if self._current(rid): self._worker=None; self._cancel=None
