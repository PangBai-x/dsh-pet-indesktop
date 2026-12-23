# PR 报告：桌宠 C++（Qt 6.12）重构 M4-T9-1——Windows 打包链（部署一条龙 + 模型随包 + Inno 安装包）（4.4.97）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/`、版本号与文档；旧 Python 版与插件未动）
- 版本：`4.4.96` → `4.4.97`（C++ 工程 `0.11.0` → `0.12.0`；**本里程碑首次产出 C++ 安装包（78.5 MB），仍不发布 Release**）
- 用户口径：「继续吧」（M4-T8 与分仓清理后推进 M4-T9；本轮做 T9-1 Windows 打包链；FFmpeg/ONNXRuntime 瘦身评估记 T9-2、Linux/macOS 真实实现 + CI 记 T9-3）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

T9-1 落地：**一条命令的 Windows 打包链**——`python cpp/scripts/package_windows.py` 从已编译产物出发：windeployqt 组装部署目录 → 拷主程序与 FFmpeg 5 DLL / ONNXRuntime 2 DLL → 许可文件随包（FFmpeg / ONNXRuntime / `THIRD_PARTY_NOTICES.md`）→ `resources/rapidocr_models`（31 MB 三模型 + 模型许可）随包拷到 exe 旁首选解析位并生成/复核 `SHA256SUMS` → 部署目录真实平台 `--self-test` 冒烟（99 PASS 才继续）→ Inno Setup 编译安装包（版本从 `cpp/CMakeLists.txt` 读取、`/DMyAppVersion` 注入，`.iss` 模板不随版本改动）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 打包脚本 `cpp/scripts/package_windows.py` | Python（仓库工具惯例，UTF-8 安全）；步骤化输出 `[package]` 前缀日志；失败即 `die()` 显式退出（缺 DLL / 模型数不对 / SHA256 不符 / 自检不过 / ISCC 缺产物均不静默）；`--skip-installer` 只组装部署目录；Qt bin / ISCC / FFmpeg root / ONNX 提取目录全部有默认值 + 参数可覆盖 |
| 2 | 模型随包 `deploy/resources/rapidocr_models` | 三模型（`PP-OCRv6_det_small.onnx` 9.9 MB / `PP-OCRv6_rec_small.onnx` 21.2 MB / `ch_ppocr_mobile_v2.0_cls_mobile.onnx` 0.6 MB）+ 模型许可（`LICENSE.txt` / `MODEL_LICENSES.md` / `NOTICE.md`）整体拷入 exe 旁（`OcrService` 的 `kModelRelDir = "resources/rapidocr_models"` 首选位，不再依赖向上 8 级找仓库）；生成标准格式 `SHA256SUMS`（`<sha256>  <name>`）并逐行回读复核 |
| 3 | 许可随包（红线 9） | `FFmpeg-LICENSE.txt`（LGPL-3.0-or-later）、`ONNXRuntime-LICENSE.txt` + `ONNXRuntime-ThirdPartyNotices.txt`（MIT）、`THIRD_PARTY_NOTICES.md`（仓库根，含 §10 ONNXRuntime）全部进入部署目录与安装包 |
| 4 | Inno 模板 `cpp/packaging/whale-pet-cpp.iss` | UTF-8 BOM；AppId 固定 GUID；**按用户安装**（`PrivilegesRequired=lowest`，`{localappdata}\Programs\whale-pet-cpp`，不需要管理员）；License 页显示仓库 `LICENSE`（AGPL-3.0-or-later）；开始菜单快捷方式 + 卸载项；`lzma2/max` 固实压缩；`CloseApplications=yes`（升级时提示关运行中的桌宠）；版本经 `/DMyAppVersion` 注入（脚本从 CMake 读取），模板零版本改动 |
| 5 | 自检门禁 | 打包中途先在部署目录跑真实平台 `--self-test`（99 PASS / exit 0 才出安装包）；安装包输出名 `whale-pet-cpp-<ver>-setup.exe` |
| 6 | **素材随包（同轮补充）** | `pet.catalog.CHARACTERS`（= dafeiyu）的 `videos/` 核心六类（click/drag/idle/move/random/turn）+ `manifest.json` / `move_strides.json` / `text_clips.json` + `assets/sounds/` + `assets/icon.ico` 随包到 exe 旁 `assets/`（`Paths.cpp` 第 1 优先级）；**`frameseq/`（旧 Python 帧序列，约 1.5 GB）与 `events/` C++ 不读，绝不随包**——这是 4.4.80「包体回落只打内置角色」以来口径的 C++ 版延续 |
| 7 | **静默安装修正（同轮补充）** | `CloseApplications=yes` 在非交互会话卡死（Inno 的 RestartManager 查询阻塞，日志都不落）→ 改 `CloseApplications=no`（桌宠常驻小工具，冲突文件由 `ignoreversion` 覆盖）；修后静默安装 7.8 s |

**红线 / 不变量**：

- 产物只在 `cpp/build/`（deploy / package），全部 gitignore；不改旧 Python 版与插件、不发布 Release（用户口径：当前无软件 Release）。
- 与旧 Python 桌宠数据目录隔离（`%APPDATA%\dsh-pet-cpp`），同一台机器并存不冲突（安装包按用户安装到独立目录）。

## 二、修改文件说明

基线 `428ed21`（交接文档迁入）；新增文件行数 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/scripts/package_windows.py` | +152（新） | 打包一条龙：windeployqt → 主程序/DLL/许可 → 模型随包 + SHA256SUMS 生成与复核 → 部署自检门禁 → ISCC（版本注入） |
| `cpp/packaging/whale-pet-cpp.iss` | +41（新） | Inno Setup 6 模板（UTF-8 BOM）：按用户安装 / AGPL License 页 / 快捷方式与卸载项 / lzma2/max；版本由脚本注入 |
| `cpp/CMakeLists.txt` | +1 −1 | 版本 `0.11.0 → 0.12.0` |

### 测试 / 版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +1 −1 | `x-pet-client-version: 0.12.0` 断言同步 |
| `pet/__init__.py` | +1 −1 | `__version__ = '4.4.97'`（版本纪律同步） |
| `packaging/dsh-pet.iss` | +1 −1 | 旧 Python 安装包版本标记 `4.4.97`（BOM 保持；未重新打包 Python 版） |

## 三、实现要点

1. **版本单一来源**：安装包版本不写在 `.iss` 里，脚本每次从 `cpp/CMakeLists.txt` 的 `project(VERSION)` 读出经 `/DMyAppVersion` 注入——CMake 版本与安装包名永远一致，不会出现「改了 CMake 忘改 iss」。
2. **自检门禁放在压缩之前**：先组装、先真实平台自检（99 PASS），通过后才让 ISCC 花 38 秒压缩——坏产物不会被压进安装包。
3. **模型放 exe 旁**：`OcrService` 的首选解析位就是 exe 旁 `resources/rapidocr_models`；随包后安装版不再依赖「向上 8 级找仓库」的开发期回退，SHA256SUMS 同时服务安装后完整性人工核查。
4. **按用户安装**：桌宠是个人软件，`PrivilegesRequired=lowest` 避免不必要的 UAC；安装目录 `{localappdata}\Programs\whale-pet-cpp` 与旧 Python 版（`%LOCALAPPDATA%\Programs\dsh-pet-standalone*` 家族）互不覆盖。

## 四、性能分析

- 打包耗时实测：windeployqt 秒级 + 模型拷贝/校验 < 2 s + ISCC lzma2/max **37.7 s**；一条命令端到端 ≈ 45 s。
- **体积账（T9-2 评估输入，部署目录 208.5 MB）**：
  - FFmpeg 5 DLL ≈ **126 MB**：`avcodec-62.dll` **89.9 MB** / `avformat-62.dll` 19.0 MB / `swscale-9.dll` 12.4 MB / `avutil-60.dll` 2.9 MB / `swresample-6.dll` ≈ 1.7 MB；
  - `onnxruntime.dll` 19.6 MB（+ providers_shared）；Qt 6 件套 ≈ 29 MB；模型 31 MB；主程序 1.2 MB。
  - **瘦身边际**：本仓只用到 matroska demux + VP9 解码（webm alpha）+ mp3/wav 解码（TTS/音效）+ swscale（YUV→RGBA）。**自编译裁剪 FFmpeg**（`--enable-decoder=vp9,mp3float,pcm_*` + `--enable-demuxer=matroska,wav,mp3` + 最小 swscale）预计 FFmpeg 126 → **20–30 MB**（净省约 95–100 MB，安装包估计再降 30–35 MB）；需要 MSYS2/nasm 构建环境与解码回归（webm alpha / mp3 / wav 三链）。**换 libvpx 直连**需自写 EBML demux，风险高不推荐。ONNXRuntime CPU-only 19.6 MB 已是官方最小形态，暂不动。
  - lzma2/max 实测：258.2 MB → **127.6 MB 安装包**（约 2.02:1；webm/模型已高熵，压缩增益有限），自编译收益主要是安装后磁盘占用。

## 五、实机运行记录

| # | 项 | 结果 |
|---|---|---|
| 1 | 打包链端到端 | `python cpp/scripts/package_windows.py` 一条命令完成：模型 SHA256 逐行复核通过、部署自检 **99 PASS（exit 0，真实平台）**、ISCC 编译成功（37.7 s） |
| 2 | 安装包产物 | `cpp/build/package/whale-pet-cpp-0.12.0-setup.exe` **127.6 MB**；部署目录合计 **258.2 MB**（含模型 31 MB、素材 49.7 MB 与许可文件） |
| 3 | 模型随包验证 | `deploy/resources/rapidocr_models/` 3 onnx + SHA256SUMS + 模型许可齐备；部署自检的 OCR 项从 exe 旁首选位加载（不再走向上回退） |
| 4 | **安装生命周期实测（同轮补充）** | `/VERYSILENT` 静默安装 **7.8 s** → 安装位 263 MB（assets/resources/许可齐备）→ **安装位自检 99 PASS / exit 0**（素材与模型全部从 exe 旁解析）→ `unins000.exe /VERYSILENT` 静默卸载 exit 0 → 安装目录整体清空；另记录 `CloseApplications=yes` 卡死根因（见能力 7） |
| 5 | 测试基线 | 六套 Qt Test **37/8/12/11/13/11 passed**（client-version 0.12.0 断言同步）；ruff 净 |

## 六、测试与验证

| # | 项 | 结果 |
|---|---|---|
| 1 | 重新配置 + 全量编译 | CMake configure OK；Release 全量编译 0 error |
| 2 | 六套 Qt Test | **37 / 8 / 12 / 11 / 13 / 11 passed**（前四套各 1 skipped） |
| 3 | 部署自检（打包内门禁） | 99 PASS / exit 0 |
| 4 | Python ruff | `All checks passed!` |
| 5 | Python 全量并行 pytest | 见台账（372 文件 / 7510 用例量级全绿） |
| 6 | PR 报告纪律测试 | `tests/test_pr_report_discipline.py` 全绿 |

## 七、已知限制与后续（T9 余项）

- **T9-2 瘦身**：自编译裁剪 FFmpeg（预计 126 → 20–30 MB）需 MSYS2/nasm 环境与三链解码回归；ONNXRuntime 暂不动（官方 CPU-only 已最小）。
- **T9-3 Linux / macOS**：打包脚本与安装包只覆盖 Windows；Linux（AppImage/deb）与 macOS（app bundle）待 Linux/macOS 平台层真实实现（ALSA/PulseAudio、CoreAudio、X11/Wayland 热键、CGEventTap）落地后推进；CI 自动构建同样待 T9-3。
- **真机余项**：安装包升级链（旧版本覆盖安装）未实测（当前仅单版本）；图形界面安装/卸载向导未人工走查（静默链路已验）；M3b/M3c 真机人感确认项不变。

## 八、风险与回滚

- 风险低：打包脚本/iss 全为新文件，主程序与运行期逻辑零改动；部署目录为构建产物（gitignore）。
- 回滚：`git revert` 本轮单笔提交即移除打包链；已生成的 `build/package/` 删除即可。
