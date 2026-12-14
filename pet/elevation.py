# -*- coding: utf-8 -*-
"""以管理员权限运行（D56「防误杀开关」，默认关、重启生效）。

**诚实口径先写在最前面**：提权 ≠ 防误杀。管理员权限改变的是进程的安全上下文
（部分安全软件对提权进程的自动处置行为不同），但被 360 / 反作弊误报时真正有效
的手段是**在其信任区添加桌宠主程序 + 提交误报申诉**，以及（发行期）代码签名。
设置行的文案与本注释都不承诺"提权就不会被杀"。

机制（``pet/__main__.py`` 在**任何锁之前**分流）：

1. ``should_relaunch_elevated``：win32 + ``run_elevated`` 开 + 当前未提权 +
   本进程尚未尝试过提权（**argv 防环标记**：``relaunch_elevated`` 给提权子进程的
   参数里追加 ``--dsh-pet-elevation-attempted``；实测 Win11 26300：ShellExecuteW
   "runas" 的提权子进程**不继承调用方环境变量**（探针三验 guard=None），环境变量
   防环在真实 UAC 下是空防——在 UAC 关闭的系统上（runas 静默以普通权限启动、
   永远到不了 is_admin 分支）没有防环会无限循环拉起，所以标记必须走 argv）。
2. ``relaunch_elevated``：``ShellExecuteW(None, "runas", ...)`` 重启自己。
   主进程在退出时**尚未持有**任何 QLockFile（决策发生在门/设置锁之前），
   提权子进程可以干净地拿门；用户在授权弹窗点拒绝 → **取消本次启动**
   （D57 用户口径：拒绝 ≠ 降级运行——开关开着的语义就是"必须提权"，降级
   启动反而违背开它的本意；显式留痕 + 非零退出码，下次启动再询问）。

配置键是**全局键**（主 config.json，任意宠可改；见 settings_pet_controls 的
GLOBAL_SCOPE_ROWS），单宠时代只有一份生效面。
"""
from __future__ import annotations

import logging
import subprocess
import sys
from pathlib import Path

logger = logging.getLogger(__name__)

#: 防环守卫（argv 标记）：``relaunch_elevated`` 给提权子进程参数里追加的旗标。
#: 不走环境变量——实测 Win11 26300：ShellExecuteW "runas" 的提权子进程拿到的是
#: **默认环境块**，调用方设的环境变量带不过去（2026-11-28 探针实测，三次复现）；
#: argv 是唯一穿透 UAC 启动链的通道。标记语义 = "本进程已尝试过一次提权"。
ELEVATION_ATTEMPT_FLAG = "--dsh-pet-elevation-attempted"


def is_admin() -> bool:
    """当前进程是否以管理员令牌运行（非 win32 / 探测异常一律 False）。"""
    if sys.platform != "win32":
        return False
    try:
        import ctypes

        return bool(ctypes.windll.shell32.IsUserAnAdmin())
    except Exception:
        return False


def main_config_path() -> Path:
    """主配置文件路径（主 config.json；提权决策只读它，不构造 Config 副作用）。"""
    from .config import APP_DIR_NAME, _default_base

    return _default_base() / APP_DIR_NAME / "config.json"


def should_relaunch_elevated(config_path: Path | None = None) -> bool:
    """提权重启的决策函数（纯读盘 + 环境，无副作用；测试友好）。"""
    if sys.platform != "win32":
        return False
    if ELEVATION_ATTEMPT_FLAG in sys.argv[1:]:
        return False  # 已尝试过一次还不提权 = UAC 缺席的病态环境，停止循环
    if is_admin():
        return False
    path = Path(config_path) if config_path is not None else main_config_path()
    try:
        import json

        data = json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return False  # 首次运行无配置 = 开关必然还是默认关
    except Exception:
        logger.warning("读取配置失败，跳过提权决策：%s", path, exc_info=True)
        return False
    return bool(data.get("run_elevated", False))


def _build_relaunch_args() -> list[str]:
    """重启自己的参数：冻结包 = 原样透传；源码运行 = 显式 ``-m pet``（入口在
    ``pet/__main__.py``，``sys.argv[0]`` 是 ``__main__.py`` 路径不能直接回放）。

    两种形态都在末尾追加 ``ELEVATION_ATTEMPT_FLAG``（防环标记走 argv——环境变量
    穿不过 UAC 启动链，见常量注释）。下游只认特定参数（``--slot`` / ``--settings``
    等），未知旗标被忽略，不干扰正常解析。"""
    args = sys.argv[1:]
    if getattr(sys, "frozen", False):
        return [*args, ELEVATION_ATTEMPT_FLAG]
    return ["-m", "pet", *args, ELEVATION_ATTEMPT_FLAG]


def _relaunch_program() -> str:
    """提权子进程用的可执行文件。

    源码运行且当前是控制台解释器（``python.exe``）时，优先用同目录的
    ``pythonw.exe``：``ShellExecuteW runas`` 会给控制台程序**新开一个控制台
    窗口**，用户看到的是「原来的控制台 + 新的控制台 + 桌宠」——实测反馈「勾了
    管理员启动后变成两个窗口」就是它。pythonw 没有控制台，提权后只剩桌宠窗。

    冻结包（``sys.frozen``）本来就是 windowed exe，原样返回。
    """
    exe = sys.executable
    if getattr(sys, "frozen", False):
        return exe
    path = Path(exe)
    if path.name.lower() == "python.exe":
        windowed = path.with_name("pythonw.exe")
        if windowed.is_file():
            return str(windowed)
    return exe


def relaunch_elevated() -> bool:
    """以管理员权限重启当前进程（阻塞式发起；成功后调用方应立即退出）。

    返回 True = 系统已接受提权请求（调用方 ``return 0`` 退出让位给提权实例）；
    False = 用户拒绝 UAC / 系统拒绝（D57：调用方留痕后**取消本次启动**，exit 2）。
    """
    if sys.platform != "win32":
        return False
    import ctypes

    params = subprocess.list2cmdline(_build_relaunch_args())
    program = _relaunch_program()
    logger.info("请求提权重启：%s %s", program, params)
    try:
        result = ctypes.windll.shell32.ShellExecuteW(
            None, "runas", program, params, None, 1  # SW_SHOWNORMAL
        )
    except Exception:
        logger.warning("提权重启失败（降级为普通权限继续）", exc_info=True)
        return False
    # int(result) > 32 = 已发起成功
    if isinstance(result, int) and result > 32:
        return True
    logger.info(
        "提权请求未成立（code=%s，常见为用户拒绝 UAC）；D57 口径：调用方取消本次启动",
        result,
    )
    return False


def maybe_relaunch_elevated() -> int | None:
    """``__main__`` 的分流入口：返回 ``None`` = 照常启动；返回 int = 以该码退出。

    两种退出情形（D57 用户口径：拒绝授权 = **取消启动**，而不是降级运行）：

    - 提权实例已发起（UAC 同意）→ ``0``：本进程干净让位（此时尚未持任何锁）。
    - 用户拒绝授权 → ``2``：显式留痕（日志 + stderr）后取消本次启动；桌宠不出。
      下次启动开关还开着会再次询问。
    """
    if not should_relaunch_elevated():
        return None
    if relaunch_elevated():
        logger.info("提权实例已发起，本进程让位退出")
        return 0
    logger.warning("run_elevated 开启但管理员授权被拒绝：取消本次启动（exit 2）")
    return 2
