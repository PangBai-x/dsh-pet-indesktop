#!/usr/bin/env python3
"""C++ 桌宠 Windows 打包一条龙（M4-T9-1）。

流程：
  1. windeployqt 组装 `cpp/build/deploy`（Qt 运行库）；
  2. 拷主程序 + FFmpeg 5 DLL + ONNXRuntime 2 DLL + 许可文件（FFmpeg / ONNXRuntime /
     `THIRD_PARTY_NOTICES.md`）；
  3. `resources/rapidocr_models` 随包拷到 `deploy/resources/rapidocr_models`
     （exe 旁，`OcrService` 首选解析位），生成并校验 `SHA256SUMS`；
  4. 部署目录真实平台 `--self-test` 冒烟（要求 exit 0）；
  5. Inno Setup（ISCC）编译安装包 → `cpp/build/package/whale-pet-cpp-<ver>-setup.exe`
     （版本取自 cpp/CMakeLists.txt 的 project VERSION，经 /DMyAppVersion 注入）。

用法：
  python cpp/scripts/package_windows.py [--skip-installer] [--qt-bin PATH]
      [--iscc PATH] [--ffmpeg-root PATH] [--onnx-license-dir PATH]

机器特定路径全部有默认值（与 cpp/CMakeLists.txt 的探测默认一致），可用参数覆盖。
"""
from __future__ import annotations

import argparse
import hashlib
import os
import shutil
import subprocess
import sys
from pathlib import Path
from typing import NoReturn

REPO_ROOT = Path(__file__).resolve().parents[2]  # 桌宠仓根（cpp/scripts → cpp → 根）
CPP_ROOT = REPO_ROOT / "cpp"
BUILD = CPP_ROOT / "build"
RELEASE = BUILD / "Release"
DEPLOY = BUILD / "deploy"
MODELS_SRC = REPO_ROOT / "resources" / "rapidocr_models"

FFMPEG_DLLS = [
    "avcodec-62.dll",
    "avformat-62.dll",
    "avutil-60.dll",
    "swscale-9.dll",
    "swresample-6.dll",
    "libvpx-1.dll",          # 裁剪版（M4-T9-2）：vp9 alpha 解码
    "libwinpthread-1.dll",   # 裁剪版：mingw 线程运行时（libvpx 依赖）
]
ONNX_DLLS = ["onnxruntime.dll", "onnxruntime_providers_shared.dll"]

QT_BIN_DEFAULT = Path("F:/Qt/6.12.1/msvc2022_64/bin")
FFMPEG_ROOT_DEFAULT = Path("F:/ffmpeg/8.1/lgpl-shared")
ONNX_EXTRACT_DEFAULT = Path("F:/onnxruntime/extract")
ISCC_DEFAULT = Path(os.environ.get("LOCALAPPDATA", "")) / "Programs" / "Inno Setup 6" / "ISCC.exe"


def die(msg: str) -> NoReturn:
    print(f"[package] 错误：{msg}", file=sys.stderr)
    sys.exit(1)


def run(cmd: list[str], **kw) -> None:
    print("[package]", " ".join(str(c) for c in cmd))
    subprocess.run([str(c) for c in cmd], check=True, **kw)


def read_cmake_version() -> str:
    text = (CPP_ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    for line in text.splitlines():
        s = line.strip()
        if s.startswith("VERSION "):
            return s.split()[1].strip()
    die("cpp/CMakeLists.txt 里找不到 project(... VERSION x.y.z)")


def sha256_of(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def step_windeployqt(qt_bin: Path) -> None:
    if not (qt_bin / "windeployqt.exe").exists():
        die(f"windeployqt 不存在：{qt_bin}/windeployqt.exe")
    run([
        qt_bin / "windeployqt.exe", "--release", "--no-translations",
        "--no-system-d3d-compiler", "--no-opengl-sw", "--dir", DEPLOY,
        RELEASE / "whale-pet-cpp.exe",
    ])
    # Qt6::Sql 的 QSQLITE 驱动（OpenCode 只读事件库）：windeployqt 默认不随 exe 复制。
    sqlite_src = qt_bin.parent / "plugins" / "sqldrivers" / "qsqlite.dll"
    if not sqlite_src.exists():
        die(f"找不到 Qt SQLite 驱动：{sqlite_src}")
    sqlite_dst = DEPLOY / "plugins" / "sqldrivers"
    sqlite_dst.mkdir(parents=True, exist_ok=True)
    shutil.copy2(sqlite_src, sqlite_dst / "qsqlite.dll")
    print("[package] SQLite 驱动已随包：plugins/sqldrivers/qsqlite.dll")


def step_files(ffmpeg_root: Path, onnx_extract: Path) -> None:
    DEPLOY.mkdir(parents=True, exist_ok=True)
    shutil.copy2(RELEASE / "whale-pet-cpp.exe", DEPLOY / "whale-pet-cpp.exe")
    for name in FFMPEG_DLLS + ONNX_DLLS:
        src = RELEASE / name
        if not src.exists():
            die(f"构建产物缺 DLL（先 cmake --build）：{src}")
        shutil.copy2(src, DEPLOY / name)
    # 许可文件随包（红线 9）：完整构建带 LICENSE.txt（LGPL-3.0），裁剪构建带
    # FFmpeg-COPYING.LGPLv2.1（LGPL-2.1）——按实际存在自动选择
    ffmpeg_license = ffmpeg_root / "LICENSE.txt"
    if not ffmpeg_license.exists():
        ffmpeg_license = ffmpeg_root / "FFmpeg-COPYING.LGPLv2.1"
    if not ffmpeg_license.exists():
        die(f"FFmpeg 许可文件缺失（LICENSE.txt 或 FFmpeg-COPYING.LGPLv2.1）：{ffmpeg_root}")
    shutil.copy2(ffmpeg_license, DEPLOY / "FFmpeg-LICENSE.txt")
    shutil.copy2(onnx_extract / "LICENSE", DEPLOY / "ONNXRuntime-LICENSE.txt")
    shutil.copy2(onnx_extract / "ThirdPartyNotices.txt",
                 DEPLOY / "ONNXRuntime-ThirdPartyNotices.txt")
    notices = REPO_ROOT / "THIRD_PARTY_NOTICES.md"
    if notices.exists():
        shutil.copy2(notices, DEPLOY / "THIRD_PARTY_NOTICES.md")


def step_models() -> None:
    """模型随包 + SHA256 清单 + 校验。"""
    if not MODELS_SRC.exists():
        die(f"找不到模型目录：{MODELS_SRC}")
    dst = DEPLOY / "resources" / "rapidocr_models"
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(MODELS_SRC, dst)
    onnx_files = sorted(p.name for p in dst.glob("*.onnx"))
    if len(onnx_files) != 3:
        die(f"模型目录应有 3 个 .onnx，实际 {len(onnx_files)}：{onnx_files}")
    sums = "\n".join(f"{sha256_of(dst / name)}  {name}" for name in onnx_files) + "\n"
    (dst / "SHA256SUMS").write_text(sums, encoding="utf-8", newline="\n")
    # 复核：逐行回读校验
    for line in (dst / "SHA256SUMS").read_text(encoding="utf-8").splitlines():
        digest, name = line.split("  ", 1)
        actual = sha256_of(dst / name)
        if actual != digest:
            die(f"SHA256 校验失败：{name}")
    print("[package] 模型 SHA256 校验通过：", ", ".join(onnx_files))


#: C++ 运行期读取的视频分类（M1/M2a）：待机/走动/转向/点击回应/拖拽/随机动作。
#: `events` 与 `frameseq/`（旧 Python 帧序列模式，~1.5 GB）C++ 不读，绝不随包。
CORE_VIDEO_DIRS = ("click", "drag", "idle", "move", "random", "turn", "events")
CORE_VIDEO_FILES = ("manifest.json", "move_strides.json", "text_clips.json")


def step_assets() -> None:
    """角色素材随包（对齐旧 Python 发布口径）：只带 `pet.catalog.CHARACTERS` 的内置
    角色的 videos 核心分类 + `events`（M4-T82 已并入随机动作池，自检亦校验）
    + manifest 文件 + sounds；`frameseq`（旧 Python 帧序列，GB 级）不随包。
    C++ 素材定位首选 exe 旁 `assets/`（`Paths.cpp` 第 1 优先级）。"""
    sys.path.insert(0, str(REPO_ROOT))
    from pet.catalog import CHARACTERS  # noqa: E402  内置角色清单唯一来源

    assets_root = DEPLOY / "assets"
    if assets_root.exists():
        shutil.rmtree(assets_root)
    for name in CHARACTERS:
        src = REPO_ROOT / "assets" / "characters" / name / "videos"
        dst = assets_root / "characters" / name / "videos"
        if not src.exists():
            die(f"内置角色素材缺失：{src}")
        for sub in CORE_VIDEO_DIRS:
            s = src / sub
            if s.is_dir():
                shutil.copytree(s, dst / sub)
        for fname in CORE_VIDEO_FILES:
            s = src / fname
            if s.exists():
                shutil.copy2(s, dst / fname)
        got = sum(f.stat().st_size for f in dst.rglob("*") if f.is_file())
        if got < (1 << 20):
            die(f"角色 {name} 随包素材异常偏小（{got} 字节），核对 videos 目录")
        print(f"[package] 素材随包：characters/{name}/videos（{got / (1 << 20):.1f} MB，"
              f"{'/'.join(CORE_VIDEO_DIRS)}）")
    sounds = REPO_ROOT / "assets" / "sounds"
    if sounds.is_dir():
        shutil.copytree(sounds, assets_root / "sounds")
    # DSH 桥接插件（M4-T57：开启联动时一键安装到 ~/.dsh/profiles，70KB）。
    bridge_src = REPO_ROOT / "integrations" / "dsh-pet-bridge"
    if bridge_src.is_dir():
        bridge_dst = DEPLOY / "integrations" / "dsh-pet-bridge"
        if bridge_dst.exists():
            shutil.rmtree(bridge_dst)
        shutil.copytree(bridge_src, bridge_dst)
        print("[package] DSH 桥接插件随包：integrations/dsh-pet-bridge")
    # 对话窗内置背景壁纸（M4-T32：builtin:* 主题从 assets/chat/<file> 读取）。
    chat_assets = REPO_ROOT / "assets" / "chat"
    if chat_assets.is_dir():
        shutil.copytree(chat_assets, assets_root / "chat")
        got = sum(f.stat().st_size for f in chat_assets.rglob("*") if f.is_file())
        print(f"[package] 对话背景壁纸随包：chat（{got / (1 << 20):.1f} MB）")
    # 彩蛋图片池（4.4.103）：「厉害了我的鲸」与自言自语/点击配图共用
    # assets/big_blue_fat_fish（旧版 popup_image_paths / self_talk_image_dir 默认池）。
    easter = REPO_ROOT / "assets" / "big_blue_fat_fish"
    if easter.is_dir():
        shutil.copytree(easter, assets_root / "big_blue_fat_fish")
        got = sum(f.stat().st_size for f in (assets_root / "big_blue_fat_fish").rglob("*") if f.is_file())
        print(f"[package] 彩蛋图片池随包：big_blue_fat_fish（{got / (1 << 20):.1f} MB）")
    else:
        die("彩蛋图片池缺失：assets/big_blue_fat_fish（趣图/配图功能依赖）")
    for fname in ("icon.ico",):
        icon = REPO_ROOT / "assets" / fname
        if icon.exists():
            shutil.copy2(icon, assets_root / fname)
    total = sum(f.stat().st_size for f in assets_root.rglob("*") if f.is_file())
    print(f"[package] 素材合计 {total / (1 << 20):.1f} MB → deploy/assets/")


def step_selftest() -> None:
    exe = DEPLOY / "whale-pet-cpp.exe"
    import tempfile
    with tempfile.TemporaryDirectory(prefix="pet-pkg-") as tmp:
        env = {k: v for k, v in os.environ.items() if k != "QT_QPA_PLATFORM"}
        proc = subprocess.run(
            [str(exe), "--data-dir", tmp, "--self-test"],
            capture_output=True, text=True, env=env, timeout=300,
        )
        output = (proc.stdout or "") + (proc.stderr or "")
        passes = output.count("PASS")
        if proc.returncode != 0 or passes == 0:
            die(f"部署自检失败（exit={proc.returncode}，PASS={passes}）\n{output[-2000:]}")
        print(f"[package] 部署自检通过：{passes} PASS（exit 0）")


def step_installer(iscc: Path, version: str) -> Path:
    if not iscc.exists():
        die(f"ISCC 不存在：{iscc}（或用 --skip-installer 跳过安装包）")
    iss = CPP_ROOT / "packaging" / "whale-pet-cpp.iss"
    run([iscc, f"/DMyAppVersion={version}", str(iss)])
    out = BUILD / "package" / f"whale-pet-cpp-{version}-setup.exe"
    if not out.exists():
        die(f"ISCC 成功但找不到安装包：{out}")
    return out


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--qt-bin", type=Path, default=QT_BIN_DEFAULT)
    ap.add_argument("--iscc", type=Path, default=ISCC_DEFAULT)
    ap.add_argument("--ffmpeg-root", type=Path, default=FFMPEG_ROOT_DEFAULT)
    ap.add_argument("--onnx-license-dir", type=Path, default=ONNX_EXTRACT_DEFAULT)
    ap.add_argument("--skip-installer", action="store_true",
                    help="只组装 deploy（含模型与自检），不出安装包")
    args = ap.parse_args()

    if not (RELEASE / "whale-pet-cpp.exe").exists():
        die(f"先编译：{RELEASE / 'whale-pet-cpp.exe'} 不存在")
    version = read_cmake_version()
    print(f"[package] 版本 {version}")

    step_windeployqt(args.qt_bin)
    step_files(args.ffmpeg_root, args.onnx_license_dir)
    step_models()
    step_assets()
    step_selftest()
    if not args.skip_installer:
        out = step_installer(args.iscc, version)
        size_mb = out.stat().st_size / (1 << 20)
        print(f"[package] 安装包完成：{out}（{size_mb:.1f} MB）")
    deploy_mb = sum(f.stat().st_size for f in DEPLOY.rglob("*") if f.is_file()) / (1 << 20)
    print(f"[package] 部署目录合计：{deploy_mb:.1f} MB")


if __name__ == "__main__":
    main()
