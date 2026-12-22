# -*- coding: utf-8 -*-
"""点击自言自语朗读（self_talk_speak_enabled）的聚焦回归。

产品契约：
- 点击触发的自言自语在**文字真实显示**之后，把同一句交给音频通道
  （窗口的 ``on_self_talk_speak``，由 app 接线到 ``AppShell.speak_self_talk``）；
- 图片气泡没有可读文本 → 不出声；
- 朗读开关关闭 → 只出气泡；
- 宿主未接线（旧宿主 / 测试替身）或通道抛异常 → 静默降级，绝不影响点击本身。
"""

from __future__ import annotations

from pet import window_alerts


class _Cfg(dict):
    def click_talk_texts_for(self, character_id, click_name):
        return list(self.get("click_texts") or [])


class _Host:
    """最小宿主替身：只实现 show_click_self_talk 依赖的那几个接口。"""

    def __init__(self, *, texts=(), speak_enabled=True, on_speaker=None, fallback_text=None):
        self.cfg = _Cfg(
            {
                "character": "dafeiyu",
                "self_talk_speak_enabled": speak_enabled,
                "click_texts": list(texts),
                "fallback_text": fallback_text,
            }
        )
        self.shown = []
        self.spoken = []
        self._last_self_talk_text = None
        if on_speaker is not None:
            self.on_self_talk_speak = on_speaker

    # PetWindow 的薄委托：本测试只关心"显示了什么、朗读了什么"
    def _show_self_talk_text(self, text):
        self.shown.append(text)
        return True

    def _show_random_self_talk(self):
        """模拟回退路径：文本落地时记 _last_self_talk_text，图片落地时记 None。"""
        text = self.cfg.get("fallback_text")
        self._last_self_talk_text = text
        if text:
            self.shown.append(text)
        return True


def _record(host):
    return lambda text: host.spoken.append(text)


def test_click_talk_text_is_spoken_verbatim():
    host = _Host(texts=["今天也要好好吃饭。"])
    host.on_self_talk_speak = _record(host)

    assert window_alerts.show_click_self_talk(host, "click-1") is True

    assert host.shown == ["今天也要好好吃饭。"]
    assert host.spoken == host.shown  # 听到的 == 看到的


def test_random_text_fallback_is_spoken():
    host = _Host(fallback_text="再陪你一会儿。")
    host.on_self_talk_speak = _record(host)

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert host.spoken == ["再陪你一会儿。"]


def test_image_bubble_stays_silent():
    host = _Host(fallback_text=None)  # 随机到图片：只弹图，没有可读文本
    host.on_self_talk_speak = _record(host)

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert host.spoken == []


def test_speech_toggle_off_keeps_bubble_only():
    host = _Host(texts=["今天也要好好吃饭。"], speak_enabled=False)
    host.on_self_talk_speak = _record(host)

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert host.shown == ["今天也要好好吃饭。"]
    assert host.spoken == []


def test_missing_channel_never_breaks_the_click():
    host = _Host(texts=["今天也要好好吃饭。"])  # 未接线：on_self_talk_speak 不存在

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert host.shown == ["今天也要好好吃饭。"]


def test_channel_exception_is_swallowed():
    def boom(text):
        raise RuntimeError("audio device gone")

    host = _Host(texts=["今天也要好好吃饭。"], on_speaker=boom)

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert host.shown == ["今天也要好好吃饭。"]


def test_missing_speak_key_at_runtime_reads_as_off():
    """运行时读取的缺省同样为关：老配置 / 配置损坏时不该突然出声（只出气泡）。

    config.py 的默认值与运行时读取各自独立读缺省，两处口径必须都是关。
    """
    host = _Host(texts=["今天也要好好吃饭。"])
    host.on_self_talk_speak = _record(host)
    del host.cfg["self_talk_speak_enabled"]

    assert window_alerts.self_talk_speak_enabled(host) is False
    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert host.shown == ["今天也要好好吃饭。"]
    assert host.spoken == []


def test_speak_setting_defaults_off_and_persists(tmp_path):
    """朗读是「额外出声」：默认关闭（与 config.py 默认值一致），打开后能落盘回读。"""
    from pet.config import Config
    from pet.settings_slot_config import route_settings_config

    # 每宠键真值在 slot0 档案：生产里设置页拿到的就是这份路由视图
    config = route_settings_config(Config(base=tmp_path, instance_id="slot-0"))
    assert config.get("self_talk_speak_enabled") is False

    config.set("self_talk_speak_enabled", True)
    assert config.save() is True

    assert route_settings_config(
        Config(base=tmp_path, instance_id="slot-0")).get("self_talk_speak_enabled") is True


def test_missing_speak_key_normalizes_to_off(tmp_path):
    """配置文件里没写过这个键（老配置文件）→ 规范化后取关闭，不是沿用旧的开启。"""
    import json

    from pet.config import Config

    root = tmp_path / "appdata"
    cfg_dir = root / "dsh-pet-standalone"
    cfg_dir.mkdir(parents=True)
    (cfg_dir / "config.json").write_text(json.dumps({"version": 4}), encoding="utf-8")

    assert Config(root).data["self_talk_speak_enabled"] is False


def test_stored_speak_choice_survives_default_flip(tmp_path):
    """默认值变更只动缺省与规范化：用户已存过的值（开、关都算）一律原样保留。"""
    import json

    from pet.config import Config

    for stored in (True, False):
        root = tmp_path / f"appdata-{stored}"
        cfg_dir = root / "dsh-pet-standalone"
        cfg_dir.mkdir(parents=True)
        (cfg_dir / "config.json").write_text(
            json.dumps({"version": 4, "self_talk_speak_enabled": stored}),
            encoding="utf-8",
        )
        assert Config(root).data["self_talk_speak_enabled"] is stored


# --------------------------------------------------------------- 点击侧与周期气泡解耦


class _ClickCfg(_Cfg):
    dir = None


def _click_once(*, click_self_talk: bool, periodic: bool, speak_enabled: bool = True):
    """走真实点击入口：``PetWindow._on_click`` + 最小宿主替身。

    只提供该路径真正用到的属性/方法；``_show_click_self_talk`` 委托到真实 seam
    （``window_alerts.show_click_self_talk``），所以"显示什么、朗读什么"由产品代码决定。
    """
    from pet.window import PetWindow

    class _Pet:
        _just_dragged = False
        clicks = ["click-1"]
        on_restore_fun_windows = None
        _effects_consume_click = None

        def __init__(self):
            self.cfg = _ClickCfg({
                "click_sound_pack": {"kind": "custom"},
                "character": "dafeiyu",
                "self_talk_speak_enabled": speak_enabled,
            })
            self.click_show_self_talk = click_self_talk
            self._self_talk_enabled = periodic
            self.shown: list[str] = []
            self.spoken: list[str] = []
            self.scheduled: list[bool] = []
            self.on_self_talk_speak = self.spoken.append

        def _pick(self, sequence):
            return sequence[0]

        def _cancel_move(self) -> None:
            pass

        def _start_squash(self) -> None:
            pass

        def _switch(self, name) -> None:
            pass

        def _schedule_click_sound(self) -> None:
            pass

        def _show_click_self_talk(self, click_name):
            return window_alerts.show_click_self_talk(self, click_name)

        def _show_self_talk_text(self, text):
            self.shown.append(text)
            self._last_self_talk_text = text
            return True

        def _show_random_self_talk(self):
            self._last_self_talk_text = "再陪你一会儿。"
            self.shown.append(self._last_self_talk_text)
            return True

        def _schedule_self_talk(self, *, after_display=False):
            self.scheduled.append(bool(after_display))

    pet = _Pet()
    PetWindow._on_click(pet)
    return pet


def test_click_self_talk_speaks_without_periodic_bubbles():
    """只开「点击触发自言自语」、关掉「气泡自言自语」也要出气泡并朗读。

    本轮解耦的契约：点击自言自语是**独立开关**，不再依附周期气泡总开关
    （原先 ``_on_click`` 要求两者同时开启，导致只想点击听声的用户无从开启）。
    """
    pet = _click_once(click_self_talk=True, periodic=False)

    assert pet.shown == ["再陪你一会儿。"]
    assert pet.spoken == ["再陪你一会儿。"]
    assert pet.scheduled == [True]


def test_click_self_talk_off_stays_silent_even_with_periodic_bubbles():
    """反向：只开周期气泡、关掉「点击触发自言自语」时，点击不出气泡也不朗读。"""
    pet = _click_once(click_self_talk=False, periodic=True)

    assert pet.shown == []
    assert pet.spoken == []
    assert pet.scheduled == []


def test_click_self_talk_speech_toggle_off_keeps_bubble_only_at_click():
    """点击侧朗读开关关闭：仍然出气泡，只是不出声。"""
    pet = _click_once(click_self_talk=True, periodic=False, speak_enabled=False)

    assert pet.shown == ["再陪你一会儿。"]
    assert pet.spoken == []


def test_click_speech_alone_asks_for_the_audio_channel():
    """音频通道存在性判定：只想要点击出声的用户也要拿到通道。"""
    from pet.app import AppShell

    class _Shell:
        def __init__(self, **values):
            self.config = _Cfg(values)

        def _self_talk_voice_configs(self):
            # 这两个键是**每宠键**：真值在各自的 slot 档案里，主配置只是 slot0 兜底。
            # 判据必须读"每只宠此刻真正在用的那份视图"（v4.3.3 用户实测：设置里
            # 勾着、档案里也有值，点击就是不朗读且无日志——判据读主配置恒 False）。
            return [self.config]

    def wanted(**values) -> bool:
        return AppShell._self_talk_speak_wanted(_Shell(**values))

    assert wanted(self_talk_speak_enabled=True, click_show_self_talk=True, self_talk_enabled=False) is True
    assert wanted(self_talk_speak_enabled=True, click_show_self_talk=False, self_talk_enabled=True) is False
    assert wanted(self_talk_speak_enabled=False, click_show_self_talk=True, self_talk_enabled=True) is False
    # 键缺失（老配置）→ 缺省为关，不因"读不到"就白建音频通道
    assert wanted(click_show_self_talk=True, self_talk_enabled=True) is False


def test_click_speech_judges_each_pet_own_slot_view():
    """通道判据按**每宠视图**判断，不看主配置（v4.3.3 用户实测的根因）。

    ``self_talk_speak_enabled`` 与 ``click_show_self_talk`` 都在 ``PER_PET_KEYS``
    里：设置页写进 ``config-slot-N.json``，主配置里根本没有这两个键。判据读主配置
    就永远是 False —— 音频通道不建，点击静默无声、连日志都没有。
    """
    from pet.app import AppShell

    class _Shell:
        def __init__(self, main, pets):
            self.config = _Cfg(main)
            self._pets = [_Cfg(values) for values in pets]

        def _self_talk_voice_configs(self):
            return self._pets

    silent_main = {}          # 主配置里没有这两个每宠键
    pet_on = {"self_talk_speak_enabled": True, "click_show_self_talk": True}
    pet_off = {"self_talk_speak_enabled": False, "click_show_self_talk": True}

    assert AppShell._self_talk_speak_wanted(_Shell(silent_main, [pet_on])) is True, (
        "slot 档案开着就必须建通道（主配置没有这些键是正常的）")
    assert AppShell._self_talk_speak_wanted(_Shell(silent_main, [pet_off])) is False
    assert AppShell._self_talk_speak_wanted(
        _Shell(silent_main, [pet_off, pet_on])) is True, "任一只开着就要通道"
    assert AppShell._self_talk_speak_wanted(_Shell(silent_main, [])) is False


# --------------------------------------------------------------- 点击互动门禁（4.4.64）


class _GateBubble:
    def __init__(self):
        self.visible = True

    def isVisible(self):
        return self.visible


def test_reclick_ignored_until_bubble_hidden_and_speech_finished():
    """一次点击回应期间（语音未读完或气泡未消失）再点不产生新互动。"""
    from pet import window_alerts

    host = _Host(texts=["今天也要好好吃饭。"])
    bubble = _GateBubble()
    host._speech_bubble = bubble
    host.speech_busy = True
    host.on_self_talk_speaking = lambda: host.speech_busy

    def speaker(text):
        host.spoken.append(text)
        return True

    host.on_self_talk_speak = speaker

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert window_alerts.click_interaction_active(host) is True
    assert host.shown == ["今天也要好好吃饭。"] and len(host.spoken) == 1

    # 气泡还在、语音还在进行：再点完全忽略（不弹新气泡、不再发起朗读）
    assert window_alerts.show_click_self_talk(host, "click-1") is False
    assert host.shown == ["今天也要好好吃饭。"] and len(host.spoken) == 1

    # 气泡消失但语音还没读完：仍不放行
    bubble.visible = False
    window_alerts._poll_click_interaction(host)
    assert window_alerts.click_interaction_active(host) is True
    assert window_alerts.show_click_self_talk(host, "click-1") is False

    # 语音读完：门禁放行，下一次点击正常产生新互动
    host.speech_busy = False
    window_alerts._poll_click_interaction(host)
    assert window_alerts.click_interaction_active(host) is False
    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert len(host.spoken) == 2


def test_gate_waits_for_bubble_when_speech_is_off():
    """只出气泡不朗读：门禁持续到气泡消失为止。"""
    from pet import window_alerts

    host = _Host(texts=["今天也要好好吃饭。"], speak_enabled=False)
    bubble = _GateBubble()
    host._speech_bubble = bubble
    host.on_self_talk_speak = lambda text: (_ for _ in ()).throw(AssertionError("不该朗读"))

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert window_alerts.click_interaction_active(host) is True
    window_alerts._poll_click_interaction(host)
    assert window_alerts.click_interaction_active(host) is True, "气泡还在就不放行"
    bubble.visible = False
    window_alerts._poll_click_interaction(host)
    assert window_alerts.click_interaction_active(host) is False


def test_second_click_on_pet_is_ignored_while_gate_active():
    """真实点击入口：门禁期间再点桌宠不产生新气泡/朗读/点击动画。"""
    from pet import window_alerts
    from pet.window import PetWindow

    pet = _click_once(click_self_talk=True, periodic=False)
    assert pet.shown == ["再陪你一会儿。"]
    first_shown = list(pet.shown)
    first_spoken = list(pet.spoken)

    PetWindow._on_click(pet)
    assert pet.shown == first_shown and pet.spoken == first_spoken

    window_alerts._clear_click_interaction(pet)
    PetWindow._on_click(pet)
    assert len(pet.shown) == len(first_shown) + 1
    assert len(pet.spoken) == len(first_spoken) + 1


def test_gate_suppresses_click_sound_and_click_feedback(monkeypatch):
    """门禁期间再点：点击音效也不响（此前只挡了 _on_click，声音照响）。"""
    from PySide6.QtCore import QPoint, Qt

    from pet import window as window_mod
    from pet.window import PetWindow

    sounds = []
    monkeypatch.setattr(window_mod, "play_press_sound",
                        lambda pair, vol: sounds.append(("press", vol)))
    monkeypatch.setattr(window_mod, "play_release_sound",
                        lambda pair, vol: sounds.append(("release", vol)))

    class _Pos:
        def __init__(self, point):
            self._point = point

        def toPoint(self):
            return self._point

    class _Event:
        def __init__(self, point):
            self._point = point

        def button(self):
            return Qt.MouseButton.LeftButton

        def globalPosition(self):
            return _Pos(self._point)

        def accept(self):
            pass

    class _ReleasePet:
        def __init__(self):
            self.cfg = _ClickCfg({"click_sound_volume": 0.7})
            self._press_sound_pair = ("press.wav", "release.wav")
            self.click_sound_enabled = True
            self._dragging = False
            self._interaction_state = "IDLE"
            self._press_global = QPoint(10, 10)
            self._lock_press_active = False
            self._grab_offset = None
            self._effects_probe_active = None
            self.scale = 1.0
            self.clicks_done = 0
            self.hint_done = 0

        def mark_activity(self):
            pass

        def _sync_drag_polling(self, value):
            pass

        def _apply_effective_mouse_through(self):
            pass

        def _update_interaction_hold(self):
            pass

        def _effects_on_release(self, was_dragging):
            pass

        def _try_open_quick_chat_from_bubble(self, g):
            return False

        def _on_click(self):
            self.clicks_done += 1

        def on_user_interaction(self):
            self.hint_done += 1

    pet = _ReleasePet()
    pet._click_interaction_active = True
    PetWindow.mouseReleaseEvent(pet, _Event(QPoint(12, 12)))
    assert sounds == []
    assert pet.clicks_done == 0 and pet.hint_done == 0

    pet._click_interaction_active = False
    PetWindow.mouseReleaseEvent(pet, _Event(QPoint(12, 12)))
    assert sounds == [("press", 0.7), ("release", 0.7)]
    assert pet.clicks_done == 1 and pet.hint_done == 1


def test_click_self_talk_holds_bubble_while_speech_busy_and_releases_after():
    """语音生成/朗读期间暂停气泡自动隐藏；语音结束后恢复剩余倒计时。

    回归：点击自说自话默认气泡时长 3.2s，TTS 合成+朗读更久时气泡先消失，
    但点击门禁仍按语音状态守着（用户实测「不可互动遵守了、气泡先没了」）。
    """
    from pet import window_alerts

    class _HoldingBubble(_GateBubble):
        def __init__(self):
            super().__init__()
            self.held = 0
            self.released = 0
            self.holding = False

        def hold_auto_hide(self):
            self.held += 1
            self.holding = True
            return True

        def release_auto_hide(self):
            self.released += 1
            self.holding = False
            return True

    host = _Host(texts=["今天也要好好吃饭。"])
    bubble = _HoldingBubble()
    host._speech_bubble = bubble
    host.speech_busy = True
    host.on_self_talk_speaking = lambda: host.speech_busy

    def speaker(text):
        host.spoken.append(text)
        return True

    host.on_self_talk_speak = speaker

    assert window_alerts.show_click_self_talk(host, "click-1") is True
    assert bubble.held == 1 and bubble.holding is True, "语音一开始就暂停气泡倒计时"
    assert window_alerts.click_interaction_active(host) is True

    window_alerts._poll_click_interaction(host)
    assert bubble.holding is True, "语音还在进行：保持暂停"
    assert window_alerts.click_interaction_active(host) is True

    host.speech_busy = False
    window_alerts._poll_click_interaction(host)
    assert bubble.released == 1 and bubble.holding is False, "语音结束恢复剩余倒计时"
    assert window_alerts.click_interaction_active(host) is True, "气泡还在屏上仍不放行"

    bubble.visible = False
    window_alerts._poll_click_interaction(host)
    assert window_alerts.click_interaction_active(host) is False
