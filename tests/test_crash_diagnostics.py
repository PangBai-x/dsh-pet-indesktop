# -*- coding: utf-8 -*-
"""崩溃取证钩子（4.4.65）：静默消失后要留下可查的现场。"""
from __future__ import annotations

import faulthandler
import os
import sys
import threading


def test_setup_crash_diagnostics_writes_header_and_enables_faulthandler(tmp_path):
    from pet import app as app_mod
    from pet.config import Config

    config = Config(base=tmp_path)
    old_handle = app_mod._crash_log_handle
    was_enabled = faulthandler.is_enabled()
    old_sys_hook = sys.excepthook
    old_thread_hook = threading.excepthook
    app_mod._crash_log_handle = None
    try:
        app_mod._setup_crash_diagnostics(config)
        crash_path = config.dir / f"pet-crash-{os.getpid()}.log"
        assert crash_path.exists()
        text = crash_path.read_text(encoding="utf-8")
        assert "start ===" in text
        assert faulthandler.is_enabled()
        assert sys.excepthook is not old_sys_hook
        assert threading.excepthook is not old_thread_hook
    finally:
        faulthandler.disable()
        sys.excepthook = old_sys_hook
        threading.excepthook = old_thread_hook
        handle, app_mod._crash_log_handle = app_mod._crash_log_handle, old_handle
        if handle is not None:
            handle.close()
        if was_enabled:
            faulthandler.enable()
