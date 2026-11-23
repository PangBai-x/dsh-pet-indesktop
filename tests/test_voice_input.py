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
    Decision,
    VoiceInputController,
    VoiceRecorder,
    VoiceStateMachine,
    pcm_to_wav,
)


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


# ---------------------------------------------------------------- 状态机（纯）
def test_state_machine_toggle_cycle():
    sm = VoiceStateMachine()
    assert sm.state == VoiceStateMachine.IDLE
    assert sm.toggle_record() == Decision(VoiceStateMachine.RECORDING, "start")
    assert sm.toggle_record() == Decision(VoiceStateMachine.PENDING, "stop")
    # 待发送中再按 = 覆盖上一轮（D17：不设取消键）
    assert sm.toggle_record() == Decision(VoiceStateMachine.RECORDING, "start_overwrite")
    assert sm.toggle_record() == Decision(VoiceStateMachine.PENDING, "stop")


def test_state_machine_send_requires_pending():
    sm = VoiceStateMachine()
    decision = sm.send()
    assert decision.state == VoiceStateMachine.IDLE
    assert decision.effect is None and decision.error == "no_pending"

    sm.toggle_record()  # recording
    decision = sm.send()
    assert decision.error == "stop_first", "录音中发送：先停止（显式，不猜）"

    sm.toggle_record()  # pending
    assert sm.send() == Decision(VoiceStateMachine.SENDING, "send")
    decision = sm.send()
    assert decision.error == "in_flight", "发送中不得重复发送"


def test_state_machine_capture_send_requires_pending():
    sm = VoiceStateMachine()
    assert sm.capture_send().error == "no_pending"
    sm.toggle_record()
    assert sm.capture_send().error == "stop_first"
    sm.toggle_record()  # pending
    assert sm.capture_send() == Decision(VoiceStateMachine.SENDING, "capture_send")


def test_state_machine_send_failure_back_to_pending():
    """发送失败回到待发送（音频还在，F10 可重试；红线 7 显式报错不静默丢音频）。"""
    sm = VoiceStateMachine()
    sm.toggle_record()
    sm.toggle_record()  # pending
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


def test_recorder_auto_stops_at_cap(qapp_):
    """60s 上限自动停（D17）：字节口径 = 秒 × 采样率 × 声道 × 2。"""
    cap_seconds = 0.02
    recorder, source, io = _make_recorder(max_seconds=cap_seconds)
    results: list[bytes] = []
    recorder.stopped.connect(results.append)
    cap_bytes = int(cap_seconds * SAMPLE_RATE * 2)

    recorder.start()
    io.push(b"\x00\x00" * (cap_bytes // 2 + 50))  # 超喂 50 采样

    assert len(results) == 1, "到上限自动停并出结果"
    assert struct.unpack("<I", results[0][40:44])[0] == cap_bytes, "超长部分截到上限"
    assert recorder.recording is False
    recorder.stop()  # 幂等：已停后主动停无害
    assert len(results) == 1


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


def test_recorder_start_when_already_recording_is_noop(qapp_):
    recorder, _source, _io = _make_recorder()
    assert recorder.start() is True
    assert recorder.start() is False, "已在录音：不重启不覆盖"


# ---------------------------------------------------------------- 控制器全流程
class _FakeProvider:
    def __init__(self, reply=("你好", "，我在"), error: Exception | None = None):
        self.calls: list[tuple[bytes, bytes | None]] = []
        self._reply = reply
        self._error = error

    def send_voice(self, audio: bytes, screenshot: bytes | None, cancel_event):
        self.calls.append((audio, screenshot))
        if self._error is not None:
            raise self._error
        yield from self._reply


def _make_controller(**overrides):
    notices: list[str] = []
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
        recorder_factory=recorder_factory,
        send_inline=True,
    )
    controller.reply_ready.connect(replies.append)
    controller.state_changed.connect(lambda _state: None)
    return controller, recorder_bundle, notices, replies, spoken


def test_controller_full_voice_flow(qapp_):
    controller, bundle, notices, replies, spoken = _make_controller()
    assert controller.state == VoiceStateMachine.IDLE

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.RECORDING
    bundle["io"].push(b"\x01\x00" * 320)

    controller.on_record_toggle()
    assert controller.state == VoiceStateMachine.PENDING

    controller.on_capture_send()  # F11：发送那刻截全屏，图+转写同条
    assert controller.state == VoiceStateMachine.IDLE
    provider = controller._provider
    assert len(provider.calls) == 1
    audio, shot = provider.calls[0]
    assert audio[:4] == b"RIFF"
    assert shot == b"JPEGDATA"
    assert replies == ["你好，我在"], "token 增量拼成完整回复"
    assert spoken == ["你好，我在"], "回复走朗读通道（功能开启时）"
    assert any("发送中" in n for n in notices)


def test_controller_send_without_pending_notices(qapp_):
    controller, _bundle, notices, _replies, _spoken = _make_controller()
    controller.on_send()
    assert controller.state == VoiceStateMachine.IDLE
    assert notices and "没有待发送的录音" in notices[-1]


def test_controller_capture_send_without_pending_notices(qapp_):
    controller, _bundle, notices, _replies, _spoken = _make_controller()
    controller.on_capture_send()
    assert notices and "没有待发送的录音" in notices[-1]


def test_controller_send_failure_keeps_pending(qapp_):
    broken = _FakeProvider(error=RuntimeError("DSH 连接失败"))
    controller, bundle, notices, _replies, _spoken = _make_controller(provider=broken)

    controller.on_record_toggle()
    controller.on_record_toggle()
    controller.on_send()
    assert controller.state == VoiceStateMachine.PENDING, "失败音频保留（可重试）"
    assert notices and "DSH 连接失败" in notices[-1], "失败显式报出（红线 7）"

    # 修复后 F10 重试成功
    controller._provider_factory = lambda: _FakeProvider()
    controller.on_send()
    assert controller.state == VoiceStateMachine.IDLE


def test_controller_dsh_disabled_is_explicit(qapp_):
    """DSH 未启用：动作显式提示，不建 provider 不发网。"""
    calls: list[str] = []

    class _CountingProvider:
        def send_voice(self, *_args):
            calls.append("sent")
            yield "x"

    controller, _bundle, notices, _replies, _spoken = _make_controller()
    controller._provider_factory = lambda: None  # dsh.enabled=False 的语义
    controller.on_record_toggle()
    controller.on_record_toggle()
    controller.on_send()
    assert calls == []
    assert notices and "DSH" in notices[-1]


def test_controller_screenshot_failure_keeps_pending(qapp_):
    """F11 截图失败：显式报错不发语音-only（不静默降级），音频保留。"""
    controller, bundle, notices, _replies, _spoken = _make_controller(
        screenshot_fn=lambda: None)

    controller.on_record_toggle()
    controller.on_record_toggle()
    controller.on_capture_send()
    assert controller.state == VoiceStateMachine.PENDING
    assert notices and "截图" in notices[-1]
    assert controller._provider is None, "截图失败不得出网"


def test_controller_overwrite_pending_on_new_record(qapp_):
    controller, bundle, notices, _replies, _spoken = _make_controller()

    controller.on_record_toggle()
    bundle["io"].push(b"\x01\x00")
    controller.on_record_toggle()  # pending
    controller.on_record_toggle()  # 覆盖：重新录音
    assert controller.state == VoiceStateMachine.RECORDING
    bundle["io"].push(b"\x02\x00")
    controller.on_record_toggle()  # 新 pending

    controller.on_send()
    provider = controller._provider
    audio = provider.calls[0][0]
    assert struct.unpack("<I", audio[40:44])[0] == 2, "发送的是覆盖后的新录音"


def test_controller_sending_state_guards(qapp_):
    """发送中：F10/F11 显式报「发送中」，F9 允许开始新一轮录音（字节已被发送方持有）。"""
    slow = _FakeProvider()
    controller, bundle, notices, _replies, _spoken = _make_controller(provider=slow)

    controller.on_record_toggle()
    bundle["io"].push(b"\x01\x00")
    controller.on_record_toggle()
    # 把状态掰到 SENDING 但不放行 worker（inline 下手动模拟发送中语义）
    controller._sm.force_sending()
    controller.state_changed.emit(controller.state)
    controller.on_send()
    assert any("发送中" in n for n in notices)
    assert controller._provider is None or controller._provider.calls == []


def test_controller_max_seconds_default_is_design_value():
    """D17：录音 60s 上限。"""
    assert MAX_RECORD_SECONDS == 60.0
