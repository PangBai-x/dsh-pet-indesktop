# -*- coding: utf-8 -*-
"""语音输入（M3.3，设计稿 D17）：三热键开关式 —— 录音开关 / 发送 / 截图并发送。

归属与纪律：

- **桌宠只录音 + 上传，STT 全在 DSH core**（红线 8：AI 配置在插件侧；§11.3
  SttProvider 链）。本模块不识别任何语音，只把 16k 单声道 PCM 包成 wav 交给
  :meth:`~pet.chat.dsh_backend.DshProvider.send_voice`。
- **三热键**（出厂不绑，D90；用户自己到「常规 → 快捷键」绑，``hotkey_spec``
  放行 F 区裸键）：
  录音开关（**空闲时连按两下**才开录——D47 防误触；**录音中再按 = 取消并丢弃**）、
  发送（**录音中先结束录音再发送**）、
  截图并发送（同前，**发送那刻**截全屏，图 + 转写同一条消息进视觉路由）。
  **结束录音由发送判定**（2026-11-24 D17 改版）；待发送只在发送失败后保留
  （F10 重试），**到录音上限 = 整段取消丢弃**。
- **录音期间气泡常驻**（``bubble_hold``）：开始录音的提示不自动消失，取消/发送/
  到上限时由结果提示替换收尾。
- **录音期间暂停 TTS**（防扬声器漏音进麦克风）：经
  :meth:`pet.voice.chime_service.VoiceChimeService.pause_for_recording` 注入的
  钩子，不属于本模块的知识。
- **失败显式**（红线 7）：设备占用/错误、DSH 未连接、截图失败、STT 失败全部
  冒泡提示；发送失败的音频**保留待发**（F10 可重试），绝不静默丢弃。
- **到录音上限 = 取消整段并丢弃**（2026-11-24 用户口径：不截断保留、不自动发送）；
  气泡显式说明上限值。

可测性接缝（与 ``hotkeys`` 的 user32 替身同一纪律）：

- 音频源 = 注入工厂（生产 :func:`qt_audio_source_factory` 包 ``QAudioSource``
  push 模式；测试喂字节的手工替身）。
- 发送 = 注入 ``provider_factory``（生产：``config.chat_settings().dsh``；测试
  的假 provider；``None`` = DSH 未启用的显式语义）。
- 截图 / 气泡 / 朗读 = 注入回调。
"""

from __future__ import annotations

import array
import logging
import struct
import threading
import time
from typing import Callable, NamedTuple

from PySide6.QtCore import QObject, Signal

logger = logging.getLogger(__name__)

#: 录音参数（D17：仅麦克风，16k 单声道 16bit PCM，wav 直进无需压码——§11.3 chat-audio 形态原生收 wav）
SAMPLE_RATE = 16000
CHANNELS = 1
SAMPLE_BITS = 16

#: 录音上限（D17）：60s 自动停。
MAX_RECORD_SECONDS = 60.0

#: 「开始录音」双击确认窗口（D47，2026-11-26 用户口径：防误触）。
#: 只作用于**空闲时开始录音**；录音中取消 / 发送 / 截图发送仍单击立即执行。
CONFIRM_WINDOW_MS = 600.0

_CapPerSecond = SAMPLE_RATE * CHANNELS * (SAMPLE_BITS // 8)

#: 判定「录到声音」的门槛（2026-12-19 用户实测：没说话直接发送时 STT 会把静音
#: 幻觉成一句「你好」）：PCM 至少 100ms，且峰值达到 SILENCE_PEAK_THRESHOLD
#: （s16 满幅 32768，200 ≈ -44 dBFS——正常说话远高于此，纯环境底噪低于此）。
MIN_SPEECH_PCM_BYTES = SAMPLE_RATE * (SAMPLE_BITS // 8) // 10
SILENCE_PEAK_THRESHOLD = 200


def wav_has_speech(wav: bytes) -> bool:
    """录音 wav 里是否真的录到了声音；空录音/纯静音 → ``False``。

    只看 44 字节标准头之后的 s16le PCM：不足 ``MIN_SPEECH_PCM_BYTES`` 或峰值
    低于 ``SILENCE_PEAK_THRESHOLD`` 都按「没录到内容」处理——控制器据此不发
    STT（普通发送提示无可发送内容；截图并发送只发截图）。
    """
    if not wav or len(wav) <= 44:
        return False
    pcm = wav[44:]
    usable = len(pcm) - (len(pcm) % 2)
    if usable < MIN_SPEECH_PCM_BYTES:
        return False
    samples = array.array("h")
    samples.frombytes(pcm[:usable])
    if samples.itemsize != 2:  # pragma: no cover - 平台字宽异常时退回逐字节判定
        return any(abs(byte - 128) >= 8 for byte in pcm[:usable])
    if not samples:
        return False
    return max(max(samples), -min(samples)) >= SILENCE_PEAK_THRESHOLD


def pcm_to_wav(pcm: bytes, *, sample_rate: int = SAMPLE_RATE, channels: int = CHANNELS,
               bits: int = SAMPLE_BITS) -> bytes:
    """裸 PCM（s16le）→ 标准 44 字节头 wav（桌宠录音直进，插件侧 parseWavHeader 校验）。"""
    byte_rate = sample_rate * channels * (bits // 8)
    block_align = channels * (bits // 8)
    header = struct.pack(
        "<4sI4s4sIHHIIHH4sI",
        b"RIFF", 36 + len(pcm), b"WAVE",
        b"fmt ", 16, 1, channels, sample_rate, byte_rate, block_align, bits,
        b"data", len(pcm),
    )
    return header + pcm


class Decision(NamedTuple):
    """状态机一步的裁决：``state`` 新状态 / ``effect`` 动作（None = 无）/ ``error``。"""
    state: str
    effect: str | None
    error: str | None = None


class VoiceStateMachine:
    """录音/发送的生命周期状态机（纯逻辑，零 Qt）。

    idle → (toggle) → recording → (toggle) → idle（**取消并丢弃**，D17 2026-11-24）
    recording → (send/capture_send) → 控制器先停录音收 wav → sending
    recording → 到上限 → idle（整段取消丢弃，不经 pending）
    pending（仅发送失败保留）→ (send/capture_send) → sending
    pending → (toggle) → recording（重新录，上一段丢弃）
    sending → 成功 → idle；失败 → pending（音频保留，可重试）。
    """

    IDLE = "idle"
    RECORDING = "recording"
    PENDING = "pending"
    SENDING = "sending"

    def __init__(self, state: str = IDLE) -> None:
        self.state = state

    def reset(self, state: str) -> None:
        """外部回滚/收敛（启动失败、发送收尾等由控制器裁定的路径）。"""
        self.state = state

    def force_sending(self) -> None:
        self.state = self.SENDING

    def fail_send(self) -> Decision:
        prev = self.state
        if prev != self.SENDING:
            return Decision(prev, None, "not_sending")
        self.state = self.PENDING
        return Decision(self.PENDING, None)

    def succeed_send(self) -> Decision:
        prev = self.state
        if prev != self.SENDING:
            return Decision(prev, None, "not_sending")
        self.state = self.IDLE
        return Decision(self.IDLE, None)

    def toggle_record(self) -> Decision:
        if self.state == self.IDLE:
            self.state = self.RECORDING
            return Decision(self.RECORDING, "start")
        if self.state == self.RECORDING:
            # 2026-11-24 改版：录音中再按 = 取消（直接丢弃），不再进待发送
            self.state = self.IDLE
            return Decision(self.IDLE, "cancel")
        if self.state == self.PENDING:
            self.state = self.RECORDING
            return Decision(self.RECORDING, "start_overwrite")
        # sending：字节已被发送方持有，开始新一轮录音是安全的
        self.state = self.RECORDING
        return Decision(self.RECORDING, "start_overwrite")

    def send(self) -> Decision:
        if self.state == self.PENDING:
            self.state = self.SENDING
            return Decision(self.SENDING, "send")
        if self.state == self.RECORDING:
            # 结束由发送判定：控制器先停录音（收 wav）再回到本机发
            return Decision(self.RECORDING, "stop_send")
        if self.state == self.SENDING:
            return Decision(self.SENDING, None, "in_flight")
        return Decision(self.IDLE, None, "no_pending")

    def capture_send(self) -> Decision:
        if self.state == self.PENDING:
            self.state = self.SENDING
            return Decision(self.SENDING, "capture_send")
        if self.state == self.RECORDING:
            return Decision(self.RECORDING, "stop_capture_send")
        if self.state == self.SENDING:
            return Decision(self.SENDING, None, "in_flight")
        return Decision(self.IDLE, None, "no_pending")


class VoiceRecorder(QObject):
    """麦克风录音器（QAudioSource push 模式的接缝封装）。

    ``source_factory`` 返回统一接缝的小对象：``start() → io``（io 有
    ``readyRead`` 信号与 ``readAll() -> bytes``）、``stop()``、``error() → str|None``。
    生产实现见 :func:`qt_audio_source_factory`；测试注入喂字节替身。

    信号：``stopped(bytes)``（wav 全量）/ ``failed(str)``（设备错误，显式）。
    """

    stopped = Signal(bytes)
    failed = Signal(str)
    #: 到录音上限自动取消（整段丢弃）：消息给控制器做显式气泡，不产出 wav。
    auto_cancelled = Signal(str)

    def __init__(self, *, max_seconds: float = MAX_RECORD_SECONDS,
                 source_factory: Callable[[], object] | None = None,
                 pause_hook: Callable[[], None] | None = None,
                 resume_hook: Callable[[], None] | None = None,
                 parent: QObject | None = None) -> None:
        QObject.__init__(self, parent)
        # 只防非正值（0/负数 = 配置错误）；下限不设"合理值"夹紧——上限语义交给调用方
        seconds = float(max_seconds)
        self._max_seconds = seconds if seconds > 0 else MAX_RECORD_SECONDS
        self._source_factory = source_factory or qt_audio_source_factory
        self.pause_hook = pause_hook
        self.resume_hook = resume_hook
        self._source: object | None = None
        self._io: object | None = None
        self._pcm = bytearray()
        self._cap_bytes = int(self._max_seconds * _CapPerSecond)
        self._recording = False
        self._paused_once = False

    # ------------------------------------------------------------ 状态
    @property
    def recording(self) -> bool:
        return self._recording

    @property
    def captured_bytes(self) -> int:
        return len(self._pcm)

    def set_max_seconds(self, seconds: float) -> None:
        """更新录音上限（下一次 start 生效；非法值忽略）。"""
        try:
            value = float(seconds)
        except (TypeError, ValueError, OverflowError):
            return
        if value > 0:
            self._max_seconds = value

    # ------------------------------------------------------------ 生命周期
    def start(self) -> bool:
        """开始录音。False = 已在录（不重启）或启动失败（失败细节走 ``failed``）。"""
        if self._recording:
            return False
        self._pcm = bytearray()
        self._cap_bytes = int(self._max_seconds * _CapPerSecond)
        try:
            source = self._source_factory()
            io = source.start()
        except Exception as exc:  # noqa: BLE001 - 设备失败必须冒泡（红线 7）
            logger.warning("语音输入：录音启动失败：%s", exc)
            self._release_pause()
            self.failed.emit(f"录音启动失败：{exc}")
            return False
        self._source = source
        self._io = io
        self._recording = True
        if self.pause_hook is not None and not self._paused_once:
            self.pause_hook()
            self._paused_once = True
        io.readyRead.connect(self._on_ready_read)
        return True

    def stop(self) -> None:
        """停止并产出 wav（幂等：没在录就是无操作）。"""
        if not self._recording:
            return
        self._recording = False
        if self._io is not None:
            try:
                self._io.readyRead.disconnect(self._on_ready_read)
            except Exception:  # noqa: BLE001 - 替身/已销毁时尽力而为
                pass
        error = self._source_error()
        try:
            self._source.stop()
        except Exception:  # noqa: BLE001
            logger.debug("语音输入：录音源 stop 异常", exc_info=True)
        self._io = None
        self._source = None
        self._release_pause()
        if error:
            self.failed.emit(f"录音设备错误：{error}")
            return
        self.stopped.emit(pcm_to_wav(bytes(self._pcm)))

    def cancel(self) -> None:
        """取消录音：停设备并丢弃已采集内容（不产 wav、不发 stopped；幂等）。"""
        if not self._recording:
            return
        self._recording = False
        if self._io is not None:
            try:
                self._io.readyRead.disconnect(self._on_ready_read)
            except Exception:  # noqa: BLE001 - 替身/已销毁时尽力而为
                pass
        try:
            self._source.stop()
        except Exception:  # noqa: BLE001
            logger.debug("语音输入：录音源 stop 异常", exc_info=True)
        self._io = None
        self._source = None
        self._pcm = bytearray()
        self._release_pause()

    def shutdown(self) -> None:
        """退出收口：丢弃在录内容（幂等）。"""
        self.cancel()

    # ------------------------------------------------------------ 内部
    def _release_pause(self) -> None:
        if self._paused_once and self.resume_hook is not None:
            self.resume_hook()
        self._paused_once = False

    def _source_error(self) -> str | None:
        try:
            return self._source.error() if self._source is not None else None
        except Exception:  # noqa: BLE001 - 替身无 error() 时按无错处理
            return None

    def _on_ready_read(self) -> None:
        if not self._recording or self._io is None:
            return
        try:
            data = self._io.readAll()
        except Exception as exc:  # noqa: BLE001
            self._recording = False
            self._release_pause()
            self.failed.emit(f"录音读取失败：{exc}")
            return
        if not data:
            return
        self._pcm += data
        error = self._source_error()
        if error:
            self._recording = False
            try:
                self._source.stop()
            except Exception:  # noqa: BLE001
                pass
            self._io = None
            self._source = None
            self._release_pause()
            self.failed.emit(f"录音设备错误：{error}")
            return
        if len(self._pcm) >= self._cap_bytes:
            # 到上限（2026-11-24 用户口径）：整段取消丢弃，不截断保留、不进待发送
            self.cancel()
            self.auto_cancelled.emit(
                f"⏱ 已到录音上限（{self._max_seconds:g} 秒），本次录音已取消丢弃")


def qt_audio_source_factory():
    """生产音频源：``QAudioSource``（默认麦克风，16k 单声道 Int16，push 模式）。

    统一接缝：``start() → self``（self 充当 io：``readyRead`` 信号 +
    ``readAll() -> bytes``）、``stop()``、``error() → str|None``。QtMultimedia
    惰性导入（打包已收集，见 scripts/build_onedir.ps1 --collect-all）。
    """
    from PySide6.QtMultimedia import QAudioFormat, QMediaDevices, QAudioSource

    fmt = QAudioFormat()
    fmt.setSampleRate(SAMPLE_RATE)
    fmt.setChannelCount(CHANNELS)
    fmt.setSampleFormat(QAudioFormat.SampleFormat.Int16)
    device = QMediaDevices.defaultAudioInput()
    if device is None or device.isNull():
        raise RuntimeError("没有可用的麦克风设备（可能被占用或被系统禁用）")
    return _QtAudioSourceAdapter(QAudioSource(device, fmt))


class _QtAudioSourceAdapter(QObject):
    """QAudioSource 的统一接缝适配（start/stop/error/readAll 一致口径）。"""

    def __init__(self, source) -> None:
        QObject.__init__(self)
        self._source = source
        self._io = None

    def start(self):  # noqa: A003 - 接缝同名
        self._io = self._source.start()
        return self

    @property
    def readyRead(self):  # noqa: N802 - QIODevice 同名信号
        return self._io.readyRead

    def readAll(self) -> bytes:  # noqa: N802 - QIODevice 同名
        if self._io is None:
            return b""
        return bytes(self._io.readAll())

    def stop(self) -> None:
        try:
            self._source.stop()
        except Exception:  # noqa: BLE001 - 设备已消失时尽力而为
            logger.debug("语音输入：QAudioSource.stop 异常", exc_info=True)

    def error(self) -> str | None:
        from PySide6.QtMultimedia import QAudio

        status = self._source.error()
        if status == QAudio.Status.NoError:
            return None
        text = {
            QAudio.Status.OpenError: "无法打开录音设备（可能被其他程序占用）",
            QAudio.Status.IOError: "录音设备读写错误",
            QAudio.Status.UnderrunError: "录音数据欠载",
            QAudio.Status.FatalError: "录音设备致命错误",
        }.get(status)
        return text or f"录音设备错误（{status}）"


class VoiceInputController(QObject):
    """语音输入编排：状态机 × 录音器 × 发送（provider）× 反馈（气泡/朗读）。

    热键回调 = :meth:`on_record_toggle` / :meth:`on_send` / :meth:`on_capture_send`；
    全部可从任意入口安全调用（内部按状态机裁决，不满足的动作显式冒泡）。

    反馈契约：``notice``（状态/错误提示文本）与 ``reply_ready``（完整回复文本）
    两个信号 + 注入的 ``bubble`` / ``speaker`` 回调。发送在工作线程跑
    （``send_inline=True`` 时同线程直跑，测试用），结果信号回 GUI 线程收口。
    """

    notice = Signal(str)
    reply_ready = Signal(str)
    state_changed = Signal(str)
    send_failed = Signal(str)
    send_completed = Signal(str)

    def __init__(self, *, provider_factory: Callable[[], object | None],
                 screenshot_fn: Callable[[], bytes | None] | None = None,
                 speaker: Callable[[str], None] | None = None,
                 bubble: Callable[[str], None] | None = None,
                 bubble_hold: Callable[[str], None] | None = None,
                 recorder_factory: Callable[[], VoiceRecorder] | None = None,
                 max_seconds: float = MAX_RECORD_SECONDS,
                 send_inline: bool = False,
                 confirm_window_ms: float = CONFIRM_WINDOW_MS,
                 clock: Callable[[], float] | None = None,
                 parent: QObject | None = None) -> None:
        QObject.__init__(self, parent)
        self._provider_factory = provider_factory
        self._screenshot_fn = screenshot_fn
        self._speaker = speaker
        self._bubble = bubble
        self._bubble_hold = bubble_hold
        self._recorder_factory = recorder_factory
        self._max_seconds = max_seconds
        self._send_inline = bool(send_inline)
        # D47：开始录音要连按两下。窗口 <= 0 = 关闭确认（退回单击即开录）。
        try:
            window = float(confirm_window_ms)
        except (TypeError, ValueError, OverflowError):
            window = CONFIRM_WINDOW_MS
        self._confirm_window = max(0.0, window) / 1000.0
        self._clock = clock or time.monotonic
        #: 首击时间戳（None = 未处于待确认状态）；可注入 clock 以便零等待测试。
        self._record_armed_at: float | None = None
        self._sm = VoiceStateMachine()
        self._recorder: VoiceRecorder | None = None
        self._pending_wav: bytes | None = None
        self._provider: object | None = None
        self._record_failed = False
        self._state_before_record: str = VoiceStateMachine.IDLE
        self._cancel_event = threading.Event()
        self.send_failed.connect(self._on_send_failed)
        self.send_completed.connect(self._on_send_completed)

    # ------------------------------------------------------------ 状态
    @property
    def state(self) -> str:
        return self._sm.state

    def set_max_seconds(self, seconds: float) -> None:
        """设置变化后更新上限（下一次录音生效；当前录音不收口）。"""
        try:
            value = float(seconds)
        except (TypeError, ValueError, OverflowError):
            return
        if value <= 0:
            return
        self._max_seconds = value
        if self._recorder is not None:
            self._recorder.set_max_seconds(value)

    # ------------------------------------------------------------ 热键回调
    def on_record_toggle(self) -> None:
        """录音键：空闲时**连按两下**才开录（D47 防误触）；录音中单击即取消。"""
        if self._sm.state == VoiceStateMachine.IDLE and not self._confirm_record_press():
            return
        self._record_armed_at = None
        decision = self._sm.toggle_record()
        if decision.effect in ("start", "start_overwrite"):
            self._start_recording(decision.effect == "start_overwrite")
        elif decision.effect == "cancel":
            self._cancel_recording()

    def _confirm_record_press(self) -> bool:
        """空闲态下的首击确认：True = 可以开录（窗口内第二击，或确认已关闭）。

        - 窗口 <= 0：不确认，直接开录（旧行为，测试/兼容用）。
        - 首击：记时间戳 + 气泡提示，状态机不动。
        - 窗口内第二击：放行。
        - 超时后再按：当作新的首击（重新计时 + 再提示），绝不「隔很久后一按就录」。
        """
        if self._confirm_window <= 0:
            return True
        now = self._clock()
        armed = self._record_armed_at
        if armed is not None and 0 <= now - armed <= self._confirm_window:
            return True
        self._record_armed_at = now
        self._emit_notice("再按一次录音键开始录音（防误触）")
        return False

    def on_send(self) -> None:
        self._record_armed_at = None
        self._handle_send(with_screenshot=False)

    def on_capture_send(self) -> None:
        self._record_armed_at = None
        self._handle_send(with_screenshot=True)

    def _handle_send(self, *, with_screenshot: bool) -> None:
        """F10/F11：录音中先结束录音（收 wav），再走发送；其余状态按状态机裁决。"""
        if self._sm.state == VoiceStateMachine.RECORDING:
            if not self._finish_recording_for_send():
                return
        decision = self._sm.capture_send() if with_screenshot else self._sm.send()
        if decision.error is not None:
            if decision.error == "no_pending":
                self._handle_no_pending(with_screenshot=with_screenshot)
                return
            self._reject(decision.error)
            self._commit()
            return
        if not self._pending_wav:
            self._handle_no_pending(with_screenshot=with_screenshot)
            return
        self._dispatch_send(with_screenshot=with_screenshot)

    def _handle_no_pending(self, *, with_screenshot: bool) -> None:
        """没有可发送的录音（没录 / 没录到声音）。

        2026-12-19 用户口径：普通发送显式提示「无可发送内容」；「截图并发送」
        不要求先录音——只截屏发过去（不再把静音送 STT 换回一句「你好」）。
        """
        if with_screenshot:
            self._dispatch_screenshot_only()
            return
        self._sm.reset(VoiceStateMachine.IDLE)
        self._commit()
        self._emit_notice("无可发送内容（先按录音键录一段）")

    def _finish_recording_for_send(self) -> bool:
        """结束当前录音并收 wav（同步路径）。False = 设备失败，发送中止。"""
        recorder = self._recorder
        if recorder is None or not recorder.recording:
            return True
        self._record_failed = False
        recorder.stop()
        return not self._record_failed

    def _cancel_recording(self) -> None:
        """F9 再按：停止并丢弃本段（不产 wav、不进待发送）。"""
        self._pending_wav = None
        recorder = self._recorder
        if recorder is not None and recorder.recording:
            recorder.cancel()
        self._commit()
        self._emit_notice("已取消录音（录音已丢弃）")

    def shutdown(self) -> None:
        """退出收口：取消发送 + 丢弃在录内容。"""
        self._cancel_event.set()
        if self._recorder is not None:
            self._recorder.shutdown()

    # ------------------------------------------------------------ 内部：录音
    def _ensure_recorder(self) -> VoiceRecorder:
        if self._recorder is None:
            self._recorder = self._recorder_factory() if self._recorder_factory else VoiceRecorder(
                max_seconds=self._max_seconds)
            self._recorder.stopped.connect(self._on_recorder_stopped)
            self._recorder.failed.connect(self._on_recorder_failed)
            self._recorder.auto_cancelled.connect(self._on_recorder_auto_cancelled)
        return self._recorder

    def _start_recording(self, overwrite: bool) -> None:
        self._state_before_record = VoiceStateMachine.PENDING if overwrite else VoiceStateMachine.IDLE
        if overwrite:
            self._pending_wav = None  # 覆盖上一轮（D17：不设取消键）
        try:
            recorder = self._ensure_recorder()
            started = recorder.start()
        except Exception as exc:  # noqa: BLE001 - 工厂失败（无设备等）显式报
            self._rollback_record()
            self._emit_notice(f"录音启动失败：{exc}")
            return
        if started:
            self._commit()
            self._emit_hold_notice(
                f"🎤 录音中…再按录音键=取消；发送键=发送，截图键=带图发送"
                f"（最长 {int(self._max_seconds)} 秒）")
        else:
            # False = 启动失败（failed 信号已发）或在录（重入）——回滚到进来前的状态
            self._rollback_record()

    def _rollback_record(self) -> None:
        self._sm.reset(self._state_before_record)
        self._commit()

    def _on_recorder_stopped(self, wav: bytes) -> None:
        if not wav_has_speech(wav):
            # 空录音/纯静音：不进待发送（STT 会把静音幻觉成「你好」——用户实测）。
            self._pending_wav = None
            if self._sm.state in (VoiceStateMachine.RECORDING, VoiceStateMachine.PENDING):
                self._sm.reset(VoiceStateMachine.IDLE)
                self._commit()
            return
        self._pending_wav = wav
        if self._sm.state == VoiceStateMachine.RECORDING:
            # 发送路径（F10/F11 先停录音收 wav）——无提示，紧接着 dispatch
            self._sm.reset(VoiceStateMachine.PENDING)
            self._commit()

    def _on_recorder_auto_cancelled(self, message: str) -> None:
        """录音到上限：整段已丢弃（recorder.cancel），回到空闲并显式提示。"""
        self._pending_wav = None
        self._sm.reset(VoiceStateMachine.IDLE)
        self._commit()
        self._emit_notice(message)

    def _on_recorder_failed(self, message: str) -> None:
        self._record_failed = True
        self._rollback_record()
        self._emit_notice(message)

    # ------------------------------------------------------------ 内部：发送
    def _reject(self, error: str) -> None:
        texts = {
            "no_pending": "无可发送内容（先按录音键录一段）",
            "in_flight": "正在发送中，稍候",
            "not_sending": "",
        }
        text = texts.get(error, error)
        if text:
            self._emit_notice(text)

    def _dispatch_screenshot_only(self) -> None:
        """没录音的「截图并发送」：只截全屏发送（不带语音、不走 STT）。"""
        try:
            screenshot = self._screenshot_fn() if self._screenshot_fn else None
        except Exception as exc:  # noqa: BLE001 - 截图失败显式报错（红线 7）
            self._sm.reset(VoiceStateMachine.IDLE)
            self._commit()
            self._emit_notice(f"截图失败：{exc}")
            return
        if not screenshot:
            self._sm.reset(VoiceStateMachine.IDLE)
            self._commit()
            self._emit_notice("截图失败")
            return
        try:
            provider = self._provider_factory()
        except Exception as exc:  # noqa: BLE001
            self._sm.reset(VoiceStateMachine.IDLE)
            self._commit()
            self._emit_notice(f"DSH 连接不可用：{exc}")
            return
        if provider is None:
            self._sm.reset(VoiceStateMachine.IDLE)
            self._commit()
            self._emit_notice("语音输入需要 DSH 连接：桌宠设置 → AI 对话 → DSH 连接")
            return
        self._provider = provider
        self._sm.force_sending()
        self._commit()
        self._emit_notice("发送中…")
        self._start_send_worker(provider, b"", screenshot)

    def _dispatch_send(self, *, with_screenshot: bool) -> None:
        # 截图在前（F11 发送那刻的全屏，本地零网络）；截图失败不出网（红线 7）
        screenshot: bytes | None = None
        if with_screenshot:
            try:
                screenshot = self._screenshot_fn() if self._screenshot_fn else None
            except Exception as exc:  # noqa: BLE001
                self._send_aborted(f"截图失败：{exc}（录音保留，可重试）")
                return
            if not screenshot:
                self._send_aborted("截图失败（录音保留，可重试）")
                return
        try:
            provider = self._provider_factory()
        except Exception as exc:  # noqa: BLE001
            self._send_aborted(f"DSH 连接不可用：{exc}")
            return
        if provider is None:
            self._send_aborted("语音输入需要 DSH 连接：桌宠设置 → AI 对话 → DSH 连接")
            return
        self._provider = provider
        self._commit()
        self._emit_notice("发送中…")
        wav = self._pending_wav or b""
        self._start_send_worker(provider, wav, screenshot)

    def _start_send_worker(self, provider, wav: bytes, screenshot: bytes | None) -> None:
        if self._send_inline:
            self._send_worker(provider, wav, screenshot)
            return
        thread = threading.Thread(
            target=self._send_worker,
            args=(provider, wav, screenshot),
            name="voice-input-send",
            daemon=True,
        )
        thread.start()

    def _send_aborted(self, message: str) -> None:
        """发送前的门槛失败：回 pending（音频保留），显式提示。"""
        self._sm.reset(VoiceStateMachine.PENDING)
        self._commit()
        self._emit_notice(message)

    def _send_worker(self, provider, wav: bytes, screenshot: bytes | None) -> None:
        """发送（可在工作线程）：只产信号，GUI 相关一律由槽收口。"""
        try:
            parts = [
                part for part in provider.send_voice(wav, screenshot, self._cancel_event)
                if isinstance(part, str)
            ]
        except Exception as exc:  # noqa: BLE001 - 失败细节显式冒泡（红线 7）
            self.send_failed.emit(str(exc))
            return
        self.send_completed.emit("".join(parts))

    def reply_session_id(self) -> str:
        """最近一次发送所用 provider 已解析的会话 id（回复朗读按档选 TTS 用）。

        取不到（替身 / 未解析）给空串；只读缓存，不联网。
        """
        cached = getattr(self._provider, "cached_session", None)
        if not callable(cached):
            return ""
        try:
            return str(cached() or "")
        except Exception:  # noqa: BLE001
            return ""

    def _on_send_failed(self, message: str) -> None:
        if self._pending_wav:
            self._sm.fail_send()  # SENDING → PENDING（音频保留可重试）
            self._commit()
            self._emit_notice(f"语音发送失败：{message}")
            return
        # 纯截图发送没有可保留的音频：回空闲，显式报错（红线 7）
        self._sm.reset(VoiceStateMachine.IDLE)
        self._commit()
        self._emit_notice(f"发送失败：{message}")

    def _on_send_completed(self, text: str) -> None:
        self._sm.succeed_send()  # SENDING → IDLE
        self._commit()
        self._pending_wav = None
        if text.strip():
            self.reply_ready.emit(text)
            if self._speaker is not None:
                try:
                    self._speaker(text)
                except Exception:  # noqa: BLE001 - 朗读失败不影响回复展示
                    logger.debug("语音输入：回复朗读失败", exc_info=True)
        else:
            self._emit_notice("（本轮没有回复内容）")

    # ------------------------------------------------------------ 内部：杂项
    def _commit(self) -> None:
        self.state_changed.emit(self._sm.state)

    def _emit_notice(self, text: str) -> None:
        self.notice.emit(text)
        if self._bubble is not None:
            try:
                self._bubble(text)
            except Exception:  # noqa: BLE001 - 气泡失败不影响主流程
                logger.debug("语音输入：气泡提示失败", exc_info=True)

    def _emit_hold_notice(self, text: str) -> None:
        """录音期提示：气泡不自动消失（优先 ``bubble_hold``，缺省退回普通气泡）。"""
        self.notice.emit(text)
        target = self._bubble_hold or self._bubble
        if target is not None:
            try:
                target(text)
            except Exception:  # noqa: BLE001 - 气泡失败不影响主流程
                logger.debug("语音输入：录音气泡常驻失败", exc_info=True)
