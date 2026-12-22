# -*- coding: utf-8 -*-
"""打包面：三端构建只把内置角色目录交给 PyInstaller（不整树拷贝 assets/characters）。

**为什么钉这道门**：4.4.72–4.77 Windows 包体比 4.4.65 骤增约 123 MB。根因不是依赖或
代码，而是打包机素材目录里的 xiaoke 工作树（自带 ``.gitignore: *``，从未入库）被
``--add-data assets/characters`` 整树拷贝进了包；Linux/macOS 由 CI 干净检出构建，
没有这个目录，包体几乎不变。``scripts/bundle_assets_manifest.py`` 以
``pet.catalog.CHARACTERS`` 为唯一来源逐条输出内置角色目录，三端构建脚本共用。
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO))

from pet import catalog  # noqa: E402

HELPER = REPO / "scripts" / "bundle_assets_manifest.py"
PS1 = REPO / "scripts" / "build_onedir.ps1"
LINUX = REPO / "scripts" / "build_linux.sh"
MACOS = REPO / "scripts" / "build_macos.sh"


def _run(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(HELPER), *args],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=60,
        cwd=str(REPO),
    )


def test_manifest_covers_exactly_builtin_characters_on_both_platforms():
    for platform, sep in (("windows", ";"), ("posix", ":")):
        proc = _run("--variant", "webm-chat", "--platform", platform)
        assert proc.returncode == 0, proc.stderr
        lines = proc.stdout.strip().splitlines()
        assert lines == [
            f"assets/characters/{cid}{sep}assets/characters/{cid}"
            for cid in catalog.CHARACTERS
        ]
        assert all("xiaoke" not in line for line in lines)


def test_gif_variant_points_at_characters_gif():
    # characters_gif 是 gif-chat 构建期派生产物，干净检出里没有，故清单预览不查目录
    proc = _run("--variant", "gif-chat", "--platform", "posix", "--allow-missing")
    assert proc.returncode == 0, proc.stderr
    lines = proc.stdout.strip().splitlines()
    assert lines
    assert all(line.startswith("assets/characters_gif/") for line in lines)


def test_manifest_rejects_unknown_variant():
    proc = _run("--variant", "unknown-variant", "--platform", "posix")
    assert proc.returncode != 0


def test_all_three_build_scripts_use_the_manifest_not_whole_tree():
    ps1 = PS1.read_text(encoding="utf-8")
    assert "bundle_assets_manifest.py" in ps1
    assert "assets/characters;assets/characters" not in ps1
    assert "foreach ($entry in $assetManifest)" not in ps1, "不得覆盖脚本入口变量 $entry"
    assert ps1.index("bundle_assets_manifest.py") < ps1.index("python -m PyInstaller")

    for script in (LINUX, MACOS):
        text = script.read_text(encoding="utf-8")
        assert "bundle_assets_manifest.py" in text
        assert '--add-data "$assets:$assets"' not in text
        assert "read -r entry" not in text, "不得覆盖入口变量 entry（packaging/pet_entry.py）"
        assert text.index("bundle_assets_manifest.py") < text.index("-m PyInstaller")


def test_untracked_local_character_pack_never_enters_manifest():
    """xiaoke 只是本机素材包工作树（未跟踪、自带 .gitignore *），不在内置清单里。"""
    assert "xiaoke" not in catalog.CHARACTERS
    proc = _run("--variant", "webm-chat", "--platform", "posix")
    assert proc.returncode == 0, proc.stderr
    assert "xiaoke" not in proc.stdout
