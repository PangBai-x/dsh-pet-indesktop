# -*- coding: utf-8 -*-
"""D97：桌宠 AI 对话聊天框的朗读按钮与语音输入。

参照 DSH Web 的两颗按钮（``pet-suite/package/client/webtts.mjs`` 与 ``voice.mjs``）：

* 助手回复动作行的 🔊：点一次念这条，**再点同一条 = 停止**；同一时刻只念一条
  （换一条 = 停旧的念新的）。
* 输入框旁的 🎤：点一次开录，再点结束并转写；转写**填进输入框、不自动发送**
  （D25 口径，用户还要能改）；录音中旁边出现 ✕（取消并丢弃）；到上限整段丢弃
  并显式说明。

能力全部由宿主注入（聊天窗不建音频通道、不拼 DSH 请求）：没有能力时两颗按钮
都不摆——摆着点了必然失败比不摆更糟。
"""
from __future__ import annotations

import time

import pytest
from PySide6.QtCore import QObject, Signal
from PySide6.QtWidgets import QApplication

from pet.config import Config


def _app():
    return QApplication.instance() or QApplication([])


def _wait_until(app, predicate, timeout: float = 3.0) -> bool:
    """等一个跨线程结果落地（转写在 worker 线程，结果经队列信号回 GUI）。"""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        app.processEvents()
        if predicate():
            return True
        time.sleep(0.01)
    app.processEvents()
    return bool(predicate())


class _FakeRecorder(QObject):
    """录音器替身：只发 VoiceRecorder 的三条信号，不碰真麦克风。"""

    stopped = Signal(bytes)
    failed = Signal(str)
    auto_cancelled = Signal(str)

    def __init__(self, *, wav: bytes = b"WAV-BYTES", fail_start: str = ""):
        super().__init__()
        self.recording = False
        self.start_calls = 0
        self.stop_calls = 0
        self._wav = wav
        self._fail_start = fail_start

    def start(self) -> bool:
        self.start_calls += 1
        if self._fail_start:
            self.failed.emit(self._fail_start)
            return False
        self.recording = True
        return True

    def stop(self) -> None:
        self.stop_calls += 1
        if not self.recording:
            return
        self.recording = False
        self.stopped.emit(self._wav)


def _window(tmp_path, *, recorder=None, **kwargs):
    from pet.chat.widgets import ChatWindow

    return ChatWindow(
        Config(tmp_path),
        "shenshen",
        recorder_factory=(lambda: recorder) if recorder is not None else None,
        **kwargs,
    )


# ---------------------------------------------------------------- 无能力
def test_no_capabilities_means_no_buttons(tmp_path):
    """没有朗读/转写能力时两颗按钮都不摆（而不是摆着点了失败）。"""
    _app()
    win = _window(tmp_path)
    try:
        assert win.composer.voice_button.isHidden(), "无转写能力不该出现麦克风"
        bubble = win._add("assistant", "你好呀")
        assert bubble.speak_button.isHidden(), "无朗读能力不该出现 🔊"
    finally:
        win.close()


def test_speak_passes_session_id_from_provider(tmp_path):
    """D98：朗读经 _speak_with_session 带本窗会话 id → 插件走 D64 档绑定。

    注入的 speak 是双参（app._speak_chat_reply 的签名）；provider 拿不到会话时
    退化为空串，仍照常朗读。单参注入的旧替身由 TypeError 回退兼容（见下一条）。
    """
    _app()
    spoken = []

    def speak(sentence, session_id=""):
        spoken.append((sentence, session_id))
        return True

    win = _window(tmp_path, speak=speak, channel_idle=lambda: True,
                  stop_speaking=lambda: None)
    try:
        class _Provider:
            def resolve_session(self):
                return "sess-from-window"

        win.service.provider = _Provider()
        bubble = win._add("assistant", "这条回复要跨端共享缓存。")
        bubble.speak_button.click()
        assert spoken == [("这条回复要跨端共享缓存。", "sess-from-window")]

        # 拿不到会话（未连 DSH / provider 无该方法）仍照常朗读，只是不带 id。
        spoken.clear()
        win.service.provider = object()
        bubble2 = win._add("assistant", "第二条回复。")
        bubble2.speak_button.click()
        assert spoken == [("第二条回复。", "")]
    finally:
        win.close()


def test_speak_accepts_legacy_single_arg_injection(tmp_path):
    """D98：只收一个参数的注入（旧测试替身/拼壳）不被双参调用打断。"""
    _app()
    spoken = []
    win = _window(tmp_path, speak=lambda s: spoken.append(s) or True,
                  channel_idle=lambda: True, stop_speaking=lambda: None)
    try:
        win._add("assistant", "单参注入照常朗读。").speak_button.click()
        assert spoken == ["单参注入照常朗读。"]
    finally:
        win.close()


def test_user_bubble_never_has_speak_button(tmp_path):
    """念自己的话没有意义——用户气泡**不建** 🔊（与 Web 端一致）。"""
    _app()
    win = _window(tmp_path, speak=lambda _s: True, channel_idle=lambda: True,
                  stop_speaking=lambda: None)
    try:
        user = win._add("user", "在吗")
        assert user.speak_button is None, "用户气泡的动作行不该有朗读按钮"
        assert user.copy_button.isVisible() or not user.copy_button.isHidden()
        assistant = win._add("assistant", "在的")
        assert assistant.speak_button is not None
    finally:
        win.close()


def test_bubble_action_icons_stay_visible_on_dark_system_theme(tmp_path):
    """D97/D103：深色系统主题下，复制/朗读两颗按钮不能被画成白底白图标。

    气泡先无父构造、再塞进聊天窗布局，构造图标那一刻沿 parent 链看不到聊天窗的
    ``menuStyle=modern``，旧实现退回系统前景色（深色系统 = 白），画在浅色动作行
    上就彻底隐形。气泡自己挂 modern 标记后应固定用 #595959 描边色。
    """
    from PySide6.QtGui import QColor, QPalette

    from pet.chat.widgets import MessageBubble

    app = _app()
    old_palette = app.palette()
    dark = QPalette(old_palette)
    for group in (QPalette.ColorGroup.Active, QPalette.ColorGroup.Inactive):
        dark.setColor(group, QPalette.ColorRole.WindowText, QColor("#ffffff"))
    app.setPalette(dark)
    try:
        bubble = MessageBubble("assistant", "看得见我吗")
        assert bubble.property("menuStyle") == "modern"
        for button in (bubble.copy_button, bubble.speak_button):
            assert button is not None
            image = button.icon().pixmap(24, 24).toImage()
            ink = [
                image.pixelColor(x, y)
                for x in range(image.width())
                for y in range(image.height())
                if image.pixelColor(x, y).alpha() > 0
            ]
            assert ink, f"{button.objectName()} 的图标是空的"
            assert min(color.lightness() for color in ink) < 150, (
                f"{button.objectName()} 的图标太浅，浅色气泡上看不见"
            )
    finally:
        app.setPalette(old_palette)


def test_prepended_bubble_can_speak_too(tmp_path):
    """D103：「加载更早」翻出来的气泡与实时新消息同口径。

    旧实现只有 ``_add`` 接了朗读，翻页走 ``_prepend`` 没接——于是历史里那条
    助手消息的 🔊 摆在那儿点了没反应（比不摆更糟）。
    """
    _app()
    spoken: list[str] = []
    win = _window(
        tmp_path,
        speak=lambda sentence: spoken.append(sentence) or True,
        channel_idle=lambda: True,
        stop_speaking=lambda: None,
    )
    try:
        bubble = win._prepend("assistant", "这是更早的一条。")
        assert bubble.speak_button is not None
        assert not bubble.speak_button.isHidden(), "有朗读能力时翻页气泡要摆 🔊"
        bubble.speak_button.click()
        assert spoken == ["这是更早的一条。"], spoken
        assert win._speaking_bubble is bubble
    finally:
        win.close()


def test_prepended_bubble_hides_speak_without_capability(tmp_path):
    """没有朗读能力时翻页气泡也不摆 🔊（与 ``_add`` 同一条口径）。"""
    _app()
    win = _window(tmp_path)
    try:
        bubble = win._prepend("assistant", "更早的一条。")
        assert bubble.speak_button is not None
        assert bubble.speak_button.isHidden()
    finally:
        win.close()


# ---------------------------------------------------------------- 朗读
def test_click_speak_feeds_the_channel_and_second_click_stops(tmp_path):
    """点 🔊 念这一条；再点同一条 = 停止（清排队 + 停通道 + 复位按钮）。"""
    _app()
    spoken: list[str] = []
    stopped: list[int] = []
    win = _window(
        tmp_path,
        speak=lambda sentence: spoken.append(sentence) or True,
        channel_idle=lambda: True,
        stop_speaking=lambda: stopped.append(1),
    )
    try:
        bubble = win._add("assistant", "今天天气不错。")
        bubble.speak_button.click()
        assert spoken == ["今天天气不错。"], spoken
        assert win._speaking_bubble is bubble
        assert not bubble.speak_button.isHidden()

        bubble.speak_button.click()
        assert stopped == [1], "再点同一条必须停通道"
        assert win._speaking_bubble is None
        assert bubble.speak_button.toolTip() == "朗读这条回复"
    finally:
        win.close()


def test_switching_bubble_stops_the_previous_one(tmp_path):
    """同一时刻只念一条：点第二条先停掉第一条。"""
    _app()
    spoken: list[str] = []
    stopped: list[int] = []
    win = _window(
        tmp_path,
        speak=lambda sentence: spoken.append(sentence) or True,
        channel_idle=lambda: True,
        stop_speaking=lambda: stopped.append(1),
    )
    try:
        first = win._add("assistant", "第一条。")
        second = win._add("assistant", "第二条。")
        first.speak_button.click()
        second.speak_button.click()
        assert spoken == ["第一条。", "第二条。"], spoken
        assert stopped == [1], "换条要停掉上一条"
        assert first.toolTip() != "" or True  # 占位：气泡自身状态在下面断言
        assert first.speak_button.toolTip() == "朗读这条回复", "上一条的按钮要复位"
        assert second.speak_button.toolTip() == "停止朗读"
    finally:
        win.close()


def test_speaking_state_resets_when_the_channel_goes_idle(tmp_path):
    """念完自动复位：队列空 + 通道空闲连续两拍 → 按钮回到「朗读」。"""
    _app()
    # channel_idle 的语义是「此刻**空闲**吗」（True = 空闲），不是「忙吗」。
    idle = {"value": False}
    win = _window(
        tmp_path,
        speak=lambda _s: True,
        channel_idle=lambda: idle["value"],
        stop_speaking=lambda: None,
    )
    try:
        bubble = win._add("assistant", "念完就该复位。")
        bubble.speak_button.click()
        assert bubble.speak_button.toolTip() == "停止朗读"
        idle["value"] = True
        assert _wait_until(_app(), lambda: win._speaking_bubble is None), "通道空闲后没复位"
        assert bubble.speak_button.toolTip() == "朗读这条回复"
    finally:
        win.close()


# ---------------------------------------------------------------- 语音输入
def test_voice_button_starts_and_stops_recording(tmp_path):
    """麦克风：空闲 → 开录（按钮变「结束并转写」+ 出现 ✕）；再点 → 结束并转写。"""
    _app()
    recorder = _FakeRecorder()
    texts: list[str] = []
    win = _window(tmp_path, transcribe=lambda wav: texts.append(wav) or "你好呀",
                  recorder=recorder)
    try:
        assert not win.composer.voice_button.isHidden(), "有转写能力要摆麦克风"
        assert win.composer.voice_cancel_button.isHidden()

        win.composer.voice_button.click()
        assert recorder.start_calls == 1
        assert recorder.recording is True
        assert not win.composer.voice_cancel_button.isHidden(), "录音中要能取消"
        assert "正在录音" in win.composer.hint.text()

        win.composer.voice_button.click()
        assert recorder.stop_calls == 1
        assert recorder.recording is False
        assert win.composer.voice_cancel_button.isHidden()
        assert _wait_until(_app(), lambda: texts == [b"WAV-BYTES"]), texts
    finally:
        win.close()


def test_transcript_fills_the_input_without_sending(tmp_path):
    """D25：转写只填进输入框，**不自动发送**（用户还要能改）。"""
    _app()
    recorder = _FakeRecorder()
    sent: list[int] = []
    win = _window(tmp_path, transcribe=lambda _wav: "帮我看看这段代码",
                  recorder=recorder)
    try:
        win.composer.send_requested.connect(lambda: sent.append(1))
        win.composer.voice_button.click()
        win.composer.voice_button.click()
        assert _wait_until(
            _app(), lambda: win.composer.input.toPlainText() == "帮我看看这段代码")
        assert sent == [], "转写后不许自动发送"
        assert win.composer.hint.text() == "内容会保存到当前角色的本地会话"
    finally:
        win.close()


def test_transcript_appends_with_a_space_when_input_not_empty(tmp_path):
    """已有半句话时补一个空格再接，避免两个词粘成一个。"""
    _app()
    recorder = _FakeRecorder()
    win = _window(tmp_path, transcribe=lambda _wav: "第二句", recorder=recorder)
    try:
        win.composer.input.setPlainText("第一句")
        win.composer.voice_button.click()
        win.composer.voice_button.click()
        assert _wait_until(
            _app(), lambda: win.composer.input.toPlainText() == "第一句 第二句"), \
            win.composer.input.toPlainText()
    finally:
        win.close()


def test_cancel_discards_the_recording(tmp_path):
    """✕ 取消：停止并丢弃这段录音——不转写、不发请求。"""
    _app()
    recorder = _FakeRecorder()
    texts: list[bytes] = []
    win = _window(tmp_path, transcribe=lambda wav: texts.append(wav) or "不该出现",
                  recorder=recorder)
    try:
        win.composer.voice_button.click()
        win.composer.voice_cancel_button.click()
        assert recorder.recording is False
        assert win.composer.voice_cancel_button.isHidden()
        # 录音器已经 emit 过 stopped，但本轮应被丢弃
        for _ in range(30):
            _app().processEvents()
            time.sleep(0.01)
        assert texts == [], "取消的录音不该送去转写"
        assert win.composer.input.toPlainText() == ""
    finally:
        win.close()


def test_limit_reached_cancels_the_whole_recording(tmp_path):
    """到上限：整段丢弃（不截断、不转写），状态行显式说明。"""
    _app()
    recorder = _FakeRecorder()
    texts: list[bytes] = []
    win = _window(tmp_path, transcribe=lambda wav: texts.append(wav) or "不该出现",
                  recorder=recorder)
    try:
        win.composer.voice_button.click()
        recorder.recording = False
        recorder.auto_cancelled.emit("录音超过 60 秒上限，已取消")
        assert win.composer.voice_cancel_button.isHidden()
        assert "60 秒上限" in win.composer.hint.text()
        assert texts == []
    finally:
        win.close()


def test_transcribe_failure_is_explicit(tmp_path):
    """转写失败必须显式说出来（红线 7），不静默、不假装成功。"""
    _app()

    def _boom(_wav):
        raise RuntimeError("DSH 连接失败（http://127.0.0.1:3080）")

    recorder = _FakeRecorder()
    win = _window(tmp_path, transcribe=_boom, recorder=recorder)
    try:
        win.composer.voice_button.click()
        win.composer.voice_button.click()
        assert _wait_until(
            _app(), lambda: "DSH 连接失败" in win.composer.hint.text()), \
            win.composer.hint.text()
        assert win.composer.input.toPlainText() == ""
        assert win.composer.voice_button.isEnabled(), "失败后麦克风要能再点"
    finally:
        win.close()


def test_microphone_start_failure_is_explicit(tmp_path):
    """麦克风打不开（被占用/无设备）：录音器 failed 信号 → 状态行说明。"""
    _app()
    recorder = _FakeRecorder(fail_start="录音启动失败：设备被占用")
    win = _window(tmp_path, transcribe=lambda _wav: "x", recorder=recorder)
    try:
        win.composer.voice_button.click()
        assert "设备被占用" in win.composer.hint.text()
        assert win.composer.voice_cancel_button.isHidden()
    finally:
        win.close()


# ---------------------------------------------------------------- 关窗收尾
def test_closing_the_window_stops_microphone_and_speaking(tmp_path):
    """关窗即收尾：麦克风立刻关（不留后台采音），正在念的朗读也停。"""
    _app()
    recorder = _FakeRecorder()
    stopped: list[int] = []
    texts: list[bytes] = []
    win = _window(
        tmp_path,
        transcribe=lambda wav: texts.append(wav) or "不该出现",
        recorder=recorder,
        speak=lambda _s: True,
        channel_idle=lambda: False,  # 通道忙：句子留在队列里，本窗一直处于「在念」
        stop_speaking=lambda: stopped.append(1),
    )
    win.composer.voice_button.click()
    bubble = win._add("assistant", "正在念的一句。")
    bubble.speak_button.click()
    assert recorder.recording is True
    assert win._speaking_bubble is bubble

    # 走公共出口 done()（X / Esc / reject 都汇到这里）；未显示的窗口上 close()
    # 不会触发 QDialog 的 reject，用 done() 才是真路径。
    win.done(0)
    assert recorder.recording is False, "关窗必须把麦克风关掉"
    assert stopped == [1], "关窗要停掉本窗正在念的朗读"
    for _ in range(20):
        _app().processEvents()
        time.sleep(0.01)
    assert texts == [], "关窗丢弃的录音不该送去转写"


# ---------------------------------------------------------------- 转写端点
def test_dsh_provider_transcribe_posts_to_stt_and_returns_text(monkeypatch):
    """``DshProvider.transcribe`` 走 ``/pet/v1/stt``，返回 text、不带会话语义。"""
    import json

    from pet.chat.dsh_backend import DshProvider
    from pet.chat.models import DshSettings

    seen: list[tuple[str, dict]] = []

    class _Response:
        def __enter__(self):
            return self

        def __exit__(self, *exc):
            return False

        def read(self):
            return json.dumps({"text": "  识别出来的话  "}).encode("utf-8")

    provider = DshProvider(DshSettings(enabled=True, base_url="http://x", token="t"))

    def _fake_open(path, payload=None, timeout=30.0):
        seen.append((path, payload or {}))
        return _Response()

    monkeypatch.setattr(provider, "_open", _fake_open)
    text = provider.transcribe(b"AUDIO", session_id="sid-1")
    assert text == "识别出来的话", "两端空白要修掉"
    assert seen[0][0] == "/pet/v1/stt"
    assert seen[0][1]["session_id"] == "sid-1"
    assert seen[0][1]["audio"] == "QVVESU8=", "音频按 base64 传"
    assert seen[0][1]["entry"] == "pet-ai", (
        "4.4.69：入口一直带——会话在插件那边过期时按这个入口的档计次（与 TTS 同口径）")


def test_dsh_provider_transcribe_reports_empty_result(monkeypatch):
    """空串（静音/没听清）是合法响应，但对用户必须显式说清楚。"""
    import json

    from pet.chat.dsh_backend import DshBackendError, DshProvider
    from pet.chat.models import DshSettings

    class _Response:
        def __enter__(self):
            return self

        def __exit__(self, *exc):
            return False

        def read(self):
            return json.dumps({"text": "   "}).encode("utf-8")

    provider = DshProvider(DshSettings(enabled=True, base_url="http://x", token=""))
    monkeypatch.setattr(provider, "_open", lambda *a, **k: _Response())
    with pytest.raises(DshBackendError) as err:
        provider.transcribe(b"AUDIO")
    assert "没有结果" in str(err.value)


def test_app_shell_speak_hands_the_scope_to_the_audio_channel():
    """fork R24 追加：``app._speak_chat_reply`` 把归属（会话 + 入口）原样交给音频通道。

    自动朗读与手动「朗读」共用这一个入口：句子属于哪条对话，通道就需要知道，
    插件才能按那个档的 TTS 链念。
    """
    from pet.app import AppShell

    shell = object.__new__(AppShell)
    spoken: list[tuple[str, dict]] = []

    class _Channel:
        def speak(self, sentence, **kwargs):
            spoken.append((sentence, kwargs))
            return True

    shell.ensure_audio_channel = lambda: _Channel()

    assert AppShell._speak_chat_reply(shell, "一句。", "sess-1", "pet-shot") is True
    assert spoken == [("一句。", {"log_tag": "回复朗读", "respect_quiet": False,
                                 "session_id": "sess-1", "entry": "pet-shot"})]
    assert AppShell._speak_chat_reply(shell, "旧调用。") is True
    assert spoken[-1][1]["session_id"] == "" and spoken[-1][1]["entry"] == ""


def test_voice_input_reply_speaker_hands_the_session_to_the_audio_channel():
    """语音输入回复朗读带本次发送解析出的会话 id（2026-12-19）。

    不带归属时插件按主入口档算，与 DSH Web 朗读按钮 / 聊天窗朗读的归属可能不同 →
    同一条回复在 Web 点朗读要重新合成。归属必须来自控制器持有的 provider 缓存。
    """
    from pet.app import AppShell

    shell = object.__new__(AppShell)
    spoken: list[tuple[str, dict]] = []

    class _Channel:
        def speak(self, sentence, **kwargs):
            spoken.append((sentence, kwargs))
            return True

    shell.ensure_audio_channel = lambda: _Channel()
    shell._chat_reply_voice_wanted = lambda: True

    class _Controller:
        def reply_session_id(self):
            return "sess-voice"

    shell._voice_input_controller = _Controller()
    AppShell._voice_reply_speaker(shell, "好的。")
    assert spoken == [("好的。", {"log_tag": "语音输入回复", "respect_quiet": False,
                                 "session_id": "sess-voice"})]

    # 取不到会话（未解析 / 替身）：session_id 为空串，朗读照常不崩
    shell._voice_input_controller = object()
    AppShell._voice_reply_speaker(shell, "照常念。")
    assert spoken[-1][0] == "照常念。" and spoken[-1][1]["session_id"] == ""


def test_auto_reader_hands_each_sentence_its_scope_through_the_real_wiring():
    """fork R24 追加：进程级「念出回复」朗读器真的接上了带归属的那个入口。

    接线守卫。朗读器缺了 ``speak_scoped`` 不会报错，只会悄悄退回不带归属的
    ``speak(text)``——那正是这次要修的缺陷（档里配的 TTS 被整个跳过）。所以不测替身：
    直接用 ``AppShell`` 自己的装配函数建朗读器，喂一条带归属的回复，看通道收到什么。
    """
    from pet.app import AppShell

    # 应用对象要先在：第二句起靠 ``QTimer.singleShot`` 排程，喂句子时还没有
    # QApplication 的话主线程没有事件派发器，定时器起不来（产品路径上应用必然先在）。
    app = _app()
    spoken: list[tuple[str, str, str]] = []

    class _Channel:
        def speak(self, sentence, *, session_id="", entry="", **_kwargs):
            spoken.append((sentence, session_id, entry))
            return True

    shell = object.__new__(AppShell)
    shell.ensure_audio_channel = lambda: _Channel()
    shell._chat_reply_voice_wanted = lambda: True
    reader = AppShell._ensure_chat_reply_reader(shell)
    try:
        reader.feed("第一句。第二句。", session_id="sess-home")
        reader.feed("入口的一句。", source="proactive:pet-shot", entry="pet-shot")
        assert _wait_until(app, lambda: len(spoken) == 3), f"三句都要念出来，实际 {spoken}"
    finally:
        reader.stop()

    assert spoken == [
        ("第一句。", "sess-home", ""),
        ("第二句。", "sess-home", ""),
        ("入口的一句。", "", "pet-shot"),
    ], "每一句都带着自己的归属到达通道（会话或入口）"
