# -*- coding: utf-8 -*-
"""打包面：发布产物只带 core 闭包素材（events/random 由素材包按需安装）。

**为什么钉这道门**：`build_onedir.ps1` 对 `assets/characters` 是整树拷贝，CI 会在
构建前先删源码树的 `frameseq/{events,random}` 与 `videos/{events,random}`，但本地
构建此前没有这一步——4.4.60 首轮实测：构建机素材树完整时产物 onedir 2.0 GB、
portable zip 1.7 GB，只能人工把素材移走、打完再搬回来。4.4.60 起脚本在 PyInstaller
之后自动调用 `scripts/slim_bundle_assets.py` 从**产物**剔除这两类目录（源码树不动），
删完自检残留、仍在即中止构建。

本文件覆盖三层：
1. `slim_bundle_assets.py` 的真实行为（临时产物目录上的功能测试）；
2. `build_onedir.ps1` 真的在 PyInstaller 之后、压 zip 之前调用它，且 `-KeepExtraAssets`
   是唯一的跳过开关；
3. 文档（`docs/ONEDIR_PACKAGING.md`）与 CI 工作流口径一致。
"""

from __future__ import annotations

import importlib.util
import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO))

SCRIPT = REPO / "scripts" / "slim_bundle_assets.py"
PS1 = REPO / "scripts" / "build_onedir.ps1"
DOC = REPO / "docs" / "ONEDIR_PACKAGING.md"
WORKFLOW = REPO / ".github" / "workflows" / "build-windows.yml"


def _load_slim_module():
    """按文件路径加载构建脚本（``scripts/`` 不是包，import 不进来）。"""
    spec = importlib.util.spec_from_file_location("slim_bundle_assets", SCRIPT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules["slim_bundle_assets"] = module
    spec.loader.exec_module(module)
    return module


def _make_bundle(root: Path) -> Path:
    """造一个最小 onedir 产物：core idle + 四类 events/random 目录。"""
    assets = root / "_internal" / "assets" / "characters" / "shenshen"
    for parent, extra in (
        ("frameseq", "idle"),
        ("frameseq", "events"),
        ("frameseq", "random"),
        ("videos", "idle"),
        ("videos", "events"),
        ("videos", "random"),
    ):
        d = assets / parent / extra
        d.mkdir(parents=True)
        (d / "clip.bin").write_bytes(b"x" * 16)
    return root


def _make_junction_or_symlink(link: Path, target: Path) -> bool:
    """优先建符号链接；Windows 无权限时退到 junction（mklink /J 不要管理员）。"""
    try:
        os.symlink(target, link, target_is_directory=True)
        return True
    except (OSError, NotImplementedError):
        pass
    if os.name == "nt":
        proc = subprocess.run(
            ["cmd", "/c", "mklink", "/J", str(link), str(target)],
            capture_output=True,
        )
        return proc.returncode == 0
    return False


# ==================================================== 一、slim_bundle_assets 行为


def test_removes_events_and_random_from_bundle_only(tmp_path):
    mod = _load_slim_module()
    app = _make_bundle(tmp_path / "bundle")

    report = mod.slim_bundle_assets(app)

    assert report["remaining"] == []
    assert report["failed"] == []
    removed = {rel.replace("\\", "/") for rel, _files, _size in report["removed"]}
    assert removed == {
        "_internal/assets/characters/shenshen/frameseq/events",
        "_internal/assets/characters/shenshen/frameseq/random",
        "_internal/assets/characters/shenshen/videos/events",
        "_internal/assets/characters/shenshen/videos/random",
    }
    assert sum(files for _rel, files, _size in report["removed"]) == 4
    assert sum(size for _rel, _files, size in report["removed"]) == 64

    assets = app / "_internal" / "assets" / "characters" / "shenshen"
    for parent in ("frameseq", "videos"):
        assert (assets / parent / "idle" / "clip.bin").exists(), "core 闭包素材被误删"
        assert not (assets / parent / "events").exists()
        assert not (assets / parent / "random").exists()


def test_unrelated_events_dir_outside_standard_parents_is_untouched(tmp_path):
    mod = _load_slim_module()
    app = tmp_path / "bundle"
    stray = app / "_internal" / "assets" / "characters" / "shenshen" / "extra" / "events"
    stray.mkdir(parents=True)
    (stray / "x.bin").write_bytes(b"x")
    mod.slim_bundle_assets(app)
    assert (stray / "x.bin").exists(), "只该删 frameseq/videos 下的 events/random"


def test_second_run_is_idempotent(tmp_path):
    mod = _load_slim_module()
    app = _make_bundle(tmp_path / "bundle")
    mod.slim_bundle_assets(app)
    report = mod.slim_bundle_assets(app)
    assert report["removed"] == []
    assert report["remaining"] == []


def test_dry_run_deletes_nothing(tmp_path):
    mod = _load_slim_module()
    app = _make_bundle(tmp_path / "bundle")
    report = mod.slim_bundle_assets(app, dry_run=True)
    assert len(report["removed"]) == 4
    assert (app / "_internal" / "assets" / "characters" / "shenshen"
            / "frameseq" / "events").is_dir()


def test_link_like_extra_dir_is_not_followed(tmp_path):
    mod = _load_slim_module()
    app = tmp_path / "bundle"
    outside = tmp_path / "outside"
    outside.mkdir()
    (outside / "precious.bin").write_bytes(b"do-not-delete")
    link = app / "_internal" / "assets" / "characters" / "shenshen" / "frameseq" / "events"
    link.parent.mkdir(parents=True)
    if not _make_junction_or_symlink(link, outside):
        pytest.skip("cannot create symlink/junction on this platform")

    report = mod.slim_bundle_assets(app)

    assert report["skipped"], "链接目录必须被跳过并报告"
    assert (outside / "precious.bin").exists(), "链接目标被误删"
    assert link.exists(), "链接本身也不该被删"


def test_bundle_without_assets_root_is_a_noop(tmp_path):
    mod = _load_slim_module()
    report = mod.slim_bundle_assets(tmp_path / "empty-bundle")
    assert report["assets_root"] is None
    assert report["removed"] == []
    assert mod.main(["--app-dir", str(tmp_path / "empty-bundle")]) == 0


def test_cli_removes_and_reports(tmp_path):
    app = _make_bundle(tmp_path / "bundle")
    proc = subprocess.run(
        [sys.executable, str(SCRIPT), "--app-dir", str(app)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
    )
    assert proc.returncode == 0, proc.stderr
    assert "removed 4 extra-asset dir(s)" in proc.stdout
    assert not (app / "_internal" / "assets" / "characters" / "shenshen"
                / "videos" / "random").exists()


# ==================================================== 二、构建脚本接线


def test_build_script_calls_slim_bundle_assets_after_pyinstaller_before_zip():
    text = PS1.read_text(encoding="utf-8")
    assert "[switch]$KeepExtraAssets" in text, "缺少保留全量素材的调试开关"
    assert "if (-not $KeepExtraAssets) {" in text, "裁剪必须默认执行，仅调试开关可跳过"

    anchor_build = text.index("python -m PyInstaller")
    call = "python scripts\\slim_bundle_assets.py --app-dir $appDir"
    anchor_call = text.index(call)
    anchor_zip = text.index("Compress-Archive")
    assert anchor_build < anchor_call < anchor_zip, (
        "素材裁剪必须在 PyInstaller 之后、压 zip 之前执行"
    )
    assert "if ($LASTEXITCODE -ne 0) { throw \"Bundle asset slimming failed" in text, (
        "裁剪失败（含 events/random 残留）必须中止构建，不能静默出包"
    )


def test_build_script_never_mutates_source_assets_for_slimming():
    """裁剪只删产物；源码素材树不应再被搬走/恢复（那是 4.4.60 之前的人工流程）。"""
    text = PS1.read_text(encoding="utf-8")
    for forbidden in ("_assets_hold", "Remove-Item assets\\characters", "Move-Item assets\\characters"):
        assert forbidden not in text


# ==================================================== 三、文档与 CI 口径


def test_docs_and_ci_describe_the_same_core_closure_rule():
    doc = DOC.read_text(encoding="utf-8")
    assert "slim_bundle_assets.py" in doc
    assert "core 闭包" in doc
    assert "-KeepExtraAssets" in doc
    assert "333.7 MB" in doc and "621 MB" in doc, "4.4.60 实测体积口径要留在文档里"

    workflow = WORKFLOW.read_text(encoding="utf-8")
    assert "Slim bundled assets to core closure" in workflow
    for rel in (
        "assets/characters/shenshen/frameseq/events",
        "assets/characters/shenshen/frameseq/random",
        "assets/characters/shenshen/videos/events",
        "assets/characters/shenshen/videos/random",
    ):
        assert rel in workflow, f"CI 源码树裁剪规则缺了 {rel}"
