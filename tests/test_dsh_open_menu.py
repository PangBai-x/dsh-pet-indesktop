# -*- coding: utf-8 -*-
"""D78：「打开 DSH 界面」= 打开桌宠所连接的 DSH 地址（chat.dsh.base_url）。

2026-12-01 用户裁定：托盘/右键该项不再是「启动本机 dsh web 服务」——桌宠是
瘦客户端，DSH 可能在 WinServer / 非默认端口；拉起本机服务只会开出一个无关实例。
本文件钉住：地址取自连接配置（含旧默认端口迁移）、连接未启用/浏览器打不开都显式
提示（红线 7）。
"""
from __future__ import annotations

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")


class _Pet:
    """最小宿主替身：``cfg``（dict）+ ``show_bubble`` 记录。"""

    def __init__(self, chat=None):
        self.cfg = {"chat": chat} if chat is not None else {}
        self.bubbles: list[str] = []

    def show_bubble(self, text, duration_ms=0):
        self.bubbles.append(str(text))
        return True


def _opened(monkeypatch):
    opened: list[str] = []
    from pet.context_menus import shared

    monkeypatch.setattr(shared, "_open_external_url",
                        lambda url: opened.append(url) or True)
    return opened


def test_opens_the_configured_dsh_address(monkeypatch):
    from pet.context_menus import shared

    opened = _opened(monkeypatch)
    pet = _Pet({"dsh": {"enabled": True, "base_url": "http://192.168.1.5:3001"}})
    assert shared.open_connected_dsh(pet) is True
    assert opened == ["http://192.168.1.5:3001"]
    assert pet.bubbles == []


def test_legacy_default_port_is_migrated_on_open(monkeypatch):
    """存量配置恰为旧默认 3080 → 打开的是新默认 3001（与 DshSettings 同一迁移）。"""
    from pet.context_menus import shared

    opened = _opened(monkeypatch)
    pet = _Pet({"dsh": {"enabled": True, "base_url": "http://127.0.0.1:3080"}})
    assert shared.open_connected_dsh(pet) is True
    assert opened == ["http://127.0.0.1:3001"]


def test_missing_scheme_gets_http(monkeypatch):
    from pet.context_menus import shared

    opened = _opened(monkeypatch)
    pet = _Pet({"dsh": {"enabled": True, "base_url": "192.168.1.5:3001"}})
    assert shared.open_connected_dsh(pet) is True
    assert opened == ["http://192.168.1.5:3001"]


def test_disabled_link_shows_explicit_hint(monkeypatch):
    from pet.context_menus import shared

    opened = _opened(monkeypatch)
    pet = _Pet({"dsh": {"enabled": False, "base_url": "http://127.0.0.1:3001"}})
    assert shared.open_connected_dsh(pet) is False
    assert opened == []
    assert pet.bubbles and "未启用" in pet.bubbles[0]


def test_browser_open_failure_is_explicit(monkeypatch):
    from pet.context_menus import shared

    monkeypatch.setattr(shared, "_open_external_url", lambda url: False)
    pet = _Pet({"dsh": {"enabled": True, "base_url": "http://127.0.0.1:3001"}})
    assert shared.open_connected_dsh(pet) is False
    assert any("无法打开浏览器" in b for b in pet.bubbles)


def test_chat_settings_reader_is_used_when_available(monkeypatch):
    """窗口路径的 Config.chat_settings() 优先（与聊天服务同一条读取链）。"""
    from types import SimpleNamespace

    from pet.context_menus import shared

    opened = _opened(monkeypatch)
    reads: list[int] = []

    class _Cfg:
        def chat_settings(self):
            reads.append(1)
            return SimpleNamespace(dsh=SimpleNamespace(
                enabled=True, base_url="http://10.0.0.9:3001"))

        def get(self, key, default=None):
            raise AssertionError("chat_settings 可用时不得回退 raw dict 读取")

    pet = SimpleNamespace(cfg=_Cfg(), show_bubble=lambda *a, **k: True)
    assert shared.open_connected_dsh(pet) is True
    assert reads == [1]
    assert opened == ["http://10.0.0.9:3001"]
