# -*- coding: utf-8 -*-
"""Linux / macOS 产物瘦身脚本（scripts/slim_bundle_posix.py）纯逻辑 + 假产物测试。

不触碰真实 dist 产物、不调用 readelf/otool：依赖闭包用注入的假 scanner，平台
形态用 tmp_path 假目录树，符号链接用注入的假 symlinker（Windows 开发机不要求
建链接权限）。真实产物由 build_linux.sh / build_macos.sh 在 runner 上调用脚本
执行（带自检）。
"""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]

ELF = b"\x7fELF" + b"\x00" * 60
MACHO = b"\xcf\xfa\xed\xfe" + b"\x00" * 60


@pytest.fixture(scope="module")
def slim():
    spec = importlib.util.spec_from_file_location(
        "slim_bundle_posix", REPO / "scripts" / "slim_bundle_posix.py")
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules["slim_bundle_posix"] = module
    spec.loader.exec_module(module)
    return module


LINUX_BUNDLE = [
    "whale-pet-standalone-webm-chat",
    "_internal/PySide6/QtCore.abi3.so",
    "_internal/PySide6/QtGui.abi3.so",
    "_internal/PySide6/QtWidgets.abi3.so",
    "_internal/PySide6/QtMultimedia.abi3.so",
    "_internal/PySide6/Qt/lib/libQt6Core.so.6",
    "_internal/PySide6/Qt/lib/libQt6Gui.so.6",
    "_internal/PySide6/Qt/lib/libQt6Widgets.so.6",
    "_internal/PySide6/Qt/lib/libQt6Multimedia.so.6",
    # Linux 上这几个被 libffmpegmediaplugin.so 等依赖，必须保留
    "_internal/PySide6/Qt/lib/libQt6Quick.so.6",
    "_internal/PySide6/Qt/lib/libQt6Qml.so.6",
    "_internal/PySide6/Qt/lib/libQt6OpenGL.so.6",
    # 可移除的模块与插件
    "_internal/PySide6/Qt/lib/libQt6Pdf.so.6",
    "_internal/PySide6/Qt/lib/libQt6PdfWidgets.so.6",
    "_internal/PySide6/Qt/lib/libQt6VirtualKeyboard.so.6",
    "_internal/PySide6/Qt/lib/libQt6VirtualKeyboardQml.so.6",
    "_internal/PySide6/Qt/plugins/imageformats/libqpdf.so",
    "_internal/PySide6/Qt/plugins/imageformats/libqsvg.so",
    "_internal/PySide6/Qt/plugins/platforminputcontexts/libqtvirtualkeyboardplugin.so",
    "_internal/PySide6/Qt/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so",
    "_internal/PySide6/Qt/plugins/platforminputcontexts/libcomposeplatforminputcontextplugin.so",
    "_internal/PySide6/Qt/plugins/platforms/libqxcb.so",
    "_internal/PySide6/Qt/plugins/multimedia/libffmpegmediaplugin.so",
    "_internal/PySide6/Qt/qml/QtQuick/plugins.qmltypes",
    "_internal/PySide6/Qt/translations/qtbase_de.qm",
    "_internal/PySide6/Qt/translations/qtbase_ja.qm",
    "_internal/PySide6/Qt/translations/qtbase_zh_CN.qm",
    "_internal/PySide6/Qt/translations/qt_zh_TW.qm",
    "_internal/PySide6/Qt/translations/qtbase_en.qm",
    "_internal/PIL/_avif.cpython-311-x86_64-linux-gnu.so",
    "_internal/PIL/Image.py",
    "_internal/cv2/libopencv_videoio_ffmpeg4110_64.so",
    "_internal/cv2/cv2.abi3.so",
]

MACOS_BUNDLE = [
    "whale-pet-standalone-webm-chat.app/Contents/MacOS/whale-pet-standalone-webm-chat",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/QtCore.abi3.so",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/QtGui.abi3.so",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/QtWidgets.abi3.so",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/QtMultimedia.abi3.so",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtCore.framework/Versions/A/QtCore",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtGui.framework/Versions/A/QtGui",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtWidgets.framework/Versions/A/QtWidgets",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtMultimedia.framework/Versions/A/QtMultimedia",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtQuick.framework/Versions/A/QtQuick",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtPdf.framework/Versions/A/QtPdf",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/lib/QtVirtualKeyboard.framework/Versions/A/QtVirtualKeyboard",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/plugins/imageformats/libqpdf.dylib",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/plugins/imageformats/libqsvg.dylib",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/plugins/platforminputcontexts/libqtvirtualkeyboardplugin.dylib",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/qml/QtQuick/qmldir",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/translations/qtbase_ja.qm",
    "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt/translations/qtbase_zh_CN.qm",
    "whale-pet-standalone-webm-chat.app/Contents/Resources/assets/icon.ico",
]


def test_linux_plan_removes_unused_qt_and_keeps_fcitx(slim):
    removals, skipped = slim.plan_removals(LINUX_BUNDLE, "linux")
    for rel in (
        "_internal/PySide6/Qt/lib/libQt6Pdf.so.6",
        "_internal/PySide6/Qt/lib/libQt6PdfWidgets.so.6",
        "_internal/PySide6/Qt/lib/libQt6VirtualKeyboard.so.6",
        "_internal/PySide6/Qt/lib/libQt6VirtualKeyboardQml.so.6",
        "_internal/PySide6/Qt/plugins/imageformats/libqpdf.so",
        "_internal/PySide6/Qt/plugins/platforminputcontexts/libqtvirtualkeyboardplugin.so",
        "_internal/PySide6/Qt/qml/QtQuick/plugins.qmltypes",
        "_internal/PySide6/Qt/translations/qtbase_de.qm",
        "_internal/PySide6/Qt/translations/qtbase_ja.qm",
        "_internal/PIL/_avif.cpython-311-x86_64-linux-gnu.so",
        "_internal/cv2/libopencv_videoio_ffmpeg4110_64.so",
    ):
        assert rel in removals, rel
    for rel in (
        "_internal/PySide6/Qt/lib/libQt6Core.so.6",
        "_internal/PySide6/Qt/lib/libQt6Multimedia.so.6",
        # 2026-12-18 Linux 闭包校验结论：ffmpeg 媒体插件 NEEDED 这三个，不能删
        "_internal/PySide6/Qt/lib/libQt6Quick.so.6",
        "_internal/PySide6/Qt/lib/libQt6Qml.so.6",
        "_internal/PySide6/Qt/lib/libQt6OpenGL.so.6",
        "_internal/PySide6/Qt/plugins/imageformats/libqsvg.so",
        "_internal/PySide6/Qt/translations/qtbase_zh_CN.qm",
        "_internal/PySide6/Qt/translations/qtbase_en.qm",
        "_internal/PIL/Image.py",
        "_internal/cv2/cv2.abi3.so",
    ):
        assert rel not in removals, rel
    # Linux 的 platforminputcontexts 里 Fcitx5 等一律跳过（只有虚拟键盘插件可删）
    assert "_internal/PySide6/Qt/plugins/platforminputcontexts/libfcitx5platforminputcontextplugin.so" in skipped
    assert "_internal/PySide6/Qt/plugins/platforminputcontexts/libcomposeplatforminputcontextplugin.so" in skipped
    assert "_internal/PySide6/Qt/plugins/platforminputcontexts/libqtvirtualkeyboardplugin.so" not in skipped


def test_macos_plan_removes_frameworks_and_plugins(slim):
    removals, _skipped = slim.plan_removals(MACOS_BUNDLE, "macos")
    base = "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt"
    for rel in (
        f"{base}/lib/QtPdf.framework/Versions/A/QtPdf",
        f"{base}/lib/QtVirtualKeyboard.framework/Versions/A/QtVirtualKeyboard",
        f"{base}/plugins/imageformats/libqpdf.dylib",
        f"{base}/plugins/platforminputcontexts/libqtvirtualkeyboardplugin.dylib",
        f"{base}/qml/QtQuick/qmldir",
        f"{base}/translations/qtbase_ja.qm",
    ):
        assert rel in removals, rel
    for keep in (
        f"{base}/lib/QtCore.framework/Versions/A/QtCore",
        f"{base}/lib/QtMultimedia.framework/Versions/A/QtMultimedia",
        f"{base}/lib/QtQuick.framework/Versions/A/QtQuick",
        f"{base}/plugins/imageformats/libqsvg.dylib",
        f"{base}/translations/qtbase_zh_CN.qm",
        f"{base}/QtCore.abi3.so",
    ):
        assert keep not in removals, keep


def test_forbidden_and_required(slim):
    assert slim.find_forbidden(["_internal/django/__init__.py"]) == ["_internal/django/__init__.py"]
    assert slim.find_forbidden(
        ["whale.app/Contents/Resources/hypothesis/x.py"]) == ["whale.app/Contents/Resources/hypothesis/x.py"]
    assert slim.find_forbidden(LINUX_BUNDLE) == []
    assert slim.verify_required(LINUX_BUNDLE, "linux") == []
    assert slim.verify_required(MACOS_BUNDLE, "macos") == []
    broken = [r for r in LINUX_BUNDLE if "libQt6Core" not in r]
    missing = slim.verify_required(broken, "linux")
    assert any("libqt6core" in m for m in missing)


def test_detect_platform(slim, tmp_path):
    app = tmp_path / "x.app"
    (app / "Contents").mkdir(parents=True)
    assert slim.detect_platform(app) == "macos"
    onedir = tmp_path / "x"
    (onedir / "_internal").mkdir(parents=True)
    assert slim.detect_platform(onedir) == "linux"


def test_closure_conflict_is_reported(slim, tmp_path):
    """保留的二进制还 NEEDED 待移除库 → 必须报冲突。"""
    root = tmp_path / "app"
    for rel in ("_internal/PySide6/Qt/lib/libQt6Core.so.6",
                "_internal/PySide6/Qt/lib/libQt6Pdf.so.6",
                "_internal/PySide6/QtCore.abi3.so"):
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(ELF)
    removals = ["_internal/PySide6/Qt/lib/libQt6Pdf.so.6"]
    remaining = ["_internal/PySide6/QtCore.abi3.so"]
    deps = {root / remaining[0]: {"libQt6Pdf.so.6", "libQt6Core.so.6"}}
    conflicts = slim.verify_closure(
        remaining, root, removals, "linux", scanner=lambda p: deps[p])
    assert conflicts == [("_internal/PySide6/QtCore.abi3.so", ["libQt6Pdf.so.6"])]
    ok = slim.verify_closure(
        remaining, root, removals, "linux", scanner=lambda p: {"libQt6Core.so.6"})
    assert ok == []


def test_macos_framework_reference_is_a_conflict(slim, tmp_path):
    root = tmp_path / "app.app"
    binary = root / "Contents/Frameworks/PySide6/QtGui.abi3.so"
    binary.parent.mkdir(parents=True, exist_ok=True)
    binary.write_bytes(MACHO)
    removals = ["Contents/Frameworks/PySide6/Qt/lib/QtPdf.framework/Versions/A/QtPdf"]
    conflicts = slim.verify_closure(
        ["Contents/Frameworks/PySide6/QtGui.abi3.so"], root, removals, "macos",
        scanner=lambda p: {"@rpath/QtPdf.framework/Versions/A/QtPdf"})
    assert conflicts and conflicts[0][0].endswith("QtGui.abi3.so")


def _build_fake_tree(root: Path, rel_paths, magic: bytes) -> None:
    for rel in rel_paths:
        p = root / rel
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(magic + rel.encode("utf-8"))


def test_run_applies_slimming_on_fake_linux_bundle(slim, tmp_path):
    root = tmp_path / "app"
    _build_fake_tree(root, LINUX_BUNDLE, ELF)
    lines = []
    code, summary = slim.run(
        root, platform="linux", scanner=lambda p: {"libQt6Core.so.6"}, out=lines.append)
    assert code == 0
    assert summary["mode"] == "applied"
    assert summary["removed_count"] == len(summary["removed"])
    assert not (root / "_internal/PySide6/Qt/lib/libQt6Pdf.so.6").exists()
    assert (root / "_internal/PySide6/Qt/lib/libQt6Quick.so.6").exists()
    assert (root / "_internal/PySide6/Qt/plugins/platforminputcontexts"
            / "libfcitx5platforminputcontextplugin.so").exists()
    assert not (root / "_internal/PySide6/Qt/qml").exists()


def test_run_applies_slimming_on_fake_macos_bundle(slim, tmp_path):
    root = tmp_path / "app.app"
    _build_fake_tree(root, MACOS_BUNDLE, MACHO)
    code, summary = slim.run(
        root, platform="macos", scanner=lambda p: {"@rpath/QtCore.framework/Versions/A/QtCore"})
    assert code == 0
    base = root / "whale-pet-standalone-webm-chat.app/Contents/Frameworks/PySide6/Qt"
    assert not (base / "lib/QtPdf.framework").exists()
    assert not (base / "lib/QtVirtualKeyboard.framework").exists()
    assert (base / "lib/QtCore.framework/Versions/A/QtCore").exists()
    assert (base / "lib/QtQuick.framework/Versions/A/QtQuick").exists()


def test_symlink_dedup_replaces_duplicate_with_link(slim, tmp_path):
    root = tmp_path / "app"
    _build_fake_tree(root, LINUX_BUNDLE, ELF)
    payload = b"Z" * (1024 * 1024 + 64)
    dup_root = root / "_internal/libopenblasp-r0-abc.so"
    dup_libs = root / "_internal/opencv_python_headless.libs/libopenblasp-r0-abc.so"
    for p in (dup_root, dup_libs):
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(payload)

    links = slim.plan_symlink_dedup(root, ["_internal/libopenblasp-r0-abc.so",
                                           "_internal/opencv_python_headless.libs/libopenblasp-r0-abc.so"])
    assert links == [("_internal/libopenblasp-r0-abc.so",
                      "_internal/opencv_python_headless.libs/libopenblasp-r0-abc.so")]

    made = []

    def fake_link(target, link_path):
        made.append((target, str(link_path)))
        Path(link_path).write_bytes(b"")

    code, summary = slim.run(
        root, platform="linux", scanner=lambda p: set(), symlinker=fake_link)
    assert code == 0
    assert summary["linked_count"] == 1
    assert summary["linked_saved_bytes"] == len(payload)
    assert len(made) == 1
    assert made[0][0].replace("\\", "/") == "opencv_python_headless.libs/libopenblasp-r0-abc.so"
    assert dup_root.stat().st_size == 0
    assert dup_libs.stat().st_size == len(payload)


def test_symlink_dedup_skips_different_content(slim, tmp_path):
    root = tmp_path / "app"
    a = root / "_internal/libfoo.so.1"
    b = root / "_internal/numpy.libs/libfoo.so.1"
    for p, ch in ((a, b"A"), (b, b"B")):
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(ch * (1024 * 1024 + 8))
    assert slim.plan_symlink_dedup(root, ["_internal/libfoo.so.1",
                                          "_internal/numpy.libs/libfoo.so.1"]) == []


def test_run_refuses_when_closure_check_unavailable(slim, tmp_path):
    root = tmp_path / "app"
    _build_fake_tree(root, LINUX_BUNDLE, ELF)

    def boom(_path):
        raise RuntimeError("readelf: not found")

    code, _ = slim.run(root, platform="linux", scanner=boom)
    assert code == 4
    # 校验不可用时一个文件都不许删
    assert (root / "_internal/PySide6/Qt/lib/libQt6Pdf.so.6").exists()


def test_run_refuses_and_removes_nothing_on_conflict(slim, tmp_path):
    root = tmp_path / "app"
    _build_fake_tree(root, LINUX_BUNDLE, ELF)
    code, _ = slim.run(
        root, platform="linux", scanner=lambda p: {"libQt6Pdf.so.6"})
    assert code == 5
    assert (root / "_internal/PySide6/Qt/lib/libQt6Pdf.so.6").exists()


def test_run_rejects_polluted_bundle(slim, tmp_path):
    root = tmp_path / "app"
    _build_fake_tree(root, LINUX_BUNDLE + ["_internal/django/__init__.py"], ELF)
    code, _ = slim.run(root, platform="linux", scanner=lambda p: set())
    assert code == 6
    assert (root / "_internal/django/__init__.py").exists()


def test_dry_run_changes_nothing(slim, tmp_path):
    root = tmp_path / "app"
    _build_fake_tree(root, LINUX_BUNDLE, ELF)
    code, summary = slim.run(
        root, platform="linux", dry_run=True, scanner=lambda p: set())
    assert code == 0
    assert summary["mode"] == "dry-run"
    assert summary["freed_bytes"] > 0
    assert summary["linked_count"] == 0
    assert (root / "_internal/PySide6/Qt/lib/libQt6Pdf.so.6").exists()


def test_expand_symlink_removals_follows_framework_links(slim, tmp_path, monkeypatch):
    """macOS 顶层符号链接（Contents/Frameworks/QtPdf）指向被删的框架二进制 → 跟着删。"""
    root = tmp_path / "app.app"
    target = root / "Contents/Frameworks/PySide6/Qt/lib/QtPdf.framework/Versions/A/QtPdf"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(MACHO)
    link = root / "Contents/Frameworks/QtPdf"
    link.write_text("fake-link")
    other = root / "Contents/Frameworks/keep.dylib"
    other.write_bytes(MACHO)

    real_link = link.resolve()
    real_target = target.resolve()
    monkeypatch.setattr(slim, "_is_link", lambda p: Path(p).resolve() == real_link)
    monkeypatch.setattr(
        slim, "_realpath",
        lambda p: str(real_target) if Path(p).resolve() == real_link else str(Path(p).resolve()))

    rels = [
        "Contents/Frameworks/PySide6/Qt/lib/QtPdf.framework/Versions/A/QtPdf",
        "Contents/Frameworks/QtPdf",
        "Contents/Frameworks/keep.dylib",
    ]
    extra = slim.expand_symlink_removals(root, rels, [rels[0]])
    assert extra == ["Contents/Frameworks/QtPdf"]


def test_closure_skips_symlinks(slim, tmp_path, monkeypatch):
    """符号链接不是独立二进制：扫描跳过，不因链接目标的自引用 ID 误报冲突。"""
    root = tmp_path / "app.app"
    target = root / "Contents/Frameworks/QtPdf"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(MACHO)
    link = root / "Contents/Frameworks/QtPdf"
    monkeypatch.setattr(slim, "_is_link", lambda p: Path(p).resolve() == link.resolve())

    def boom(_path):
        raise AssertionError("符号链接不应被送进依赖扫描")

    conflicts = slim.verify_closure(
        ["Contents/Frameworks/QtPdf"], root,
        ["Contents/Frameworks/PySide6/Qt/lib/QtPdf.framework/Versions/A/QtPdf"],
        "macos", scanner=boom)
    assert conflicts == []
