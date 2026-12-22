# -*- coding: utf-8 -*-
"""语音输入（M3.3，D17）单测：WAV 打包、状态机、录音器（注入替声音源）、控制器全流程。

**不碰真实麦克风**：``VoiceRecorder`` 的音频源是注入的工厂（生产 = ``QAudioSource``
16k 单声道 Int16 push 模式；测试 = 喂字节的手工替身），与 ``test_hotkeys`` 的
``user32`` 替身同一纪律。发送路径的 provider / 截图 / 气泡 / 朗读全部注入替身。
"""
from __future__ import annotations

import os
import struct

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtCore import QObject, Signal
from PySide6.QtWidgets import QApplication

from pet.voice_input import (
    MAX_RECORD_SECONDS,
    SAMPLE_RATE,
    SILENCE_PEAK_THRESHOLD,
    Decision,
    VoiceInputController,
    VoiceRecorder,
    VoiceStateMachine,
    pcm_to_wav,
    wav_has_speech,
)


def _speech_pcm(samples: int = 1600) -> bytes:
    """有声音的 s16le PCM：峰值 300 ≥ SILENCE_PEAK_THRESHOLD，默认 1600 采样 = 100ms 门槛。"""
    return b"\x2c\x01" * samples


def _silence_pcm(samples: int = 1600) -> bytes:
    return b"\x00\x00" * samples


@pytest.fixture
def qapp_():
    app = QApplication.instance() or QApplication([])
    return app


# ---------------------------------------------------------------- 纯函数：WAV 打包
def test_pcm_to_wav_header_is_standard_44_bytes():
    pcm = b"\x01\x00" * 160  # 160 samples = 10ms @16k mono s16
    wav = pcm_to_wav(pcm)
    assert len(wav) == 44 + len(pcm)
    assert wav[:4] == b"RIFF" and wav[8:12] == b"WAVE"
    assert struct.unpack("<I", wav[4:8])[0] == 36 + len(pcm)
    assert wav[12:16] == b"fmt "
    assert struct.unpack("<I", wav[16:20])[0] == 16  # fmt 块长（PCM 无扩展）
    assert struct.unpack("<H", wav[20:22])[0] == 1   # PCM
    assert struct.unpack("<H", wav[22:24])[0] == 1   # mono
    assert struct.unpack("<I", wav[24:28])[0] == SAMPLE_RATE
    assert struct.unpack("<I", wav[28:32])[0] == SAMPLE_RATE * 2  # byte rate
    assert struct.unpack("<H", wav[32:34])[0] == 2   # block align
    assert struct.unpack("<H", wav[34:36])[0] == 16  # bits
    assert wav[36:40] == b"data"
    assert struct.unpack("<I", wav[40:44])[0] == len(pcm)


# ---------------------------------------------------------------- 纯函数：静音判定
def test_wav_has_speech_requires_peak_and_minimum_length():
    """空录音 / 纯静音 / 过短 → 不算有声音；正常音量 ≥ 100ms → 有声音。"""
    assert wav_has_speech(b"") is False
    assert wav_has_speech(pcm_to_wav(b"")) is False
    assert wav_has_speech(pcm_to_wav(_silence_pcm(1600))) is False
    assert wav_has_speech(pcm_to_wav(_speech_pcm(1599))) is False, "不足 100ms 不算有声音"
    assert wav_has_speech(pcm_to_wav(_speech_pcm(1600))) is True
    below = b"\x00\x00" * 1600
    below = struct.pack("<h", SILENCE_PEAK_THRESHOLD - 1) + below[2:]
    assert wav_has_speech(pcm_to_wav(below)) is False, "峰值低于门槛按静音处理"
    at = struct.pack("<h", SILENCE_PEAK_THRESHOLD) + below[2:]
    assert wav_has_speech(pcm_to_wav(at)) is True, "峰值达到门槛即算有声音（负峰值同理）"
    neg = struct.pack("<h", -SILENCE_PEAK_THRESHOLD) + below[2:]
    assert wav_has_speech(pcm_to_wav(neg)) is True


# ---------------------------------------------------------------- 状态机（纯）
def test_state_machine_toggle_start_cancel_cycle():
    """F9 语义（2026-11-24 改版）：空闲按 = 开始；录音中按 = **取消并丢弃**。"""
    sm = VoiceStateMachine()
    assert sm.state == VoiceStateMachine.IDLE
    assert sm.toggle_record() == Decision(VoiceStateMachine.RECORDING, "start")
    assert sm.toggle_record() == Decision(VoiceStateMachine.IDLE, "cancel")
    assert sm.toggle_record() == Decision(VoiceStateMachine.RECORDING, "start")


def test_state_machine_pending_overwrite_still_drops_previous():
    """发送失败留下的待发送再按 F9 = 重新录，上一段丢弃（不设保留键）。"""
    sm = VoiceStateMachine()
    sm.reset(VoiceStateMachine.PENDING)
    assert sm.toggle_record() == Decision(VoiceStateMachine.RECORDING, "start_overwrite")


def test_state_machine_send_while_recording_stops_then_sends():
    """F10/F11 在录音中 = 先结束录音再发送（结束由发送判定，不再要求先按停止）。"""
    sm = VoiceStateMachine()
    sm.toggle_record()  # recording
    assert sm.send() == Decision(VoiceStateMachine.RECORDING, "stop_send")
    assert sm.capture_send() == Decision(VoiceStateMachine.RECORDING, "stop_capture_send")

    sm.reset(VoiceStateMachine.IDLE)
    decision = sm.send()
    assert decision.state == VoiceStateMachine.IDLE
    assert decision.effect is None and decision.error == "no_pending"

    sm.reset(VoiceStateMachine.PENDING)
    assert sm.send() == Decision(VoiceStateMachine.SENDING, "send")
    decision = sm.send()
    assert decision.error == "in_flight", "发送中不得重复发送"


def test_state_machine_capture_send_from_pending():
    sm = VoiceStateMachine()
    assert sm.capture_send().error == "no_pending"
    sm.reset(VoiceStateMachine.PENDING)
    assert sm.capture_send() == Decision(VoiceStateMachine.SENDING, "capture_send")


def test_state_machine_send_failure_back_to_pending():
    """发送失败回到待发送（音频还在，F10 可重试；红线 7 显式报错不静默丢音频）。"""
    sm = VoiceStateMachine()
    sm.reset(VoiceStateMachine.PENDING)
    sm.force_sending()
    assert sm.fail_send() == Decision(VoiceStateMachine.PENDING, None)
    sm.force_sending()  # 重试再次发送
    assert sm.succeed_send() == Decision(VoiceStateMachine.IDLE, None)


# ---------------------------------------------------------------- 录音器（替声音源）
class _FakeIODevice(QObject):
    readyRead = Signal()

    def __init__(self):
        QObject.__init__(self)
        self._buffer = b""

    def push(self, data: bytes) -> None:
        self._buffer += data
        self.readyRead.emit()

    def readAll(self) -> bytes:  # noqa: N802 - QIODevice 同名
        out, self._buffer = self._buffer, b""
        return out


class _FakeAudioSource:
    def __init__(self, io: _FakeIODevice):
        self._io = io
        self._error: str | None = None
        self.started = False
        self.stopped = False
        self.raise_on_start = False

    def start(self):  # noqa: A003 - QAudioSource 同名
        if self.raise_on_start:
            raise RuntimeError("设备被占用")
        self.started = True
        return self._io

    def stop(self) -> None:
        self.stopped = True

    def error(self) -> str | None:  # noqa: A003 - 接缝同名
        return self._error

    def fail(self, message: str) -> None:
        self._error = message


def _make_recorder(max_seconds: float = 60.0):
    io = _FakeIODevice()
    source = _FakeAudioSource(io)
    recorder = VoiceRecorder(max_seconds=max_seconds,
                             source_factory=lambda: source)
    return recorder, source, io


def test_recorder_records_chunks_into_wav(qapp_):
    recorder, source, io = _make_recorder()
    results: list[bytes] = []
    recorder.stopped.connect(results.append)
    failures: list[str] = []
    recorder.failed.connect(failures.append)

    assert recorder.start() is True
    assert source.started
    io.push(b"\x01\x00" * 160)
    io.push(b"\x02\x00" * 160)
    recorder.stop()

    assert len(results) == 1
    wav = results[0]
    assert wav[:4] == b"RIFF"
    assert struct.unpack("<I", wav[40:44])[0] == 640  # 320*2 samples of 2 bytes
    assert failures == []
    assert recorder.recording is False
    assert source.stopped


def test_recorder_cap_cancels_and_discards_whole_clip(qapp_):
    """到上限（D17 2026-11-24 用户口径）：整段取消丢弃，不截断保留、不产 wav。"""
    cap_seconds = 0.02
    recorder, source, io = _make_recorder(max_seconds=cap_seconds)
    results: list[bytes] = []
    cancelled: list[str] = []
    recorder.stopped.connect(results.append)
    recorder.auto_cancelled.connect(cancelled.append)
    cap_bytes = int(cap_seconds * SAMPLE_RATE * 2)

    recorder.start()
    io.push(b"\x00\x00" * (cap_bytes // 2 + 50))  # 超喂 50 采样 → 触发上限

    assert len(cancelled) == 1 and "上限" in cancelled[0] and "取消" in cancelled[0]
    assert results == [], "到上限不得产出 wav（整段丢弃）"
    assert recorder.recording is False
    assert recorder.captured_bytes == 0
    assert source.stopped
    recorder.stop()  # 幂等：已取消再主动停无害
    assert results == []
    assert len(cancelled) == 1


def test_recorder_reports_device_failure(qapp_):
    recorder, source, io = _make_recorder()
    failures: list[str] = []
    recorder.failed.connect(failures.append)

    recorder.start()
    source.fail("IO 错误")
    io.push(b"\x00\x00")

    assert len(failures) == 1 and "IO 错误" in failures[0], "设备错误显式报出（红线 7）"
    assert recorder.recording is False


def test_recorder_start_failure_is_explicit(qapp_):
    recorder, source, io = _make_recorder()
    source.raise_on_start = True
    failures: list[str] = []
    recorder.failed.connect(failures.append)
    assert recorder.start() is False
    assert failures and "设备被占用" in failures[0]


def test_recorder_pauses_tts_while_recording(qapp_):
    """录音期间暂停 TTS（D17：防扬声器漏音进麦克风）——开始时暂停、结束/失败恢复。"""
    events: list[str] = []
    recorder, source, io = _make_recorder()
    recorder.pause_hook = lambda: events.append("pause")
    recorder.resume_hook = lambda: events.append("resume")

    recorder.start()
    io.push(b"\x00\x00")
    recorder.stop()
    assert events == ["pause", "resume"]

    events.clear()
    source.raise_on_start = True
    recorder.start()
    assert events == [], "启动失败时暂停从未生效，不得误发恢复钩子"


def test_recorder_cancel_discards_without_emitting_wav(qapp_):
    """取消（F9 再按）：丢字节、不产 stopped、恢复 TTS、停设备；幂等。"""
    events: list[str] = []
    recorder, source, io = _make_recorder()
    recorder.pause_hook = lambda: events.append("pause")
    recorder.resume_hook = lambda: events.append("resume")
    results: list[bytes] = []
    recorder.stopped.connect(results.append)

    assert recorder.start() is True
    io.push(b"\x00\x00" * 160)
    assert recorder.captured_bytes > 0
    recorder.cancel()

    assert results == [], "取消不得产出 wav（直接丢弃）"
    assert recorder.recording is False
    assert recorder.captured_bytes == 0
    assert source.stopped
    assert events == ["pause", "resume"]
    recorder.cancel()  # 幂等：已取消再取消无害
    assert events == ["pause", "resume"]


def test_recorder_start_when_already_recording_is_noop(qapp_):
    recorder, _source, _io = _make_recorder()
    assert recorder.start() is True
    assert recorder.start() is False, "已在录音：不重启不覆盖"


# ---------------------------------------------------------------- 控制器全流程
class _FakeProvider:
    def __init__(self, reply=("你好", "，我在"), error: Exception | None = None,
                 session_id: str = ""):
        self.calls: list[tuple[bytes, bytes | None]] = []
        self._reply = reply
        self._error = error
        self._session_id = session_id

    def cached_session(self) -> str:
        return self._session_id

    def send_voice(self, audio: bytes, screenshot: bytes | None, cancel_event):
        self.calls.append((audio, screenshot))
        if self._error is not None:
            raise self._error
        yield from self._reply


def _make_controller(**overrides):
    notices: list[str] = []
    holds: list[str] = []
    replies: list[str] = []
    spoken: list[str] = []
    recorder_bundle: dict = {}

    def recorder_factory():
        recorder, source, io = _make_recorder(max_seconds=overrides.pop("max_seconds", 60.0)
                                              if "max_seconds" in overrides else 60.0)
        recorder_bundle.update(source=source, io=io, recorder=recorder)
        return recorder

    controller = VoiceInputController(
        provider_factory=lambda: overrides.get("provider") or _FakeProvider(),
        screenshot_fn=overrides.get("screenshot_fn", lambda: b"JPEGDATA"),
        speaker=spoken.append,
        bubble=notices.append,
        bubble_hold=holds.append,
        recorder_factory=recorder_factory,
        send_inline=True,
        # D47：默认关掉「开始录音双击确认」，让既有的单按流程用例逐位不变；
        # 双击确认本身在下面的专用用例里用假 clock 覆盖。
        confirm_window_ms=overrides.pop("confirm_window_ms", 0),
        clock=overrides.pop("clock", None),
    )
    controller.reply_ready.connect(replies.append)
    controller.state_changed.connect(lambda _state: None)
    recorder_bundle.update(holds=holds, notices=notices)
    return controller, recorder_bundle, notices, replies, spoken


def test_controller_send_finishes_recording_then_sends(qapp_):
    """F10 在录音中 = 先结束录音，再发送（结束由发送判定，D17 2026-11-24 改版）。"""
    controller, bundle, notices, replies, spoken = _make_controller()
    assert controller.state == VoiceStateMachine.IDLE

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING
    bundle["io"].push(_speech_pcm(1600))
    assert bundle["recorder"].recording

    controller.on_send()
    assert bundle["recorder"].recording is False, "发送前先结束录音"
    assert controller.state == VoiceStateMachine.IDLE
    provider = controller._provider
    assert len(provider.calls) == 1
    audio, shot = provider.calls[0]
    assert audio[:4] == b"RIFF"
    assert struct.unpack("<I", audio[40:44])[0] == 3200, "发的是停止那刻的整段录音"
    assert shot is None
    assert replies == ["你好，我在"], "token 增量拼成完整回复"
    assert spoken == ["你好，我在"], "回复走朗读通道（功能开启时）"
    assert any("发送中" in n for n in notices)
    assert len(bundle["holds"]) == 1 and "录音中" in bundle["holds"][0], "录音期气泡曾常驻"


def test_controller_capture_send_finishes_recording_then_sends(qapp_):
    """F11 在录音中 = 先结束录音，再截全屏发送（图+转写同条）。"""
    controller, bundle, notices, _replies, _spoken = _make_controller()
    controller.on_record_toggle()
    bundle["io"].push(_speech_pcm(1600))

    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.IDLE
    provider = controller._provider
    assert len(provider.calls) == 1
    audio, shot = provider.calls[0]
    assert audio[:4] == b"RIFF"
    assert shot == b"JPEGDATA"
    assert any("发送中" in n for n in notices)


def test_controller_toggle_while_recording_cancels(qapp_):
    """F9 再按 = 取消并丢弃（不产 wav、不进待发送、不出网）。"""
    controller, bundle, notices, _replies, _spoken = _make_controller()
    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING
    bundle["io"].push(b"\x01\x00" * 320)

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.IDLE
    assert controller._pending_wav is None, "取消 = 丢弃，绝不保留上一段"
    assert bundle["recorder"].recording is False
    assert bundle["recorder"].captured_bytes == 0
    assert controller._provider is None, "取消不得出网"
    assert notices and "取消" in notices[-1]
    assert bundle["holds"] and "录音中" in bundle["holds"][0]


def test_controller_recording_bubble_is_held_until_outcome(qapp_):
    """录音期间气泡常驻（不 3.2s 消失），结束时由结果提示替换收尾。"""
    holds: list[str] = []
    notices: list[str] = []

    def recorder_factory():
        recorder, _source, _io = _make_recorder()
        return recorder

    controller = VoiceInputController(
        provider_factory=lambda: None,
        bubble=notices.append,
        bubble_hold=holds.append,
        recorder_factory=recorder_factory,
        send_inline=True,
    )
    controller.on_record_toggle()  # D47：首击只提示
    controller.on_record_toggle()  # 第二击才开录
    assert holds and "录音中" in holds[0]
    assert "录音键" in holds[0] and "发送键" in holds[0] and "取消" in holds[0]
    assert "最长 60 秒" in holds[0]

    controller.on_record_toggle()  # 取消
    assert notices and "取消" in notices[-1], "结果提示走普通气泡（自动收）"


def test_controller_recording_tip_uses_configured_limit(qapp_):
    """录音上限可调（D17 2026-11-24）：气泡提示写实际配置值，不是写死 60。"""
    holds: list[str] = []

    def recorder_factory():
        recorder, _source, _io = _make_recorder(max_seconds=120.0)
        return recorder

    controller = VoiceInputController(
        provider_factory=lambda: None,
        bubble_hold=holds.append,
        recorder_factory=recorder_factory,
        max_seconds=120.0,
        send_inline=True,
    )
    controller.on_record_toggle()  # D47：首击只提示
    controller.on_record_toggle()  # 第二击才开录
    assert holds and "最长 120 秒" in holds[0]
    controller.on_record_toggle()


def test_controller_set_max_seconds_applies_next_recording(qapp_):
    """设置页改上限后（外部保存链）控制器热更新：下一次录音按新值。"""
    holds: list[str] = []

    def recorder_factory():
        recorder, _source, _io = _make_recorder()
        return recorder

    controller = VoiceInputController(
        provider_factory=lambda: None,
        bubble_hold=holds.append,
        recorder_factory=recorder_factory,
        send_inline=True,
    )
    controller.on_record_toggle()  # D47：首击只提示
    controller.on_record_toggle()  # 第二击才开录
    assert "最长 60 秒" in holds[0]
    controller.on_record_toggle()  # 取消（录音中单击即取消）
    controller.set_max_seconds(120)
    controller.on_record_toggle()  # 首击
    controller.on_record_toggle()  # 第二击
    assert "最长 120 秒" in holds[-1]
    controller.on_record_toggle()


def test_controller_send_without_pending_notices(qapp_):
    """没录音直接按发送：显式提示「无可发送内容」，不出网。"""
    controller, _bundle, notices, _replies, _spoken = _make_controller()
    controller.on_send()
    assert controller.state == VoiceStateMachine.IDLE
    assert controller._provider is None, "无内容不得出网"
    assert notices and "无可发送内容" in notices[-1]


def test_controller_capture_send_without_pending_sends_screenshot_only(qapp_):
    """没录音直接「截图并发送」：只发截图（audio 为空串，不带语音、不走 STT）。"""
    controller, _bundle, notices, replies, spoken = _make_controller()
    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.IDLE
    provider = controller._provider
    assert provider is not None
    assert provider.calls == [(b"", b"JPEGDATA")], "只发截图，不带任何音频"
    assert any("发送中" in n for n in notices)
    assert replies == ["你好，我在"]
    assert spoken == ["你好，我在"]


def test_controller_capture_send_without_pending_screenshot_failure_is_explicit(qapp_):
    controller, _bundle, notices, _replies, _spoken = _make_controller(
        screenshot_fn=lambda: None)
    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.IDLE
    assert controller._provider is None, "截图失败不得出网"
    assert notices and "截图失败" in notices[-1]


def test_controller_capture_send_without_pending_dsh_disabled_is_explicit(qapp_):
    controller, _bundle, notices, _replies, _spoken = _make_controller()
    controller._provider_factory = lambda: None
    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.IDLE
    assert notices and "DSH" in notices[-1]


def test_controller_silent_recording_is_discarded_not_sent(qapp_):
    """录到的是纯静音（没说话）：不进待发送、不出网、普通发送提示无可发送内容。"""
    controller, bundle, notices, _replies, _spoken = _make_controller()
    controller.on_record_toggle()
    bundle["io"].push(_silence_pcm(1600))

    controller.on_send()
    assert controller.state == VoiceStateMachine.IDLE
    assert controller._pending_wav is None, "静音不进待发送"
    assert controller._provider is None, "静音不得送 STT（否则会幻觉出「你好」）"
    assert notices and "无可发送内容" in notices[-1]


def test_controller_silent_recording_capture_send_sends_screenshot_only(qapp_):
    """录到纯静音后「截图并发送」：只发截图，音频为空。"""
    controller, bundle, notices, _replies, _spoken = _make_controller()
    controller.on_record_toggle()
    bundle["io"].push(_silence_pcm(1600))

    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.IDLE
    provider = controller._provider
    assert provider is not None
    assert provider.calls == [(b"", b"JPEGDATA")]
    assert notices and "截图" not in notices[-1], "正常发送截图不报错"


def test_controller_send_failure_keeps_pending(qapp_):
    broken = _FakeProvider(error=RuntimeError("DSH 连接失败"))
    controller, bundle, notices, _replies, _spoken = _make_controller(provider=broken)

    controller.on_record_toggle()
    bundle["io"].push(_speech_pcm(1600))
    controller.on_send()
    assert controller.state == VoiceStateMachine.PENDING, "失败音频保留（可重试）"
    assert notices and "DSH 连接失败" in notices[-1], "失败显式报出（红线 7）"

    # 修复后 F10 重试成功
    controller._provider_factory = lambda: _FakeProvider()
    controller.on_send()
    assert controller.state == VoiceStateMachine.IDLE


def test_controller_screenshot_only_send_failure_returns_idle(qapp_):
    """纯截图发送失败：没有可保留的音频 → 回空闲 + 显式报错。"""
    broken = _FakeProvider(error=RuntimeError("DSH 连接失败"))
    controller, _bundle, notices, _replies, _spoken = _make_controller(provider=broken)
    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.IDLE
    assert notices and "发送失败" in notices[-1] and "DSH 连接失败" in notices[-1]


def test_controller_reply_session_id_reads_provider_cache(qapp_):
    provider = _FakeProvider(session_id="sess-123")
    controller, bundle, _notices, _replies, _spoken = _make_controller(provider=provider)
    assert controller.reply_session_id() == "", "还没发送时无会话"
    controller.on_record_toggle()
    bundle["io"].push(_speech_pcm(1600))
    controller.on_send()
    assert controller.reply_session_id() == "sess-123"


def test_controller_dsh_disabled_is_explicit(qapp_):
    """DSH 未启用：动作显式提示，不建 provider 不发网。"""
    calls: list[str] = []

    class _CountingProvider:
        def send_voice(self, *_args):
            calls.append("sent")
            yield "x"

    controller, bundle, notices, _replies, _spoken = _make_controller()
    controller._provider_factory = lambda: None  # dsh.enabled=False 的语义
    controller.on_record_toggle()
    bundle["io"].push(_speech_pcm(1600))
    controller.on_send()
    assert calls == []
    assert notices and "DSH" in notices[-1]
    assert controller.state == VoiceStateMachine.PENDING, "录音保留，连接好后可重发"


def test_controller_screenshot_failure_keeps_pending(qapp_):
    """F11 截图失败：显式报错不发语音-only（不静默降级），音频保留。"""
    controller, bundle, notices, _replies, _spoken = _make_controller(
        screenshot_fn=lambda: None)

    controller.on_record_toggle()
    bundle["io"].push(_speech_pcm(1600))
    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.PENDING
    assert notices and "截图" in notices[-1]
    assert controller._provider is None, "截图失败不得出网"


def test_controller_cap_cancels_and_discards(qapp_):
    """到上限 = 整段取消丢弃：回空闲、无待发送、绝不出网（2026-11-24 用户口径）。"""
    controller, bundle, notices, _replies, _spoken = _make_controller(max_seconds=0.02)
    controller.on_record_toggle()
    cap_bytes = int(0.02 * SAMPLE_RATE * 2)
    bundle["io"].push(b"\x00\x00" * (cap_bytes // 2 + 50))

    assert controller.state == VoiceStateMachine.IDLE, "到上限 = 取消，不进待发送"
    assert controller._pending_wav is None, "整段丢弃，不留音频"
    assert bundle["recorder"].recording is False
    assert bundle["recorder"].captured_bytes == 0
    assert notices and "上限" in notices[-1] and "取消" in notices[-1]
    assert controller._provider is None, "到上限不得出网"
    controller.on_send()  # 之后按发送键：没有可发送内容
    assert "无可发送内容" in notices[-1]


def test_controller_overwrite_pending_on_new_record(qapp_):
    """发送失败留下的待发送段可被 F9 重新录覆盖（待发送语义仅失败重试保留）。"""
    broken = _FakeProvider(error=RuntimeError("DSH 连接失败"))
    controller, bundle, _notices, _replies, _spoken = _make_controller(provider=broken)
    controller.on_record_toggle()
    bundle["io"].push(_speech_pcm(1600))
    controller.on_send()
    assert controller.state == VoiceStateMachine.PENDING

    controller.on_record_toggle()  # 覆盖：重新录音
    assert controller.state == VoiceStateMachine.RECORDING
    bundle["io"].push(_speech_pcm(1700))
    controller._provider_factory = lambda: _FakeProvider()
    controller.on_send()

    provider = controller._provider
    audio = provider.calls[0][0]
    assert struct.unpack("<I", audio[40:44])[0] == 3400, "发送的是覆盖后的新录音"


def test_controller_sending_state_guards(qapp_):
    """发送中：F10/F11 显式报「发送中」，F9 允许开始新一轮录音（字节已被发送方持有）。"""
    slow = _FakeProvider()
    controller, _bundle, notices, _replies, _spoken = _make_controller(provider=slow)

    controller.on_record_toggle()
    # 把状态掰到 SENDING 但不放行 worker（inline 下手动模拟发送中语义）
    controller._sm.force_sending()
    controller.state_changed.emit(controller.state)
    controller.on_send()
    assert any("发送中" in n for n in notices), "发送中再按发送键显式拒绝"
    controller.on_capture_send()
    assert sum("发送中" in n for n in notices) >= 2, "F11 同)"
    assert controller._provider is None or controller._provider.calls == []


def test_controller_max_seconds_default_is_design_value():
    """D17：录音 60s 上限。"""
    assert MAX_RECORD_SECONDS == 60.0


# ---------------------------------------------------------------- D47 双击确认
class _FakeClock:
    """可拨动的单调时钟（D47 测试零等待）。"""

    def __init__(self, now: float = 1000.0):
        self.now = float(now)

    def __call__(self) -> float:
        return self.now

    def advance(self, seconds: float) -> None:
        self.now += float(seconds)


def _make_confirm_controller(window_ms: float = 600.0):
    clock = _FakeClock()
    controller, bundle, notices, replies, spoken = _make_controller(
        confirm_window_ms=window_ms, clock=clock)
    return controller, bundle, notices, replies, spoken, clock


def test_record_start_requires_two_presses(qapp_):
    """D47：空闲时首击只提示、不开录；窗口内第二击才进录音。"""
    controller, bundle, notices, _replies, _spoken, _clock = _make_confirm_controller()

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.IDLE, "首击不得开录（防误触）"
    assert "recorder" not in bundle, "首击连录音器都不该创建"
    assert notices and "再按一次" in notices[-1], "首击要有显式提示"

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING, "窗口内第二击开录"
    assert bundle["recorder"].recording is True


def test_record_start_confirmation_expires(qapp_):
    """超过确认窗口后，那一按只算新的首击——绝不「隔很久一按就录」。"""
    controller, bundle, notices, _replies, _spoken, clock = _make_confirm_controller()

    controller.on_record_toggle()
    clock.advance(0.7)  # > 600ms
    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.IDLE, "过期首击不算确认"
    assert "recorder" not in bundle, "过期首击不得创建录音器"
    assert sum("再按一次" in n for n in notices) == 2, "每次首击都重新提示"

    clock.advance(0.1)  # 距上一次首击 100ms，窗口内
    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING


def test_record_cancel_while_recording_is_single_press(qapp_):
    """录音中再按 = 立即取消（用户口径：只有「开始录音」需要双击）。"""
    controller, bundle, notices, _replies, _spoken, _clock = _make_confirm_controller()
    controller.on_record_toggle()
    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.IDLE, "录音中单击即取消"
    assert bundle["recorder"].recording is False
    assert notices and "已取消录音" in notices[-1]


def test_send_and_capture_send_are_single_press(qapp_):
    """F10/F11 不受双击确认影响，且会清掉待确认的首击。"""
    controller, bundle, notices, _replies, _spoken, clock = _make_confirm_controller()
    controller.on_record_toggle()  # 首击：待确认
    controller.on_send()  # 未在录音 → 显式提示没有可发送内容
    assert "无可发送内容" in notices[-1]

    clock.advance(0.1)
    controller.on_record_toggle()  # 上一步清了待确认，这次又是首击
    assert controller.state == VoiceStateMachine.IDLE
    assert "再按一次" in notices[-1]


def test_record_confirmation_can_be_disabled(qapp_):
    """confirm_window_ms=0 = 旧行为（单击即开录），供兼容/测试用。"""
    controller, bundle, _notices, _replies, _spoken = _make_controller(confirm_window_ms=0)
    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING
    assert bundle["recorder"].recording is True
