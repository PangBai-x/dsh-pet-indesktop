# -*- coding: utf-8 -*-
"""「以管理员权限运行」开关（D56）的决策/重启/接线测试。

用户口径：设置-常规加防误杀开关，默认关，重启生效。诚实口径（模块注释同源）：
提权≠防误杀——本文件锁的是机制语义（决策矩阵 / UAC 拒绝=取消启动（D57）/
行接线），不承诺提权的防杀效果。防环标记走 argv（实测环境变量穿不过 UAC
启动链，见 pet/elevation.py 常量注释）。
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import pytest

pytest.importorskip("PySide6.QtWidgets")

# UAC 提权是 Windows 专属：pet.elevation 在非 Windows 一律不重启且不碰 windll，
# 这些用例的断言（含 ctypes.windll 替身）只在 win32 有意义。
pytestmark = pytest.mark.skipif(
    sys.platform != "win32", reason="UAC 提权只存在于 Windows")

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from pet import elevation  # noqa: E402


@pytest.fixture(autouse=True)
def _clean_attempt_flag(monkeypatch):
    """每例从干净 argv 出发：防环标记只认 argv（环境变量穿不过 UAC 启动链）。"""
    monkeypatch.setattr(sys, "argv", [r"F:\x\pet\__main__.py"])


def _write_config(tmp_path: Path, **extra) -> Path:
    path = tmp_path / "config.json"
    path.write_text(json.dumps({"run_elevated": True, **extra}), encoding="utf-8")
    return path


def test_decision_off_by_default(tmp_path):
    """无配置文件 / 开关缺省 = 不提权（首次运行零打扰）。"""
    assert elevation.should_relaunch_elevated(tmp_path / "missing.json") is False
    path = tmp_path / "config.json"
    path.write_text("{}", encoding="utf-8")
    assert elevation.should_relaunch_elevated(path) is False


def test_decision_on_when_key_set(tmp_path):
    assert elevation.should_relaunch_elevated(_write_config(tmp_path)) is True


def test_decision_guarded_by_attempt_flag(monkeypatch, tmp_path):
    """防环守卫（argv 标记）：带尝试标记的进程绝不二次拉起（UAC 关闭系统上的静默循环）。

    为什么是 argv 不是环境变量：实测 Win11 26300，ShellExecuteW "runas" 的提权子
    进程拿到的是**默认环境块**，调用方设的环境变量带不过去（探针三验）；argv 是
    唯一穿透 UAC 启动链的通道。"""
    monkeypatch.setattr(sys, "argv", ["python", elevation.ELEVATION_ATTEMPT_FLAG])
    assert elevation.should_relaunch_elevated(_write_config(tmp_path)) is False


def test_decision_false_on_broken_config(tmp_path):
    path = tmp_path / "config.json"
    path.write_text("{broken", encoding="utf-8")
    assert elevation.should_relaunch_elevated(path) is False


def test_decision_false_when_already_admin(monkeypatch, tmp_path):
    monkeypatch.setattr(elevation, "is_admin", lambda: True)
    assert elevation.should_relaunch_elevated(_write_config(tmp_path)) is False


def test_relaunch_builds_source_args_and_reports_success(monkeypatch):
    """源码运行 = 显式 ``-m pet`` 回放入参 + 末尾防环标记；ShellExecuteW 成功（>32）→ True。"""
    seen = {}

    def fake_shell_execute(hwnd, verb, exe, params, _dir, _show):
        seen["verb"] = verb
        seen["exe"] = exe
        seen["params"] = params
        return 42

    monkeypatch.setattr(sys, "argv", [r"F:\x\pet\__main__.py", "--slot", "0"])
    monkeypatch.setattr("ctypes.windll.shell32.ShellExecuteW", fake_shell_execute)
    assert elevation.relaunch_elevated() is True
    assert seen["verb"] == "runas"
    assert seen["exe"] == elevation._relaunch_program()
    assert "--slot" in seen["params"] and "-m pet" in seen["params"]
    assert seen["params"].endswith(elevation.ELEVATION_ATTEMPT_FLAG), (
        "提权子进程必须带防环标记（环境变量穿不过 UAC，标记走 argv）"
    )


def test_relaunch_user_cancelled_uac_degrades_to_false(monkeypatch):
    """用户拒绝 UAC（SE_ERR_ACCESSDENIED=5）→ False = 调用方显式降级，不抛不重试。"""
    monkeypatch.setattr(sys, "argv", [r"F:\x\pet\__main__.py"])
    monkeypatch.setattr("ctypes.windll.shell32.ShellExecuteW", lambda *a: 5)
    assert elevation.relaunch_elevated() is False


def test_maybe_relaunch_success_returns_exit_zero(monkeypatch):
    """分流入口：提权发起成功 → 返回 0（调用方让位退出，非错误）。"""
    monkeypatch.setattr(sys, "argv", [r"F:\x\pet\__main__.py"])
    monkeypatch.setattr("ctypes.windll.shell32.ShellExecuteW", lambda *a: 42)
    monkeypatch.setattr(
        elevation, "should_relaunch_elevated", lambda *a, **k: True)
    assert elevation.maybe_relaunch_elevated() == 0


def test_maybe_relaunch_declined_cancels_startup(monkeypatch):
    """D57 用户口径：拒绝授权 = 取消启动——返回非零退出码，不再降级为普通权限运行。"""
    monkeypatch.setattr(sys, "argv", [r"F:\x\pet\__main__.py"])
    monkeypatch.setattr("ctypes.windll.shell32.ShellExecuteW", lambda *a: 5)
    monkeypatch.setattr(
        elevation, "should_relaunch_elevated", lambda *a, **k: True)
    result = elevation.maybe_relaunch_elevated()
    assert result == 2, "拒绝授权必须取消启动（非零退出码），不许降级运行"


def test_maybe_relaunch_returns_none_when_switch_off(monkeypatch):
    """开关关 = 照常启动（None），不发起提权。"""
    monkeypatch.setattr(
        elevation, "should_relaunch_elevated", lambda *a, **k: False)
    assert elevation.maybe_relaunch_elevated() is None


def test_frozen_exe_relays_args_plus_attempt_flag(monkeypatch):
    """冻结包：入口就是 exe，参数原样透传（不能再塞 -m pet）+ 防环标记。"""
    seen = {}
    monkeypatch.setattr(sys, "argv", [r"C:\app\dsh-pet.exe", "--slot", "0"])
    monkeypatch.setattr(sys, "frozen", True, raising=False)
    monkeypatch.setattr(
        "ctypes.windll.shell32.ShellExecuteW",
        lambda _h, _v, exe, params, _d, _s: seen.update(exe=exe, params=params) or 42,
    )
    assert elevation.relaunch_elevated() is True
    assert seen["params"] == f"--slot 0 {elevation.ELEVATION_ATTEMPT_FLAG}"


def test_settings_row_wired_into_general_launch_section():
    """行接线：源码级断言（与托盘守卫同一验证口径）——常规域「应用启动」
    组按键名认领 run_elevated，保存链写回同名键，win32-only。"""
    import inspect

    import pet.modern_settings_dialog as dialog_mod
    import pet.settings_pet_controls as controls_mod

    dialog_src = inspect.getsource(dialog_mod)
    assert 'claim("autostart", "run_elevated")' in dialog_src, (
        "常规域装配表必须认领 run_elevated，否则行被架空"
    )
    assert "run_elevated_check" in inspect.getsource(controls_mod), (
        "控件构建必须产出 run_elevated_check（win32-only）"
    )
    assert 'self.config.set("run_elevated"' in dialog_src, "保存链必须写回 run_elevated"
    assert "RUN_ELEVATED_HINT" in dialog_src
    # 诚实口径钉住：说明文案不许承诺「防误杀」，必须带加白/申诉指引
    hint = controls_mod.RUN_ELEVATED_HINT
    assert "不等于防误杀" in hint
    assert "信任区" in hint and "申诉" in hint
    assert "重启后生效" in hint
    # D57 用户口径：拒绝授权 = 取消启动（不是降级运行）
    assert "拒绝则本次不启动" in hint


def test_config_key_defaults_off(tmp_path):
    """默认关 + 全局键路由：无配置时读到 False；显式 true 能读回。"""
    from pet.config import Config

    cfg = Config(base=tmp_path)
    assert cfg.get("run_elevated", False) is False
    cfg.set("run_elevated", True)
    assert cfg.save()
    cfg2 = Config(base=tmp_path)
    assert cfg2.get("run_elevated", False) is True


# ---------------------------------------------------------------- 提权子进程窗口形态
def test_relaunch_prefers_pythonw_to_avoid_a_second_console(tmp_path, monkeypatch):
    """源码 + 控制台解释器：提权子进程要用 pythonw，否则 runas 会新开一个控制台。"""
    python = tmp_path / "python.exe"
    windowed = tmp_path / "pythonw.exe"
    python.write_bytes(b"")
    windowed.write_bytes(b"")
    monkeypatch.setattr(elevation.sys, "executable", str(python))
    monkeypatch.setattr(elevation.sys, "frozen", False, raising=False)

    assert elevation._relaunch_program() == str(windowed)


def test_relaunch_falls_back_to_the_same_interpreter(tmp_path, monkeypatch):
    """没有 pythonw（或本身就是 pythonw / 冻结 exe）时原样使用当前可执行文件。"""
    python = tmp_path / "python.exe"
    python.write_bytes(b"")
    monkeypatch.setattr(elevation.sys, "executable", str(python))
    monkeypatch.setattr(elevation.sys, "frozen", False, raising=False)
    assert elevation._relaunch_program() == str(python)

    frozen_exe = tmp_path / "dsh-pet.exe"
    frozen_exe.write_bytes(b"")
    monkeypatch.setattr(elevation.sys, "executable", str(frozen_exe))
    monkeypatch.setattr(elevation.sys, "frozen", True, raising=False)
    assert elevation._relaunch_program() == str(frozen_exe)


def test_frozen_entries_route_elevation_before_app_import():
    """安装版走 packaging/pet_entry*.py：提权分流必须登记在那里，且早于 pet.app。"""
    from pathlib import Path

    for name in ("packaging/pet_entry.py", "packaging/pet_entry_no_chat.py"):
        source = Path(name).read_text(encoding="utf-8")
        assert "maybe_relaunch_elevated" in source, f"{name} 未接提权分流"
        assert source.index("maybe_relaunch_elevated") < source.index("from pet.app import main"), (
            f"{name} 的提权分流必须在 import pet.app 之前（否则先拿门，提权实例被拒）"
        )
