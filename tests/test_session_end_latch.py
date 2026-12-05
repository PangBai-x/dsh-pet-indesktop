# -*- coding: utf-8 -*-
"""AppShell 的会话结束闩（``_session_end_done``）分流。

这两条原在 ``tests/test_harness_ownership.py``（dsh web 自拉起的门控与收口）。
自拉起链已随 D123 整体删除、该文件随之退役；但「正常退出不得误当会话结束」
与 harness 无关——它是关机窗口里「不再派生任何进程」纪律（issue #111）的
开关，漏了会让正常退出跳过本该做的收口，所以单独留在这里。
"""
from __future__ import annotations

import os

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication

import pet.app as app_mod
from pet import harness_launcher as hl
from pet.config import Config


def _real_shell(tmp_path, monkeypatch, *, dsh_link: bool = True) -> app_mod.AppShell:
    """真 AppShell + 真 Config；探活打桩（不碰本机真实端口）。"""
    monkeypatch.setattr(hl, "is_running", lambda port=None: False)
    cfg = Config(base=tmp_path)
    agent_cfg = dict(cfg.get("agent_link") or {})
    agent_cfg["dsh"] = dsh_link
    cfg.set("agent_link", agent_cfg)
    cfg.save()
    shell = app_mod.AppShell(QApplication.instance() or QApplication([]), cfg, enable_chat=True)
    # 与本用例无关的进程级服务同步/启停全部置空（只测会话闩）
    shell._sync_todo_service = lambda: None
    shell._sync_chime_service = lambda: None
    shell._sync_festival_service = lambda: None
    return shell


def test_session_end_done_not_set_by_plain_about_to_quit(tmp_path, monkeypatch):
    """ops5.5 终审 C2：aboutToQuit 兜底 arm 不得置 ``_session_end_done``。

    正常退出（托盘/最后一窗）也会经 SessionWatcher 汇进 ``_on_session_end``——
    那不是「会话结束」。主退出先行置 ``_plain_about_to_quit``（Qt 按连接序调槽），
    ``_on_session_end`` 凭它分流：兜底路径只做冻结/闸门，不置会话结束闩——
    否则 :2137/:2185/:2369 三处会把正常退出误当会话结束跳过收口。
    """
    shell = _real_shell(tmp_path, monkeypatch, dsh_link=True)
    shell._on_about_to_quit()
    shell._on_session_end()  # = watcher arm 的兜底回调（aboutToQuit 路径）
    assert not getattr(shell, "_session_end_done", False), \
        "aboutToQuit 兜底路径不得置 _session_end_done（那是正常退出，不是会话结束）"


def test_session_end_done_set_by_real_session_end(tmp_path, monkeypatch):
    """对照：真会话结束（无 aboutToQuit 先行）→ 必须置 ``_session_end_done``。"""
    shell = _real_shell(tmp_path, monkeypatch, dsh_link=True)
    shell._on_session_end()
    assert getattr(shell, "_session_end_done", False) is True
