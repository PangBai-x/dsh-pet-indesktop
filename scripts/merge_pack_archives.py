# -*- coding: utf-8 -*-
"""把同一版本的分件 zip 合并成**一个整包**（core + extra1..extraN → 一个 zip）。

**为什么合并**：分件是为慢网设计的（每块 ~256MB，断点续传）。网好的人面对 7 个
包要点 7 次，「哪块装过」的状态对用户也没有意义。合并包**保留每段 clip 的原始
``part`` 归属**（core/extra1…），这一点不是随手选的：

* 激活闸门按 ``part == "core"`` 找交互闭包（``character_pack.core_gaps``），
  core 段必须还是 ``core``；
* 已经装过旧分件的目录可以**原地重装合并包**——同名 clip 的 part 与
  ``content_sha`` 都没变，``_check_release_identity`` 判为幂等重装。若把
  extra1..6 一律压成 ``extra``，老用户重装会被「分件归属冲突」拒掉。

产物布局与 ``build_character_pack.py`` 一致：``part.json`` + ``manifest.json``
+ 行为 sidecar（取自 core）+ ``anim/<category>/<clip>/f_*.webp``，压缩方式沿用
``ZIP_STORED``（解包体积 ≈ 包体积，下载页的磁盘预检就是按这个口径）。

用法::

    py -3.11 scripts/merge_pack_archives.py 桌面上那七个.zip --out dist-packs
    py -3.11 scripts/merge_pack_archives.py dist-packs/*.zip --out dist-packs \\
        --url-base https://github.com/PangBai-x/dsh-pet-indesktop/releases/download/assets-v1
"""
from __future__ import annotations

import argparse
import hashlib
import json
import sys
import urllib.parse
import zipfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from pet import character_pack as cp  # noqa: E402
from pet import frameseq_provision as fp  # noqa: E402
from pet import pack_download as pd  # noqa: E402

#: 合并包的 ``part`` 名。沿用 ``<id>-<ver>-<variant>-<WxH>.<part>.zip`` 的既有
#: 文件名文法（``_parse_part_filename`` / 发布页命名约定都认这套），所以选一个
#: 分件名而不是去掉那一段。
FULL_PART = "full"

#: 分件顶层只允许这些文件（其余都是 anim/ 下的帧与 meta）
_SIDECARS = ("manifest.json", "text_clips.json", "move_strides.json")

#: 身份字段：七个分件必须逐字段一致，否则根本不是同一发行
_IDENT_KEYS = ("schema", "id", "name", "canvas", "fps", "pipeline", "format")


class MergeError(RuntimeError):
    """分件之间对不上（不是同一版本 / 重名 / 缺件）。"""


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            chunk = fh.read(1 << 20)
            if not chunk:
                break
            digest.update(chunk)
    return digest.hexdigest()


def _read_part(path: Path) -> tuple[dict, dict]:
    """读一个分件：返回 ``(part.json, {顶层 sidecar 名: 字节})``。"""
    with zipfile.ZipFile(path) as zf:
        try:
            doc = json.loads(zf.read("part.json"))
        except KeyError as exc:
            raise MergeError(f"{path.name} 缺少 part.json") from exc
        except ValueError as exc:
            raise MergeError(f"{path.name} 的 part.json 不是合法 JSON: {exc}") from exc
        sidecars = {name: zf.read(name) for name in _SIDECARS if name in zf.namelist()}
    return doc, sidecars


def _part_json_stamp(path: Path) -> tuple:
    """源分件里 ``part.json`` 条目的时间戳（合并包的顶层清单沿用它）。"""
    with zipfile.ZipFile(path) as zf:
        for info in zf.infolist():
            if info.filename == "part.json":
                return info.date_time
    return (1980, 1, 1, 0, 0, 0)


def merge_parts(paths, out_dir, *, name: str | None = None,
                part_name: str = FULL_PART) -> dict:
    """把 ``paths`` 里的分件合并成一个 zip，返回注册表用的 part 描述。

    校验顺序（任一不过即抛 :class:`MergeError`，**不写半个产物**）：

    1. 身份字段逐字段一致（同 id/canvas/fps/pipeline/format）；
    2. clip 名字与目录全局唯一（合并后同一目录被两段占用 = 装不上）；
    3. zip 条目名全局唯一（大小写折叠后，Windows 上 ``A`` 与 ``a`` 是同一目录）。
    """
    paths = [Path(p) for p in paths]
    if not paths:
        raise MergeError("没有给分件")
    docs: list[dict] = []
    sidecar_bytes: dict[str, bytes] = {}
    for path in paths:
        doc, sidecars = _read_part(path)
        docs.append(doc)
        for key, data in sidecars.items():
            # manifest 各分件必须一致；行为 sidecar 只有 core 带（后到的同内容不算错）
            if key in sidecar_bytes and sidecar_bytes[key] != data:
                raise MergeError(f"{path.name} 的 {key} 与前面的分件不一致")
            sidecar_bytes.setdefault(key, data)

    first = docs[0]
    for path, doc in zip(paths, docs):
        diff = {k: (first.get(k), doc.get(k)) for k in _IDENT_KEYS
                if first.get(k) != doc.get(k)}
        if diff:
            raise MergeError(f"{path.name} 与 {paths[0].name} 不是同一发行: {diff}")

    clips: list[dict] = []
    seen_names: set[str] = set()
    seen_dirs: set[str] = set()
    for path, doc in zip(paths, docs):
        for clip in doc.get("clips") or []:
            cname = str(clip.get("name"))
            cdir = str(clip.get("dir"))
            if cname in seen_names:
                raise MergeError(f"clip 名字重复: {cname}（{path.name}）")
            if cdir.lower() in seen_dirs:
                raise MergeError(f"clip 目录重复: {cdir}（{path.name}）")
            seen_names.add(cname)
            seen_dirs.add(cdir.lower())
            clips.append(clip)
    if not clips:
        raise MergeError("分件里一段 clip 都没有")

    parts = sorted({str(c.get("part", "core")) for c in clips})
    merged = {
        "schema": first["schema"],
        "id": first["id"],
        "name": first["name"],
        "canvas": list(first["canvas"]),
        "fps": first["fps"],
        "pipeline": first["pipeline"],
        "format": first["format"],
        # **version/variant 写进包内**（R23 / 2026-12-16 追加）：改前这两个值只
        # 存在于文件名里，``registry_entry`` 从文件名反推。用户把包改名成
        # 「鲸鱼娘女仆标清2.0.zip」后反推得到 0.0.0——清单写错版本、安装目录也
        # 变成 0.0.0-base-640x360（与已装的那套并存，白占一份磁盘）。
        "version": _version_of(paths[0]),
        "variant": _variant_of(paths[0]),
        "parts": parts,
        "clips": sorted(clips, key=lambda c: str(c.get("name"))),
    }

    out_dir = Path(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    if name is None:
        stem = f"{merged['id']}-{_version_of(paths[0])}-{_variant_of(paths[0])}"
        w, h = merged["canvas"]
        name = f"{stem}-{w}x{h}.{part_name}.zip"
    target = out_dir / name
    tmp = target.with_name(target.name + ".tmp")

    # 条目按**原始大小写**记账、按折叠后的名字查重：Windows 上 A 与 a 是同一目录，
    # 两个分件各带一份就会在解包时互相覆盖（合并包必须比解包后的结果更严）。
    # 时间戳沿用源分件——否则同一批分件隔几秒合并两次 sha256 就变（发布页写的
    # 摘要和用户下到的包对不上，校验必然失败）。
    entries: dict[str, tuple[str, bytes, tuple]] = {}
    for path in paths:
        with zipfile.ZipFile(path) as zf:
            for info in zf.infolist():
                key = info.filename
                if key == "part.json" or key.rstrip("/") in _SIDECARS:
                    continue          # 顶层清单最后统一写
                folded = key.lower()
                if folded in entries:
                    raise MergeError(f"zip 条目重复（大小写折叠后）: {key}（{path.name}）")
                entries[folded] = (key, zf.read(key), info.date_time)

    # 顶层清单的时间戳也取源分件 part.json 的，不取"现在"
    stamp = _part_json_stamp(paths[0])

    def _info(name: str) -> zipfile.ZipInfo:
        info = zipfile.ZipInfo(name, date_time=stamp)
        info.compress_type = zipfile.ZIP_STORED
        return info

    with zipfile.ZipFile(tmp, "w", compression=zipfile.ZIP_STORED) as out:
        out.writestr(_info("part.json"),
                     json.dumps(merged, ensure_ascii=False, indent=1))
        for key in _SIDECARS:
            if key in sidecar_bytes:
                out.writestr(_info(key), sidecar_bytes[key])
        for name, data, stamp_i in entries.values():
            info = zipfile.ZipInfo(name, date_time=stamp_i)
            info.compress_type = zipfile.ZIP_STORED
            out.writestr(info, data)
    tmp.replace(target)

    size = target.stat().st_size
    return {"name": part_name, "bytes": size,
            # ZIP_STORED：解包体积 ≈ 包体积（磁盘预检的口径）
            "unpacked_bytes": size,
            "sha256": _sha256_file(target), "urls": [], "archive": target.name}


def _version_of(path: Path) -> str:
    """从 ``<id>-<version>-<variant>-<WxH>.<part>.zip`` 里取 version。"""
    parsed = _split_stem(path)
    return parsed[1] if parsed else "0.0.0"


def _variant_of(path: Path) -> str:
    parsed = _split_stem(path)
    return parsed[2] if parsed else "base"


def _part_of(path: Path) -> str:
    """压缩包名最后那一段（``…640x360.full.zip`` → ``full``）。

    文件名不是发布命名约定（例如改了中文名「鲸鱼娘女仆标清2.0.0.zip」）时，
    最后一个点后面是版本号的一段（``0``）——认不出就按整包 ``full``。
    """
    if _split_stem(path) is None:
        return FULL_PART
    stem = path.name
    for suffix in (".zip", ".part"):
        if stem.endswith(suffix):
            stem = stem[: -len(suffix)]
    _head, _, part = stem.rpartition(".")
    return part or FULL_PART


def _split_stem(path: Path):
    """``<id>-<version>-<variant>-<WxH>.<part>.zip`` → ``(id, version, variant, WxH)``。

    **不能直接 ``split(".")``**：版本号本身就是 ``2.0.0``，点号在里面。分件名是
    最后一个点之后那一段，所以从右边切一次就够了。
    """
    stem = path.name
    for suffix in (".zip", ".part"):
        if stem.endswith(suffix):
            stem = stem[: -len(suffix)]
    head, _, _part = stem.rpartition(".")
    if not head:
        return None
    fields = head.rsplit("-", 3)
    if len(fields) != 4:
        return None
    return fields[0], fields[1], fields[2], fields[3]


def verify_install(archive: Path, *, expect_clips: int | None = None) -> dict:
    """把合并包**真装进临时目录**并过发布门（与 build_character_pack 同一套闸）。

    装得上不算完：core 闭包 + 运行时采纳闸门（admissible）都得过——只装得上
    却播不了的包，用户装完只会看到「用不了」。
    """
    import tempfile
    with tempfile.TemporaryDirectory() as tmp:
        target = Path(tmp) / "char"
        info = pd.install_part(archive, target)
        if expect_clips is not None and info["clips"] != expect_clips:
            raise MergeError(f"合并包装了 {info['clips']} 段，期望 {expect_clips} 段")
        index = cp.load_index(target)
        if index is None:
            raise MergeError("装完没有索引")
        gaps = cp.core_gaps(target, index)
        if gaps:
            raise MergeError(f"core 闭包不过（激活闸门会拒）: {gaps[:5]}")
        bad = []
        for entry in index.clips:
            clip_dir = target / entry.dir
            meta = fp.read_meta(clip_dir)
            names = sorted(p.name for p in clip_dir.glob("f_*.webp"))
            ok, why = cp.admissible(entry, meta, names, encoder=fp.ENCODER_DESC,
                                    fps=float(index.fps), canvas=index.canvas)
            if not ok:
                bad.append(f"{entry.name}: {why}")
        if bad:
            raise MergeError("运行时采纳闸门不过: " + "; ".join(bad[:5]))
        return info


def registry_entry(archive: Path, *, app_min: str = "4.4.0",
                   urls=()) -> dict:
    """一个合并包的注册表条目（``packs-index.json`` 里 ``packs[]`` 的一项）。

    ``parts[0]`` 上带 ``file`` 与 ``clips``：下载页把 **file** 当素材包名显示
    （用户口径「名字直接显示拉取到的压缩包的名字」），clips 用来在卡片上写
    「N 段动作」。两者都是可选字段，老客户端读不懂也不会因此失效。

    **id/version/variant 优先取包内 ``part.json``**（R23 / 2026-12-16 追加）：
    文件名是给用户看的显示名，改成中文后反推版本会得到 0.0.0。只有老包
    （part.json 里没写）才退回按文件名解析。
    """
    archive = Path(archive)
    with zipfile.ZipFile(archive) as zf:
        doc = json.loads(zf.read("part.json"))
    version = str(doc.get("version") or "").strip() or _version_of(archive)
    variant = str(doc.get("variant") or "").strip() or _variant_of(archive)
    return {
        "id": doc["id"],
        "name": doc["name"],
        "variant": variant,
        "version": version,
        "canvas": doc["canvas"],
        "pipeline": doc["pipeline"],
        "format": doc["format"],
        "app_min": app_min,
        "parts": [{
            "name": _part_of(archive),
            "file": archive.name,
            "bytes": archive.stat().st_size,
            # ZIP_STORED：解包体积 ≈ 包体积（磁盘预检的口径）
            "unpacked_bytes": archive.stat().st_size,
            "sha256": _sha256_file(archive),
            "clips": len(doc.get("clips") or []),
            "urls": list(urls),
        }],
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="把分件 zip 合并成一个整包")
    ap.add_argument("parts", nargs="+", help="同一版本的分件 zip（core + extra1..N）")
    ap.add_argument("--out", default="dist-packs", help="输出目录（默认 dist-packs/）")
    ap.add_argument("--name", default=None,
                    help="合并包文件名（默认 <id>-<ver>-<variant>-<WxH>.full.zip）")
    ap.add_argument("--url-base", default="",
                    help="下载地址前缀；留空则输出占位（urls 为空）")
    ap.add_argument("--index", default="packs-index.json",
                    help="要并入的总清单（相对仓库根；默认 packs-index.json）")
    ap.add_argument("--no-index", action="store_true", help="只出包，不动总清单")
    ap.add_argument("--skip-verify", action="store_true",
                    help="跳过发布门（真装进临时目录 + core 闭包 + 采纳闸门）")
    args = ap.parse_args()

    info = merge_parts(args.parts, args.out, name=args.name)
    archive = Path(args.out) / info["archive"]
    print(f"合并包: {archive}")
    print(f"  {info['bytes'] / 1048576:.1f} MB  sha256={info['sha256'][:16]}…")
    if args.url_base:
        # 文件名可能含中文/空格（用户口径：改成什么名就显示什么名），进 URL 前
        # 必须百分号编码——原始字符在 HTTP 请求行里是非法的，Release 也会 404。
        direct = (f"{args.url_base.rstrip('/')}/"
                  f"{urllib.parse.quote(archive.name)}")
        # 与 build_character_pack 同一顺序：直连优先、镜像兜底
        info["urls"] = [direct,
                        f"https://mirror.ghproxy.com/{direct}",
                        f"https://gh-proxy.com/{direct}"]

    if not args.skip_verify:
        got = verify_install(archive)
        print(f"发布门：真实安装 {got['clips']} 段 + core 闭包 + 运行时采纳闸门 全部通过")

    if not info["urls"]:
        print("\n提示：没给 --url-base，清单里不会有下载地址（上传到 Release 后重跑）")

    if args.no_index:
        print(json.dumps(info, ensure_ascii=False, indent=1))
        return 0

    index_path = REPO_ROOT / args.index
    doc = json.loads(index_path.read_text(encoding="utf-8"))
    entry = registry_entry(archive, urls=info["urls"])
    key = (entry["id"], entry["variant"], entry["version"],
           entry["canvas"][0], entry["canvas"][1])
    kept = [p for p in doc.get("packs", [])
            if (p.get("id"), p.get("variant", "base"), p.get("version"),
                *p.get("canvas", [0, 0])) != key]
    doc["packs"] = kept + [entry]
    index_path.write_text(json.dumps(doc, ensure_ascii=False, indent=1),
                          encoding="utf-8")
    print(f"清单已更新: {index_path}（{len(doc['packs'])} 个包）")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
