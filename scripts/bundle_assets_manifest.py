# -*- coding: utf-8 -*-
"""输出随包内置角色的 PyInstaller ``--add-data`` 条目（三端构建唯一来源）。

**为什么需要**：三端构建以前把 ``assets/characters`` 整树 --add-data。Windows 本地
打包机若在素材目录里留着未入库的角色包工作树（例如 ``assets/characters/xiaoke``，
自带 ``.gitignore: *``，只存在于本机），整树拷贝会把它一起打进包——4.4.72–4.77
实测多出 **123.2 MB**（videos 40.7 MB + frameseq 75.1 MB + artwork 1.7 MB），
而 Linux/macOS 由 CI 干净检出构建，没有这个目录，包体几乎不变。内置素材只有
``pet.catalog.CHARACTERS`` 列出的角色；可下载角色包（dafeiyu / xiaoke）由素材包
安装到用户数据目录，绝不随包分发。

输出：每行一条 ``src<sep>dest``（相对仓库根）；
``--platform windows`` 用 ``;``（PyInstaller on Windows），``--platform posix`` 用 ``:``。

用法：
    python scripts/bundle_assets_manifest.py --variant webm-chat --platform windows
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from pet.catalog import CHARACTERS  # noqa: E402

VARIANT_ROOTS = {
    "webm-chat": "assets/characters",
    "gif-chat": "assets/characters_gif",
}
PLATFORM_SEP = {"windows": ";", "posix": ":"}


def entries(variant: str, platform: str, *, allow_missing: bool = False) -> list[str]:
    """返回内置角色目录的 add-data 条目；调用方据此逐个传给 PyInstaller。"""
    root = VARIANT_ROOTS[variant]
    sep = PLATFORM_SEP[platform]
    result: list[str] = []
    for cid in CHARACTERS:
        rel = f"{root}/{cid}"
        if not allow_missing and not (ROOT / rel).is_dir():
            raise FileNotFoundError(
                f"built-in character dir missing: {rel} (variant={variant})"
            )
        result.append(f"{rel}{sep}{rel}")
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Built-in character --add-data manifest")
    parser.add_argument("--variant", required=True, choices=sorted(VARIANT_ROOTS))
    parser.add_argument("--platform", required=True, choices=("windows", "posix"))
    parser.add_argument(
        "--allow-missing", action="store_true",
        help="清单预览：不检查目录存在（构建脚本不传）",
    )
    args = parser.parse_args(argv)
    try:
        lines = entries(args.variant, args.platform, allow_missing=args.allow_missing)
    except FileNotFoundError as exc:
        print(f"[assets] {exc}", file=sys.stderr)
        return 1
    print("\n".join(lines))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
