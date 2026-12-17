# -*- coding: utf-8 -*-
"""全新安装默认无桌宠（只有托盘）→ 托盘右键生成并起名 → 桌宠上屏。

覆盖两条拓扑：overlay（OverlayShell._restore_slot0）与 legacy（AppShell.spawn_pet）。
起名走 ``character_aliases``（角色显示名别名）；取消起名 = 不生成、不写活跃集合。
"""
from __future__ import annotations

import os
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from types import SimpleNamespace

import pytest
from PySide6.QtWidgets import QApplication, QInputDialog

import pet.overlay_shell as overlay_shell_mod
import tests.test_overlay_window_capabilities as cap
from pet import pet_profiles
from pet import overlay_settings_command
from pet.app import AppShell
from pet.config import Config
from pet.overlay_shell import OverlayShell

app = QApplication.instance() or QApplication([])


def _fresh_overlay(tmp_path):
    """真 Config + 缺失的活跃集合文件（= 全新安装）。"""
    cfg = Config(base=tmp_path)
    cfg.save()
    pet_profiles.active_set_path(cfg.dir).unlink(missing_ok=True)
    screen = cap.FakeScreen((0, 0, 1920, 1080), (0, 0, 1920, 1040))
    shell = OverlayShell(
        app, cap.CapInstance(cfg), screen=screen,
        sprite_factory=lambda lib, pos, scale: cap.CapSprite(lib, pos, scale))
    return shell, cfg


def test_overlay_fresh_install_starts_with_tray_only(tmp_path):
    shell, cfg = _fresh_overlay(tmp_path)
    try:
        assert shell.sprite is None
        assert shell._active_slots() == []
        assert shell.tray is not None, "零桌宠时托盘必须在（唯一可见入口）"
        labels = [a.text() for a in shell.tray.contextMenu().actions()]
        assert "生成 / 恢复 slot0" in labels, labels
        assert pet_profiles.load_active_set(cfg.dir).slots == ()
    finally:
        shell.stop()


def test_overlay_tray_generate_asks_name_then_spawns(tmp_path, monkeypatch):
    shell, cfg = _fresh_overlay(tmp_path)
    try:
        monkeypatch.setattr(
            QInputDialog, "getText",
            staticmethod(lambda *a, **k: ("小鲸", True)))
        shell._restore_slot0()

        assert shell.sprite is not None, "起名确认后桌宠才出现"
        assert cfg.character_alias("shenshen") == "小鲸"
        assert cfg.character_display_name("shenshen") == "小鲸"
        assert pet_profiles.load_active_set(cfg.dir).slots == (0,)
    finally:
        shell.stop()


def test_overlay_tray_generate_cancel_spawns_nothing(tmp_path, monkeypatch):
    shell, cfg = _fresh_overlay(tmp_path)
    try:
        monkeypatch.setattr(
            QInputDialog, "getText",
            staticmethod(lambda *a, **k: ("", False)))
        shell._restore_slot0()

        assert shell.sprite is None, "取消起名不许生成"
        assert pet_profiles.load_active_set(cfg.dir).slots == ()
        assert cfg.character_alias("shenshen") == ""
    finally:
        shell.stop()


def test_legacy_fresh_install_tray_only_then_generate_with_name(tmp_path, monkeypatch):
    monkeypatch.setenv("PET_RENDER_TOPOLOGY", "legacy")
    overlay_settings_command.reset_topology_snapshot()
    cfg = Config(base=tmp_path)
    cfg.save()
    pet_profiles.active_set_path(cfg.dir).unlink(missing_ok=True)
    shell = AppShell(app, cfg, enable_chat=False)
    created: list = []
    monkeypatch.setattr(shell, "_create_ui_with_character_fallback",
                        lambda cid: created.append(cid))
    monkeypatch.setattr(shell, "_refresh_tray_menu", lambda: None)
    monkeypatch.setattr(shell._shared.agent_link.monitors["dsh"], "start", lambda: False)
    try:
        shell.start()
        assert shell.instance.win is None
        assert shell._active_pet_slots == []
        assert shell.tray is not None, "零桌宠时 legacy 也必须留托盘"

        monkeypatch.setattr(
            QInputDialog, "getText",
            staticmethod(lambda *a, **k: ("阿鲸", True)))
        shell.spawn_pet()

        assert created == ["shenshen"]
        assert cfg.character_alias("shenshen") == "阿鲸"
        assert pet_profiles.load_active_set(cfg.dir).slots == (0,)
    finally:
        shell._shared.stop_all()
        overlay_settings_command.reset_topology_snapshot()


def test_overlay_name_dialog_asks_for_pet_not_character(tmp_path, monkeypatch):
    """起名对话框文案是「给桌宠起个名字」，不许出现内部角色 id（如 shenshen）。"""
    shell, _cfg = _fresh_overlay(tmp_path)
    prompts: list[tuple] = []

    def fake_get_text(*args, **kwargs):
        prompts.append(args)
        return ("小鲸", True)

    try:
        monkeypatch.setattr(QInputDialog, "getText", staticmethod(fake_get_text))
        shell._restore_slot0()
        assert shell.sprite is not None
        assert prompts, "首次起名应弹对话框"
        title, label = prompts[0][1], prompts[0][2]
        assert title == "生成桌宠"
        assert label == "给桌宠起个名字："
        assert "shenshen" not in label
    finally:
        shell.stop()


def test_overlay_generate_reuses_saved_alias_without_asking(tmp_path, monkeypatch):
    """已起过名（character_aliases 有记录）时再次生成直接沿用，不再重复弹框。"""
    shell, cfg = _fresh_overlay(tmp_path)
    cfg.set_character_alias("shenshen", "海沫")
    asked: list = []
    try:
        monkeypatch.setattr(
            QInputDialog, "getText",
            staticmethod(lambda *a, **k: asked.append(a) or ("不该被问", True)))
        shell._restore_slot0()

        assert shell.sprite is not None, "已有名字应直接生成，无需再确认"
        assert asked == [], "起过名后不得再次弹起名框"
        assert cfg.character_alias("shenshen") == "海沫"
        assert pet_profiles.load_active_set(cfg.dir).slots == (0,)
    finally:
        shell.stop()


def test_legacy_generate_reuses_saved_alias_without_asking(tmp_path, monkeypatch):
    monkeypatch.setenv("PET_RENDER_TOPOLOGY", "legacy")
    overlay_settings_command.reset_topology_snapshot()
    cfg = Config(base=tmp_path)
    cfg.set_character_alias("shenshen", "海沫")
    cfg.save()
    pet_profiles.active_set_path(cfg.dir).unlink(missing_ok=True)
    shell = AppShell(app, cfg, enable_chat=False)
    created: list = []
    asked: list = []
    monkeypatch.setattr(shell, "_create_ui_with_character_fallback",
                        lambda cid: created.append(cid))
    monkeypatch.setattr(shell, "_refresh_tray_menu", lambda: None)
    monkeypatch.setattr(shell, "_ask_pet_name",
                        lambda: asked.append(1) or "不该被问")
    monkeypatch.setattr(shell._shared.agent_link.monitors["dsh"], "start", lambda: False)
    try:
        shell.start()
        shell.spawn_pet()
        assert created == ["shenshen"]
        assert asked == [], "已起过名后生成不得再询问"
        assert cfg.character_alias("shenshen") == "海沫"
        assert pet_profiles.load_active_set(cfg.dir).slots == (0,)
    finally:
        shell._shared.stop_all()
        overlay_settings_command.reset_topology_snapshot()


def test_legacy_single_window_exit_quits_and_keeps_active_set(tmp_path, monkeypatch):
    """单窗右键「退出」= 退出应用：保留活跃集合（重启自动复活、不再重新起名）。"""
    monkeypatch.setenv("PET_RENDER_TOPOLOGY", "legacy")
    overlay_settings_command.reset_topology_snapshot()
    cfg = Config(base=tmp_path)
    cfg.save()
    pet_profiles.save_active_set(cfg.dir, [0])
    shell = AppShell(app, cfg, enable_chat=False)
    quit_calls: list = []
    exit_calls: list = []
    monkeypatch.setattr(shell, "request_app_quit", lambda: quit_calls.append(1))
    monkeypatch.setattr(shell, "_on_window_exit_requested",
                        lambda inst: exit_calls.append(inst))
    try:
        shell.instance.win = SimpleNamespace()
        shell.instance._request_exit_window()
        assert quit_calls == [1], "单窗退出应退出应用"
        assert exit_calls == [], "单窗退出不得走「退出这只」把主宠从活跃集合摘掉"
        assert pet_profiles.load_active_set(cfg.dir).slots == (0,), (
            "退出应用必须保留活跃集合，下次启动自动复活桌宠")
    finally:
        shell._shared.stop_all()
        overlay_settings_command.reset_topology_snapshot()


def test_packaging_smoke_seeds_active_set_for_fresh_default_no_pet():
    """打包主窗冒烟必须在隔离 APPDATA 预置活跃集合。

    4.4.56 起全新安装默认无桌宠（只有托盘、不建主窗）：空配置下启动 exe 永远等不到
    主窗，干净 CI runner / 没跑过该变体的本机都会假红（2026-12-17 本机打包实踩）。
    """
    script = (Path(__file__).resolve().parent.parent
              / "scripts" / "build_onedir.ps1").read_text(encoding="utf-8-sig")
    marker = '[smoke] Launching $exePath ...'
    assert marker in script
    start = script.index(marker)
    block = script[start:script.index('[smoke] exe started OK', start)]
    assert 'dsh-main-smoke' in block and '$env:APPDATA = $smokeBase' in block
    assert 'overlay-active-pets.json' in block
    assert '{"version": 2, "slots": [0]}' in block
