#!/usr/bin/env python3
"""C++ 桌宠 Linux / macOS 打包一条龙（M4-T71）。

与 `package_windows.py` 共用版本读取、模型 SHA256 校验与素材随包逻辑，
按目标平台组装运行目录并发放产物：

  Linux  : cpp/build/package/whale-pet-cpp-<ver>-linux-x86_64.tar.gz（保底）
           cpp/build/package/whale-pet-cpp-<ver>-x86_64.AppImage（装了 linuxdeploy 时）
  macOS  : cpp/build/package/whale-pet-cpp-<ver>-macos-<arch>.dmg / .zip

用法：
  python3 cpp/scripts/package_posix.py [--platform linux|macos] [--qt-bin PATH]
      [--skip-build] [--skip-tests] [--skip-appimage]

依赖：Qt 6.12（含 macdeployqt / linuxdeploy）、FFmpeg 与 ONNXRuntime 开发包
（由 CMake 的 FFMPEG_ROOT / ONNXRUNTIME_ROOT 指定）、resources/rapidocr_models。
"""
from __future__ import annotations

import argparse
import os
import platform
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import package_windows as pw  # noqa: E402  复用版本/模型/素材逻辑

CPP_ROOT = pw.CPP_ROOT
BUILD = pw.BUILD
DEPLOY = BUILD / "deploy_posix"
PACKAGE = BUILD / "package"
DESKTOP = CPP_ROOT / "packaging" / "whale-pet-cpp.desktop"


def run(cmd: list[str | Path], *, env: dict[str, str] | None = None) -> None:
    print("[posix-pkg]", " ".join(str(c) for c in cmd))
    subprocess.run([str(c) for c in cmd], check=True, env=env)


def detect_platform() -> str:
    if sys.platform.startswith("linux"):
        return "linux"
    if sys.platform == "darwin":
        return "macos"
    pw.die("package_posix.py 仅供 Linux / macOS 使用；Windows 请用 package_windows.py")


def find_executable(candidates: list[str | Path]) -> str:
    for c in candidates:
        p = Path(c)
        if p.is_file() and os.access(p, os.X_OK):
            return str(p)
        found = shutil.which(str(c))
        if found:
            return found
    return ""


def step_build(skip_tests: bool) -> None:
    cmake = shutil.which("cmake")
    if not cmake:
        pw.die("找不到 cmake")
    BUILD.mkdir(parents=True, exist_ok=True)
    run([cmake, "-S", CPP_ROOT, "-B", BUILD, "-DCMAKE_BUILD_TYPE=Release"])
    run([cmake, "--build", BUILD, "--config", "Release", "-j", "4"])
    if not skip_tests:
        run([cmake, "--build", BUILD, "--config", "Release", "--target",
             "pet_cpp_tests", "pet_cpp_voice_tests", "pet_cpp_m3b_tests",
             "pet_cpp_m3b2_tests", "pet_cpp_m3c1_tests", "pet_cpp_weather_tests",
             "pet_cpp_todo_tests", "pet_cpp_proactive_tests",
             "pet_cpp_agent_link_tests", "pet_cpp_hdr_tests",
             "pet_cpp_m3c2_tests", "pet_cpp_uninstall_tests", "-j", "4"])
        ctest = shutil.which("ctest")
        if ctest:
            run([ctest, "--test-dir", BUILD, "-C", "Release", "--output-on-failure"])


def step_deploy_common() -> None:
    if DEPLOY.exists():
        shutil.rmtree(DEPLOY)
    DEPLOY.mkdir(parents=True, exist_ok=True)
    exe = BUILD / "Release" / "whale-pet-cpp"
    if not exe.exists():
        exe = BUILD / "whale-pet-cpp"
    if not exe.exists():
        pw.die("找不到构建产物 whale-pet-cpp")
    shutil.copy2(exe, DEPLOY / "whale-pet-cpp")
    os.chmod(DEPLOY / "whale-pet-cpp", 0o755)

    # 复用 Windows 打包脚本的模型校验与素材随包（只改 DEPLOY 指向）。
    pw.DEPLOY = DEPLOY
    pw.step_models()
    pw.step_assets()

    for env_name, names in (
        ("FFMPEG_ROOT", ("LICENSE.txt", "FFmpeg-COPYING.LGPLv2.1")),
        ("ONNXRUNTIME_ROOT", ("LICENSE", "ThirdPartyNotices.txt")),
    ):
        root = os.environ.get(env_name)
        if not root:
            continue
        for name in names:
            src = Path(root) / name
            if src.is_file():
                prefix = "FFmpeg" if env_name == "FFMPEG_ROOT" else "ONNXRuntime"
                suffix = "-LICENSE.txt" if name == "LICENSE" else f"-{name}"
                shutil.copy2(src, DEPLOY / f"{prefix}{suffix}")
    notices = pw.REPO_ROOT / "THIRD_PARTY_NOTICES.md"
    if notices.exists():
        shutil.copy2(notices, DEPLOY / "THIRD_PARTY_NOTICES.md")


def step_selftest() -> None:
    exe = DEPLOY / "whale-pet-cpp"
    with tempfile.TemporaryDirectory(prefix="pet-posix-pkg-") as tmp:
        env = dict(os.environ)
        env["QT_QPA_PLATFORM"] = "offscreen"
        proc = subprocess.run([str(exe), "--self-test", "--data-dir", tmp],
                              env=env, capture_output=True, text=True)
        if proc.returncode != 0:
            print(proc.stdout[-3000:], file=sys.stderr)
            print(proc.stderr[-3000:], file=sys.stderr)
            pw.die(f"部署目录自检失败：exit={proc.returncode}")
        print("[posix-pkg] 部署目录 --self-test 通过")


def step_linux(qt_bin: Path, version: str, skip_appimage: bool) -> None:
    PACKAGE.mkdir(parents=True, exist_ok=True)
    run_sh = DEPLOY / "run.sh"
    run_sh.write_text(
        "#!/usr/bin/env sh\n"
        "DIR=\"$(CDPATH= cd -- \"$(dirname -- \"$0\")\" && pwd)\"\n"
        "export LD_LIBRARY_PATH=\"$DIR/lib:${LD_LIBRARY_PATH:-}\"\n"
        "export QT_PLUGIN_PATH=\"$DIR/plugins:${QT_PLUGIN_PATH:-}\"\n"
        "export QT_QPA_PLATFORM_PLUGIN_PATH=\"$DIR/plugins/platforms:${QT_QPA_PLATFORM_PLUGIN_PATH:-}\"\n"
        "exec \"$DIR/whale-pet-cpp\" \"$@\"\n",
        encoding="utf-8",
        newline="\n",
    )
    os.chmod(run_sh, 0o755)
    # 把 Qt / FFmpeg / ONNXRuntime 运行库拷进 lib/（存在时），让 tar.gz 开箱即用。
    lib_dir = DEPLOY / "lib"
    for env_name in ("FFMPEG_ROOT", "ONNXRUNTIME_ROOT"):
        root = os.environ.get(env_name)
        if not root:
            continue
        for candidate in ("lib", "lib/x86_64-linux-gnu"):
            src = Path(root) / candidate
            if src.is_dir():
                lib_dir.mkdir(parents=True, exist_ok=True)
                for so in sorted(src.glob("*.so*")):
                    if so.is_file() or so.is_symlink():
                        shutil.copy2(so, lib_dir / so.name, follow_symlinks=False)
                break
    qt_lib = qt_bin.parent / "lib"
    if qt_lib.is_dir():
        lib_dir.mkdir(parents=True, exist_ok=True)
        for so in sorted(qt_lib.glob("libQt6*.so*")):
            if so.is_file() or so.is_symlink():
                shutil.copy2(so, lib_dir / so.name, follow_symlinks=False)
    qt_plugins = qt_bin.parent / "plugins"
    if qt_plugins.is_dir():
        shutil.copytree(qt_plugins, DEPLOY / "plugins", dirs_exist_ok=True)

    arch = platform.machine() or "x86_64"
    tarball = PACKAGE / f"whale-pet-cpp-{version}-linux-{arch}.tar.gz"
    with tarfile.open(tarball, "w:gz") as tf:
        tf.add(DEPLOY, arcname="whale-pet-cpp")
    print("[posix-pkg] 已生成：", tarball)

    if skip_appimage:
        return
    linuxdeploy = find_executable([qt_bin / "linuxdeploy", qt_bin / "linuxdeploy-x86_64.AppImage",
                                   "linuxdeploy", "linuxdeploy-x86_64.AppImage"])
    appimagetool = find_executable([qt_bin / "appimagetool", "appimagetool"])
    if not linuxdeploy or not appimagetool or not DESKTOP.exists():
        print("[posix-pkg] 未找到 linuxdeploy/appimagetool，跳过 AppImage（tar.gz 已生成）")
        return
    appdir = BUILD / "AppDir"
    if appdir.exists():
        shutil.rmtree(appdir)
    shutil.copytree(DEPLOY, appdir / "usr")
    shutil.copy2(DESKTOP, appdir / "whale-pet-cpp.desktop")
    icon = pw.REPO_ROOT / "assets" / "icon.ico"
    shutil.copy2(icon, appdir / "whale-pet-cpp.ico")
    env = dict(os.environ)
    env["LD_LIBRARY_PATH"] = str(appdir / "usr" / "lib")
    env["QT_PLUGIN_PATH"] = str(appdir / "usr" / "plugins")
    env["OUTPUT"] = str(PACKAGE / f"whale-pet-cpp-{version}-x86_64.AppImage")
    env["ARCH"] = "x86_64"
    run([linuxdeploy, "--appdir", appdir, "--executable", appdir / "usr" / "whale-pet-cpp",
         "--desktop-file", appdir / "whale-pet-cpp.desktop",
         "--icon-file", appdir / "whale-pet-cpp.ico", "--plugin", "qt", "--output", "appimage"],
        env=env)
    print("[posix-pkg] 已生成：", env["OUTPUT"])


def step_macos(qt_bin: Path, version: str) -> None:
    PACKAGE.mkdir(parents=True, exist_ok=True)
    arch = platform.machine() or "arm64"
    app = PACKAGE / "whale-pet-cpp.app"
    if app.exists():
        shutil.rmtree(app)
    contents = app / "Contents"
    macos = contents / "MacOS"
    resources = contents / "Resources"
    macos.mkdir(parents=True)
    resources.mkdir(parents=True)
    shutil.copy2(DEPLOY / "whale-pet-cpp", macos / "whale-pet-cpp")
    os.chmod(macos / "whale-pet-cpp", 0o755)
    shutil.copytree(DEPLOY / "assets", resources / "assets")
    shutil.copytree(DEPLOY / "resources", resources / "resources")
    if (DEPLOY / "integrations").is_dir():
        shutil.copytree(DEPLOY / "integrations", resources / "integrations")
    for f in DEPLOY.iterdir():
        if f.is_file() and f.name != "whale-pet-cpp":
            shutil.copy2(f, resources / f.name)
    (contents / "Info.plist").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" '
        '"http://www.apple.com/DTDs/PropertyList-1.0.dtd">\n'
        '<plist version="1.0"><dict>\n'
        '  <key>CFBundleName</key><string>whale-pet-cpp</string>\n'
        '  <key>CFBundleIdentifier</key><string>cn.whalepet.cpp</string>\n'
        f'  <key>CFBundleShortVersionString</key><string>{version}</string>\n'
        f'  <key>CFBundleVersion</key><string>{version}</string>\n'
        '  <key>CFBundleExecutable</key><string>whale-pet-cpp</string>\n'
        '  <key>CFBundlePackageType</key><string>APPL</string>\n'
        '  <key>LSUIElement</key><true/>\n'
        '</dict></plist>\n',
        encoding="utf-8",
        newline="\n",
    )
    macdeployqt = find_executable([qt_bin / "macdeployqt", "macdeployqt"])
    if macdeployqt:
        run([macdeployqt, app, "-dmg"])
    else:
        print("[posix-pkg] 未找到 macdeployqt：仅生成未含 Qt 框架的 .app/.zip")
    dmg = PACKAGE / f"whale-pet-cpp-{version}-macos-{arch}.dmg"
    if not dmg.exists():
        hdiutil = shutil.which("hdiutil")
        if hdiutil:
            run([hdiutil, "create", "-volname", f"whale-pet-cpp-{version}",
                 "-srcfolder", app, "-ov", "-format", "UDZO", dmg])
    zip_path = PACKAGE / f"whale-pet-cpp-{version}-macos-{arch}.zip"
    with zipfile.ZipFile(zip_path, "w", zipfile.ZIP_DEFLATED) as zf:
        for f in app.rglob("*"):
            if f.is_file() or f.is_symlink():
                zf.write(f, f.relative_to(PACKAGE))
    print("[posix-pkg] 已生成：", zip_path)
    if dmg.exists():
        print("[posix-pkg] 已生成：", dmg)


def main() -> None:
    parser = argparse.ArgumentParser(description="Linux/macOS C++ 桌宠打包")
    parser.add_argument("--platform", choices=("linux", "macos"), default=None)
    parser.add_argument("--qt-bin", type=Path,
                        default=Path(os.environ.get("QT_BIN", "/usr/lib/qt6/bin")))
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument("--skip-tests", action="store_true")
    parser.add_argument("--skip-appimage", action="store_true")
    args = parser.parse_args()
    if args.platform is None:
        args.platform = detect_platform()

    version = pw.read_cmake_version()
    print(f"[posix-pkg] 目标平台={args.platform} 版本={version}")
    if not args.skip_build:
        step_build(args.skip_tests)
    step_deploy_common()
    step_selftest()
    if args.platform == "linux":
        step_linux(args.qt_bin, version, args.skip_appimage)
    else:
        step_macos(args.qt_bin, version)


if __name__ == "__main__":
    main()
