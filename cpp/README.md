# 鲸鱼娘桌宠 · C++ (Qt 6) 重构版

这里是桌宠本体的 C++ 重构目录（**只重构桌宠**；插件 `dsh-pet-suite` 不在此范围）。
旧 Python 版仍完整保留在仓库根（`pet/`、`tests/`、`scripts/` 等），两者**并存**：
本目录独立 CMake 工程，构建与运行期数据/配置/日志/单实例锁全部分开，互不干扰；
等 C++ 版验收通过后再替换旧版（最后一步，尚未发生）。

## 现状（M1：动画与点击交互，2026-12-23）

- **角色动画**：直接解 `assets/characters/dafeiyu/videos/<分类>/*.webm`（VP9 + alpha，
  640×360 @24 fps），保留透明通道；按 0.72 缩放绘制（窗口 461×259）。
  解码在后台线程（FFmpeg `libvpx-vp9`，单线程），GUI 线程按素材 fps 取帧；
  待机循环、点击回应一次性播放、拖拽悬空循环。
- **交互**：
  - 左键只在角色不透明像素（alpha ≥ 16）上生效；透明区不响应；
  - 拖动（位移 ≥ 5px）= 移动窗口 + 播拖拽悬空动画，松开回待机并保存位置；
  - 点击（未移动）= 随机播一条 `click/` 回应 + `assets/sounds/click.wav` 音效；
    可开 `click_show_self_talk` 再弹头顶气泡（默认台词五句、时长 3.2s）；
  - **点击互动门禁**：点击回应未结束（动画没播完 或 气泡还在屏上）时再次点击忽略；
  - 右键菜单（隐藏到托盘 / 回到右下角 / 退出）与系统托盘沿用 M0。
- **气泡**：`SpeechBubble`（圆角白底 + 小尾巴，自动换行、贴屏内、跟随桌宠），
  自带 `holdAutoHide()` / `releaseAutoHide()` 暂停/恢复自动隐藏剩余倒计时——
  4.4.83 的「语音生成/朗读期间气泡不先消失」机制在 C++ 侧提前备好，M3 语音直接接。
- **配置**：`<dataDir>/cpp-config.json` 新增 `click_show_self_talk`、
  `self_talk_enabled`、`self_talk_texts`、`self_talk_duration_seconds`
  （键名与旧 Python `config.json` 一致，便于最后切换导入）。
- **日志**：`<dataDir>/pet-cpp-<pid>.log`；单实例：`<dataDir>/instance.lock`。
- `--self-test`：离屏自检 **33 项**（配置、素材索引、首帧解码/alpha、窗口 flags/尺寸、
  气泡显示/暂停/恢复、托盘图标、日志），退出码 0/1。
- 单元测试（Qt Test）：**17 项**（配置含自言自语字段、素材索引、webm alpha/rewind、
  播放器循环/一次性收尾、气泡暂停、点击门禁、真实鼠标点击与抓图透明性）。

### 数据目录（并存期刻意与 Python 版隔离）

- Windows：`%APPDATA%\dsh-pet-cpp`（旧 Python 版是 `%APPDATA%\dsh-pet-standalone`）
- 其它平台：`QStandardPaths::AppDataLocation`（org `PangBai-x`、app `dsh-pet-cpp`）
- 可用 `--data-dir <dir>` 或环境变量 `DSH_PET_CPP_DATA_DIR` 覆盖。

素材目录解析顺序：`--assets-dir` > `DSH_PET_CPP_ASSETS` > 可执行文件旁 `assets/`
> 从可执行文件目录向上逐级找含 `characters/dafeiyu/videos/manifest.json` 的 `assets/`。
开发期直接复用仓根 `assets/`（只读），不复制素材。

## 环境要求（已在本机实测）

| 组件 | 版本 / 路径 |
|---|---|
| Visual Studio | Community 2026 18.13，Native Desktop 工作负载、MSVC 14.52（v145）、Windows SDK 10.0.26100 |
| CMake / Ninja | `D:\IDEA\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe`（4.3.1）、`...\Ninja\ninja.exe`（1.13.2） |
| Qt | **6.12.1 LTS**，`F:\Qt\6.12.1\msvc2022_64`（模块：qtbase、qtsvg、qttools、qtmultimedia、qtwebsockets、qtimageformats） |
| FFmpeg | **8.1 LGPL shared**，`F:\ffmpeg\8.1\lgpl-shared`（BtbN `ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip`，含 `libvpx-vp9`） |

Qt 安装说明：`aqtinstall 3.3.0` 尚不认识 Qt 6.12 的仓库新布局（会找
`qt6_6121/qt6_6121/Updates.xml`，实际是 `qt6_6121/qt6_6121_msvc2022_64/Updates.xml`），
本次是按 Qt 在线仓库 `Updates.xml` 的归档直下 + 解压到 `F:\Qt\6.12.1\msvc2022_64`。
Qt 6.12 LTS 与项目 AGPL-3.0-or-later 兼容，按 **LGPLv3 动态链接**使用（发布时
`windeployqt` 随包带 DLL 并附 Qt 许可声明）。

### FFmpeg 开发包（M1 新增，解动画透明通道必需）

- **为什么要它**：角色 webm 的透明通道是 VP9 alpha。QtMultimedia 的
  `QMediaPlayer`/`QVideoSink` 实测会丢 alpha（角落像素 alpha=1、黑底），且 Qt 自带的
  精简 `avcodec-63.dll` 不含 libvpx。FFmpeg 的 `libvpx-vp9` 解码器能完整保留 alpha。
- **来源**：
  `https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/latest/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip`
  （约 78 MB，解压到 `F:\ffmpeg\8.1\lgpl-shared`，保留 `bin/ include/ lib/`）。
- **验证**：`F:\ffmpeg\8.1\lgpl-shared\bin\ffmpeg.exe -hide_banner -decoders | findstr libvpx-vp9`
  应输出 `libvpx-vp9`（本机 `libvpx v1.17.0`）。
- **CMake 定位**：`-DPET_FFMPEG_ROOT=<路径>` > 环境变量 `FFMPEG_ROOT` > 默认
  `F:/ffmpeg/8.1/lgpl-shared`（不存在则配置阶段直接报错提示）。
- **随包运行库**：只拷 5 个 DLL（`avcodec-62` / `avformat-62` / `avutil-60` /
  `swscale-9` / `swresample-6`，合计约 126 MB）到可执行文件旁；不拷
  `avfilter`/`avdevice`。部署目录当前约 **157 MB**（Qt ~30 MB + FFmpeg ~126 MB）。
- **许可**：该构建启用了 `--enable-version3`，属 **LGPL-3.0-or-later**；动态链接使用，
  与项目 AGPL-3.0-or-later 兼容。部署/打包时须随包携带 `FFmpeg-LICENSE.txt`
  （取自 `F:\ffmpeg\8.1\lgpl-shared\LICENSE.txt`）与 `THIRD_PARTY_NOTICES.md` 第 9 节。

## 构建与测试

```powershell
$cmake = "D:\IDEA\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
cd F:\code\鲸鱼娘\vendor\dsh-pet-indesktop\cpp

# 配置（VS 2026 生成器自动定位 MSVC/SDK；FFmpeg 默认 F:/ffmpeg/8.1/lgpl-shared）
& $cmake -S . -B build -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON

# 编译（POST_BUILD 自动把 5 个 FFmpeg DLL 拷到 Release 目录）
& $cmake --build build --config Release --parallel

# 单测（QtTest 直接在控制台打印在 Windows 不稳定，建议 -o 写文件看结果）
$env:QT_QPA_PLATFORM = "offscreen"
$env:PATH = "F:\Qt\6.12.1\msvc2022_64\bin;$env:PATH"
.\build\Release\pet_cpp_tests.exe -o C:\Users\13307\AppData\Local\Temp\petcpp_test.txt,txt
Get-Content C:\Users\13307\AppData\Local\Temp\petcpp_test.txt

# 自检（离屏）
.\build\Release\whale-pet-cpp.exe --self-test
# 正常运行（真实桌面）
.\build\Release\whale-pet-cpp.exe
```

部署（M1 已产出独立可运行目录约 157 MB）：

```powershell
$env:PATH = "F:\Qt\6.12.1\msvc2022_64\bin;$env:PATH"
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
  --dir build\deploy build\Release\whale-pet-cpp.exe
Copy-Item build\Release\whale-pet-cpp.exe build\deploy\
Copy-Item build\Release\avcodec-62.dll, build\Release\avformat-62.dll, `
  build\Release\avutil-60.dll, build\Release\swscale-9.dll, `
  build\Release\swresample-6.dll build\deploy\
Copy-Item F:\ffmpeg\8.1\lgpl-shared\LICENSE.txt build\deploy\FFmpeg-LICENSE.txt
```

注意：`windeployqt` 只带 `platforms/qwindows.dll`；离屏跑部署目录需另拷
`qoffscreen.dll`（且离屏插件没有字体目录，气泡中文会显示方块，仅测试环境现象），
真实桌面平台运行 `--self-test` 或直接启动都正常。

## 目录结构

```
cpp/
├─ CMakeLists.txt          # 静态库 pet_cpp_core + 可执行 whale_pet_cpp + 测试 pet_cpp_tests
├─ src/
│  ├─ main.cpp             # 参数解析、日志、单实例、--self-test、进入事件循环
│  ├─ core/                # 与 UI 无关的基础设施（后续语音/DSH/OCR 服务也挂这里）
│  │  ├─ Paths.*           # 数据目录 / 素材目录解析、平台描述
│  │  ├─ Config.*          # Config 结构 + 容错 JSON 读写（cpp-config.json）
│  │  ├─ Logging.*         # Qt 消息处理器 → 文件 + stderr
│  │  ├─ WebmClip.*        # FFmpeg(libvpx-vp9) 同步解码器，RGBA8888 保留 alpha
│  │  ├─ ClipPlayer.*      # 后台线程解码 + 有界队列 + GUI 定时取帧（循环/一次性）
│  │  └─ CharacterLibrary.*# 角色素材索引（idle/click/drag/turn/move/random + manifest）
│  ├─ platform/
│  │  └─ SoundPlayer.*     # 音效播放（Windows winmm PlaySoundW；其余平台回退）
│  ├─ ui/
│  │  ├─ PetWindow.*       # 透明置顶无边框主窗：动画绘制/alpha 命中/拖动/点击/门禁
│  │  └─ SpeechBubble.*    # 头顶气泡：自动隐藏 + hold/release 暂停恢复
│  └─ app/
│     └─ AppController.*   # 配置 + 主窗 + 托盘 + 位置保存 + 退出收口
└─ tests/
   └─ test_core.cpp        # Qt Test 单测（17 项）
```

## 路线图

| 里程碑 | 内容 | 状态 |
|---|---|---|
| M0 | 工程底座：CMake/Qt 6.12、配置/日志/单实例、透明置顶主窗、托盘、单测、部署冒烟 | ✅ 4.4.85 |
| M1 | 角色动画渲染（webm VP9+alpha / FFmpeg libvpx-vp9、后台线程解码、循环/一次性）、透明区命中、点击回应、拖拽悬空动画、点击互动门禁、头顶气泡（含 hold/release）、点击自言自语与点击音效（winmm） | ✅ 4.4.86 |
| M2 | 全局热键（Raw Input 主通道 + 旧通道回退，沿用 4.4.81/4.4.84 修法）、设置页、档/角色/会话、AI 对话与文件解读、DSH HTTP/SSE 桥接、移动/转向/随机动作池与拖拽物理、自动自言自语节奏 | 待做 |
| M3 | 语音：DSH TTS 主链 + **保留本地 edge 兜底（选 A：桌宠不依赖 DSH 在线；QtWebSockets + SSML + token）** + QtMultimedia/winmm 播放（含音量、duck 音效）；OCR（onnxruntime C++ + rapidocr 模型 `resources/rapidocr_models`）；报时/节日/每日一签/主动唤醒 | 待做 |
| M4 | 主动识屏与截屏（Win32 DXGI，后续平台层）、上下文/配置全量迁移（兼容导入旧 `config.json`）、三端打包（Windows Inno、Linux、macOS）与 CI（含精简 FFmpeg / 许可文件随包） | 待做 |

### M1 已知限制

- 点击音效走 `PlaySoundW`，`click_sound_volume` 暂未生效；`assets/sounds/duck/*.mp3` 未接（M3 音频引擎）。
- 拖拽为窗口直接跟随，无惯性/抛掷/落地物理；`turn/`、`move/`、`random/` 尚未播放（素材已索引）。
- `self_talk_enabled` 只持久化，自动定时自言自语未接（点击自言自语可用）。
- 本地 `frameseq/` 帧缓存（gitignore 的 Python 转换产物，未入库）不参与；直接解 webm 已满足 24 fps。
- 包体 157 MB 中 FFmpeg 占 126 MB，M4 打包前评估精简自编译或换 libvpx 直连。

## 约束

- **不动旧 Python 版**：并存期间 `pet/`、`tests/`、Python 打包脚本保持原样；改 C++ 只在本目录。
- 平台专属代码一律收敛到 `src/platform/`，核心保持可跨平台（Linux/macOS 后续出包）。
- 新增第三方二进制/库需同步 `THIRD_PARTY_NOTICES.md` 与打包脚本。
- 涉及 fork 行为的改动按桌宠仓纪律记入 `docs/fork-deltas-archive.md`（R32 起追加）并跑 `scripts/ledger_index.py`。
