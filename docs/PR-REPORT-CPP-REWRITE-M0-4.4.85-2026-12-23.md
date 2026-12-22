# PR 报告：桌宠 C++（Qt 6.12）重构底座 M0——独立 cpp/ 工程、透明置顶主窗与托盘、配置/日志/单测（fork 4.4.85，2026-12-23）

## 一、问题与根因

用户口径：「保留现在的，新建一个文件夹在里面进行c++的重构。我测完没问题再完全清除旧的，用C++版的」「只重构桌宠」；并确认两条设计口径：① 本地 edge 兜底保留（「a 更合适吧，毕竟桌宠不一定要连 dsh」，即 C++ 版 TTS = DSH 插件主链 + 桌宠本地 edge 兜底，需 QtWebSockets 实现 edge 客户端）；② Qt 用 **6.12 LTS**。

**本步目标**：不动旧 Python 版，在桌宠仓内新建 `cpp/` 独立 CMake/Qt 6 工程，先落地可编译、可部署、带单测与自检的 M0 底座，作为后续里程碑（动画/交互/热键/设置/DSH/语音/OCR/打包）的共同基座。

**环境事实（2026-12-23 实测，用户更新 VS 后复核）**：
- VS Community 2026 由 18.10 升至 **18.13.12514.329**；MSVC **14.52.37025**（v145）；Native Desktop 工作负载、CMake 项目、vcpkg、Windows 11 SDK 10.0.26100 均在（SDK 在 `D:\Windows Kits\10`）；CMake **4.3.1-msvc1**、Ninja **1.13.2**（VS 自带目录，不在 PATH）。
- Qt 未装 → 在线仓库实测 6.12.1 的 Windows 包为 `qt6_6121_msvc2022_64`（v143 ABI，MSVC 14.52 可链接）；`aqtinstall 3.3.0`（最新）仍按旧布局找 `qt6_6121/qt6_6121/Updates.xml`（404）而失败 → 改按 `Updates.xml` 归档直下并解压到 `F:\Qt\6.12.1\msvc2022_64`（qtbase/qtsvg/qttools/qtmultimedia/qtwebsockets/qtimageformats，约 918 MB 解压后）。核对 `Qt6MultimediaDependencies.cmake`：`Qt6::Multimedia` 仅依赖 Core/Gui/Concurrent/Network，**不需要 qtdeclarative/Quick**（仅 `Qt6MultimediaQuick.dll` 需要，不部署）。
- GitHub 直连现为 200（此前 000）；F 盘 73 GB 可用。

**M0 交付**：CMake 工程（静态库 `pet_cpp_core` + GUI 可执行 `whale-pet-cpp.exe` + 控制台测试 `pet_cpp_tests.exe`）；程序参数/日志/单实例/配置读写/素材定位；透明置顶无边框 Tool 主窗（`WindowDoesNotAcceptFocus`、`WA_TranslucentBackground`、图标占位绘制、拖动、右键菜单、位置记忆）；系统托盘（显示/隐藏、回到右下角、退出，无托盘降级）；`--self-test` 离屏自检；Qt Test 单测（6 个用例）；`windeployqt` 部署验证（32 MB 独立目录可启动自检通过）。

**关键设计决定（并存期）**：
- 数据目录独立：Windows `%APPDATA%\dsh-pet-cpp`（旧 Python 版 `dsh-pet-standalone`），配置文件名 `cpp-config.json`、日志 `pet-cpp-<pid>.log`、单实例锁 `instance.lock` 都在各自目录，两边可同时运行互不干扰；支持 `--data-dir` / `DSH_PET_CPP_DATA_DIR` 覆盖。
- 素材只读复用仓根 `assets/`（`--assets-dir` > `DSH_PET_CPP_ASSETS` > exe 旁 `assets` > 向上逐级查找 `characters/dafeiyu/videos/manifest.json`）；旧版及素材不动。
- 版本号按桌宠仓纪律 `4.4.84`→`4.4.85`（Python 源码未改；C++ 工程自身 `project(VERSION 0.1.0)`）。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `cpp/CMakeLists.txt`（新） | Qt 6.12 `Core Gui Widgets`（测试加 `Test`）、C++20；`pet_cpp_core` 静态库 → `whale_pet_cpp`（WIN32，输出 `whale-pet-cpp`）→ `pet_cpp_tests`（控制台子系统，以便 QtTest 输出）；MSVC `/W4 /permissive- /utf-8 /Zc:__cplusplus`；`PET_CPP_VERSION` 定义 |
| `cpp/src/core/Paths.h/.cpp`（新） | 数据目录（`%APPDATA%/dsh-pet-cpp` 或 AppDataLocation，参数/环境变量覆盖）、素材目录探测、`executableDir()`、`platformDescription()` |
| `cpp/src/core/Config.h/.cpp`（新） | `Config{character, windowPos, clickThrough, clickSoundEnabled, clickSoundVolume}`；`Config::fromJson` 容错（脏字段回退/夹取 0-100）；`ConfigStore` `QSaveFile` 原子写盘，文件缺失=首次启动返回 true，损坏返回 false 并保留默认 |
| `cpp/src/core/Logging.h/.cpp`（新） | `qInstallMessageHandler` → `<dataDir>/pet-cpp-<pid>.log`（时间/级别/类别/消息）+ stderr 回显；`logFilePath()`、`uninstallLogging()` |
| `cpp/src/ui/PetWindow.h/.cpp`（新） | `FramelessWindowHint | WindowStaysOnTopHint | Tool | WindowDoesNotAcceptFocus`、`WA_TranslucentBackground`、`WA_ShowWithoutActivating`；280×320；`assets/icon.ico` 占位绘制 + 「C++ 重构底座 · M0」标注（缺失时显式占位）；左键拖动结束 `positionCommitted`；右键菜单（隐藏到托盘/回到右下角/退出）；`restorePosition`（仅落在现有屏幕可见区才恢复，否则默认主屏右下角） |
| `cpp/src/app/AppController.h/.cpp`（新） | 加载配置、建窗、连托盘（`isSystemTrayAvailable` 为假只记日志）、位置变更落盘、退出/切换；`aboutToQuit` 由主流程收口 |
| `cpp/src/main.cpp`（新） | `QCommandLineParser`（`--self-test`、`--assets-dir`、`--data-dir`、`--version`）；日志安装；`QLockFile` 单实例；`setQuitOnLastWindowClosed(false)`；`runSelfTest()` 14 项检查（配置读写回读、窗口 flags/属性、托盘图标、日志打开） |
| `cpp/tests/test_core.cpp`（新） | Qt Test 6 个用例：默认值、读写往返、损坏 JSON 回退、脏字段/越界夹取、素材目录解析（仓根 `assets` + 负例）、窗口 flags/透明属性/托盘图标 |
| `cpp/.gitignore`（新） | `build/`、`out/`、VS 用户文件 |
| `cpp/README.md`（新） | 重构目标与边界、M0 现状、环境要求（VS 2026 18.13 / MSVC 14.52 / CMake 4.3.1 / Qt 6.12.1 路径与获取说明）、构建/测试/部署命令、目录结构、M0–M4 路线图（M3 明确「保留本地 edge 兜底」）、约束 |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.84` → `4.4.85`（Python 行为与打包输入不变；未打包、未发 Release） |
| `AGENTS.md`、`README.md`、`docs/INDEX.md`、`docs/fork-deltas-archive.md`、`docs/fork-deltas.md`、本报告 | 现状快照（C++ 重构底座状态、版本/测试基线）、变更说明顶部条目、`cpp/README.md` 与报告登记、R32 追加段（`ledger_index.py` 重建） |

### 未改动

- `pet/`、`tests/`、Python 打包脚本、插件 `dsh-pet-suite` 一律未动；旧 Python 版仍可照常构建运行。
- 未引入 FFmpeg / onnxruntime / nlohmann-json 等后续依赖（M1/M3 接入时再拉，GitHub 走代理或直连实测）。

## 三、性能分析

- M0 仅 Qt Widgets 空壳：主窗 280×320 固定尺寸、`paintEvent` 只画一张 200px 图标；无定时器、无轮询、无后台线程。
- 产物：`whale-pet-cpp.exe` 77 KB（动态链接 Qt）；`windeployqt` 后目录 32 MB（含 Qt6Core/Gui/Network/Svg/Widgets 与平台/图片插件，`--no-translations --no-opengl-sw --no-system-d3d-compiler`）；相比 Python onedir（portable ≈350 MB）已可见量级差。
- 单测 8 项（含 init/cleanup）27 ms；`--self-test` 约 15 ms（离屏）。
- 启动时只做配置 JSON 读取、图标加载、窗口创建、托盘探测；无网络。

## 四、实机运行记录

- 2026-12-23 本机（Windows 11 26H2 x86_64 build 26300，VS 2026 18.13，MSVC 14.52.37025，Qt 6.12.1 msvc2022_64，CMake 4.3.1 VS 生成器）：
  - 配置：`cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON` 成功（10.9 s）；`--build --config Release --parallel` 成功。
  - 单测：`pet_cpp_tests.exe -o <file>,txt` → **8 passed / 0 failed / 0 skipped**（27 ms）；注：QtTest 直接向控制台输出在该 Shell 下读不到（已改测试目标为控制台子系统仍只能靠 `-o` 文件，结果文件实测 8 项）。
  - 自检：`QT_QPA_PLATFORM=offscreen whale-pet-cpp.exe --self-test --data-dir <tmp>` → 退出码 **0**，日志 17 行全 PASS（含 dataDir/assetsDir/配置读写回读/窗口 flags 4 项/透明背景/托盘图标/日志文件）。
  - 正常模式离屏冒烟（`timeout 3 ... --data-dir <tmp>`，退出 124 为超时预期）：日志「配置…角色=dafeiyu」「主窗已显示 pos=456,384」，托盘在 offscreen 下正确降级「不可用（无托盘环境）」；offscreen 插件两条良性告警（`raise()` 不支持、lib/fonts 目录，真实 Windows 平台无此问题）。
  - 部署：`windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --dir build/deploy build/Release/whale-pet-cpp.exe` 成功（deploy_exit=0，32 MB，含 `platforms/qwindows.dll` 等）；复制 exe 后 `whale-pet-cpp.exe --self-test --data-dir <tmp>`（默认 windows 平台，不显示窗口）→ 退出码 **0**，日志末行 `[self-test] OK`。
    - 踩坑记录：部署目录只有 `qwindows.dll`，带 `QT_QPA_PLATFORM=offscreen` 启动部署版会因缺 `qoffscreen.dll` 弹窗卡住（已结束进程）；离屏跑部署目录需另拷插件或直接走默认平台。
- Python 侧回归（只加新目录/版本号/文档，不改 Python 逻辑）：全量并行 372 文件 / 7490 条用例 → **7475 passed / 0 failed / 15 skipped / 0 errors**（176.2 s）；定向 `test_pr_report_discipline` / `test_packaging_keyring_notices` / `test_updater` / `test_ci_workflows` 409 passed；`ruff check pet tests scripts` 通过；`git diff --check` 与 `ledger_index.py --check`（32 轮 / 248 段）通过。
- 未做：未在真实桌面肉眼验证窗口渲染/拖动/托盘交互（留给用户；命令见 `cpp/README.md`）；未打包、未发 Release；未接动画（M1）。
