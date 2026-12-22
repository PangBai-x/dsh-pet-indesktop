# -*- coding: utf-8 -*-
"""全局快捷键：文本口径（``hotkey_spec``）与服务（``hotkeys``）的回归。

**不碰真实系统**：``user32`` 是注入的替身（内部维护"已占用组合"表），原生消息
由手工构造的 ``MSG`` 喂进 ``nativeEventFilter``，所以这些用例在 CI 的三个平台上
都能跑（非 Windows 走 ``supported=False`` 那条路）。
"""
from __future__ import annotations

import ctypes
import os

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

from pet import hotkey_spec as spec
from pet import hotkeys
from pet.hotkeys import GlobalHotkeyService


@pytest.fixture
def qapp_():
    app = QApplication.instance() or QApplication([])
    return app


# ---------------------------------------------------------------- 文本口径
@pytest.mark.parametrize("text,expected", [
    ("Ctrl+Alt+P", (spec.MOD_CONTROL | spec.MOD_ALT, 0x50)),
    ("ctrl+shift+f9", (spec.MOD_CONTROL | spec.MOD_SHIFT, 0x78)),
    ("Alt+Space", (spec.MOD_ALT, 0x20)),
    ("Win+F1", (spec.MOD_WIN, 0x70)),
    (" Meta + num5 ", (spec.MOD_WIN, 0x65)),
])
def test_parse_accepts_common_combinations(text, expected):
    assert spec.parse(text) == expected


@pytest.mark.parametrize("text", [
    "P",            # 没有修饰键：会抢走整个系统的普通打字
    "Ctrl",         # 只有修饰键
    "Ctrl+P+Q",     # 两个普通键
    "Ctrl+",        # 残缺
    "Ctrl+Alt+😂",   # 白名单外
    "",
    None,
])
def test_parse_rejects_unsafe_or_incomplete(text):
    assert spec.parse(text) is None


def test_normalize_fixes_order_case_and_garbage():
    assert spec.normalize("alt+ctrl+p") == "Ctrl+Alt+P"
    assert spec.normalize("SHIFT+WIN+F24") == "Shift+Win+F24"
    assert spec.normalize("garbage") == ""
    assert spec.display("") == "未设置"
    # 反向：注册位（含 MOD_NOREPEAT）能解回规范写法
    assert spec.from_win32(spec.MOD_CONTROL | spec.MOD_NOREPEAT, 0x50) == "Ctrl+P"


# ---------------------------------------------------------------- 服务
class _FakeUser32:
    """``RegisterHotKey`` 替身：可指定"已被占用"的组合。"""

    def __init__(self, occupied=()):
        self.occupied = {(int(m), int(v)) for m, v in occupied}
        self.registered: dict[int, tuple[int, int]] = {}
        self.unregistered: list[int] = []
        self._next = 1

    def RegisterHotKey(self, hwnd, hotkey_id, modifiers, vk):  # noqa: N802
        if (int(modifiers) & ~spec.MOD_NOREPEAT, int(vk)) in self.occupied:
            return 0
        self.registered[int(hotkey_id)] = (int(modifiers), int(vk))
        return 1

    def UnregisterHotKey(self, hwnd, hotkey_id):  # noqa: N802
        self.unregistered.append(int(hotkey_id))
        return 1 if self.registered.pop(int(hotkey_id), None) else 0


def test_apply_registers_bindings_and_reports_failures():
    user32 = _FakeUser32(occupied={(spec.MOD_CONTROL | spec.MOD_ALT, 0x50)})
    service = GlobalHotkeyService(app=None, user32=user32, install_native_filter=False,
                                 supported=True)
    failures = service.apply(
        {"look_screen": "Ctrl+Alt+P", "screen_capture": "Ctrl+Alt+L", "voice_record": ""},
        {"look_screen": lambda: None, "screen_capture": lambda: None})

    assert [item[0] for item in failures] == ["look_screen"], "被占用必须如实报出来"
    assert "可能已被其他程序占用" in failures[0][2]
    assert set(service.active_bindings()) == {"screen_capture"}, "只有真的注册上的才算生效"
    assert len(user32.registered) == 1


def test_apply_is_a_full_reset_and_clear_unregisters_everything():
    user32 = _FakeUser32()
    service = GlobalHotkeyService(app=None, user32=user32, install_native_filter=False,
                                 supported=True)
    service.apply({"look_screen": "Ctrl+Alt+P"}, {})
    first_ids = set(user32.registered)

    service.apply({"screen_capture": "Ctrl+Alt+L"}, {})

    assert first_ids and not (first_ids & set(user32.registered)), "改键后旧键不能还活着"
    assert set(user32.unregistered) >= first_ids

    service.clear()
    assert user32.registered == {}
    assert service.active_bindings() == {}


def test_unsupported_platform_registers_nothing():
    user32 = _FakeUser32()
    service = GlobalHotkeyService(app=None, user32=user32, install_native_filter=False,
                                 supported=False)
    assert service.apply({"look_screen": "Ctrl+Alt+P"}, {}) == []
    assert user32.registered == {}, "非 Windows 不许装模作样注册"
    assert service.install() is False


def _feed_hotkey(service, hotkey_id):
    msg = hotkeys._MSG()
    msg.message = hotkeys.WM_HOTKEY
    msg.wParam = int(hotkey_id)
    return service.nativeEventFilter(b"windows_generic_MSG", ctypes.addressof(msg))


def test_wm_hotkey_dispatches_the_bound_action():
    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True)
    fired: list[str] = []
    service.apply({"look_screen": "Ctrl+Alt+P"},
                  {"look_screen": lambda: fired.append("look_screen")})

    hotkey_id = next(iter(user32.registered))
    handled, _result = _feed_hotkey(service, hotkey_id)
    assert handled is True, "认领这条原生消息"
    assert fired == [], "重活必须回事件循环，不在原生消息里直接跑"

    qapp.processEvents()
    assert fired == ["look_screen"]


def test_wm_hotkey_for_unknown_id_is_ignored():
    qapp = QApplication.instance() or QApplication([])
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(),
                                 install_native_filter=False, supported=True)
    service.apply({"look_screen": "Ctrl+Alt+P"}, {"look_screen": lambda: None})
    handled, _ = _feed_hotkey(service, 0x6EFE)
    assert handled is False, "别人的热键 id 不许吞"


# ---------------------------------------------------------------- 设置页接线
def test_chord_to_text_requires_a_modifier_and_known_key():
    """录入控件只收「修饰键 + 白名单按键」，其余返回空串（= 不绑）。"""
    from PySide6.QtGui import QKeySequence

    from pet import settings_hotkeys

    assert settings_hotkeys.chord_to_text(QKeySequence("Ctrl+Alt+P")) == "Ctrl+Alt+P"
    assert settings_hotkeys.chord_to_text(QKeySequence("Alt+F9")) == "Alt+F9"
    assert settings_hotkeys.chord_to_text(QKeySequence("P")) == "", "无修饰键会抢走打字"
    assert settings_hotkeys.chord_to_text(QKeySequence()) == ""


def test_hotkey_rows_exist_and_save_round_trips(tmp_path, monkeypatch):
    """「互动 · 快捷键」三行 + 录音上限确实在页里，保存能把值写进配置。"""
    from PySide6.QtWidgets import QApplication, QSpinBox

    from pet.config import Config
    from pet.modern_settings_dialog import ModernSettingsDialog
    from pet import hotkey_spec as spec

    qapp = QApplication.instance() or QApplication([])
    config = Config(base=tmp_path)
    dialog = ModernSettingsDialog(config, include_ai=False)
    try:
        for action in hotkeys.ACTIONS:
            assert dialog.findChild(object, f"hotkeyEdit_{action}") is not None
            assert dialog.findChild(object, f"hotkeyClear_{action}") is not None

        limit = dialog.findChild(QSpinBox, "voiceMaxSecondsSpin")
        assert limit is not None, "录音上限行必须在「互动 · 快捷键」页"
        assert limit.minimum() == 10 and limit.maximum() == 240
        assert limit.value() == 60, "默认 60 秒"

        dialog._hotkey_values = {"look_screen": "Ctrl+Alt+P",
                                 "screen_capture": ""}
        limit.setValue(120)
        from pet import settings_hotkeys

        settings_hotkeys.save_hotkey_settings(dialog)
        # 设置页用的是 SlotRoutedConfig（全局键最终落主 config.json）
        assert dialog.config.get("hotkey_look_screen") == "Ctrl+Alt+P"
        assert dialog.config.get("hotkey_screen_capture") == ""
        assert dialog.config.get("voice_input_max_seconds") == 120
        dialog.config.save()
        assert Config(base=tmp_path).get("hotkey_look_screen") == "Ctrl+Alt+P", "要真落盘"
        assert Config(base=tmp_path).get("voice_input_max_seconds") == 120, "上限落盘"

        dialog._hotkey_values = {"look_screen": "nonsense"}
        settings_hotkeys.save_hotkey_settings(dialog)
        assert dialog.config.get("hotkey_look_screen") == "", "脏值不许写进配置"
    finally:
        dialog.deleteLater()
        qapp.processEvents()


# ---------------------------------------------------------------- 审查补的边界
@pytest.mark.parametrize("text", ["Ctrl+ß", "Ctrl+é", "Ctrl+²", "Ctrl+中"])
def test_parse_never_raises_on_non_ascii_single_characters(text):
    """非 ASCII 单字符：``"ß".isalpha()`` 为真但 `"ß".upper() == "SS"`，`ord("SS")` 会抛
    TypeError——那异常发生在 ``Config.__init__`` 的归一化里，一条手改配置就能让主程序
    和设置页都起不来。这里断言"绝不抛、且判为不支持"。"""
    assert spec.parse(text) is None
    assert spec.normalize(text) == ""


def test_config_survives_a_unicode_hotkey_value(tmp_path):
    """手写一个非法热键进配置文件，Config 必须能构造出来并清空它。"""
    from pet.config import Config

    payload = tmp_path / "config.json"
    payload.write_text('{"hotkey_look_screen": "Ctrl+ß"}', encoding="utf-8")
    config = Config(base=tmp_path)  # 不许抛
    assert config.get("hotkey_look_screen") == ""


@pytest.mark.parametrize("text", ["Ctrl+Alt+P", "Win+F1", "Ctrl+num5",
                                  "Ctrl+PrintScreen", "Ctrl+PageUp", "Alt+Space"])
def test_our_notation_round_trips_through_the_edit_widget(text):
    """录入框回显必须走 ``(mods, vk)`` 反构造，不能 ``QKeySequence(text)``。

    后者对我们自己的写法（``Win`` / ``num5``）实测解析成空序列——控件显示"未设置"
    而配置里明明有值。这里断言"文本 → 序列 → 文本"回到同一个规范写法。
    """
    from PySide6.QtWidgets import QApplication

    from pet import settings_hotkeys

    qapp = QApplication.instance() or QApplication([])
    sequence = settings_hotkeys.text_to_sequence(text)
    assert not sequence.isEmpty(), f"{text} 必须能回显到录入框"
    assert settings_hotkeys.chord_to_text(sequence) == text
    # 小键盘数字要用小键盘的虚拟键码，不能悄悄变成主键盘数字
    if "num" in text:
        assert spec.parse(settings_hotkeys.chord_to_text(sequence))[1] >= 0x60
    del qapp


@pytest.mark.parametrize("text", [
    "Ctrl+ı", "Ctrl+ſ", "Ctrl+CapsLocK", "Ctrl+NumLocK", "Ctrl+BacKspace",
    "Ctrl+Ａ", "Ctrl+中",
])
def test_unicode_variants_never_register_another_ascii_key(text):
    """非 ASCII 变体一律不支持——包括「小写化后变成 ASCII」的那些。

    - ``"ı".upper() == "I"``、``"ſ".upper() == "S"``（单字符分支）
    - ``"K".lower() == "k"``：``"CapsLocK"`` 小写化后是纯 ASCII，会命中 CapsLock
      （多字符分支）
    两条分支都必须看**原始串**是不是 ASCII，否则这些字符会静默绑到别的键上。
    """
    assert spec.parse(text) is None, f"{text} 不许被当成合法热键"
    assert spec.normalize(text) == ""


def test_second_service_instance_is_reported(qapp_, caplog):
    """进程内出现第二个服务实例要告警（热键 id 是进程级的，会互相顶掉）。"""
    import logging as _logging

    from pet import hotkeys as hk

    user32 = _FakeUser32()
    first = GlobalHotkeyService(app=qapp_, user32=user32, install_native_filter=False,
                                supported=True)
    second = GlobalHotkeyService(app=qapp_, user32=user32, install_native_filter=False,
                                 supported=True)
    with caplog.at_level(_logging.WARNING):
        first.install()
        second.install()

    assert any("第二个服务实例" in record.getMessage() for record in caplog.records)
    del hk
    first.uninstall()
    second.uninstall()


@pytest.mark.parametrize("text", ["Ctrl+num*", "Ctrl+numplus", "Ctrl+num-",
                                  "Ctrl+num.", "Ctrl+num/", "Ctrl+num5",
                                  "Ctrl+CapsLock", "Ctrl+NumLock", "Ctrl+ScrollLock"])
def test_numpad_and_lock_keys_round_trip(text):
    """小键盘运算符与三个锁键：录入 → 保存 → 回显必须闭环。

    这些键在 Win32 侧是独立虚拟键码，在 Qt 侧是"普通键 + KeypadModifier"；任一方向
    漏映射都会变成"绑上了但框里显示空"。
    """
    from PySide6.QtWidgets import QApplication

    from pet import settings_hotkeys

    qapp = QApplication.instance() or QApplication([])
    sequence = settings_hotkeys.text_to_sequence(text)
    assert not sequence.isEmpty(), f"{text} 必须能回显"
    assert settings_hotkeys.chord_to_text(sequence) == text


def test_legacy_num_plus_spelling_still_parses():
    """旧写法 ``Ctrl+num+``（与分隔符冲突）在入口归一化后仍能解析。"""
    assert spec.parse("Ctrl+num+") == (spec.MOD_CONTROL, 0x6B)
    assert spec.normalize("ctrl+NUM+") == "Ctrl+numplus"


# ---------------------------------------------------------------- F 区裸键（D17 语音输入）
@pytest.mark.parametrize("text,vk", [("F9", 0x78), ("f10", 0x79), (" F11 ", 0x7A), ("F24", 0x87)])
def test_parse_accepts_bare_function_keys(text, vk):
    """D17：F 区允许裸键（裸字母是灾难，F 区是约定俗成的"不参与打字"区域；
    语音输入三热键可绑裸 F9/F10/F11——出厂不预占，D90）。"""
    assert spec.parse(text) == (0, vk)


@pytest.mark.parametrize("text", ["P", "5", "Enter", "Space", "PrintScreen",
                                  "num5", "numplus", "CapsLock"])
def test_parse_still_rejects_bare_non_function_keys(text):
    """原纪律保持：裸字母/数字会抢走系统打字；裸命名键同样有全局吞键问题，
    不在 D17 放行范围内（只放 F1..F24）。"""
    assert spec.parse(text) is None


def test_canonical_allows_zero_mods_only_for_function_keys():
    assert spec.canonical(0, 0x78) == "F9"
    assert spec.canonical(0, 0x50) is None, "裸字母照样不给规范写法"
    assert spec.canonical(spec.MOD_CONTROL, 0x78) == "Ctrl+F9"


def test_normalize_round_trips_bare_f_keys():
    assert spec.normalize("f9") == "F9"
    assert spec.from_win32(spec.MOD_NOREPEAT, 0x78) == "F9"


def test_actions_include_voice_input_trio():
    """D17 三动作进 ACTIONS（设置页按这张表自动生成行）。"""
    assert set(hotkeys.ACTIONS) >= {"voice_record", "voice_send", "voice_capture_send"}
    assert hotkeys.ACTIONS["voice_record"] == "hotkey_voice_record"
    assert hotkeys.ACTIONS["voice_send"] == "hotkey_voice_send"
    assert hotkeys.ACTIONS["voice_capture_send"] == "hotkey_voice_capture"
    for action in ("voice_record", "voice_send", "voice_capture_send"):
        assert hotkeys.ACTION_LABELS.get(action), "每个动作都要有中文名"


def test_apply_registers_bare_f_key_binding():
    """裸 F9 全链路：apply → RegisterHotKey（仅 MOD_NOREPEAT，无修饰位）→ 派发。"""
    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True)
    fired: list[str] = []
    failures = service.apply(
        {"voice_record": "F9", "voice_send": "", "voice_capture_send": ""},
        {"voice_record": lambda: fired.append("voice_record")})
    assert failures == []
    assert list(user32.registered.values()) == [(spec.MOD_NOREPEAT, 0x78)]
    hotkey_id = next(iter(user32.registered))
    handled, _ = _feed_hotkey(service, hotkey_id)
    assert handled
    qapp.processEvents()
    assert fired == ["voice_record"]


def test_voice_hotkey_defaults_are_unbound(tmp_path):
    """D90：语音三热键出厂**不绑**（裸 F 区全局吞键，不该替新装用户占键）。

    F 区裸键的解析/注册能力照旧保留（用户自己绑 F9/F10/F11 仍然可用）。
    """
    from pet.config import Config

    config = Config(base=tmp_path)
    assert config.get("hotkey_voice_record") == ""
    assert config.get("hotkey_voice_send") == ""
    assert config.get("hotkey_voice_capture") == ""


def test_chord_to_text_allows_bare_function_keys():
    """录入框对裸 F 键放行（与 parse 放行同口径；裸字母仍拒）。"""
    from PySide6.QtGui import QKeySequence

    from pet import settings_hotkeys

    assert settings_hotkeys.chord_to_text(QKeySequence("F9")) == "F9"
    assert settings_hotkeys.chord_to_text(QKeySequence("F11")) == "F11"
    assert settings_hotkeys.chord_to_text(QKeySequence("P")) == ""


def test_ai_chat_hotkey_is_removed(tmp_path):
    """4.4.64：删除「AI 对话」热键（动作/配置键/设置行都不再有）。"""
    from pet.config import Config

    assert "open_chat" not in hotkeys.ACTIONS
    assert "hotkey_open_chat" not in hotkeys.ACTIONS.values()
    cfg = Config(base=tmp_path)
    assert "hotkey_open_chat" not in cfg.data


# ---------------------------------------------------------------- 低级键盘钩子回退（2026-12-19）
class _FakeHookApi:
    """WH_KEYBOARD_LL 钩子替身：记录 install/uninstall，``fire`` 模拟键盘事件。"""

    def __init__(self, fail: bool = False):
        self.fail = fail
        self.handler = None
        self.installed = 0
        self.uninstalled = 0
        self.handles: list = []

    def install(self, handler):
        self.installed += 1
        if self.fail:
            return None
        self.handler = handler
        handle = ("hook", self.installed)
        self.handles.append(handle)
        return handle

    def uninstall(self, handle):
        self.uninstalled += 1
        assert handle in self.handles
        self.handler = None
        return True

    def fire(self, vk, down=True, mods=0):
        if self.handler is not None:
            self.handler(int(vk), bool(down), int(mods))


def test_low_level_hook_dispatches_when_wm_hotkey_is_blocked():
    """前台为管理员权限全屏游戏时 WM_HOTKEY 被 UIPI 屏蔽：低级钩子仍能触发动作。"""
    qapp = QApplication.instance() or QApplication([])
    hook = _FakeHookApi()
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(), install_native_filter=False,
                                 supported=True, hook_api=hook)
    fired: list[str] = []
    failures = service.apply(
        {"voice_record": "F9", "voice_send": "Ctrl+Alt+S"},
        {"voice_record": lambda: fired.append("voice_record"),
         "voice_send": lambda: fired.append("voice_send")})
    assert failures == []
    assert hook.installed == 1

    # 只走钩子（模拟 WM_HOTKEY 永远不到）：F9 裸键、Ctrl+Alt+S
    hook.fire(0x78, down=True, mods=0)
    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    assert fired == [], "重活回事件循环，不在钩子回调里直接跑"
    qapp.processEvents()
    assert fired == ["voice_record", "voice_send"]


def test_low_level_hook_and_wm_hotkey_fire_once_per_press():
    """同一次按键两路都到：钩子先派发、WM_HOTKEY 紧随其后按重复丢弃，只触发一次。"""
    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    hook = _FakeHookApi()
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook)
    fired: list[str] = []
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: fired.append("rec")})
    hotkey_id = next(iter(user32.registered))

    hook.fire(0x78, down=True, mods=0)
    handled, _ = _feed_hotkey(service, hotkey_id)
    assert handled is True
    qapp.processEvents()
    assert fired == ["rec"], "一次物理按键只触发一次"

    # 松开后再按：两路又各来一次，仍只触发一次（第二次按键照样生效）
    hook.fire(0x78, down=False, mods=0)
    hook.fire(0x78, down=True, mods=0)
    _feed_hotkey(service, hotkey_id)
    qapp.processEvents()
    assert fired == ["rec", "rec"]


def test_wm_hotkey_still_works_when_hook_saw_nothing():
    """钩子没看到这次按键（被系统摘钩/超时）：WM_HOTKEY 照常兜底触发。"""
    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    hook = _FakeHookApi()
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook)
    fired: list[str] = []
    service.apply({"look_screen": "Ctrl+Alt+P"}, {"look_screen": lambda: fired.append("look")})
    hotkey_id = next(iter(user32.registered))
    _feed_hotkey(service, hotkey_id)
    qapp.processEvents()
    assert fired == ["look"]


def test_low_level_hook_matches_modifiers_and_ignores_auto_repeat():
    qapp = QApplication.instance() or QApplication([])
    hook = _FakeHookApi()
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(), install_native_filter=False,
                                 supported=True, hook_api=hook)
    fired: list[str] = []
    service.apply({"voice_send": "Ctrl+Alt+S"},
                  {"voice_send": lambda: fired.append("send")})

    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL)          # 少一个修饰键
    hook.fire(0x53, down=False, mods=spec.MOD_CONTROL)
    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL | spec.MOD_SHIFT)  # 多一个修饰键
    hook.fire(0x53, down=False, mods=spec.MOD_CONTROL | spec.MOD_SHIFT)
    hook.fire(0x54, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)    # 不是绑定的键
    hook.fire(0x54, down=False, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)    # 按住不放的自动重复
    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)    # 仍是重复
    qapp.processEvents()
    assert fired == ["send"], "修饰键必须精确匹配，按住不放只触发一次"

    hook.fire(0x53, down=False, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    hook.fire(0x53, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    qapp.processEvents()
    assert fired == ["send", "send"], "松开后再按是新的按键"


def test_low_level_hook_installed_and_removed_with_bindings():
    qapp = QApplication.instance() or QApplication([])
    hook = _FakeHookApi()
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(), install_native_filter=False,
                                 supported=True, hook_api=hook)
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: None})
    assert hook.installed == 1 and hook.handler is not None
    service.clear()
    assert hook.uninstalled == 1 and hook.handler is None
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: None})
    assert hook.installed == 2, "重新绑定后再装回钩子"
    service.uninstall()
    assert hook.uninstalled == 2 and hook.handler is None


def test_occupied_binding_does_not_fall_back_to_hook(caplog):
    """被别的程序占用的组合不得用钩子偷偷触发（否则那个程序也收到键 = 双份）。"""
    import logging as _logging

    qapp = QApplication.instance() or QApplication([])
    hook = _FakeHookApi()
    user32 = _FakeUser32(occupied={(spec.MOD_CONTROL | spec.MOD_ALT, 0x50)})
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook)
    fired: list[str] = []
    with caplog.at_level(_logging.WARNING):
        failures = service.apply(
            {"look_screen": "Ctrl+Alt+P", "screen_capture": "Ctrl+Alt+L"},
            {"look_screen": lambda: fired.append("look"),
             "screen_capture": lambda: fired.append("cap")})
    assert [item[0] for item in failures] == ["look_screen"]
    hook.fire(0x50, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    hook.fire(0x4C, down=True, mods=spec.MOD_CONTROL | spec.MOD_ALT)
    qapp.processEvents()
    assert fired == ["cap"], "占用失败的组合不挂钩子；注册成功的照常触发"


def test_hook_install_failure_degrades_to_register_hotkey_with_warning(caplog):
    import logging as _logging

    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    hook = _FakeHookApi(fail=True)
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook)
    fired: list[str] = []
    with caplog.at_level(_logging.WARNING):
        failures = service.apply({"voice_record": "F9"},
                                 {"voice_record": lambda: fired.append("rec")})
    assert failures == [], "钩子失败不影响 RegisterHotKey"
    assert any("低级键盘钩子未装上" in record.getMessage() for record in caplog.records)
    hotkey_id = next(iter(user32.registered))
    _feed_hotkey(service, hotkey_id)
    qapp.processEvents()
    assert fired == ["rec"], "降级后 RegisterHotKey 仍生效"


def test_unsupported_platform_installs_no_low_level_hook():
    hook = _FakeHookApi()
    service = GlobalHotkeyService(app=None, user32=_FakeUser32(), install_native_filter=False,
                                 supported=False, hook_api=hook)
    assert service.apply({"voice_record": "F9"}, {}) == []
    assert hook.installed == 0


# ---------------------------------------------------------------- Raw Input 主通道（2026-12-22，4.4.81）
class _FakeRawApi:
    """Raw Input 替身：记录窗口/注册/注销，``next_key`` 供 WM_INPUT 解析。"""

    def __init__(self, register_ok: bool = True):
        self.register_ok = register_ok
        self.hwnds: list[int] = []
        self.handlers: list = []
        self.unregistered = 0
        self.destroyed = 0
        self.next_key = None

    def available(self) -> bool:
        return True

    def create_target(self, handler) -> int:
        self.handlers.append(handler)
        return 0xF00D

    def destroy_target(self, hwnd) -> None:
        self.destroyed += 1

    def register(self, hwnd):
        if not self.register_ok:
            return False
        self.hwnds.append(int(hwnd))
        return True

    def unregister(self):
        self.unregistered += 1
        return True

    def read_keyboard(self, l_param):
        return self.next_key


def test_raw_input_is_primary_and_does_not_register_hotkey():
    """Raw Input 可用时是主通道：不占系统热键表、不装低级钩子（管理员游戏也生效）。"""
    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    hook = _FakeHookApi()
    raw = _FakeRawApi()
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook, raw_api=raw)
    fired: list[str] = []
    failures = service.apply(
        {"voice_record": "F9", "voice_send": "Ctrl+Alt+S"},
        {"voice_record": lambda: fired.append("rec"), "voice_send": lambda: fired.append("send")})
    assert failures == []
    assert raw.hwnds == [0xF00D] and len(raw.handlers) == 1, "注册到专属隐藏原生窗口"
    assert user32.registered == {}, "Raw Input 主通道不再占 RegisterHotKey（否则键按下被系统吞掉，原始输入只收抬起）"
    assert hook.installed == 0, "Raw Input 生效时不装低级钩子"
    assert set(service.active_bindings()) == {"voice_record", "voice_send"}

    # 模拟 Raw Input：裸 F9、Ctrl+Alt+S（左右 Ctrl/Alt 虚拟码都要认）
    service._on_raw_key(0xA2, True)   # 左 Ctrl
    service._on_raw_key(0x12, True)   # Alt
    service._on_raw_key(0x53, True)   # S
    service._on_raw_key(0x53, False)
    service._on_raw_key(0x12, False)
    service._on_raw_key(0xA2, False)
    service._on_raw_key(0x78, True)   # F9
    service._on_raw_key(0x78, False)
    assert fired == [], "重活回事件循环，不在原始输入回调里直接跑"
    qapp.processEvents()
    assert fired == ["send", "rec"]


def test_raw_input_modifiers_repeat_and_second_press():
    qapp = QApplication.instance() or QApplication([])
    raw = _FakeRawApi()
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(), install_native_filter=False,
                                 supported=True, raw_api=raw)
    fired: list[str] = []
    service.apply({"voice_send": "Ctrl+Alt+S"},
                  {"voice_send": lambda: fired.append("send")})

    service._on_raw_key(0x11, True)   # Ctrl（通用码）
    service._on_raw_key(0xA4, True)   # 右 Alt
    service._on_raw_key(0x53, True)   # 命中
    service._on_raw_key(0x53, True)   # 自动重复：忽略
    service._on_raw_key(0x53, True)
    service._on_raw_key(0x53, False)
    service._on_raw_key(0xA4, False)
    service._on_raw_key(0x11, False)
    qapp.processEvents()
    assert fired == ["send"]
    # 缺修饰键 / 多修饰键都不触发
    service._on_raw_key(0x11, True)
    service._on_raw_key(0x53, True)
    service._on_raw_key(0x53, False)
    service._on_raw_key(0x11, False)
    service._on_raw_key(0x11, True)
    service._on_raw_key(0x10, True)
    service._on_raw_key(0x53, True)
    service._on_raw_key(0x53, False)
    service._on_raw_key(0x10, False)
    service._on_raw_key(0x11, False)
    qapp.processEvents()
    assert fired == ["send"], "修饰键必须精确匹配"
    # 松开后再按是新的按键
    service._on_raw_key(0x11, True)
    service._on_raw_key(0x12, True)
    service._on_raw_key(0x53, True)
    service._on_raw_key(0x53, False)
    service._on_raw_key(0x12, False)
    service._on_raw_key(0x11, False)
    qapp.processEvents()
    assert fired == ["send", "send"]


def test_raw_wm_input_handler_dispatches_through_getrawinputdata_path():
    """原生窗口 WndProc 收到 WM_INPUT → 回调 service → 解析键盘 → 派发。"""
    qapp = QApplication.instance() or QApplication([])
    raw = _FakeRawApi()
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(), install_native_filter=False,
                                 supported=True, raw_api=raw)
    fired: list[str] = []
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: fired.append("rec")})

    raw.next_key = (0x78, True)
    raw.handlers[-1](0x1234)  # 模拟 WndProc 把 HRAWINPUT 传给回调
    qapp.processEvents()
    assert fired == ["rec"]
    raw.next_key = None
    raw.handlers[-1](0x1234)
    raw.next_key = (0x79, True)  # 未绑定的键
    raw.handlers[-1](0x1234)
    qapp.processEvents()
    assert fired == ["rec"]


def test_raw_input_failure_falls_back_to_register_hotkey_with_warning(caplog):
    import logging as _logging

    qapp = QApplication.instance() or QApplication([])
    user32 = _FakeUser32()
    hook = _FakeHookApi()
    raw = _FakeRawApi(register_ok=False)
    service = GlobalHotkeyService(app=qapp, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook, raw_api=raw)
    fired: list[str] = []
    with caplog.at_level(_logging.WARNING):
        failures = service.apply({"voice_record": "F9"},
                                 {"voice_record": lambda: fired.append("rec")})
    assert failures == [], "回退旧通道照常生效"
    assert any("键盘原始输入注册失败" in r.getMessage() for r in caplog.records)
    assert raw.destroyed == 1, "注册失败要销毁临时原始输入窗口"
    assert len(user32.registered) == 1 and hook.installed == 1
    hotkey_id = next(iter(user32.registered))
    _feed_hotkey(service, hotkey_id)
    qapp.processEvents()
    assert fired == ["rec"]
    # 未注册 Raw Input 时原始输入事件不得派发
    service._on_raw_key(0x78, True)
    qapp.processEvents()
    assert fired == ["rec"]


def test_raw_input_is_unregistered_on_clear_and_reapplied():
    qapp = QApplication.instance() or QApplication([])
    raw = _FakeRawApi()
    service = GlobalHotkeyService(app=qapp, user32=_FakeUser32(), install_native_filter=False,
                                 supported=True, raw_api=raw)
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: None})
    assert raw.hwnds == [0xF00D] and raw.unregistered == 0 and raw.destroyed == 0
    service.clear()
    assert raw.unregistered == 1 and raw.destroyed == 1 and service.active_bindings() == {}
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: None})
    assert len(raw.hwnds) == 2 and len(raw.handlers) == 2, "重新绑定后再建窗口注册"
    # 空绑定不建窗口/不注册设备
    service.clear()
    service.apply({"voice_record": ""}, {})
    assert len(raw.hwnds) == 2 and raw.unregistered == 2 and raw.destroyed == 2


def test_raw_input_legacy_when_no_raw_api_and_no_qt_widget_needed():
    """没注入 raw_api 时：真实通道不可用（非 Windows 或替身无 API）→ 走旧通道。"""
    hook = _FakeHookApi()
    user32 = _FakeUser32()
    service = GlobalHotkeyService(app=None, user32=user32, install_native_filter=False,
                                 supported=True, hook_api=hook)
    service.apply({"voice_record": "F9"}, {"voice_record": lambda: None})
    assert len(user32.registered) == 1 and hook.installed == 1
