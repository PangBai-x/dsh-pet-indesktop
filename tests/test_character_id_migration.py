# -*- coding: utf-8 -*-
"""4.4.79：角色 id shenshen → dafeiyu + 内置素材 dafeiyu-1.0.0（迁移与兼容）。

覆盖：
- 默认角色常量与内置素材目录 / manifest（id=dafeiyu、version=1.0.0）；
- 配置读入归一（character / character_aliases / character_profiles / 每宠快照）；
- 角色目录迁移（shenshen → dafeiyu，索引 id/name 改写、冲突保留新内容、幂等）；
- 会话缓存迁移（目录 + 文件内 character_id、幂等）；
- 旧素材包（part.json id=shenshen）安装 / 认身份 / 注册表解析 / 已装列表归一到 dafeiyu；
- 旧目录兼容发现（未迁移时按别名找到内置 / 外部素材）。
"""
from __future__ import annotations

import json
import zipfile
from pathlib import Path

from pet import catalog
from pet import character_migration as migration
from pet import pack_download as pd
from pet.config import APP_DIR_NAME, Config, normalize_pet_profile_snapshot


def test_default_character_is_dafeiyu_and_builtin_asset_is_1_0_0(monkeypatch):
    monkeypatch.setattr(catalog, "external_character_dirs", lambda: [])
    assert catalog.DEFAULT_CHARACTER == "dafeiyu"
    assert catalog.CHARACTERS == ("dafeiyu",)
    assert catalog.BUILTIN_CHARACTER_VERSION == "1.0.0"
    assert catalog.canonical_character_id("shenshen") == "dafeiyu"
    assert catalog.canonical_character_id("xiaoke") == "xiaoke"
    assert catalog.canonical_character_id("") == ""

    asset_dir = catalog.character_video_dir("dafeiyu")
    assert asset_dir == catalog.characters_dir() / "dafeiyu" / "videos"
    assert (asset_dir / "manifest.json").is_file()
    manifest = json.loads((asset_dir / "manifest.json").read_text(encoding="utf-8"))
    assert manifest["id"] == "dafeiyu"
    assert manifest["name"] == "dafeiyu"
    assert manifest["version"] == "1.0.0"
    # 旧 id 也指向同一套内置素材（别名解析）
    assert catalog.character_video_dir("shenshen") == asset_dir
    assert catalog.resolve_character_video_dir("shenshen") == asset_dir


def test_config_normalizes_legacy_character_keys(tmp_path):
    config_dir = tmp_path / APP_DIR_NAME
    config_dir.mkdir(parents=True)
    (config_dir / "config.json").write_text(json.dumps({
        "version": 4,
        "character": "shenshen",
        "character_aliases": {"shenshen": "海沫"},
        "character_profiles": {
            "shenshen": {"click_talk_bindings": {"点击回应-开心跃动": ["你好"]}},
        },
    }, ensure_ascii=False), encoding="utf-8")

    cfg = Config(tmp_path)
    assert cfg.get("character") == "dafeiyu"
    assert cfg.character_alias("dafeiyu") == "海沫"
    assert cfg.character_alias("shenshen") == "海沫"
    assert cfg.click_talk_texts_for("dafeiyu", "点击回应-开心跃动") == ["你好"]
    # 规范键已存在时以规范键为准（旧键不覆盖）
    cfg.data["character_aliases"] = {"shenshen": "旧名", "dafeiyu": "新名"}
    cfg._normalize_pet_settings()
    assert cfg.character_alias("dafeiyu") == "新名"
    # 写入也归一到规范键
    cfg.set_character_alias("shenshen", "改名")
    assert cfg.data["character_aliases"].get("dafeiyu") == "改名"
    assert "shenshen" not in cfg.data["character_aliases"]


def test_slot_snapshot_and_profile_snapshot_normalize_character():
    from pet.pet_profiles import SlotProfile

    snap = normalize_pet_profile_snapshot({"character": "shenshen"})
    assert snap["character"] == "dafeiyu"
    profile = SlotProfile(path=Path("x"), exists=True, status="ok",
                          data={"character": "shenshen"})
    assert profile.value("character") == "dafeiyu"
    assert SlotProfile(path=Path("x"), exists=False, status="missing").value(
        "character") == "dafeiyu"


def test_migrate_character_roots_renames_and_normalizes(tmp_path):
    root = tmp_path / "characters"
    version = root / "shenshen" / "2.0.0-base-640x360"
    version.mkdir(parents=True)
    (version / "character.json").write_text(json.dumps({
        "schema": 1, "id": "shenshen", "name": "shenshen", "canvas": [640, 360],
        "fps": 24.0, "pipeline": "white-v6", "format": "lossless-frame-v1",
        "parts": ["core"], "clips": [],
    }), encoding="utf-8")
    (root / "shenshen" / "active.json").write_text(
        json.dumps({"use": "2.0.0-base-640x360"}), encoding="utf-8")

    out = migration.migrate_character_roots([root])
    assert out["characters_renamed"] == [str(root / "dafeiyu")]
    assert not (root / "shenshen").exists()
    new_version = root / "dafeiyu" / "2.0.0-base-640x360"
    assert new_version.is_dir()
    idx = json.loads((new_version / "character.json").read_text(encoding="utf-8"))
    assert idx["id"] == "dafeiyu"
    assert idx["name"] == "dafeiyu"
    assert json.loads((root / "dafeiyu" / "active.json").read_text(encoding="utf-8")) == {
        "use": "2.0.0-base-640x360"}

    # 幂等：第二次没有改动
    out2 = migration.migrate_character_roots([root])
    assert out2["characters_renamed"] == []
    assert out2["packs_updated"] == []


def test_migrate_character_roots_conflict_keeps_existing_and_merges(tmp_path):
    root = tmp_path / "characters"
    (root / "shenshen" / "1.0.0-base-640x360").mkdir(parents=True)
    (root / "shenshen" / "1.0.0-base-640x360" / "character.json").write_text(
        json.dumps({"id": "shenshen", "name": "shenshen"}), encoding="utf-8")
    (root / "shenshen" / "3.0.0-base-640x360").mkdir(parents=True)
    (root / "shenshen" / "3.0.0-base-640x360" / "character.json").write_text(
        json.dumps({"id": "shenshen", "name": "shenshen"}), encoding="utf-8")
    (root / "dafeiyu" / "1.0.0-base-640x360").mkdir(parents=True)
    existing = root / "dafeiyu" / "1.0.0-base-640x360" / "character.json"
    existing.write_text(json.dumps({"id": "dafeiyu", "name": "dafeiyu"}), encoding="utf-8")

    out = migration.migrate_character_roots([root])
    assert out["warnings"], "冲突应留下警告（不静默丢数据）"
    # 目标已有的版本保留不动
    assert json.loads(existing.read_text(encoding="utf-8"))["id"] == "dafeiyu"
    # 不冲突的旧版本搬进来并归一
    moved = root / "dafeiyu" / "3.0.0-base-640x360" / "character.json"
    assert moved.is_file()
    assert json.loads(moved.read_text(encoding="utf-8"))["id"] == "dafeiyu"
    # 冲突的那份留在旧目录（不删）
    assert (root / "shenshen" / "1.0.0-base-640x360" / "character.json").is_file()


def test_migrate_sessions_renames_and_rewrites_character_id(tmp_path):
    config_dir = tmp_path / "cfg"
    for name in ("sessions", "sessions-slot-1"):
        folder = config_dir / name / "shenshen"
        folder.mkdir(parents=True)
        (folder / "s1.json").write_text(json.dumps({
            "session_id": "s1", "character_id": "shenshen", "messages": [],
        }, ensure_ascii=False), encoding="utf-8")
        (folder / "memory.json").write_text("{}", encoding="utf-8")

    out = migration.migrate_sessions(config_dir)
    assert len(out["sessions_renamed"]) == 2
    assert len(out["sessions_updated"]) == 2
    for name in ("sessions", "sessions-slot-1"):
        folder = config_dir / name / "dafeiyu"
        assert folder.is_dir()
        assert not (config_dir / name / "shenshen").exists()
        doc = json.loads((folder / "s1.json").read_text(encoding="utf-8"))
        assert doc["character_id"] == "dafeiyu"
        assert (folder / "memory.json").is_file()

    out2 = migration.migrate_sessions(config_dir)
    assert out2["sessions_renamed"] == []
    assert out2["sessions_updated"] == []


def test_legacy_pack_identity_and_registry_normalize_to_dafeiyu(tmp_path):
    # part.json 里还是旧 id 的 zip（已发布的 dafeiyu-2.0.0-640x360.zip 就是这样）
    zip_path = tmp_path / "dafeiyu-2.0.0-640x360.zip"
    part_doc = {
        "schema": 1, "id": "shenshen", "name": "shenshen", "canvas": [640, 360],
        "fps": 24.0, "pipeline": "white-v6", "format": "lossless-frame-v1",
        "version": "2.0.0", "variant": "base", "parts": ["core"],
        "clips": [{
            "name": "待机", "category": "idle", "dir": "anim/idle/待机",
            "frames": 1, "key_every": 12, "part": "core",
            "content_sha": "a" * 64, "bytes": 1,
        }],
    }
    with zipfile.ZipFile(zip_path, "w") as zf:
        zf.writestr("part.json", json.dumps(part_doc, ensure_ascii=False))
        zf.writestr("anim/idle/待机/f_0001.webp", b"x")

    from pet.character_packs_page import archive_identity, installed_packs
    ident = archive_identity(zip_path)
    assert ident == {"id": "dafeiyu", "version": "2.0.0", "variant": "base",
                     "canvas": (640, 360)}

    # 真正走一遍安装（verify=False 跳过帧解码校验；身份归一与索引合并是真路径）
    target = tmp_path / "chars" / ident["id"] / "2.0.0-base-640x360"
    pd.install_part(zip_path, target, verify=False)
    idx = json.loads((target / "character.json").read_text(encoding="utf-8"))
    assert idx["id"] == "dafeiyu"
    assert idx["name"] == "dafeiyu"

    # 注册表里旧 id / 旧 name 也归一到 dafeiyu
    packs = pd.parse_registry({"schema": 1, "packs": [{
        "id": "shenshen", "name": "shenshen", "variant": "base", "version": "2.0.0",
        "canvas": [640, 360], "pipeline": "white-v6", "format": "lossless-frame-v1",
        "app_min": "4.4.0", "parts": [{
            "name": "full", "file": "dafeiyu-2.0.0-640x360.zip",
            "bytes": 10, "sha256": "b" * 64, "clips": 1,
            "urls": ["https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/assets-v1/dafeiyu-2.0.0-640x360.zip"],
        }],
    }]})
    assert packs[0].id == "dafeiyu"
    assert packs[0].name == "dafeiyu"

    # 未迁移的旧索引（id=shenshen）在已装列表里也按 dafeiyu 显示
    legacy_dir = tmp_path / "chars2" / "dafeiyu" / "2.0.0-base-640x360"
    legacy_dir.mkdir(parents=True)
    (legacy_dir / "character.json").write_text(json.dumps({
        "schema": 1, "id": "shenshen", "name": "shenshen", "canvas": [640, 360],
        "fps": 24.0, "pipeline": "white-v6", "format": "lossless-frame-v1",
        "parts": ["core"], "clips": [],
    }), encoding="utf-8")
    (legacy_dir / "install-receipt.json").write_text(json.dumps({
        "archive": "dafeiyu-2.0.0-640x360.zip",
        "archive_sha256": "c" * 64,
    }), encoding="utf-8")
    rows = installed_packs(tmp_path / "chars2", current_character="dafeiyu")
    assert len(rows) == 1
    assert rows[0]["id"] == "dafeiyu"
    assert rows[0]["name"] == "dafeiyu"
    assert rows[0]["pack_name"] == "dafeiyu-2.0.0"


def test_legacy_dir_discovery_maps_to_dafeiyu(tmp_path, monkeypatch):
    chars = tmp_path / "characters"
    videos = chars / "shenshen" / "videos"
    videos.mkdir(parents=True)
    (videos / "待机呼吸休闲.webm").write_bytes(b"x")
    monkeypatch.setattr(catalog, "external_character_dirs", lambda: [chars])
    assert "dafeiyu" in catalog.list_available_characters()
    assert "shenshen" not in catalog.list_available_characters()
    assert catalog.resolve_character_video_dir("dafeiyu") == videos


def test_packs_index_uses_dafeiyu_id():
    root = Path(__file__).resolve().parents[1]
    doc = json.loads((root / "packs-index.json").read_text(encoding="utf-8"))
    ids = [p["id"] for p in doc["packs"]]
    assert "dafeiyu" in ids
    assert "shenshen" not in ids
    pack = next(p for p in doc["packs"] if p["id"] == "dafeiyu")
    assert pack["parts"][0]["file"] == "dafeiyu-2.0.0-640x360.zip"
