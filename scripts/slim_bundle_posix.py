# -*- coding: utf-8 -*-
"""Linux / macOS onedir 产物瘦身（构建期调用，见 scripts/build_linux.sh / build_macos.sh）。

与 Windows 侧 ``scripts/slim_bundle.py`` 同口径：**只动白名单里的「产品零引用」文件**，
且移除前必须通过两道硬校验（任一不过即中止构建，绝不静默产出残缺包）：

1. 依赖闭包校验：仍保留的原生二进制（Linux 用 ``readelf -dW`` 读 NEEDED，macOS 用
   ``otool -L`` 读依赖列表）若引用了待移除文件，立即中止——说明该模块仍在运行链上；
2. 必需清单校验：瘦身前/后核心运行文件（Qt 核心库、Python 绑定、平台/多媒体插件）
   必须齐全，缺一个即中止。

白名单（与 Windows 同依据：同一份源码，全仓无 QVirtualKeyboard / QtPdf 使用）：

- Qt VirtualKeyboard 与 QtPdf 族（库 + 对应插件：``platforminputcontexts/*virtualkeyboard*``
  与 ``plugins/imageformats/libqpdf.*``）。Linux 形态是 ``libQt6*.so*``，macOS 形态是
  ``Qt*.framework`` / ``libQt6*.dylib``。
- PySide6 的 ``qml/`` 数据目录（纯 QML 文件，桌宠为纯 QtWidgets 应用，不加载 QML）。
- Qt 翻译：只留 zh_CN / zh_TW / en（界面为中文）。
- PIL 的 avif 插件（全仓无 AVIF 图片）。
- OpenCV 的 videoio ffmpeg 后端（本地 OCR 只用 cv2 图像算子，不碰视频 I/O）。

**与 Windows 有意不同的三处**（2026-12-18 Linux 实跑 50122937518 的闭包校验结论）：

- **Linux 不删 Qt Quick / Qml / OpenGL 库**：Linux 的 ``libffmpegmediaplugin.so``（音频
  播放必需）NEEDED 里带着 ``libQt6OpenGL/Qml/Quick.so.6``，EglFS / wayland 插件也依赖
  OpenGL——闭包校验会拒绝（Windows 的 ``ffmpegmediaplugin.dll`` 不链这几个 DLL，所以
  Windows 侧照删）。同理不删 QuickWidgets 等派生模块，避免依赖链误判。
- Linux 的 ``plugins/platforminputcontexts/`` 除 ``*virtualkeyboard*`` 外**一律不动**：
  Fcitx5 插件在那里，中文输入必需（见 build_linux.sh 的 Fcitx 硬门）。
- macOS 没有 ``opengl32sw.dll`` 这类 Mesa 后备，白名单里没有该项。

**符号链接去重（2026-12-18 新增）**：Linux 产物里同名共享库常在 ``_internal/`` 根与
``<pkg>.libs/`` / ``PySide6/Qt/lib/`` 各有一份（实测 libopenblasp 39 MB ×2、
libscipy_openblas64 25 MB ×2、libicudata 32 MB ×2，合计约 96 MB 重复）。内容 sha256
完全相同才处理：保留一份规范副本，其余**替换为指向它的相对符号链接**——两个路径
照旧都能加载（不依赖 RPATH 推断，零运行期风险），``zip -y`` / ``ditto`` 打包后
重复内容只存一份。只对 ≥1 MB 的共享库生效。

stdout 最后一行打印 JSON 摘要（removed_count / freed_bytes / linked_count /
linked_saved_bytes / removed / linked / skipped），所有日志为 ASCII。
"""

from __future__ import annotations

import argparse
import fnmatch
import hashlib
import json
import os
import re
import subprocess
import sys
from pathlib import Path

TRANSLATION_KEEP = ("_zh_CN", "_zh_TW", "_en")
QT_TRANSLATION_DIR = "translations"
#: 符号链接去重的最小文件大小（小文件不值得动，也避免噪音）。
DEDUP_MIN_BYTES = 1024 * 1024

#: 构建机环境污染（产品零引用）一旦被连带收集直接判失败（与 Windows 同清单）。
FORBIDDEN_SEGMENTS = ("django", "hypothesis")

#: Linux：libQt6{VirtualKeyboard*,Pdf*}.so[.N]
_LINUX_QT_MODULE_RE = re.compile(r"^libqt6(?:virtualkeyboard|pdf)[^/]*\.so(?:\.[0-9]+)*$")
#: macOS：Qt{VirtualKeyboard,Pdf}*.framework 目录段（或 dylib 形态）
_MAC_QT_FRAMEWORK_PREFIXES = (
    "qtvirtualkeyboard", "qtpdf", "libqt6virtualkeyboard", "libqt6pdf",
)
_MAC_QT_DYLIB_RE = re.compile(r"^libqt6(?:virtualkeyboard|pdf)[^/]*\.dylib$")

#: 瘦身后必须仍然存在（glob，路径统一小写；`*` 吃掉布局前缀差异）。
REQUIRED_GLOBS = {
    "linux": (
        "*_internal/pyside6/qtcore.abi3.so",
        "*_internal/pyside6/qtgui.abi3.so",
        "*_internal/pyside6/qtwidgets.abi3.so",
        "*_internal/pyside6/qtmultimedia.abi3.so",
        "*_internal/pyside6/qt/lib/libqt6core.so*",
        "*_internal/pyside6/qt/lib/libqt6gui.so*",
        "*_internal/pyside6/qt/lib/libqt6widgets.so*",
        "*_internal/pyside6/qt/lib/libqt6multimedia.so*",
        "*_internal/pyside6/qt/plugins/platforms/libqxcb.so",
        "*_internal/pyside6/qt/plugins/multimedia/*",
    ),
    "macos": (
        "*contents/frameworks/pyside6/qtcore.abi3.so",
        "*contents/frameworks/pyside6/qtgui.abi3.so",
        "*contents/frameworks/pyside6/qtwidgets.abi3.so",
        "*contents/frameworks/pyside6/qtmultimedia.abi3.so",
        "*contents/frameworks/pyside6/qt/lib/qtcore.framework*",
        "*contents/frameworks/pyside6/qt/lib/qtgui.framework*",
        "*contents/frameworks/pyside6/qt/lib/qtwidgets.framework*",
        "*contents/frameworks/pyside6/qt/lib/qtmultimedia.framework*",
    ),
}

_ELF_MAGIC = b"\x7fELF"
_MACHO_MAGICS = (
    b"\xcf\xfa\xed\xfe",  # 64-bit little endian
    b"\xce\xfa\xed\xfe",  # 32-bit little endian
    b"\xfe\xed\xfa\xcf",  # 64-bit big endian
    b"\xfe\xed\xfa\xce",  # 32-bit big endian
    b"\xca\xfe\xba\xbe",  # fat binary
)


def _norm(rel: str) -> str:
    return rel.replace("\\", "/")


def _rel(app_dir: Path, path: Path) -> str:
    return _norm(os.path.relpath(str(path), str(app_dir)))


def _segments(rel: str) -> list[str]:
    return [seg.lower() for seg in _norm(rel).split("/") if seg]


def detect_platform(app_dir: Path) -> str:
    """按产物形态判定平台：``*.app`` 目录（含 ``Contents/``）→ macos，其余 → linux。"""
    if str(app_dir).lower().endswith(".app") or (app_dir / "Contents").is_dir():
        return "macos"
    return "linux"


def find_forbidden(rel_paths) -> list[str]:
    """命中违禁清单（django / hypothesis 整目录）的相对路径。"""
    hits: list[str] = []
    for rel in rel_paths:
        if any(seg in FORBIDDEN_SEGMENTS for seg in _segments(rel)):
            hits.append(_norm(rel))
    return hits


def _is_qt_module_path(rel: str, platform: str) -> bool:
    segs = _segments(rel)
    if not segs:
        return False
    name = segs[-1]
    if platform == "linux":
        return bool(_LINUX_QT_MODULE_RE.match(name))
    if _MAC_QT_DYLIB_RE.match(name):
        return True
    for seg in segs:
        if seg.endswith(".framework"):
            stem = seg[: -len(".framework")]
            if any(stem.startswith(prefix) for prefix in _MAC_QT_FRAMEWORK_PREFIXES):
                return True
    return False


def _is_removed_plugin(rel: str, platform: str) -> bool:
    """随 Qt 模块一起移除的插件：qpdf 图像格式插件、虚拟键盘输入法插件。"""
    segs = _segments(rel)
    if not segs:
        return False
    name = segs[-1]
    if "imageformats" in segs and name.startswith("libqpdf"):
        return True
    if "platforminputcontexts" in segs and "virtualkeyboard" in name:
        return True
    return False


def plan_removals(rel_paths, platform: str):
    """纯函数：bundle 内相对路径列表 → (待移除列表, 显式跳过列表)。

    Linux 下 ``platforminputcontexts`` 里除虚拟键盘插件外一律跳过（Fcitx5 输入法插件）。
    """
    removals: list[str] = []
    skipped: list[str] = []
    for rel in rel_paths:
        item = _norm(rel)
        segs = _segments(item)
        if not segs:
            continue
        name = segs[-1]
        if platform == "linux" and "platforminputcontexts" in segs and not _is_removed_plugin(item, platform):
            skipped.append(item)
            continue
        if _is_qt_module_path(item, platform) or _is_removed_plugin(item, platform):
            removals.append(item)
            continue
        # PySide6 的 qml/ 数据目录（整个目录树；只删数据，Quick/Qml 库在 Linux 保留）
        if "qml" in segs and "pyside6" in segs:
            removals.append(item)
            continue
        # Qt 翻译：只留 zh_CN / zh_TW / en
        if (
            len(segs) >= 2
            and segs[-2] == QT_TRANSLATION_DIR
            and "pyside6" in segs
            and not any(key.lower() in name for key in TRANSLATION_KEEP)
        ):
            removals.append(item)
            continue
        # PIL 的 avif 插件
        if "pil" in segs and "avif" in name:
            removals.append(item)
            continue
        # OpenCV 的 videoio ffmpeg 后端
        if "opencv_videoio_ffmpeg" in name:
            removals.append(item)
            continue
    return removals, skipped


def verify_required(rel_paths, platform: str) -> list[str]:
    """必需清单里缺失的模式（空 = 齐全）。"""
    lows = [_norm(r).lower() for r in rel_paths]
    missing: list[str] = []
    for pat in REQUIRED_GLOBS[platform]:
        if not any(fnmatch.fnmatch(rel, pat) for rel in lows):
            missing.append(pat)
    return missing


def is_elf(path: Path) -> bool:
    try:
        with open(path, "rb") as handle:
            return handle.read(4) == _ELF_MAGIC
    except OSError:
        return False


def is_macho(path: Path) -> bool:
    try:
        with open(path, "rb") as handle:
            return handle.read(4) in _MACHO_MAGICS
    except OSError:
        return False


def _run_tool(cmd: list[str]) -> str:
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    if proc.returncode != 0:
        raise RuntimeError(
            f"{cmd[0]} failed (exit {proc.returncode}): {proc.stderr.strip()[:200]}"
        )
    return proc.stdout


def scan_elf_needed(path: Path) -> set[str]:
    """``readelf -dW`` 读 ELF 的 NEEDED soname 集合。"""
    out = _run_tool(["readelf", "-dW", str(path)])
    deps: set[str] = set()
    for line in out.splitlines():
        if "(NEEDED)" not in line:
            continue
        match = re.search(r"\[([^\]]+)\]", line)
        if match:
            deps.add(match.group(1))
    return deps


def scan_macho_deps(path: Path) -> set[str]:
    """``otool -L`` 读 Mach-O 的依赖列表（保留原始路径，供 framework 段匹配）。

    dylib / framework 的 ``otool -L`` 第一条「依赖」其实是它自己的 install name
    （ID，如 ``@rpath/QtPdf``）——必须剔除，否则同名不同副本会被误判成
    「保留文件还在引用被删文件」。用 ``otool -D`` 取 ID。
    """
    out = _run_tool(["otool", "-L", str(path)])
    deps: set[str] = set()
    lines = out.splitlines()
    for line in lines[1:]:  # 第一行是文件自身
        text = line.strip()
        if not text:
            continue
        dep = text.split(" (compatibility", 1)[0].strip()
        if dep:
            deps.add(dep)
    try:
        id_out = _run_tool(["otool", "-D", str(path)])
        id_lines = [line.strip() for line in id_out.splitlines()[1:] if line.strip()]
        if id_lines:
            deps.discard(id_lines[0])
    except RuntimeError:
        pass  # 取不到 ID（如可执行文件）：otool -L 里本来就没有自引用行
    return deps


def default_dep_scanner(platform: str):
    return scan_elf_needed if platform == "linux" else scan_macho_deps


def _is_binary(path: Path, platform: str) -> bool:
    return is_elf(path) if platform == "linux" else is_macho(path)


def _is_link(path: Path) -> bool:
    """是否符号链接（单独成函数便于单测注入）。"""
    return os.path.islink(path)


def _realpath(path: Path) -> str:
    return os.path.realpath(path)


def expand_symlink_removals(app_dir: Path, rel_paths, removals) -> list[str]:
    """符号链接展开：指向待移除文件的链接也一并移除（避免留下悬空链接）。

    macOS .app 里 PyInstaller 在 ``Contents/Frameworks`` / ``Contents/Resources``
    下放了指向 ``PySide6/Qt/lib/QtX.framework/...`` 的顶层符号链接；框架本体被删后
    这些链接会悬空，必须跟着删。
    """
    removed_real = {
        os.path.normcase(_realpath(app_dir / _norm(r))) for r in removals
    }
    extra: list[str] = []
    for rel in rel_paths:
        item = _norm(rel)
        if item in removals:
            continue
        path = app_dir / item
        if not _is_link(path):
            continue
        if os.path.normcase(_realpath(path)) in removed_real:
            extra.append(item)
    return extra


def verify_closure(remaining, app_dir: Path, removals, platform: str, scanner=None):
    """返回 [(保留文件, [被它引用的待移除项]), ...]；空列表 = 通过。

    任何依赖读取失败向上抛出（调用方按「校验不可用」中止，不静默放行）。
    符号链接不是独立二进制（目标文件另扫；指向待移除文件的链接由
    :func:`expand_symlink_removals` 一并删掉），扫描时跳过。
    """
    scanner = scanner or default_dep_scanner(platform)
    removal_set = {_norm(r).lower() for r in removals}
    removed_names = {_norm(r).rsplit("/", 1)[-1].lower() for r in removals}
    removed_frameworks = {
        seg for rel in removals for seg in _segments(rel) if seg.endswith(".framework")
    }
    conflicts = []
    for rel in remaining:
        if _norm(rel).lower() in removal_set:
            continue
        path = app_dir / _norm(rel)
        if _is_link(path):
            continue
        if not _is_binary(path, platform):
            continue
        deps = scanner(path)
        hit: set[str] = set()
        for dep in deps:
            dep_segs = _segments(dep)
            base = dep_segs[-1] if dep_segs else ""
            if base in removed_names:
                hit.add(dep)
                continue
            if any(seg in removed_frameworks for seg in dep_segs if seg.endswith(".framework")):
                hit.add(dep)
        if hit:
            conflicts.append((_norm(rel), sorted(hit)))
    return conflicts


# ---------------------------------------------------------------- 符号链接去重
def _is_shared_lib(rel: str) -> bool:
    segs = _segments(rel)
    if not segs:
        return False
    name = segs[-1]
    if name.endswith(".so") or ".so." in name or name.endswith(".dylib"):
        return True
    return any(seg.endswith(".framework") for seg in segs)


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with open(path, "rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _canonical_rank(rel: str) -> tuple[int, str]:
    """规范副本优先级：包内 libs 目录 > PySide6/Qt/lib > 其他（同分按路径字典序）。"""
    segs = _segments(rel)
    if any(seg.endswith(".libs") for seg in segs):
        return (0, rel)
    if "pyside6" in segs and "qt" in segs and "lib" in segs:
        return (1, rel)
    return (2, rel)


def plan_symlink_dedup(app_dir: Path, rel_paths):
    """纯函数（读文件算 sha256）：同内容重复共享库 → [(重复文件, 规范副本), ...]。"""
    groups: dict[tuple[str, int], list[str]] = {}
    for rel in rel_paths:
        item = _norm(rel)
        if not _is_shared_lib(item):
            continue
        path = app_dir / item
        if path.is_symlink():
            continue
        try:
            size = path.stat().st_size
        except OSError:
            continue
        if size < DEDUP_MIN_BYTES:
            continue
        groups.setdefault((path.name.lower(), size), []).append(item)

    links: list[tuple[str, str]] = []
    for _key, rels in groups.items():
        if len(rels) < 2:
            continue
        by_hash: dict[str, list[str]] = {}
        for rel in rels:
            by_hash.setdefault(_sha256(app_dir / rel), []).append(rel)
        for _digest, same in by_hash.items():
            if len(same) < 2:
                continue
            same_sorted = sorted(same, key=_canonical_rank)
            canonical = same_sorted[0]
            for rel in same_sorted[1:]:
                links.append((rel, canonical))
    return sorted(links)


def _make_symlink(target: str, link_path: Path) -> None:
    """建相对符号链接（单独成函数便于单测注入）。"""
    os.symlink(target, link_path)


def prune_empty_dirs(app_dir: Path) -> int:
    """清理瘦身后留下的空目录（仅 app_dir 内部，不越界）。"""
    removed = 0
    for root, dirs, _files in os.walk(app_dir, topdown=False):
        for name in dirs:
            target = Path(root) / name
            try:
                if not any(target.iterdir()):
                    target.rmdir()
                    removed += 1
            except OSError:
                pass
    return removed


def _entry_paths(app_dir: Path) -> list[str]:
    """bundle 内全部条目（普通文件 + 符号链接，含指向目录的链接）。"""
    return [
        _rel(app_dir, p) for p in app_dir.rglob("*")
        if p.is_file() or _is_link(p)
    ]


def _dangling_links(app_dir: Path, rel_paths) -> list[str]:
    """目标已不存在的符号链接（含指向空目录/被删目录的目录链接）。"""
    out: list[str] = []
    for rel in rel_paths:
        path = app_dir / _norm(rel)
        if not _is_link(path):
            continue
        try:
            exists = path.exists()
        except OSError:
            exists = False
        if not exists:
            out.append(_norm(rel))
    return out


def run(app_dir: Path, *, platform: str | None = None, dry_run: bool = False,
        scanner=None, symlinker=None, out=print) -> tuple[int, dict]:
    """执行瘦身；返回 (退出码, JSON 摘要)。"""
    app_dir = Path(app_dir).resolve()
    if not app_dir.is_dir():
        print(f"[slim] FAIL app dir missing: {app_dir}", file=sys.stderr)
        return 2, {}
    platform = platform or detect_platform(app_dir)
    if platform not in REQUIRED_GLOBS:
        print(f"[slim] FAIL unknown platform: {platform}", file=sys.stderr)
        return 2, {}
    symlinker = symlinker or _make_symlink

    before = _entry_paths(app_dir)
    forbidden = find_forbidden(before)
    if forbidden:
        print(
            "[slim] FAIL bundle contains build-env pollution (product has zero imports; "
            "fix the build env or the exclude list): " + ", ".join(forbidden[:10]),
            file=sys.stderr,
        )
        return 6, {}
    missing_before = verify_required(before, platform)
    if missing_before:
        print("[slim] FAIL bundle incomplete before slimming: " + ", ".join(missing_before),
              file=sys.stderr)
        return 3, {}

    removals, skipped = plan_removals(before, platform)
    # 指向待移除文件的符号链接跟着删（macOS .app 的顶层框架链接会因此悬空）
    removals = removals + expand_symlink_removals(app_dir, before, removals)
    removal_set = set(removals)
    remaining = [rel for rel in before if rel not in removal_set]
    try:
        conflicts = verify_closure(remaining, app_dir, removals, platform, scanner=scanner)
    except Exception as exc:  # noqa: BLE001 - 校验能力缺失必须中止，不得静默放行
        print(f"[slim] FAIL dependency closure check unavailable: {exc}", file=sys.stderr)
        return 4, {}
    if conflicts:
        for rel, hit in conflicts[:10]:
            print(f"[slim] REFUSED {rel} still links: {', '.join(hit)}", file=sys.stderr)
        print("[slim] FAIL dependency closure check - nothing removed", file=sys.stderr)
        return 5, {}

    freed = 0
    removed: list[str] = []
    for rel in removals:
        path = app_dir / rel
        is_link = _is_link(path)
        try:
            size = 0 if is_link else path.stat().st_size
        except OSError:
            continue
        freed += size
        if not dry_run:
            try:
                path.unlink()
            except OSError as exc:
                print(f"[slim] FAIL remove {rel}: {exc}", file=sys.stderr)
                return 6, {}
        removed.append(rel)

    links = plan_symlink_dedup(app_dir, remaining) if not dry_run else []
    linked_saved = 0
    linked: list[str] = []
    for dup_rel, canonical_rel in links:
        dup_path = app_dir / dup_rel
        canonical_path = app_dir / canonical_rel
        try:
            size = dup_path.stat().st_size
        except OSError:
            continue
        target = os.path.relpath(str(canonical_path), str(dup_path.parent))
        try:
            dup_path.unlink()
            symlinker(target, dup_path)
        except OSError as exc:
            print(f"[slim] FAIL link {dup_rel} -> {canonical_rel}: {exc}", file=sys.stderr)
            return 8, {}
        linked_saved += size
        linked.append(dup_rel)

    if not dry_run:
        # 悬空链接清理 + 空目录清理，交替几轮（删目录可能让目录链接变悬空）
        for _ in range(3):
            dangling = _dangling_links(app_dir, _entry_paths(app_dir))
            if not dangling:
                break
            for rel in dangling:
                try:
                    (app_dir / rel).unlink()
                except OSError:
                    pass
                else:
                    removed.append(rel)
            prune_empty_dirs(app_dir)
        prune_empty_dirs(app_dir)

    if dry_run:
        after = remaining
    else:
        after = _entry_paths(app_dir)
    missing_after = verify_required(after, platform)
    if missing_after:
        print("[slim] FAIL required files missing after slimming: " + ", ".join(missing_after),
              file=sys.stderr)
        return 7, {}

    summary = {
        "platform": platform,
        "mode": "dry-run" if dry_run else "applied",
        "removed_count": len(removed),
        "freed_bytes": freed,
        "freed_mb": round(freed / 1048576, 2),
        "linked_count": len(linked),
        "linked_saved_bytes": linked_saved,
        "linked_saved_mb": round(linked_saved / 1048576, 2),
        "skipped_count": len(skipped),
        "removed": sorted(removed),
        "linked": sorted(linked),
        "skipped": sorted(skipped),
    }
    text = json.dumps(summary, ensure_ascii=True)
    out(f"[slim] {platform}: removed {summary['removed_count']} files "
        f"({summary['freed_mb']} MB), linked {summary['linked_count']} duplicates "
        f"({summary['linked_saved_mb']} MB saved)")
    out(text)
    return 0, summary


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description="Slim a PyInstaller Linux/macOS bundle.")
    parser.add_argument("--app-dir", required=True)
    parser.add_argument("--platform", choices=sorted(REQUIRED_GLOBS), default=None)
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args(argv)
    code, _summary = run(Path(args.app_dir), platform=args.platform, dry_run=args.dry_run)
    return code


if __name__ == "__main__":
    raise SystemExit(main())
