# PR 报告：桌宠 C++（Qt 6.12）重构 M4-T9-2——FFmpeg 自编译裁剪瘦身（4.4.98）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/`、版本号与文档；旧 Python 版与插件未动）
- 版本：`4.4.97` → `4.4.98`（C++ 工程 `0.12.0` → `0.13.0`；未发布 Release；本地安装包随版本重出）
- 用户口径：「继续」（T9-1 收尾后推进 T9-2 瘦身；用户同意安装 MSYS2 工具链）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

T9-2 落地：**自编译裁剪 FFmpeg 8.1 共享库**——本仓只用到 matroska(webm) demux + VP9 解码（**必须走 libvpx-vp9，原生 vp9 丢 alpha**）+ mp3/wav 解码 + swscale/swresample，用 MSYS2 UCRT64 工具链（winget 安装 MSYS2 + pacman 装 gcc 16.2/nasm/make/libvpx）`--disable-everything` 定向构建，产物放进 `F:/ffmpeg/8.1/trimmed-shared`，CMake 默认根改为优先裁剪版（完整 lgpl-shared 回退）。

| # | 项 | 结果 |
|---|---|---|
| 1 | **体积** | FFmpeg 运行库五件套 126 MB → **约 7 MB**：`avcodec-62` **89.9 → 1.57 MB**、`avformat` 19.0 → 0.31、`swscale` 12.4 → 0.82、`avutil` 2.9 → 0.71、`swresample` 1.7 → 0.10；新增随包 `libvpx-1.dll`（1.3 MB，vp9 解码）与 `libwinpthread-1.dll`（0.1 MB，libvpx 的 mingw 线程运行时） |
| 2 | **端到端效果** | 部署目录 **258.2 → 140.9 MB**（−45%）；Windows 安装包 **127.6 → 92.1 MB**（−28%） |
| 3 | 构建产物布局 | `trimmed-shared/{include,lib,bin}`：include = FFmpeg 8.1 原生头；lib = MinGW 导入库（MSVC link 实测可用）；bin = 6 个 DLL + `FFmpeg-COPYING.LGPLv2.1`（LGPL-2.1-or-later，裁剪构建未启用 GPL 组件） |
| 4 | **运行时依赖审计** | `dumpbin /DEPENDENTS` 逐 DLL 核验：avcodec/avformat/libvpx 依赖**只有 KERNEL32 + UCRT api-sets（Win10+ 自带）+ ole32 + libvpx-1.dll + libwinpthread-1.dll**，零 mingw 运行时残留（x86_64 SEH 无 libgcc_s） |
| 5 | **三链解码回归** | webm（VP9+alpha）：自检「VP9 走 libvpx-vp9」「首帧角色区不透明」「首帧 640×360」全 PASS，`libvpx v1.17.0` 加载；mp3：**新增固定 fixture 用例** `audioClipDecodesMp3Fixture`（`tests/data/audio_sample.mp3`，libmp3lame 生成的 24 kHz 单声道 1 s 正弦）→ 9 passed；wav：既有 `audioClipDecodesWav` 用例 |
| 6 | CMake / 打包适配 | `pet_copy_ffmpeg_runtime` GLOB 增加 `libvpx*.dll` / `libwinpthread*.dll`；`package_windows.py` 的 `FFMPEG_DLLS` 同步 + FFmpeg 许可按根目录自动选择（完整版 LICENSE.txt / 裁剪版 FFmpeg-COPYING.LGPLv2.1）；CMake 默认根探测顺序 裁剪 → 完整 |

**红线 / 不变量**：

- 原完整 lgpl-shared 构建原样保留作回退；`trimmed-src`/`trimmed-shared` 在 `F:/ffmpeg/8.1/`（仓外，不入库）。
- 构建脚本与说明入仓（`trimmed-src/build.sh` 机器路径写死但含注释，可按需调整）；许可随包口径不变（FFmpeg LGPL / ONNXRuntime MIT / THIRD_PARTY_NOTICES.md）。

## 二、修改文件说明

基线 `432f496`（T9-1 收尾）。

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/CMakeLists.txt` | +10 −3 | 默认 FFmpeg 根探测顺序 裁剪 → 完整；版本 `0.12.0 → 0.13.0`；`pet_copy_ffmpeg_runtime` 增加 libvpx/winpthread GLOB；`pet_cpp_voice_tests` 增加 `PET_CPP_TEST_DATA_DIR` |
| `cpp/tests/test_voice.cpp` | +19 −0 | 新用例 `audioClipDecodesMp3Fixture`：固定 mp3 fixture 解码（采样率/声道/时长/PCM 下限断言）——裁剪 mp3float + swresample 链的永久回归 |
| `cpp/tests/data/audio_sample.mp3` | 新增（6.6 KB） | mp3 fixture（libmp3lame 生成 440 Hz 正弦 1 s / 24 kHz 单声道） |
| `cpp/scripts/package_windows.py` | +9 −3 | `FFMPEG_DLLS` 增加 libvpx-1 / libwinpthread-1；FFmpeg 许可文件按根目录自动选择 |
| `cpp/tests/test_core.cpp` | +1 −1 | `x-pet-client-version: 0.13.0` |
| `pet/__init__.py` | +1 −1 | `__version__ = '4.4.98'` |
| `packaging/dsh-pet.iss` | +1 −1 | 默认版本标记 4.4.98（BOM 保持；CI 从 `pet/__init__.py` 注入） |

仓外新增（不入库）：`F:/ffmpeg/8.1/trimmed-src/{ffmpeg-8.1/, build.sh, gen_msvc_libs.py}`、`F:/ffmpeg/8.1/trimmed-shared/{include,lib,bin}`；系统级：MSYS2（winget）+ pacman 包（gcc/nasm/make/libvpx/pkg-config/diffutils）。

## 三、实现要点

1. **libvpx 不能省**：`WebmClip` 显式选 `libvpx-vp9`（原生 vp9 丢 WebM alpha，代码注释是 M1 的实测结论）——裁剪配置因此 `--enable-libvpx`（MSYS2 pacman 的 libvpx 经 pkg-config 接入），并连带把 `libvpx-1.dll` / `libwinpthread-1.dll` 纳入随包链。
2. **`--disable-everything` 定向白名单**：demuxer 只开 matroska/wav/mp3，decoder 只开 libvpx_vp9/vp9/mp3float/PCM 族，parser 只开 vp9/mpegaudio，protocol 只开 file；avdevice/avfilter/programs/doc/network 全禁——这正是体积从 126 → 7 MB 的来源（avcodec 里数百个无关编解码器全部裁掉）。
3. **MSVC 链接兼容**：FFmpeg `make install` 产物里的 `.lib` 为 MinGW dlltool 格式，实测 MSVC `link.exe` 可直接链接（C++ 全量编译 0 error；若环境不同可改用 `gen_msvc_libs.py`（dumpbin 解析导出 → `lib.exe /def`）生成，脚本已入仓外 trimmed-src 备用）。
4. **CMake 默认根切换**：`trimmed-shared` 存在即优先，避免每次构建都链回 126 MB 完整版；显式 `-DPET_FFMPEG_ROOT` 仍可覆盖。

## 四、性能分析

- 构建耗时：MSYS2 安装 40 s（winget）+ pacman 工具链 31 s + 源码下载 27 s + configure+make+install **3 m 19 s**（-j8）——以后改 FFmpeg 配置重建的成本很低。
- 运行期：解码路径不变（libvpx-vp9 + swscale/swresample），SIMD（nasm）保留，`--enable-small` 仅以代码体积为优化目标；自检/测试耗时与裁剪前持平（六套 ≈22 s 总量）。
- 体积净收益：部署 −117.3 MB（258.2 → 140.9），安装包 −35.5 MB（127.6 → 92.1）。

## 五、实机运行记录

| # | 项 | 结果 |
|---|---|---|
| 1 | 全新配置 + 编译 | `-DPET_FFMPEG_ROOT=F:/ffmpeg/8.1/trimmed-shared` 全量编译 0 error（`FFmpeg root: .../trimmed-shared`）；随后改默认探测顺序重配，确认默认命中裁剪根 |
| 2 | 六套 Qt Test | **37 / 9 / 12 / 11 / 13 / 11 passed**（voice +1 mp3 fixture 用例） |
| 3 | 源码离屏自检 | **99 PASS / exit 0**：`VP9 走 libvpx-vp9` PASS（libvpx v1.17.0）、首帧 alpha/640×360、mp3/wav 链全过 |
| 4 | 打包 | `package_windows.py`（默认根即裁剪版）→ 部署 **140.9 MB**、安装包 `whale-pet-cpp-0.13.0-setup.exe` **92.1 MB**；部署自检 99 PASS 门禁通过 |
| 5 | 安装生命周期（裁剪版） | 静默安装 5.4 s → 装位自检 **99 PASS / exit 0** → 静默卸载目录清空（0 残留） |

## 六、测试与验证

| # | 项 | 结果 |
|---|---|---|
| 1 | webm/VP9+alpha | 自检 3 项断言 + 六套套件内 CharacterLibrary/WebmClip 用例全过（libvpx 1.17.0） |
| 2 | mp3 | 新 `audioClipDecodesMp3Fixture`（fixture 6.6 KB）+ tts-cache 真实 mp3 同链路 |
| 3 | wav | 既有 `audioClipDecodesWav`（8/16-bit PCM） |
| 4 | Python ruff / 全量并行 / 纪律测试 | 见台账（全绿） |

## 七、已知限制与后续

- 裁剪白名单若未来新增音视频能力（如 events 视频格式、其他音频容器），需同步扩 configure 白名单并重建（`build.sh` 已入仓外 `trimmed-src/`，重建 3 分钟级）。
- `trimmed-src`/`trimmed-shared` 依赖本机路径 `F:/ffmpeg/8.1/`；换机需按 README「FFmpeg 裁剪构建」一节重建（脚本与说明在仓）。
- T9-3 Linux/macOS 打包与 CI（前置：平台层真实实现）仍未动；M3b/M3c 真机人感确认项不变。

## 八、风险与回滚

- 回滚：CMake 显式 `-DPET_FFMPEG_ROOT=F:/ffmpeg/8.1/lgpl-shared`（或删除 trimmed-shared 目录走默认回退）即回到完整库；代码侧 `git revert` 本轮提交。
- 风险点已闭环：alpha（libvpx 保留）、mp3/wav（fixture 回归）、运行时依赖（dumpbin 审计）、许可（LGPL-2.1 随包）。
