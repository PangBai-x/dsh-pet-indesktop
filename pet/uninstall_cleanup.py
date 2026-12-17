# -*- coding: utf-8 -*-
"""卸载清理：删除自启项、移除 Claude hooks、卸载 DSH 桥接插件；可选彻底清除个人数据。

供 `--uninstall-cleanup` / `--uninstall-cleanup --purge` 参数使用——安装包
（Inno Setup）卸载时调用。两个冻结入口（`packaging/pet_entry.py` /
`pet_entry_no_chat.py`）必须在 import `pet.app` 之前分流到本模块的 :func:`main`，
否则参数会当成普通启动、清理根本不会执行。

两种模式：
- 默认（保留配置，`--uninstall-cleanup`）：删开机自启、移除本产品注入的 Claude
  hooks、在无其他实例使用时卸载 DSH 桥接插件；数据目录（配置/会话/角色/日志）与
  系统钥匙串里的凭据保留，方便重装后沿用。
- 彻底清理（`--purge`）：在默认步骤之后继续删除当前变体的数据目录、系统钥匙串
  里本产品命名空间下的凭据、产品自有的临时缓存目录，以及（无其他实例开启联动时）
  全局 ``dsh-pet-bridge`` 事件/桥接目录。只删当前变体自己的数据目录，不碰上游
  ``dsh-pet-standalone*`` 或同机其他变体的目录。

该路径不启动 QApplication/事件循环，只做必要的清理，便于「无 Qt 依赖路径」
（仍可 import Qt 模块，但不建窗口）下执行。

多实例占用判断由 agent_link 模块统一提供（语义并集：当前变体目录 + <base>
下全部变体任一认为在用即保留），本模块只负责消费。
"""

from __future__ import annotations

import logging
import os
import shutil
import stat
import sys
import tempfile
import time
from pathlib import Path

from .agent_link import ClaudeCodeMonitor, DshMonitor, other_instances_use_agent

# 结果留痕文件名（保留配置模式写在配置目录里）：冻结入口是 windowed exe，没有
# 控制台，只靠 stdout 的话卸载清理的结果在用户机器上等于消失。
RESULT_LOG_NAME = "uninstall-cleanup.log"
# 彻底清理模式会把数据目录整棵删掉，留痕改写到系统临时目录（固定文件名）。
PURGE_RESULT_LOG_NAME = "whale-pet-uninstall-cleanup.log"

PURGE_FLAG = "--purge"

#: 系统钥匙串里本产品的服务名（与 tts_secrets / translation_secrets / SecretStore 一致）
CREDENTIAL_SERVICE = "whale-pet-standalone"
#: 固定凭据 ref：DSH 连接口令 + 翻译旧默认实例（动态实例 id 从配置收集）。
STATIC_CREDENTIAL_REFS = ("dsh/token", "translate.baidu.secret", "translate.aliyun.secret")

#: 产品自有临时缓存目录（系统临时目录下）：缩略图 / 音效 / 更新包缓存。
TEMP_CACHE_DIR_NAMES = ("dsh-pet-thumbs", "dsh-pet", "dsh-pet-updates")
#: 与变体无关的全局 DSH 桥接事件目录（位于数据目录的父目录，即 %APPDATA%）。
BRIDGE_DIR_NAME = "dsh-pet-bridge"

#: 数据目录名的合法前缀：fork 独立版 whale 变体 + 源码运行/测试的共享名。
_OWN_DATA_DIR_NAMES = ("dsh-pet-standalone", "whale-pet-standalone")
_OWN_DATA_DIR_PREFIXES = ("whale-pet-standalone-", "dsh-pet-standalone-")

# keyring 的"没有可用后端"占位实现（与 pet.chat.models 同一判据，全名精确匹配）。
_PLACEHOLDER_BACKENDS = frozenset({
    "keyring.backends.fail.Keyring",
    "keyring.backends.null.Keyring",
})


def _is_own_data_dir_name(name: str) -> bool:
    return name in _OWN_DATA_DIR_NAMES or name.startswith(_OWN_DATA_DIR_PREFIXES)


def _is_link_like(path: Path) -> bool:
    """符号链接 / junction / 其他重解析点：删除前一律不跟随、不删。"""
    try:
        info = os.lstat(path)
    except OSError:
        return False
    if stat.S_ISLNK(info.st_mode):
        return True
    attributes = getattr(info, "st_file_attributes", 0)
    return bool(attributes & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0))


def _on_rmtree_error(func, path, _exc_info) -> None:
    """清掉只读位后再试一次（Windows 下只读文件会让 rmtree 中途停下）。"""
    try:
        os.chmod(path, stat.S_IWRITE)
        func(path)
    except OSError:
        pass


def _rmtree_once(path: Path) -> None:
    try:
        shutil.rmtree(path, onexc=_on_rmtree_error)
    except TypeError:  # Python < 3.12 没有 onexc 参数
        shutil.rmtree(path, onerror=_on_rmtree_error)


def _remove_tree(path: Path) -> bool:
    """删除整棵目录（带只读文件处理与短暂重试）；链接类路径拒绝删除。"""
    if not os.path.lexists(path):
        return True
    if _is_link_like(path):
        return False
    for attempt in range(3):
        try:
            _rmtree_once(path)
        except OSError:
            pass
        if not os.path.lexists(path):
            return True
        if attempt < 2:
            time.sleep(0.15)  # 刚停掉的进程/杀软可能还捏着文件句柄
    return not os.path.lexists(path)


def _usable_keyring():
    """可用的系统钥匙串后端；没有 keyring 或只有 fail/null 占位后端返回 None。"""
    try:
        import keyring  # noqa: PLC0415 —— 惰性导入：卸载清理路径不拖慢启动
    except Exception:
        return None
    try:
        backend = keyring.get_keyring()
    except Exception:
        return None
    backend_type = type(backend)
    if f"{backend_type.__module__}.{backend_type.__name__}" in _PLACEHOLDER_BACKENDS:
        return None
    return keyring


def credential_refs(config) -> list[str]:
    """彻底清理要删除的凭据 ref 列表（固定项 + 配置/注册表动态项）。"""
    refs = list(STATIC_CREDENTIAL_REFS)
    data = getattr(config, "data", None)
    if isinstance(data, dict):
        translation = data.get("translation")
        providers = translation.get("providers") if isinstance(translation, dict) else None
        if isinstance(providers, list):
            for item in providers:
                if not isinstance(item, dict):
                    continue
                entry_id = str(item.get("id") or "").strip()
                if entry_id:
                    refs.append(f"translate.{entry_id}.secret")
    try:
        from . import tts  # noqa: PLC0415 —— TTS 注册表可能不可用（裁剪构建）

        for provider in tts.providers():
            for spec in tts.secret_fields(provider):
                ref = str(getattr(spec, "secret_ref", "") or "").strip()
                if ref:
                    refs.append(ref)
    except Exception:  # noqa: BLE001 —— 注册表不可用不影响其他凭据清理
        pass
    seen: set[str] = set()
    unique: list[str] = []
    for ref in refs:
        if ref and ref not in seen:
            seen.add(ref)
            unique.append(ref)
    return unique


def purge_credentials(config) -> bool:
    """删除本产品命名空间下系统钥匙串里的凭据；全部成功/本来就不存在 → True。"""
    keyring = _usable_keyring()
    if keyring is None:
        return True  # 没有可用钥匙串 = 没有持久化凭据
    ok = True
    for ref in credential_refs(config):
        try:
            keyring.delete_password(CREDENTIAL_SERVICE, ref)
        except Exception as exc:  # noqa: BLE001 —— 各后端"不存在"的异常类型不同
            name = type(exc).__name__
            message = str(exc).lower()
            if (
                name in ("PasswordDeleteError", "KeyringError")
                or "not found" in message
                or "1168" in message
            ):
                continue
            logging.getLogger(__name__).warning("清理凭据失败(%s): %s", ref, exc)
            ok = False
    return ok


def _purge_temp_cache() -> bool:
    root = Path(tempfile.gettempdir())
    ok = True
    for name in TEMP_CACHE_DIR_NAMES:
        target = root / name
        if not os.path.lexists(target):
            continue
        if _is_link_like(target) or not _remove_tree(target):
            ok = False
    return ok


def _purge_bridge_dir(config) -> bool:
    target = Path(config.dir).parent / BRIDGE_DIR_NAME
    if not os.path.lexists(target):
        return True
    if _is_link_like(target):
        return False
    return _remove_tree(target)


def _purge_config_dir(config) -> bool:
    target = Path(config.dir)
    if not os.path.lexists(target):
        return True
    if not _is_own_data_dir_name(target.name) or _is_link_like(target):
        logging.getLogger(__name__).warning("拒绝清理不属于本产品的数据目录: %s", target)
        return False
    return _remove_tree(target)


def run_uninstall_cleanup(config=None, *, purge: bool = False) -> dict:
    """执行卸载清理各步骤，返回结果字典（供测试与日志）。

    默认步骤：
    1. 删除当前变体开机自启项（autostart.disable）；
    2. 若无其他实例使用 Claude 联动，移除 Claude hooks（ClaudeCodeMonitor.uninstall_hooks）；
    3. 若无其他实例使用 DSH 联动，卸载 DSH 桥接插件（DshMonitor.uninstall_bridge）。

    ``purge=True``（彻底清理，不保留配置）时追加：
    4. 删除系统钥匙串里本产品命名空间下的凭据（DSH 口令 / 翻译 API Key 等）；
    5. 删除产品自有临时缓存目录（缩略图 / 音效 / 更新包）；
    6. 无其他实例开启任一联动时，删除全局 ``dsh-pet-bridge`` 事件目录；
    7. 最后删除当前变体的数据目录（配置 / 会话 / 角色素材 / 日志）。
    """
    from . import autostart

    if config is None:
        from .config import Config
        config = Config()

    results = {"autostart": bool(autostart.disable())}

    # 其他实例仍在使用对应联动则保留（hooks/桥接插件是全局状态）
    protected_agents: list[bool] = []
    for agent_key, result_key, uninstaller in (
        ("claude", "claude_hooks", ClaudeCodeMonitor.uninstall_hooks),
        ("dsh", "dsh_bridge", DshMonitor.uninstall_bridge),
    ):
        protected = bool(other_instances_use_agent(config, agent_key))
        protected_agents.append(protected)
        if protected:
            results[result_key] = "skipped"
        else:
            results[result_key] = bool(uninstaller())

    if purge:
        results["credentials"] = purge_credentials(config)
        results["temp_cache"] = _purge_temp_cache()
        results["bridge_events"] = (
            "skipped" if any(protected_agents) else _purge_bridge_dir(config)
        )
        results["config_dir"] = _purge_config_dir(config)

    return results


def _describe_step(value) -> str:
    if value is True:
        return "ok"
    if value == "skipped":
        return "skipped（其他实例仍在使用，保留）"
    return "failed"


def _format_results(results: dict, error: str, *, purge: bool = False) -> list[str]:
    mode = "彻底清理，不保留配置" if purge else "保留配置"
    lines = [f"dsh-pet 卸载清理结果（{mode}）："]
    if error:
        lines.append(f"  清理执行失败：{error}")
    for step, value in results.items():
        lines.append(f"  {step} = {_describe_step(value)}")
    failed = [step for step, value in results.items() if value is False]
    if error:
        lines.append("  结论：清理异常，见上面错误")
    elif failed:
        lines.append("  结论：有步骤失败（" + "、".join(failed) + "）")
    else:
        lines.append("  结论：全部完成")
    return lines


def _write_result_record(log_path: Path, lines: list[str], *, ok: bool) -> bool:
    """把本次结果追加进留痕文件；失败只返回 False，不打断清理。"""
    try:
        log_path.parent.mkdir(parents=True, exist_ok=True)
        stamp = time.strftime("%Y-%m-%d %H:%M:%S")
        with open(log_path, "a", encoding="utf-8") as handle:
            handle.write(f"[{stamp}] pid={os.getpid()} exit={0 if ok else 1}\n")
            for line in lines:
                handle.write(f"{line}\n")
    except Exception:
        return False
    return True


def main(config=None, argv=None) -> int:
    """``--uninstall-cleanup [--purge]`` 入口：执行清理、输出可诊断结果、返回退出码。

    ``--purge`` = 不保留配置（额外清数据目录/凭据/缓存/桥接事件目录）。
    退出码语义与 ``pet/__main__.py`` 的既有分流一致：任一步骤明确失败（False）
    或清理本身异常即 1，成功与 skipped 为 0——安装器据此判断是否需要提示用户。
    """
    logger = logging.getLogger(__name__)
    args = list(sys.argv[1:] if argv is None else argv)
    purge = PURGE_FLAG in args
    if config is None:
        try:
            from .config import Config

            config = Config()
        except Exception as exc:  # 读不到配置也要给出结果与退出码，不能抛 traceback
            lines = _format_results({}, f"配置不可读：{type(exc).__name__}: {exc}", purge=purge)
            for line in lines:
                print(line, flush=True)
            logger.error("卸载清理无法读取配置：%s", exc)
            return 1

    try:
        results = run_uninstall_cleanup(config, purge=purge)
        error = ""
    except Exception as exc:  # 清理崩了也要有结果与退出码，不能只留 traceback
        results = {}
        error = f"{type(exc).__name__}: {exc}"

    failed = [step for step, value in results.items() if value is False]
    lines = _format_results(results, error, purge=purge)
    for line in lines:
        print(line, flush=True)
    if error:
        logger.error("卸载清理异常：%s", error)
    elif failed:
        logger.warning("卸载清理有步骤失败：%s", "、".join(failed))
    else:
        logger.info("卸载清理完成：%s", results)

    if purge:
        log_path = Path(tempfile.gettempdir()) / PURGE_RESULT_LOG_NAME
    else:
        log_path = Path(config.dir) / RESULT_LOG_NAME
    _write_result_record(log_path, lines, ok=not error and not failed)
    return 1 if (error or failed) else 0
