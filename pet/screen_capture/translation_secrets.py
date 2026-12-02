# -*- coding: utf-8 -*-
"""截图翻译凭据（百度密钥 / 阿里云 AccessKeySecret）的存取。

与 ``pet/tts_secrets.py`` 同一形态：系统钥匙串优先，keyring 不可用时退化为
**写它的那个进程**的内存（重启即丢）。设置页默认跑在独立进程，主宠进程读不到
那份内存，所以调用方（设置页）必须据 ``set()`` 的返回值与 ``persisted()``
如实告诉用户「已保存」还是「仅本次运行」——不许把内存值说成已持久化。

服务名与 chat / TTS 共用 ``dsh-pet-standalone``，用户不会在系统凭据管理器里
看到第二个条目。本模块不依赖 Qt、不依赖 pet.chat（no-chat 变体也能用）。
"""

from __future__ import annotations

SERVICE_NAME = "dsh-pet-standalone"

#: 固定 ref：两家密钥各一条（AppID / AccessKeyId 是非敏感值，存 config）
REF_BAIDU = "translate.baidu.secret"
REF_ALIYUN = "translate.aliyun.secret"

#: keyring 不可用时的进程内兜底（只活到进程退出，绝不落盘）
_memory: dict[str, str] = {}


def _keyring_module():
    try:
        import keyring  # noqa: PLC0415 —— 惰性导入：没有 keyring 也不该拖慢启动
    except Exception:
        return None
    return keyring


def persisted(ref: str) -> bool:
    """该凭据是否真的躺在系统钥匙串里（内存兜底不算持久化）。"""
    if not ref:
        return False
    module = _keyring_module()
    if module is None:
        return False
    try:
        return bool(module.get_password(SERVICE_NAME, ref))
    except Exception:
        return False


def get(ref: str) -> str:
    """读凭据：钥匙串优先，其次进程内存兜底；都没有返回空串。"""
    if not ref:
        return ""
    module = _keyring_module()
    if module is not None:
        try:
            value = module.get_password(SERVICE_NAME, ref)
            if value:
                return str(value)
        except Exception:
            pass
    return _memory.get(ref, "")


def set(ref: str, value: str) -> bool:  # noqa: A001 —— 与 keyring/SecretStore 的命名对齐
    """写凭据；返回是否已持久化到钥匙串（False = 只存进了进程内存）。

    空值视为「清除」：钥匙串与内存一并清掉。
    """
    if not ref:
        return False
    text = str(value or "")
    if not text:
        clear(ref)
        return False
    _memory[ref] = text
    module = _keyring_module()
    if module is None:
        return False
    try:
        module.set_password(SERVICE_NAME, ref, text)
        return True
    except Exception:
        return False


def clear(ref: str) -> None:
    """清除凭据（钥匙串 + 内存）。"""
    if not ref:
        return
    _memory.pop(ref, None)
    module = _keyring_module()
    if module is None:
        return
    try:
        module.delete_password(SERVICE_NAME, ref)
    except Exception:
        pass


def reset_memory() -> None:
    """清空进程内兜底（测试用：避免用例之间互相污染）。"""
    _memory.clear()