# -*- coding: utf-8 -*-
"""``scripts/merge_pack_archives.py``（分件合并成整包）的回归测试。

合并包必须**原样保留每段 clip 的 part 归属**（core 还是 core、extra3 还是
extra3）：激活闸门按 ``part == "core"`` 找交互闭包，而已装过旧分件的目录要能
原地重装合并包（同名 clip 的 part/content_sha 都没变 = 幂等重装）。
"""
from __future__ import annotations

import json
import zipfile
from pathlib import Path

import pytest

from scripts import merge_pack_archives as mp


def _real_webp(path: Path, marker: int, *, size=(32, 24)) -> None:
    """写一张真可解码的 webp（安装校验会真的解码抽查）。"""
    from PySide6.QtGui import QImage
    img = QImage(size[0], size[1], QImage.Format.Format_ARGB32)
    img.fill(0xFF000000 | ((marker * 37 % 256) << 8) | (marker % 256 + 1))
    assert img.save(str(path), "webp", 100)


def _write_part(tmp_path: Path, part: str, clips, *, size=(32, 24),
                sidecars: dict | None = None, ident: dict | None = None) -> Path:
    """造一个分件 zip：真 webp 帧 + 与打包脚本同口径的 meta/part.json。"""
    from pet import frameseq_provision as fp
    from pet import pack_download as pd

    ident = ident or {}
    src = tmp_path / f"src-{part}"
    entries = []
    for name, category, frames, marker in clips:
        d = src / "anim" / category / name
        d.mkdir(parents=True)
        for i in range(1, frames + 1):
            _real_webp(d / f"f_{i:04d}.webp", marker * 16 + i, size=size)
        digest = pd.frame_digest(d)
        (d / "meta.json").write_text(json.dumps({
            "fps": 24.0, "frames": frames, "encoder": fp.ENCODER_DESC,
            "canvas": list(size), "content_sha": digest}), encoding="utf-8")
        entries.append({
            "name": name, "category": category, "dir": f"anim/{category}/{name}",
            "frames": frames, "key_every": 12, "part": part, "content_sha": digest,
            "bytes": sum(p.stat().st_size for p in d.iterdir())})
    zpath = tmp_path / f"shenshen-2.0.0-base-32x24.{part}.zip"
    doc = {
        "schema": 1, "id": "shenshen", "name": "深深", "canvas": list(size),
        "fps": 24.0, "pipeline": fp.UNBLEND_MARK,
        "format": "lossless-frame-v1", "version": "2.0.0", "variant": "base",
        "parts": [part], "clips": entries,
    }
    doc.update(ident)
    with zipfile.ZipFile(zpath, "w", compression=zipfile.ZIP_STORED) as zf:
        zf.writestr("part.json", json.dumps(doc, ensure_ascii=False, indent=1))
        zf.writestr("manifest.json", json.dumps({"body_box": [1, 2, 3, 4]}))
        for key, text in (sidecars or {}).items():
            zf.writestr(key, text)
        for name, category, _frames, _marker in clips:
            d = src / "anim" / category / name
            for f in sorted(d.iterdir()):
                zf.write(f, f"anim/{category}/{name}/{f.name}")
    return zpath


def _core_clips():
    """core 必须覆盖激活闸门要求的全部交互类，否则合并包激活不了。"""
    return [("待机", "idle", 2, 1), ("走路", "move", 2, 2), ("转身", "turn", 2, 3),
            ("点击", "click", 2, 4), ("拖拽", "drag", 2, 5)]


def test_merge_keeps_original_part_labels(tmp_path):
    """合并后每段 clip 的 part 归属不变（core 仍 core，extra3 仍 extra3）。"""
    core = _write_part(tmp_path, "core", _core_clips())
    extra = _write_part(tmp_path, "extra3", [("拍手", "random", 2, 9)])

    info = mp.merge_parts([core, extra], tmp_path / "out")

    archive = tmp_path / "out" / info["archive"]
    with zipfile.ZipFile(archive) as zf:
        doc = json.loads(zf.read("part.json"))
    by_name = {c["name"]: c["part"] for c in doc["clips"]}
    assert by_name["待机"] == "core"
    assert by_name["拍手"] == "extra3", "extra3 不许被压成 extra"
    assert doc["parts"] == ["core", "extra3"], "parts 列表必须列出真实归属"


def test_merge_archive_installs_and_activates(tmp_path):
    """合并包必须能真装上，且过 core 闭包（否则用户装完激活不了）。"""
    core = _write_part(tmp_path, "core", _core_clips())
    extra = _write_part(tmp_path, "extra1", [("拍手", "random", 2, 9)])
    info = mp.merge_parts([core, extra], tmp_path / "out")

    got = mp.verify_install(tmp_path / "out" / info["archive"], expect_clips=6)
    assert got["clips"] == 6


def test_merge_rejects_mismatched_identity(tmp_path):
    """不同 canvas/fps 的分件不是同一发行，必须拒（否则装出来索引自相矛盾）。"""
    core = _write_part(tmp_path, "core", _core_clips())
    other = _write_part(tmp_path, "extra1", [("拍手", "random", 2, 9)],
                        size=(64, 48))
    with pytest.raises(mp.MergeError, match="不是同一发行"):
        mp.merge_parts([core, other], tmp_path / "out")


def test_merge_rejects_duplicate_clip_name(tmp_path):
    """同名 clip 出现在两个分件里 → 合并后装不上，必须提前拒。"""
    core = _write_part(tmp_path, "core", _core_clips())
    dup = _write_part(tmp_path, "extra1", [("待机", "random", 2, 9)])
    with pytest.raises(mp.MergeError, match="clip 名字重复"):
        mp.merge_parts([core, dup], tmp_path / "out")


def test_merge_rejects_duplicate_dir_case_folded(tmp_path):
    """目录大小写折叠后相同（Windows 上就是同一目录）必须拒。"""
    core = _write_part(tmp_path, "core", _core_clips())
    other = _write_part(tmp_path, "extra1", [("拍手", "random", 2, 9)])
    # 把 extra 的目录改成 core 某段的另一种大小写写法
    with zipfile.ZipFile(other) as zf:
        raw = {i.filename: zf.read(i.filename) for i in zf.infolist()}
    patched = tmp_path / "patched.zip"
    with zipfile.ZipFile(patched, "w", compression=zipfile.ZIP_STORED) as zf:
        for name, data in raw.items():
            if name == "part.json":
                doc = json.loads(data)
                doc["clips"][0]["dir"] = "anim/IDLE/待机"
                data = json.dumps(doc, ensure_ascii=False).encode("utf-8")
            zf.writestr(name.replace("anim/random/拍手", "anim/IDLE/待机"), data)
    with pytest.raises(mp.MergeError, match="clip 目录重复"):
        mp.merge_parts([core, patched], tmp_path / "out")


def test_merge_rejects_missing_part_json(tmp_path):
    bad = tmp_path / "shenshen-2.0.0-base-32x24.core.zip"
    with zipfile.ZipFile(bad, "w") as zf:
        zf.writestr("manifest.json", "{}")
    with pytest.raises(mp.MergeError, match="缺少 part.json"):
        mp.merge_parts([bad], tmp_path / "out")


def test_merge_is_reproducible(tmp_path):
    """同一批分件合并两次，字节完全一致（可复现发布，便于核对 sha256）。"""
    core = _write_part(tmp_path, "core", _core_clips())
    extra = _write_part(tmp_path, "extra1", [("拍手", "random", 2, 9)])
    a = mp.merge_parts([core, extra], tmp_path / "out-a")
    b = mp.merge_parts([core, extra], tmp_path / "out-b")
    assert a["sha256"] == b["sha256"]


def test_merge_does_not_embed_the_merge_time(tmp_path):
    """合并包**不许**写入"合并时刻"：zip 条目时间戳沿用源分件的。

    实测抓到过：``zipfile.writestr`` 默认用当前时间，同一批分件隔几秒合并两次
    sha256 就变了——发布页写的摘要和用户下到的包对不上，校验必然失败。
    """
    core = _write_part(tmp_path, "core", _core_clips())
    # 把源分件的时间戳改成很久以前：合并包若用"当前时间"就会与它对不上
    stamped = tmp_path / "stamped.zip"
    with zipfile.ZipFile(core) as zf:
        items = [(i.filename, zf.read(i.filename)) for i in zf.infolist()]
    with zipfile.ZipFile(stamped, "w", compression=zipfile.ZIP_STORED) as zf:
        for name, data in items:
            info = zipfile.ZipInfo(name, date_time=(2001, 2, 3, 4, 5, 6))
            info.compress_type = zipfile.ZIP_STORED
            zf.writestr(info, data)

    info = mp.merge_parts([stamped], tmp_path / "out")
    with zipfile.ZipFile(tmp_path / "out" / info["archive"]) as zf:
        stamps = {i.date_time for i in zf.infolist()}
    assert stamps == {(2001, 2, 3, 4, 5, 6)}, f"合并包混进了合并时刻: {stamps}"



def test_merge_archive_name_follows_publish_convention(tmp_path):
    """产物名必须过 ``_parse_part_filename``（发布页/本地安装都认这套文法）。"""
    from pet.character_packs_page import _parse_part_filename

    core = _write_part(tmp_path, "core", _core_clips())
    info = mp.merge_parts([core], tmp_path / "out")
    assert _parse_part_filename(Path(info["archive"])) == \
        ("shenshen", "2.0.0-base-32x24")


def test_merged_registry_entry_carries_archive_name_and_clip_count(tmp_path):
    """注册表条目要带 ``file`` 与 ``clips``：下载页显示的就是这个压缩包名。"""
    core = _write_part(tmp_path, "core", _core_clips())
    extra = _write_part(tmp_path, "extra1", [("拍手", "random", 2, 9)])
    index = tmp_path / "packs-index.json"
    index.write_text('{"schema": 1, "packs": []}', encoding="utf-8")

    out = tmp_path / "out"
    mp.merge_parts([core, extra], out)
    entry = mp.registry_entry(out / "shenshen-2.0.0-base-32x24.full.zip")

    assert entry["parts"][0]["file"] == "shenshen-2.0.0-base-32x24.full.zip"
    assert entry["parts"][0]["clips"] == 6
    # 能被注册表解析器接受（清单就是它读的）
    from pet import pack_download as pd
    doc = {"schema": 1, "packs": [{**entry, "urls": None}]}
    doc["packs"][0]["parts"][0]["urls"] = ["https://cdn.jsdelivr.net/x"]
    part = pd.parse_registry(doc)[0].parts[0]
    assert part.archive_name() == "shenshen-2.0.0-base-32x24.full.zip"
    assert part.clips == 6



def test_merged_part_json_carries_version_and_variant(tmp_path):
    """合并包的 ``part.json`` 必须自带 version/variant：**改名之后仍能重建清单**。

    改前这两个值只存在于文件名里（``registry_entry`` 从文件名反推）。用户一旦
    把包改名成「鲸鱼娘女仆标清2.0.zip」，反推就得到 ``0.0.0``——清单会写错版本，
    安装目录也会变成 ``0.0.0-base-640x360``（与已装的那套并存，等于装了两份）。
    """
    core = _write_part(tmp_path, "core", _core_clips())
    info = mp.merge_parts([core], tmp_path / "out")
    with zipfile.ZipFile(tmp_path / "out" / info["archive"]) as zf:
        doc = json.loads(zf.read("part.json"))
    assert doc["version"] == "2.0.0"
    assert doc["variant"] == "base"


def test_registry_entry_survives_rename(tmp_path):
    """改名成中文后重建清单：id/version/variant 仍来自包内，``file`` 是新名字。"""
    core = _write_part(tmp_path, "core", _core_clips())
    info = mp.merge_parts([core], tmp_path / "out")
    renamed = tmp_path / "鲸鱼娘女仆标清2.0.zip"
    (tmp_path / "out" / info["archive"]).rename(renamed)

    entry = mp.registry_entry(renamed, urls=("https://cdn.jsdelivr.net/x",))
    assert entry["id"] == "shenshen"
    assert entry["version"] == "2.0.0", "版本不许从中文文件名反推成 0.0.0"
    assert entry["variant"] == "base"
    assert entry["parts"][0]["name"] == "full", "整包分件名不该被文件名里的 2.0.0 带成 '0'"
    assert entry["parts"][0]["file"] == "鲸鱼娘女仆标清2.0.zip"

    from pet import pack_download as pd
    part = pd.parse_registry({"schema": 1, "packs": [entry]})[0].parts[0]
    assert part.archive_name() == "鲸鱼娘女仆标清2.0.zip"


def test_merged_archive_reinstalls_over_old_parts(tmp_path):
    """已装过旧分件的目录能**原地重装**合并包（这就是保留 part 标签的理由）。

    老用户先装 core、再装 extra1，之后只想用合并包修一遍——合并包里的
    extra1 段若被压成 ``extra``，``_check_release_identity`` 会判「分件归属冲突」
    直接拒装，用户只能删目录重下 1.4GB。
    """
    from pet import pack_download as pd

    core = _write_part(tmp_path, "core", _core_clips())
    extra = _write_part(tmp_path, "extra1", [("拍手", "random", 2, 9)])
    info = mp.merge_parts([core, extra], tmp_path / "out")
    merged = tmp_path / "out" / info["archive"]

    target = tmp_path / "char"
    pd.install_part(core, target)             # 老路径：先装分件
    pd.install_part(extra, target)
    got = pd.install_part(merged, target)     # 再装合并包（幂等重装）
    assert got["clips"] == 6

