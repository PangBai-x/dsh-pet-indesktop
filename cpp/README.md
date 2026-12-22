# 鲸鱼娘桌宠 · C++ (Qt 6) 重构版

这里是桌宠本体的 C++ 重构目录（**只重构桌宠**；插件 `dsh-pet-suite` 不在此范围）。
旧 Python 版仍完整保留在仓库根（`pet/`、`tests/`、`scripts/` 等），两者**并存**：
本目录独立 CMake 工程，构建与运行期数据/配置/日志/单实例锁全部分开，互不干扰；
等 C++ 版验收通过后再替换旧版（最后一步，尚未发生）。

## 现状（M0 底座，2026-12-23）

- 透明置顶无边框主窗（不抢前台焦点、不进任务栏）+ 左键拖动 + 右键菜单 + 位置记忆；
  M0 以 `assets/icon.ico` 图标占位显示（角色动画在 M1 接入）。
- 系统托盘（显示/隐藏、回到右下角、退出）；无托盘环境自动降级为仅主窗并记日志。
- 配置读写：`<dataDir>/cpp-config.json`（原子写盘；损坏/字段脏回退默认值并记日志）。
- 日志：`<dataDir>/pet-cpp-<pid>.log`（含平台、Qt 版本、窗口位置、配置错误等）。
- 单实例：`<dataDir>/instance.lock`（`QLockFile`）。
- `--self-test`：离屏自检（配置读写、窗口 flags/属性、图标、日志），退出码 0/1。
- 单元测试（Qt Test）：配置默认/往返/损坏/脏字段、素材目录解析、窗口 flags 与托盘图标。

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

Qt 安装说明：`aqtinstall 3.3.0` 尚不认识 Qt 6.12 的仓库新布局（会找
`qt6_6121/qt6_6121/Updates.xml`，实际是 `qt6_6121/qt6_6121_msvc2022_64/Updates.xml`），
本次是按 Qt 在线仓库 `Updates.xml` 的归档直下 + 解压到 `F:\Qt\6.12.1\msvc2022_64`。
Qt 6.12 LTS 与项目 AGPL-3.0-or-later 兼容，按 **LGPLv3 动态链接**使用（发布时
`windeployqt` 随包带 DLL 并附 Qt 许可声明）。

## 构建与测试

```powershell
$cmake = "D:\IDEA\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
cd F:\code\鲸鱼娘\vendor\dsh-pet-indesktop\cpp

# 配置（VS 2026 生成器自动定位 MSVC/SDK，无需 vcvars）
& $cmake -S . -B build -G "Visual Studio 18 2026" -A x64 `
  -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON

# 编译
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

部署（M0 已验证 `windeployqt` 可产出独立可运行目录，体积约 32 MB）：

```powershell
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw `
  --dir build\deploy build\Release\whale-pet-cpp.exe
Copy-Item build\Release\whale-pet-cpp.exe build\deploy\
```

注意：`windeployqt` 只带 `platforms/qwindows.dll`；离屏跑部署目录需另拷
`qoffscreen.dll`，或直接用默认 windows 平台跑 `--self-test`（不会显示窗口）。

## 目录结构

```
cpp/
├─ CMakeLists.txt          # 静态库 pet_cpp_core + 可执行 whale_pet_cpp + 测试 pet_cpp_tests
├─ src/
│  ├─ main.cpp             # 参数解析、日志、单实例、--self-test、进入事件循环
│  ├─ core/                # 与 UI 无关的基础设施（后续语音/DSH/OCR 服务也挂这里）
│  │  ├─ Paths.*           # 数据目录 / 素材目录解析、平台描述
│  │  ├─ Config.*          # Config 结构 + 容错 JSON 读写（cpp-config.json）
│  │  └─ Logging.*         # Qt 消息处理器 → 文件 + stderr
│  ├─ ui/
│  │  └─ PetWindow.*       # 透明置顶无边框主窗：占位绘制/拖动/右键菜单/位置恢复
│  ├─ app/
│  │  └─ AppController.*   # 配置 + 主窗 + 托盘 + 位置保存
│  └─ platform/            # （预留）win32 / linux / macos 平台层
└─ tests/
   └─ test_core.cpp        # Qt Test 单测
```

## 路线图

| 里程碑 | 内容 | 状态 |
|---|---|---|
| M0 | 工程底座：CMake/Qt 6.12、配置/日志/单实例、透明置顶主窗、托盘、单测、部署冒烟 | ✅ 本次落地 |
| M1 | 角色动画渲染：webm 逐帧解码（FFmpeg 或 QtMultimedia）、frameseq 缓存兼容、点击/拖拽物理、点击互动门禁、气泡、点击自言自语与点击音效（winmm） | 待做 |
| M2 | 全局热键（Raw Input 主通道 + 旧通道回退，沿用 4.4.81/4.4.84 修法）、设置页、档/角色/会话、AI 对话与文件解读、DSH HTTP/SSE 桥接 | 待做 |
| M3 | 语音：DSH TTS 主链 + **保留本地 edge 兜底（选 A：桌宠不依赖 DSH 在线；QtWebSockets + SSML + token）** + QtMultimedia/winmm 播放；OCR（onnxruntime C++ + rapidocr 模型 `resources/rapidocr_models`）；报时/节日/每日一签/主动唤醒 | 待做 |
| M4 | 主动识屏与截屏（Win32 DXGI，后续平台层）、上下文/配置全量迁移（兼容导入旧 `config.json`）、三端打包（Windows Inno、Linux、macOS）与 CI | 待做 |

## 约束

- **不动旧 Python 版**：并存期间 `pet/`、`tests/`、Python 打包脚本保持原样；改 C++ 只在本目录。
- 平台专属代码一律收敛到 `src/platform/`，核心保持可跨平台（Linux/macOS 后续出包）。
- 新增第三方二进制/库需同步 `THIRD_PARTY_NOTICES.md` 与打包脚本。
- 涉及 fork 行为的改动按桌宠仓纪律记入 `docs/fork-deltas-archive.md`（R32 起追加）并跑 `scripts/ledger_index.py`。
