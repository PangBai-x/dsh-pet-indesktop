# -*- coding: utf-8 -*-
"""旧角色 id 数据迁移：``shenshen`` → ``dafeiyu``（4.4.79）。

**为什么需要**：4.4.79 起默认角色 id 从 ``shenshen`` 改成 ``dafeiyu``（内置素材
口径 ``dafeiyu-1.0.0``）。老用户盘上还留着旧 id 命名的数据：

- 用户角色目录 ``characters/shenshen/``（含已装素材包 ``character.json`` 里的旧 id）；
- 会话缓存 ``sessions*/shenshen/*.json``（文件里的 ``character_id`` 也是旧 id）。

启动时（主进程与独立设置进程）各跑一次，幂等：已经是新 id 的数据不会被碰；
冲突时**保留新目录里已有的内容**，旧目录里冲突的那份不删、只记日志，不静默丢数据。
配置里的 ``character`` / ``character_aliases`` / ``character_profiles`` 由
``pet/config.py`` 的读入归一负责（内存即新 id，下次保存自然写回新 id）。
"""
from __future__ import annotations

import json
import logging
import os
from pathlib import Path

from . import catalog

logger = logging.getLogger(__name__)

LEGACY_ID = "shenshen"
CURRENT_ID = "dafeiyu"


def _atomic_write_json(path: Path, doc: dict) -> None:
    tmp = path.with_name(path.name + ".tmp")
    tmp.write_text(json.dumps(doc, ensure_ascii=False, indent=2), encoding="utf-8")
    os.replace(tmp, path)


def _normalize_pack_doc(path: Path) -> bool:
    """把 ``character.json`` / ``manifest.json`` 里的旧 id/name 改成新 id。"""
    try:
        doc = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return False
    if not isinstance(doc, dict):
        return False
    changed = False
    raw_id = doc.get("id")
    if isinstance(raw_id, str):
        new_id = catalog.canonical_character_id(raw_id)
        if new_id != raw_id:
            doc["id"] = new_id
            changed = True
            if isinstance(doc.get("name"), str) and doc["name"].strip() == raw_id.strip():
                doc["name"] = new_id
                changed = True
    raw_name = doc.get("name")
    if isinstance(raw_name, str):
        new_name = catalog.canonical_character_id(raw_name)
        if new_name != raw_name:
            doc["name"] = new_name
            changed = True
    if changed:
        try:
            _atomic_write_json(path, doc)
        except OSError:
            logger.warning("迁移角色索引失败（保留旧内容）: %s", path, exc_info=True)
            return False
    return changed


def _merge_dir(src: Path, dst: Path, *, warnings: list[str]) -> bool:
    """把 ``src`` 目录里的条目并进 ``dst``（``dst`` 已存在时用）。

    - 目标不存在 → 移动；目标已存在 → 保留目标、旧条目留在原处并记警告（不丢数据）。
    - 返回 ``src`` 是否被清空删除。
    """
    moved = False
    try:
        children = list(src.iterdir())
    except OSError:
        return False
    for child in children:
        target = dst / child.name
        if target.exists():
            warnings.append(f"冲突保留新内容，旧条目未动: {child} -> {target}")
            continue
        try:
            os.replace(child, target)
            moved = True
        except OSError:
            warnings.append(f"移动失败（旧条目未动）: {child} -> {target}")
    if moved:
        try:
            src.rmdir()
            return True
        except OSError:
            pass
    return False


def migrate_character_roots(roots=None) -> dict:
    """迁移各角色根下的 ``shenshen/`` → ``dafeiyu/`` 并归一已装包的索引。

    ``roots`` 缺省 = ``catalog.external_character_dirs()``（含用户数据目录、exe 旁、
    旧目录兜底）；测试可传显式列表。
    """
    if roots is None:
        roots = [*catalog.external_character_dirs(), catalog.user_characters_dir()]
    seen: set[str] = set()
    renamed: list[str] = []
    updated: list[str] = []
    warnings: list[str] = []
    for root in roots:
        root = Path(root)
        key = str(root)
        if key in seen:
            continue
        seen.add(key)
        if not root.is_dir():
            continue
        old = root / LEGACY_ID
        new = root / CURRENT_ID
        if old.is_dir():
            if not new.exists():
                try:
                    os.replace(old, new)
                    renamed.append(str(new))
                except OSError:
                    warnings.append(f"重命名角色目录失败: {old} -> {new}")
            else:
                if _merge_dir(old, new, warnings=warnings):
                    renamed.append(str(new))
        if not new.is_dir():
            continue
        # 归一已装角色包索引（<id>/<version>-<variant>-<WxH>/character.json 等）
        candidates = [new / "manifest.json", *new.glob("*/character.json"),
                      *new.glob("*/manifest.json")]
        for path in candidates:
            if path.is_file() and _normalize_pack_doc(path):
                updated.append(str(path))
    return {"characters_renamed": renamed, "packs_updated": updated,
            "warnings": warnings}


def migrate_sessions(config_dir) -> dict:
    """迁移会话缓存：``sessions*/shenshen/`` → ``sessions*/dafeiyu/`` 并改文件内角色 id。"""
    config_dir = Path(config_dir)
    renamed: list[str] = []
    updated: list[str] = []
    warnings: list[str] = []
    if not config_dir.is_dir():
        return {"sessions_renamed": renamed, "sessions_updated": updated,
                "warnings": warnings}
    for sessions_dir in sorted(config_dir.glob("sessions*")):
        if not sessions_dir.is_dir():
            continue
        old = sessions_dir / LEGACY_ID
        new = sessions_dir / CURRENT_ID
        if old.is_dir():
            if not new.exists():
                try:
                    os.replace(old, new)
                    renamed.append(str(new))
                except OSError:
                    warnings.append(f"重命名会话目录失败: {old} -> {new}")
            else:
                if _merge_dir(old, new, warnings=warnings):
                    renamed.append(str(new))
        if not new.is_dir():
            continue
        for path in sorted(new.glob("*.json")):
            if path.name == "memory.json":
                continue
            try:
                doc = json.loads(path.read_text(encoding="utf-8"))
            except (OSError, ValueError):
                continue
            if not isinstance(doc, dict):
                continue
            cid = doc.get("character_id")
            if isinstance(cid, str) and catalog.canonical_character_id(cid) != cid:
                doc["character_id"] = catalog.canonical_character_id(cid)
                try:
                    _atomic_write_json(path, doc)
                    updated.append(str(path))
                except OSError:
                    warnings.append(f"写回会话角色 id 失败: {path}")
    return {"sessions_renamed": renamed, "sessions_updated": updated,
            "warnings": warnings}


def migrate_legacy_character_data(config_dir=None, *, roots=None) -> dict:
    """一次性跑完角色目录与会话迁移（幂等）；返回合并后的摘要。"""
    result = migrate_character_roots(roots)
    if config_dir is not None:
        result.update(migrate_sessions(config_dir))
    for warning in result.get("warnings", []):
        logger.warning("角色 id 迁移：%s", warning)
    return result
