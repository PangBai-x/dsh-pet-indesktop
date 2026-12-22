# -*- coding: utf-8 -*-
"""从打包产物里剔除按需素材（``events`` / ``random``），把发布包收敛到 core 闭包。

**发布形态 = 精简内置（2026-10-22 定）**：只带 core 闭包五类
（``idle`` / ``move`` / ``turn`` / ``click`` / ``drag``，共 11 段），``events`` /
``random`` 由素材包按需安装。CI 在算缓存 key 前对**源码树**做同样裁剪
（``.github/workflows/build-windows.yml`` 的 *Slim bundled assets to core closure*）。

本地构建此前没有这一步：``build_onedir.ps1`` 的 ``--add-data assets/characters`` 是
整树拷贝，构建机素材树里带着 ``frameseq/{events,random}``（实测 1.3 GB + 82 MB）与
``videos/{events,random}`` 时，产物 onedir 2.0 GB、portable zip 1.7 GB（4.4.60 首轮
实测），只能人工把素材移走、打完再搬回来。本脚本把这件事固化在产物侧：

- 只动 ``--app-dir`` 下的 ``_internal/assets``（或 ``assets``），**不碰源码素材树**，
  因此不需要手工移动/恢复 ``assets/characters``；
- 删除后自检：仍在的 ``events`` / ``random`` 目录即判失败（退出码 1），绝不静默
  产出超重包；
- 不跟随符号链接 / junction（只记录 skipped，不删链接目标）；
- 幂等：已精简过的产物再跑一次是 0 删除、退出码 0。

用法：
    python scripts/slim_bundle_assets.py --app-dir dist-onedir\\<name> [--dry-run]

退出码：0 = 产物已收敛到 core 闭包；1 = 仍有 events/random 残留或删除失败。
"""
from __future__ import annotations

import argparse
import os
import shutil
import stat
import sys
from pathlib import Path

#: 按需素材目录名（发布包不带；素材包按需安装）。
EXTRA_ASSET_DIRS = ("events", "random")
#: 可能承载素材的角色根目录（webm 变体 = characters；GIF 变体 = characters_gif）。
CHARACTER_ROOTS = ("characters", "characters_gif")
#: 可能带 events/random 子目录的层级（帧序列与视频源）。
EXTRA_ASSET_PARENTS = ("frameseq", "videos")


def _is_link_like(path: Path) -> bool:
    """符号链接 / junction 一律不跟随（删链接本身会动到源码素材或外部目录）。"""
    try:
        if path.is_symlink():
            return True
        st = os.lstat(path)
    except OSError:
        return False
    attrs = getattr(st, "st_file_attributes", 0)
    reparse = getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0)
    return bool(attrs & reparse)


def _rmtree_once(path: Path) -> None:
    """删一棵树，先修掉只读位再删（PyInstaller 产物里可能带只读文件）。"""

    def _on_error(func, target, exc_info):  # pragma: no cover - 仅失败路径
        try:
            os.chmod(target, stat.S_IWRITE | stat.S_IREAD | stat.S_IEXEC)
        except OSError:
            pass
        func(target)

    if sys.version_info >= (3, 12):
        shutil.rmtree(path, onexc=_on_error)
    else:
        shutil.rmtree(path, onerror=_on_error)


def _measure(path: Path) -> tuple[int, int]:
    """返回 (文件数, 字节数)；不跟随链接。"""
    files = 0
    size = 0
    for root, dirs, names in os.walk(path, followlinks=False):
        dirs[:] = [d for d in dirs if not _is_link_like(Path(root) / d)]
        for name in names:
            files += 1
            try:
                size += os.lstat(os.path.join(root, name)).st_size
            except OSError:
                pass
    return files, size


def _assets_root(app_dir: Path) -> Path | None:
    """定位产物里的 assets 根：onedir 布局在 _internal/assets，兼容平铺 assets。"""
    for candidate in (app_dir / "_internal" / "assets", app_dir / "assets"):
        if candidate.is_dir():
            return candidate
    return None


def _candidate_dirs(assets_root: Path) -> list[Path]:
    targets: list[Path] = []
    for root_name in CHARACTER_ROOTS:
        root = assets_root / root_name
        if not root.is_dir():
            continue
        for char_dir in sorted(p for p in root.iterdir() if p.is_dir()):
            for parent_name in EXTRA_ASSET_PARENTS:
                parent = char_dir / parent_name
                if not parent.is_dir():
                    continue
                for extra in EXTRA_ASSET_DIRS:
                    target = parent / extra
                    if target.exists() or _is_link_like(target):
                        targets.append(target)
    return targets


def slim_bundle_assets(app_dir: Path, *, dry_run: bool = False) -> dict:
    """从产物里删掉 events/random，返回报告 dict。

    报告键：``assets_root``（str | None）、``removed``（[(相对路径, 文件数, 字节数)]）、
    ``skipped``（[(相对路径, 原因)]）、``failed``（[(相对路径, 错误)]）、
    ``remaining``（[相对路径]）。
    """
    app_dir = Path(app_dir)
    report: dict = {
        "assets_root": None,
        "removed": [],
        "skipped": [],
        "failed": [],
        "remaining": [],
    }
    assets_root = _assets_root(app_dir)
    if assets_root is None:
        # 产物里没有素材根（例如只构建代码的最小包）：不是错误，0 删除。
        return report
    report["assets_root"] = str(assets_root)

    for target in _candidate_dirs(assets_root):
        rel = str(target.relative_to(app_dir))
        if _is_link_like(target):
            report["skipped"].append((rel, "link-like (symlink/junction), not followed"))
            continue
        files, size = _measure(target)
        if dry_run:
            report["removed"].append((rel, files, size))
            continue
        try:
            _rmtree_once(target)
        except OSError as exc:
            report["failed"].append((rel, f"{type(exc).__name__}: {exc}"))
            continue
        report["removed"].append((rel, files, size))

    # 自检：目标目录一个都不许留下（删除失败/被占用都算失败，不能静默出包）。
    for target in _candidate_dirs(assets_root):
        if not _is_link_like(target):
            report["remaining"].append(str(target.relative_to(app_dir)))
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Slim built bundle to core-closure assets")
    parser.add_argument("--app-dir", required=True, help="onedir build output directory")
    parser.add_argument("--dry-run", action="store_true", help="report only, delete nothing")
    args = parser.parse_args(argv)

    report = slim_bundle_assets(Path(args.app_dir), dry_run=args.dry_run)
    if report["assets_root"] is None:
        print("[assets] no assets root under app dir; nothing to slim")
        return 0

    total_files = sum(item[1] for item in report["removed"])
    total_bytes = sum(item[2] for item in report["removed"])
    verb = "would remove" if args.dry_run else "removed"
    print(f"[assets] {verb} {len(report['removed'])} extra-asset dir(s), "
          f"{total_files} file(s), {total_bytes / (1024 * 1024):.1f} MiB")
    for rel, files, size in report["removed"]:
        print(f"[assets]   {verb}: {rel} ({files} files, {size / (1024 * 1024):.1f} MiB)")
    for rel, reason in report["skipped"]:
        print(f"[assets]   skipped: {rel} ({reason})")
    for rel, err in report["failed"]:
        print(f"[assets]   FAILED: {rel} ({err})", file=sys.stderr)
    if report["remaining"]:
        print("[assets] extra-asset directories still present in bundle: "
              + ", ".join(report["remaining"]), file=sys.stderr)
        return 1
    if report["failed"]:
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
