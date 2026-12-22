# -*- coding: utf-8 -*-
"""多开配置隔离：instance_id（--slot / 生小肥鱼）使用独立 config 文件，单开行为不变。"""
from __future__ import annotations

import json
import os

import pytest

from pet.config import Config


def test_instance_config_is_isolated_from_default(tmp_path):
    instance = Config(base=tmp_path, instance_id="pet2")
    instance.set("rx", 0.5)
    instance.set("ry", 0.6)
    instance.save()

    default = Config(base=tmp_path)
    assert default.get("rx") is None
    assert default.get("ry") is None

    reloaded = Config(base=tmp_path, instance_id="pet2")
    assert reloaded.get("rx") == 0.5
    assert reloaded.get("ry") == 0.6


def test_default_config_still_uses_plain_file(tmp_path):
    default = Config(base=tmp_path)
    assert default.path.name == "config.json"

    instance = Config(base=tmp_path, instance_id="pet3")
    assert instance.path.name == "config-pet3.json"


class _NoKeyring:
    """钥匙串不可用：set 恒失败、get 恒空、delete 恒失败。"""

    def __init__(self, *args, **kwargs):
        pass

    def get(self, ref):
        return ""

    def set(self, ref, value):
        return False

    def delete(self, ref):
        return False


def test_save_redacts_dsh_token_and_writes_no_local_provider(tmp_path, monkeypatch):
    """DSH 连接口令的正式存储是钥匙串；钥匙串不可用时口令只留内存，写盘副本必须剔除明文。

    D124 起聊天域只剩对话开关与 DSH 连接面：上游本地 provider 骨架不再出厂、不再落盘。
    """
    monkeypatch.setattr("pet.chat.models.SecretStore", _NoKeyring)
    config = Config(base=tmp_path)
    settings = config.chat_settings()
    settings.dsh.token = "whale-secret-token"
    config.set_chat_settings(settings)
    assert config.save() is True

    raw = json.loads(config.path.read_text(encoding="utf-8"))
    assert "token" not in raw["chat"]["dsh"]
    assert "providers" not in raw["chat"] and "active_provider" not in raw["chat"]
    # 内存中保留，本次运行仍可用
    assert config.chat_settings().dsh.token == "whale-secret-token"
    assert config.chat_settings().dsh.enabled is False


#: 旧版本写在盘上、现在没有任何代码读的顶层语音键：豆包 / 旧 MiMo / SAPI 三个已摘除的本地引擎。
DEAD_VOICE_KEYS = (
    "voice_chime_doubao_speaker", "voice_chime_doubao_pitch",
    "voice_chime_mimo_model", "voice_chime_mimo_voice", "voice_chime_mimo_style",
    "voice_chime_sapi_voice", "voice_chime_sapi_rate",
)
#: 与旧键只差中间一段的现行键：清旧键时不许误删。
LIVE_VOICE_KEYS = {
    "voice_chime_tts_backend": "edge", "voice_chime_voice": "zh-CN-XiaoxiaoNeural",
    "voice_chime_pitch": 0, "voice_chime_rate": 5,
}


def _write_config_with_dead_keys(config: Config) -> None:
    """盘上的 config.json = 现行键 + 旧版本留下的 7 个旧键（本机三份配置的实况）。"""
    stale = {key: "left-over" for key in DEAD_VOICE_KEYS}
    config.path.parent.mkdir(parents=True, exist_ok=True)
    config.path.write_text(
        json.dumps({"version": 4, **stale, **LIVE_VOICE_KEYS}), encoding="utf-8")


@pytest.mark.parametrize("profile_migrated", [False, True],
                         ids=["profile-not-migrated", "profile-already-migrated"])
def test_save_purges_retired_voice_keys_left_on_disk(tmp_path, profile_migrated):
    """盘上残留的旧语音键（豆包 / 旧 MiMo / SAPI）在 save() 时清掉，现行键不许误删。

    实况（2026-12-21）：本机三份 config.json 里都还躺着这 7 个键。引擎早已摘除，读入白名单
    把它们挡在内存外，但 save() 以盘上那份为底做合并——不进退役键清单就一直被原样写回。
    本机两份配置的每宠档案（``config-slot-0.json``）早已迁出，所以「已迁移」是真实路径。
    """
    config = Config(base=tmp_path)
    if profile_migrated:
        # 先让一份干净配置保存一次：save() 会顺手建好 config-slot-0.json。
        assert config.save() is True
        assert config.path.with_name("config-slot-0.json").is_file()
    _write_config_with_dead_keys(config)
    assert config.reload() is True

    assert all(key not in config.data for key in DEAD_VOICE_KEYS), "读入时就不进内存"
    assert config.get("voice_chime_rate") == 5, "现行值读进来了"
    assert config.save() is True

    raw = json.loads(config.path.read_text(encoding="utf-8"))
    assert [key for key in DEAD_VOICE_KEYS if key in raw] == [], "盘上的旧键被清掉"
    assert {key: raw[key] for key in LIVE_VOICE_KEYS} == LIVE_VOICE_KEYS, "现行键原样保留"
    assert Config(base=tmp_path).get("voice_chime_rate") == 5, "重载后现行值仍在"


#: whale.8 退役、现在没有任何读方的键：本地记忆 3 键（顶层）+ 场景扮演 3 键（每宠键，
#: 历史版本也可能落在顶层）。2026-12-21 实况：本机 config.json 还带记忆 3 键、
#: config-slot-0.json 还带场景扮演 3 键。
DEAD_MEMORY_ROLEPLAY_KEYS = (
    "chat_memory_enabled", "chat_memory_auto_extract", "chat_memory_extract_interval",
    "roleplay_enabled", "roleplay_scene", "roleplay_cast",
)


def test_save_purges_retired_memory_and_roleplay_keys(tmp_path):
    """盘上残留的本地记忆 / 场景扮演键在 save() 时清掉，现行全局键不许误删。"""
    config = Config(base=tmp_path)
    config.path.parent.mkdir(parents=True, exist_ok=True)
    config.path.write_text(json.dumps({
        "version": 4,
        "chat_memory_enabled": False, "chat_memory_auto_extract": True,
        "chat_memory_extract_interval": 9,
        "roleplay_enabled": True, "roleplay_scene": "cafe", "roleplay_cast": ["a"],
        "animation_gap_seconds": 0.25,
    }), encoding="utf-8")
    assert config.reload() is True
    assert all(key not in config.data for key in DEAD_MEMORY_ROLEPLAY_KEYS), "读入时就不进内存"
    assert config.save() is True

    raw = json.loads(config.path.read_text(encoding="utf-8"))
    assert [key for key in DEAD_MEMORY_ROLEPLAY_KEYS if key in raw] == [], "盘上的旧键被清掉"
    assert raw["animation_gap_seconds"] == 0.25, "现行键原样保留"


#: 4.4.75：盘上还残留、`pet/` 下零引用的其它退役顶层键（2026-12-21 本机 config.json 实况
#: + 键名机检）。来源：子宠播种策略（D51）/ 余额与成本（D51）/ 灵动岛（D52）/ 游戏帧率 /
#: harness 启动 / 网络探测 / 插件合成旧开关（D86 改名前的键）。``dynamic_island`` 是容器。
DEAD_OTHER_TOP_LEVEL_KEYS = (
    "spawn_inherit_size", "spawn_scale", "spawn_inherit_dynamic_island",
    "quick_launch_apps", "quiet_also_on_fullscreen",
    "balance_refresh_minutes", "balance_tier_labels_mode",
    "balance_tier_label_peak", "balance_tier_label_idle", "balance_tier_color_enabled",
    "agent_cost_enabled", "golden_spin_on_click", "golden_spin_direct",
    "harness_autostart", "harness_launch_target",
    "dynamic_island", "island_metrics",
    "game_fps_target_mode", "game_fps_process",
    "island_network_enabled", "network_probe_interval_seconds",
    "voice_chime_use_plugin_tts",
)


def test_save_purges_every_confirmed_dead_top_level_key(tmp_path):
    """盘上残留的退役键（`pet/` 下零引用）在 save() 时全部清掉；现行键不许误删。"""
    config = Config(base=tmp_path)
    config.path.parent.mkdir(parents=True, exist_ok=True)
    dead = {key: {"any": 1} for key in DEAD_OTHER_TOP_LEVEL_KEYS}
    config.path.write_text(json.dumps({
        "version": 4, **dead,
        "animation_gap_seconds": 0.25, "voice_chime_rate": 5,
    }), encoding="utf-8")
    assert config.reload() is True
    assert all(key not in config.data for key in DEAD_OTHER_TOP_LEVEL_KEYS), "读入时就不进内存"
    assert config.save() is True

    raw = json.loads(config.path.read_text(encoding="utf-8"))
    assert [key for key in DEAD_OTHER_TOP_LEVEL_KEYS if key in raw] == [], "盘上的旧键被清掉"
    assert raw["animation_gap_seconds"] == 0.25 and raw["voice_chime_rate"] == 5


def test_save_returns_false_on_write_failure(tmp_path):
    """写盘失败（此处置目标为目录迫使 os.replace 失败）时 save 返回 False。"""
    config = Config(base=tmp_path)
    config.path.mkdir(parents=True, exist_ok=True)
    assert config.save() is False


def test_reload_preserves_dsh_token_when_keyring_unavailable(tmp_path, monkeypatch):
    """钥匙串不可用时口令只存内存：磁盘重载（config.reload()）不得冲掉内存里的口令。

    回归背景：设置页保存前会调用 config.reload() 从磁盘重读以吸收外部改动，
    而 _redacted_data() 写盘时剔除了明文口令——磁盘文件里没有它，reload() 若
    直接覆盖内存，用户没重启就丢了口令。
    """
    monkeypatch.setattr("pet.chat.models.SecretStore", _NoKeyring)
    config = Config(base=tmp_path)
    settings = config.chat_settings()
    settings.dsh.token = "whale-secret-token"
    settings.dsh.base_url = "http://127.0.0.1:3001/"
    config.set_chat_settings(settings)
    assert config.save() is True
    assert "token" not in json.loads(config.path.read_text(encoding="utf-8"))["chat"]["dsh"]

    # 模拟设置对话框保存前从磁盘重读：内存口令必须仍在
    config.reload()
    reloaded = config.chat_settings().dsh
    assert reloaded.token == "whale-secret-token"
    assert reloaded.base_url == "http://127.0.0.1:3001"

    # 磁盘依然没有明文（防回归：reload 不得把内存口令写回磁盘）
    assert "token" not in json.loads(config.path.read_text(encoding="utf-8"))["chat"]["dsh"]


# ------------------------------------------ 写盘瞬时共享冲突（Windows 实机 S1）
def _flaky_replace(target, failures: int, *, exc_type=PermissionError):
    """把 ``os.replace`` 换成"目标路径前 ``failures`` 次失败"的桩。

    ``target`` 之外的替换原样转发给真 ``os.replace``（Config 只替换自己的
    config.json，但同测试会话内别的模块也可能落盘）。返回 (桩, 计数)。
    """
    real = os.replace
    seen = {"n": 0}

    def fake(src, dst, *args, **kwargs):
        if os.fspath(dst) == os.fspath(target) and seen["n"] < failures:
            seen["n"] += 1
            if exc_type is PermissionError:
                raise PermissionError(13, "Permission denied")
            raise exc_type(2, "No such file or directory")
        return real(src, dst, *args, **kwargs)

    return fake, seen


def test_save_retries_transient_share_conflict(tmp_path, monkeypatch):
    """实机：主进程读同一配置文件撞上设置进程 ``os.replace`` → WinError 5。

    瞬时共享冲突（MSVCRT ``_wopen`` 共享模式不含 FILE_SHARE_DELETE）必须退避
    重试后成功，而不是让「保存并退出」弹"配置未能写入磁盘"。

    用**全局**键（动画间隔）当载荷：``rx`` 这类每宠键／位置键的真值在
    ``config-slot-0.json``，全局整表写会按归属表把它过滤掉，这里断的就是
    ``Config.save`` 自己的写盘重试。
    """
    config = Config(base=tmp_path)
    config.set("animation_gap_seconds", 0.25)
    fake, seen = _flaky_replace(config.path, 2)
    monkeypatch.setattr(os, "replace", fake)

    assert config.save() is True
    assert seen["n"] == 2                     # 前两次冲突都重试掉了
    assert json.loads(config.path.read_text(encoding="utf-8"))["animation_gap_seconds"] == 0.25
    assert list(config.dir.glob("*.tmp")) == []


def test_save_gives_up_bounded_and_cleans_temp(tmp_path, monkeypatch):
    """冲突不消失：有界重试（5 次）后返回 False，且不留 ``.tmp`` 残留。"""
    config = Config(base=tmp_path)
    fake, seen = _flaky_replace(config.path, 10 ** 6)
    monkeypatch.setattr(os, "replace", fake)

    assert config.save() is False
    assert seen["n"] == 5                     # 有界：不是无限重试
    assert list(config.dir.glob("*.tmp")) == []
    assert not config.path.exists()


def test_save_does_not_retry_non_conflict_error(tmp_path, monkeypatch):
    """非共享冲突的 OSError（ENOENT 等）立即失败，不进重试循环。"""
    config = Config(base=tmp_path)
    fake, seen = _flaky_replace(config.path, 10 ** 6, exc_type=FileNotFoundError)
    monkeypatch.setattr(os, "replace", fake)

    assert config.save() is False
    assert seen["n"] == 1                     # 一次定生死，不重试
    assert list(config.dir.glob("*.tmp")) == []
