# PR 报告：桌宠 C++（Qt 6.12）重构 M4-T7——平台层按平台拆分与截屏下沉（4.4.95）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/`、版本号与文档；旧 Python 版与插件未动）
- 版本：`4.4.94` → `4.4.95`（C++ 工程 `0.9.1` → `0.10.0`；未打包、未发 Release）
- 用户口径：多 Agent 协作推进 M4（交接文档 `docs/CPP-REWRITE-AGENT-HANDOVER.md` §2 的 T7 任务包：拆 `platform/win|linux|macos/`，保证 CMake 按平台选择源文件）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

T7 落地：**平台层目录化拆分**——公共头留在 `src/platform/`（调用方 `#include "platform/xxx.h"` 不变），实现按平台分目录，CMake 按当前平台只编译对应目录；Windows 实现原样迁入 `platform/win/`（内容零改动），Linux/macOS 新增**显式失败桩**（对齐既有「非 Windows 显式报错」口径）；同时把 `AppController` 内嵌的主屏截屏逻辑下沉为平台层 `ScreenCapture` 服务，为后续 Win32 DXGI / ScreenCaptureKit 留出接缝。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 目录拆分 | `src/platform/{AudioOut,AudioIn,SoundPlayer,RawInputHotkeys}.cpp` → `src/platform/win/`；四个公共头 + 新增 `ScreenCapture.h` 留在 `src/platform/`。win 实现文件内容**零改动**（保守卫 `Q_OS_WIN`，只在 Windows 编译，守护与目录双重保险） |
| 2 | Linux 显式失败桩 `platform/linux/` | `AudioOut::play` → false「当前平台未实现语音播放（Linux 待补 ALSA/PulseAudio）」；`AudioIn::start` → false「当前平台未实现麦克风录音（Linux 待补 ALSA/PulseAudio）」；`SoundPlayer::playWav` → false（调用方只记日志不阻断交互）；`RawInputHotkeys::isSupportedPlatform()` → false、`apply()` 返回空（调用方按「平台不支持」显式提示）。全部对齐红线 7：显式报错，绝不静默 |
| 3 | macOS 显式失败桩 `platform/macos/` | 与 Linux 桩同口径，注释标注各自待补实现（CoreAudio / CGEventTap 全局监听 / ScreenCaptureKit） |
| 4 | CMake 按平台选源 | `if(WIN32)` → `platform/win/`，`elseif(APPLE)` → `platform/macos/`，`else()` → `platform/linux/`，统一进 `PET_PLATFORM_SOURCES` 后加入 `pet_cpp_core`；FFmpeg/ONNXRuntime 的 include/lib 链接分支保持不变 |
| 5 | 截屏下沉 `platform/ScreenCapture` | 新 `namespace pet::ScreenCapture::capturePrimaryScreen(QString *error)`：win/linux/macos 三份实现（当前均为 Qt `QScreen::grabWindow(0)`，行为与 M3c-2 逐字一致；win 文件头注释 DXGI 升级路径、macOS 注释屏幕录制权限、linux 注释 Wayland 受限）；`AppController::capturePrimaryScreen` 改为一行委托，错误文案不变 |
| 6 | 版本同步 | C++ `0.10.0`；桌宠 `4.4.95`（`pet/__init__.py` + `packaging/dsh-pet.iss`，BOM 保持）；`test_core.cpp` 的 `x-pet-client-version` 断言同步 |

**红线 / 不变量**：

- 纯结构重构，**零行为变化**：Windows 上四个类的 API、错误文案、调用方代码均不变（`AppController`/`PetWindow`/`main.cpp` 的 include 路径一字未动）。
- 非 Windows 平台显式失败（红线 7），桩内不实现半吊子逻辑、不静默返回假成功。
- 不新增配置键（红线 8）；不改旧 Python 版与插件； licences 无新增依赖。

## 二、修改文件说明

基线 `dd2df2f`（M3c-2 / 4.4.94）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/platform/win/AudioIn.cpp` | 173 行（自 `platform/AudioIn.cpp` 原样迁移） | winmm `waveIn` 录音实现，内容零改动 |
| `cpp/src/platform/win/AudioOut.cpp` | 186 行（原样迁移） | winmm `waveOut` 语音播放实现，内容零改动 |
| `cpp/src/platform/win/RawInputHotkeys.cpp` | 440 行（原样迁移） | Raw Input 主通道 + RegisterHotKey/LL 钩子回退实现，内容零改动 |
| `cpp/src/platform/win/SoundPlayer.cpp` | 234 行（原样迁移） | winmm 点击音效实现，内容零改动 |
| `cpp/src/platform/win/ScreenCapture.cpp` | +34（新） | Windows 主屏截图（Qt `grabWindow`，注释 DXGI 升级路径） |
| `cpp/src/platform/linux/AudioOut.cpp` | +36（新） | Linux 语音播放显式失败桩 |
| `cpp/src/platform/linux/AudioIn.cpp` | +28（新） | Linux 麦克风录音显式失败桩 |
| `cpp/src/platform/linux/SoundPlayer.cpp` | +16（新） | Linux 音效播放显式失败桩 |
| `cpp/src/platform/linux/RawInputHotkeys.cpp` | +61（新） | Linux 全局快捷键显式失败桩（`apply()` 返回空，状态清空完整） |
| `cpp/src/platform/linux/ScreenCapture.cpp` | +34（新） | Linux 主屏截图（Qt `grabWindow`，注释 Wayland 受限与原生化路径） |
| `cpp/src/platform/macos/*.cpp` | +173（新，5 文件） | macOS 桩：与 Linux 同口径，注释标注 CoreAudio / CGEventTap / ScreenCaptureKit 待补 |
| `cpp/src/platform/ScreenCapture.h` | +16（新） | `namespace pet::ScreenCapture::capturePrimaryScreen` 公共 API 与平台归属说明 |
| `cpp/src/platform/AudioOut.h / AudioIn.h / SoundPlayer.h / RawInputHotkeys.h` | 各 +1/2 −1 | 「非 Windows 平台（M4 出包时补各平台实现）」注释更新为指向 `platform/linux|macos/` 显式失败桩（M4-T7） |
| `cpp/src/app/AppController.cpp` | +3 −19 | 截屏逻辑移除，`capturePrimaryScreen` 改为委托 `ScreenCapture::capturePrimaryScreen`（错误文案不变）；include 增加 `platform/ScreenCapture.h` |
| `cpp/CMakeLists.txt` | +30 −5 | 版本 `0.9.1 → 0.10.0`；四个平台源文件条目替换为 `PET_PLATFORM_SOURCES`（按 `WIN32/APPLE/else` 三分支选择目录）；新增 `ScreenCapture.h` 登记 |

### 测试 / 版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +1 −1 | `x-pet-client-version: 0.9.1 → 0.10.0` 断言同步 |
| `pet/__init__.py` | +1 −1 | `__version__ = '4.4.95'` |
| `packaging/dsh-pet.iss` | +1 −1 | `MyAppVersion "4.4.95"`（BOM 保持） |

### 未改动（行为不变的证据）

- 四个 win 实现文件、`AppController`/`PetWindow`/`main.cpp` 的 include 与调用点、全部测试用例逻辑（除版本断言一行）——六套 Qt Test 与 `--self-test` 全绿证明重构零行为变化。

## 三、实现要点

1. **公共头 + 按平台实现**：类的声明（含 `Q_OS_WIN` 条件成员、pimpl `AudioIn::Impl` 前置声明）本就平台中立，留在 `platform/`；调用方零改动。这比「每个平台各带一份头文件拷贝」少了三倍维护面。
2. **win 实现原样迁移而非重写**：Raw Input 热键是 4.4.81/4.4.84 血泪修法（`lpfnWndProc` 注册后永不改变），任何「顺手清理」都有回归风险——迁移纪律 = 内容零改动。
3. **桩的完整性与显式失败**：`RawInputHotkeys` 桩实现 `apply()` 时仍完整清空绑定状态（与真实现 `clear()` 同形），保证对象可复用；所有桩的错误文案带平台与待补实现名，用户/日志一眼可辨。
4. **ScreenCapture 三平台同 API**：当前 Qt `grabWindow` 跨平台可用，故三份实现同形；真正的平台差异（DXGI 帧率、macOS 权限、Wayland 受限）写进各文件头注释，接缝留给后续里程碑。

## 四、性能分析

- 纯结构重构，无运行期逻辑变化：无新增分配、无新增间接层调用（`capturePrimaryScreen` 的委托是单次静态分发，且仅每 4 秒限流的识屏链路调用）。
- 二进制体积与启动路径不变：部署目录 179 MB（0.9.1 为 178 MB，差异来自 windeployqt 重新收集的浮点误差级波动，文件清单一致）。
- 编译影响：非 Windows 平台不再编译 winmm/Raw Input 代码（当前开发机即 Windows，无实际收益；Linux/macOS CI 配置后可少编译 833 行 Windows 实现）。

## 五、实机运行记录

| # | 项 | 结果 |
|---|---|---|
| 1 | 真实桌面运行部署版 | `build/deploy/whale-pet-cpp.exe 0.10.0`（真实 Win32 平台、Windows 11 26H2）运行 8 秒：日志「whale-pet-cpp 0.10.0 启动」「主窗已显示 pos= 2035,1037 | 托盘= 可用 | DSH 对话窗就绪」、`libvpx-vp9 v1.17.0` 解码器加载、角色动画正常渲染；无告警、无错误，主动结束 |
| 2 | 部署目录自检 | `--self-test` **91 PASS / exit 0**（真实平台） |
| 3 | 源码离屏自检 | `--self-test` **91 PASS / exit 0**（`QT_QPA_PLATFORM=offscreen`） |

## 六、测试与验证

| # | 项 | 结果 |
|---|---|---|
| 1 | 重新配置 + 全量编译 | CMake configure OK（FFmpeg `F:/ffmpeg/8.1/lgpl-shared`、ONNXRuntime `F:/onnxruntime/1.32.0`）；Release 全量编译通过，6 个测试目标 + 主程序全部产出 |
| 2 | `pet_cpp_tests` | **35 passed / 0 failed / 1 skipped** |
| 3 | `pet_cpp_voice_tests` | **8 passed / 0 failed / 1 skipped** |
| 4 | `pet_cpp_m3b_tests` | **12 passed / 0 failed / 1 skipped** |
| 5 | `pet_cpp_m3b2_tests` | **11 passed / 0 failed / 1 skipped** |
| 6 | `pet_cpp_m3c1_tests` | **13 passed / 0 failed** |
| 7 | `pet_cpp_m3c2_tests` | **11 passed / 0 failed** |
| 8 | Python ruff | `All checks passed!`（pet / tests / scripts） |
| 9 | Python 全量并行 pytest | 372 文件 / 7508 用例 → **7493 passed / 0 failed / 15 skipped / 0 errors**（153.5 s，并发 8） |
| 10 | PR 报告纪律测试 | `tests/test_pr_report_discipline.py` 全绿（本报告按模板齐备八章） |

## 七、已知限制与后续

- Linux/macOS 目前是**显式失败桩**：语音、录音、音效、全局热键四类能力不可用（报错文案明确）。真实实现（ALSA/PulseAudio、CoreAudio、X11 XGrabKey / Wayland portal、CGEventTap）留待三端出包前补齐（T9 的前置项）。
- `ScreenCapture` 当前三平台均为 Qt `grabWindow`：Windows DXGI Desktop Duplication（帧率/多屏一致性）为可选优化，接缝已留。
- M4 其余任务包：T8 配置全量迁移（旧 `config.json` 兼容导入）、T9 三端打包与瘦身（FFmpeg 5 DLL 126 MB + ONNXRuntime 20.6 MB 精简评估；`resources/rapidocr_models` 随包 + sha256 校验）。
- 真机待确认项不变（M3b/M3c 遗留）：物理热键、语音听感、报时/节日/抽签、看看屏幕/截图提问全链人感。

## 八、风险与回滚

- 风险极低：win 实现内容零改动、调用方零改动，全部既有测试原样通过。
- 回滚：`git revert` 本轮单笔提交即可整体恢复原 `platform/` 平铺结构（CMake 回到固定四个源文件条目）。
