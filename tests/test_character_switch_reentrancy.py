# -*- coding: utf-8 -*-
"""角色热切换的配置 watcher 重入保护 + GUI 线程 GC（4.4.76）。

外机实测（2026-12-18 08:21）：切换角色时主线程 AppHang（事件 1002），日志停在
全屏心跳、所有后台线程同时失声。两处根因/加固点在这里钉住：

1. legacy ``PetInstance.switch_character`` 先写 ``config-slot-0.json``，目录 watcher
   若在窗口重建中途（事件泵/``win.show``）派发 ``_refresh_legacy_profile_if_changed``，
   会拿**旧窗**的 ``profile_character`` 判成外部换角色 → 递归重建并 ``old.close()``；
   切换期必须跳过 watcher 的档案应用，结束后同步签名。
2. 循环 GC 若在后台线程回收带 Python 覆写的 QObject，会与主线程构造 QObject
   互等 Qt 信号槽锁 / GIL（D125 实测）。自动 GC 关闭、只允许 GUI 线程定时 collect。
"""
from __future__ import annotations

import gc
import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

app = QApplication.instance() or QApplication([])


class _FakeWin:
    def __init__(self, cfg, character="dafeiyu"):
        self.cfg = cfg
        self.profile_character = character
        self.agent_link_manager = None
        self.proactive_watcher = None
        self.detach_calls = 0

    def detach_decode_sessions(self):
        self.detach_calls += 1


class _FakeLib:
    def shutdown(self):
        pass


def test_watcher_does_not_reenter_rebuild_mid_switch(tmp_path, monkeypatch):
    import pet.app as app_mod
    from pet.config import Config
    from pet import pet_profiles

    config = Config(base=tmp_path)
    config.save()
    pet_profiles.save_active_set(config.dir, [0])
    shell = app_mod.AppShell(app, config, enable_chat=False)
    inst = shell.instance
    inst.win = _FakeWin(inst.config, str(config.get("character", "dafeiyu")))
    monkeypatch.setattr(inst, "_create_library", lambda cid: _FakeLib())
    monkeypatch.setattr(shell, "_refresh_tray_menu", lambda: None)
    applied = []
    monkeypatch.setattr(shell, "_apply_legacy_profile",
                        lambda slot=0: applied.append(slot) or True)

    builds = []

    def fake_build(self, character_id, lib=None, build_tray=True):
        builds.append(character_id)
        # 模拟 watcher 在重建窗口的半途（音效预热泵事件 / show）派发：
        # 此刻 self.win 还是旧窗、profile_character 还是旧角色。
        shell._refresh_legacy_profile_if_changed()
        win = _FakeWin(self.config, character_id)
        self.win = win
        return win

    monkeypatch.setattr(app_mod.PetInstance, "_build_window", fake_build)

    target = "xiaoke"
    assert target != str(config.get("character", "dafeiyu"))
    inst.switch_character(target)

    assert builds == [target], f"切换期 watcher 不得递归再建一次窗口，实际 {builds}"
    assert applied == [], "切换中 watcher 不得插进来应用档案"
    assert inst._switching_character is False
    assert inst.win.profile_character == target


def test_install_qt_safe_gc_disables_auto_gc_and_uses_gui_timer():
    import pet.app as app_mod

    old_enabled = gc.isenabled()
    old_timer = app_mod._gc_collect_timer
    if old_timer is not None:
        old_timer.stop()
        old_timer.deleteLater()
    app_mod._gc_collect_timer = None
    try:
        assert app_mod._install_qt_safe_gc(app, interval_ms=5000) is True
        assert gc.isenabled() is False, "自动循环 GC 必须关闭（只允许 GUI 线程 collect）"
        timer = app_mod._gc_collect_timer
        assert timer is not None and timer.isActive()
        assert timer.interval() == 5000

        class _FakeApp:
            pass

        # 测试替身不是真 QCoreApplication：不得改全局 GC 状态
        assert app_mod._install_qt_safe_gc(_FakeApp()) is False
    finally:
        timer, app_mod._gc_collect_timer = app_mod._gc_collect_timer, old_timer
        if timer is not None:
            timer.stop()
            timer.deleteLater()
        if old_enabled:
            gc.enable()
