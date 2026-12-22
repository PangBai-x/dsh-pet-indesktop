# -*- coding: utf-8 -*-
"""截图翻译凭据（百度密钥 / 阿里云 AccessKeySecret）的存取。

D93 起供应商是**可重复的实例列表**：每个实例一条凭据（``translate.<id>.secret``），
所以同一家的两个账号各存各的密钥，调整顺序也不会串。``REF_BAIDU`` /
``REF_ALIYUN`` 保留给 D87–D92 的旧调用与迁移（它们恰好等于 ``ref_for("baidu")``
/ ``ref_for("aliyun")``，老密钥升级后照旧读得到）。

与 ``pet/tts_secrets.py`` 同一形态：系统钥匙串优先，keyring 不可用时退化为
**写它的那个进程**的内存（重启即丢）。设置页默认跑在独立进程，主宠进程读不到
那份内存，所以调用方（设置页）必须据 ``set()`` 的返回值与 ``persisted()``
如实告诉用户「已保存」还是「仅本次运行」——不许把内存值说成已持久化。

服务名与 chat / TTS 共用 ``whale-pet-standalone``（fork 独立命名空间，与上游
``dsh-pet-standalone`` 分开），两个版本并存时凭据条目互不覆盖。本模块不依赖 Qt、
不依赖 pet.chat（no-chat 变体也能用）。
"""

from __future__ import annotations

SERVICE_NAME = "whale-pet-standalone"

#: 每个供应商**实例**一条钥匙串条目（D93：同一家可以有多个账号，各存各的密钥）。
#: 实例 id 来自 ``translation.providers[*].id``（``baidu`` / ``baidu-2`` / …）。
_REF_PREFIX = "translate."
_REF_SUFFIX = ".secret"


def ref_for(instance_id: str) -> str:
    """实例 id → 钥匙串条目名；空 id 返回空串（调用方按「没有凭据」处理）。"""
    text = str(instance_id or "").strip()
    if not text:
        return ""
    return f"{_REF_PREFIX}{text}{_REF_SUFFIX}"


#: D87 时代的两条固定 ref：等于 ``ref_for("baidu")`` / ``ref_for("aliyun")``，
#: 所以 D92 及更早存的密钥在迁移后照旧读得到（迁移把第一家命名为 ``baidu``/``aliyun``）。
REF_BAIDU = ref_for("baidu")
REF_ALIYUN = ref_for("aliyun")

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