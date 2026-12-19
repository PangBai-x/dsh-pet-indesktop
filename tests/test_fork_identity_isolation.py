# -*- coding: utf-8 -*-
"""fork 身份与数据隔离：产物名统一为 dsh-pet-standalone（4.4.68），数据目录仍独立。

覆盖：
- 安装包：Inno AppId / 发布者保持 fork 专属；产物短名 / exe 名 / 显示名改为
  `dsh-pet-standalone`（用户口径：程序名不要再叫 whale-pet-standalone-webm-chat）；
- 构建：三端构建脚本的产物名都改为 `dsh-pet-standalone` 前缀，与 `.iss` 默认值一致；
- 运行时数据：打包变体的配置目录**仍为** `whale-pet-standalone-<variant>`——升级
  后旧配置/素材/会话不丢，也不与上游/开发目录撞车；
- 全局状态：自启值名、凭据服务名、归属标记保持旧命名空间（改了要重新输密码、
  旧自启项失效）；卸载清理扫描同时覆盖上游与 fork 目录；
- 更新器：优先新安装包名 `dsh-pet-standalone-setup.exe`，旧名仍认一版。
"""

from __future__ import annotations

import json
import sys
import types
from pathlib import Path
from types import SimpleNamespace

import pytest

ROOT = Path(__file__).resolve().parents[1]

UPSTREAM_APP_IDS = (
    "3424d6cc-af3c-4383-8797-ab520b923aa6",
    "ED2590E4-A968-4E8D-B7C4-75DFE012D0E9",
    "7FE1EEDD-91DB-4F4B-834D-894DFE782256",
    "308454BF-3FD5-4A30-B0FF-1D23BF31DCF1",
)
FORK_CHAT_APP_ID = "e35c4f78-1581-45c6-be60-f875cab84a40"


def _text(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8-sig")


class TestInstallerIdentity:
    def test_iss_defaults_are_fork_specific(self):
        iss = _text("packaging/dsh-pet.iss")
        assert f'#define MyAppId "{{{{{FORK_CHAT_APP_ID}}}"' in iss
        assert '#define MyAppShortName "dsh-pet-standalone"' in iss
        assert '#define MyAppExeName "dsh-pet-standalone.exe"' in iss
        assert '#define MyAppDir "..\\dist-onedir\\dsh-pet-standalone"' in iss
        assert '#define MyAppDisplay "dsh-pet-standalone"' in iss
        assert "AppPublisher=PangBai-x" in iss
        # 用户选什么目录就装什么目录，不再自动追加一层产品名子目录
        assert "\nAppendDefaultDirName=no\n" in iss
        for upstream_id in UPSTREAM_APP_IDS:
            assert upstream_id not in iss

    def test_windows_workflow_has_no_non_chat_installer(self):
        """2026-12-18 起无 Chat 变体已删除：工作流不再编译 webm 安装包。"""
        text = _text(".github/workflows/build-windows.yml")
        assert "$webm = @(" not in text
        assert "ISCC.exe @webm" not in text
        assert "MyAppDisplay=Whale Pet (WebM)" not in text
        for upstream_id in UPSTREAM_APP_IDS:
            assert upstream_id not in text

    @pytest.mark.parametrize(
        ("rel", "needle"),
        [
            ("scripts/build_onedir.ps1", "Name = 'dsh-pet-standalone'"),
            ("scripts/build_linux.sh", 'name="dsh-pet-standalone-$variant"'),
            ("scripts/build_macos.sh", 'name="dsh-pet-standalone-$variant"'),
            (".github/workflows/build-linux.yml", 'APP="dsh-pet-standalone-$VARIANT"'),
            (".github/workflows/build-macos.yml", 'APP="dsh-pet-standalone-$VARIANT"'),
        ],
    )
    def test_bundle_names_are_fork_specific(self, rel, needle):
        assert needle in _text(rel)


class TestRuntimeDataIsolation:
    def test_packaged_variant_dir_uses_whale_prefix(self, monkeypatch):
        from pet import config as config_mod

        monkeypatch.setitem(
            sys.modules, "build_variant", types.SimpleNamespace(VARIANT="webm-chat")
        )
        assert config_mod._app_dir_name() == "whale-pet-standalone-webm-chat"

    def test_source_run_still_uses_shared_dir(self):
        from pet import config as config_mod

        assert config_mod._app_dir_name() == "dsh-pet-standalone"

    def test_whale_dir_does_not_inherit_legacy_shared_config(self, tmp_path, monkeypatch):
        """fork 独立版首次启动是全新配置：不复制旧共享目录（可能属于上游）的配置。"""
        from pet import config as config_mod

        legacy = tmp_path / "dsh-pet-standalone"
        legacy.mkdir()
        (legacy / "config.json").write_text('{"version": 3, "scale": 0.85}', encoding="utf-8")
        (legacy / "sessions").mkdir()

        monkeypatch.setattr(config_mod, "APP_DIR_NAME", "whale-pet-standalone-webm-chat")
        cfg = config_mod.Config(tmp_path)
        assert cfg.dir == tmp_path / "whale-pet-standalone-webm-chat"
        assert not cfg.path.exists(), "不得把旧共享/上游配置复制进独立目录"
        assert not (cfg.dir / "sessions").exists()
        # 旧目录原样保留（不删、不改上游数据）
        assert (legacy / "config.json").is_file()
        assert (legacy / "sessions").is_dir()

    def test_whale_dir_does_not_inherit_upstream_variant_config(self, tmp_path, monkeypatch):
        from pet import config as config_mod

        upstream_variant = tmp_path / "dsh-pet-standalone-webm-chat"
        upstream_variant.mkdir()
        (upstream_variant / "config.json").write_text('{"version": 3, "scale": 0.5}', encoding="utf-8")

        monkeypatch.setattr(config_mod, "APP_DIR_NAME", "whale-pet-standalone-webm-chat")
        cfg = config_mod.Config(tmp_path)
        assert not cfg.path.exists()
        assert json.loads((upstream_variant / "config.json").read_text(encoding="utf-8")) == {
            "version": 3, "scale": 0.5
        }

    def test_autostart_identity_is_independent_of_upstream(self):
        from pet import autostart as autostart_mod

        assert autostart_mod._APP_BASE_ID == "com.pangbaix.whale-pet"
        assert "merzlin" not in autostart_mod._APP_BASE_ID.lower()
        for name in (
            "whale-pet-standalone",
            "whale-pet-standalone-webm",
            "whale-pet-standalone-webm-chat",
        ):
            assert name in autostart_mod.KNOWN_VALUE_NAMES
        # 上游旧值名仍在清理范围内（只清指向失效路径的），不能误删仍有效的上游自启
        assert "dsh-pet-standalone-webm-chat" in autostart_mod.KNOWN_VALUE_NAMES

    def test_credentials_use_fork_service_namespace(self):
        from pet.chat.models import SecretStore
        from pet import tts_secrets
        from pet.screen_capture import translation_secrets

        assert SecretStore().service_name == "whale-pet-standalone"
        assert tts_secrets.SERVICE_NAME == "whale-pet-standalone"
        assert translation_secrets.SERVICE_NAME == "whale-pet-standalone"

    def test_runtime_owner_marker_is_independent_of_upstream(self):
        from pet import runtime_cleanup

        assert runtime_cleanup.PRODUCT_OWNER_ID == "whale-pet-standalone"
        assert runtime_cleanup.PRODUCT_OWNER_ID != "dsh-pet-standalone"

    def test_other_instances_scan_covers_both_upstream_and_whale_dirs(self, tmp_path):
        from pet.agent_link import other_instances_use_agent

        whale = tmp_path / "whale-pet-standalone-webm-chat"
        whale.mkdir()
        (whale / "config.json").write_text(
            json.dumps({"agent_link": {"claude": True}}), encoding="utf-8"
        )
        # 当前实例（上游侧目录）卸载时应看到 fork 独立版的联动状态
        current_dir = tmp_path / "dsh-pet-standalone-webm-chat"
        current_dir.mkdir()
        current = SimpleNamespace(dir=current_dir, path=current_dir / "config.json")
        assert other_instances_use_agent(current, "claude") is True
        assert other_instances_use_agent(current, "dsh") is False

        # 反过来：fork 独立版卸载时也要看到上游目录的联动状态
        upstream = tmp_path / "dsh-pet-standalone-webm-chat"
        (upstream / "config.json").write_text(
            json.dumps({"agent_link": {"dsh": True}}), encoding="utf-8"
        )
        current2 = SimpleNamespace(dir=whale, path=whale / "config.json")
        # 本变体自己的 config 不算“别的实例”，扫到的 True 来自上游目录的 config.json
        assert other_instances_use_agent(current2, "claude") is False
        assert other_instances_use_agent(current2, "dsh") is True


class TestUpdaterAssets:
    def test_select_windows_installer_uses_fork_asset_names(self, monkeypatch):
        from pet import updater

        monkeypatch.setattr(updater, "os", types.SimpleNamespace(name="nt"))
        release = {
            "assets": {
                "dsh-pet-standalone-setup.exe": "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v4.4.68/new.exe",
                "whale-pet-standalone-webm-chat-setup.exe": "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v4.4.59/old.exe",
                "whale-pet-standalone-webm-setup.exe": "https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/v4.4.59/a.exe",
                "dsh-pet-standalone-webm-chat-setup.exe": "https://github.com/MerZlin/dsh-pet-indesktop/releases/download/v4.4.0/c.exe",
            },
            "asset_details": {},
        }
        chat = updater.select_windows_installer(release, include_chat=True)
        assert chat["name"] == "dsh-pet-standalone-setup.exe"
        assert chat["urls"][0].endswith("/new.exe")
        webm = updater.select_windows_installer(release, include_chat=False)
        assert webm["name"] == "whale-pet-standalone-webm-setup.exe"
        assert webm["urls"][0].endswith("/a.exe")

    def test_select_windows_installer_falls_back_to_old_name(self, monkeypatch):
        """只带旧资产名的 Release（4.4.68 之前）仍能被选中。"""
        from pet import updater

        monkeypatch.setattr(updater, "os", types.SimpleNamespace(name="nt"))
        release = {"assets": {"whale-pet-standalone-webm-chat-setup.exe": "https://x/old.exe"}}
        chat = updater.select_windows_installer(release, include_chat=True)
        assert chat["name"] == "whale-pet-standalone-webm-chat-setup.exe"
