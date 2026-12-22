# 鲸鱼娘桌宠 · C++ (Qt 6) 重构版

这里是桌宠本体的 C++ 重构目录（**只重构桌宠**；插件 `dsh-pet-suite` 不在此范围）。
旧 Python 版仍完整保留在仓库根（`pet/`、`tests/`、`scripts/` 等），两者**并存**：
本目录独立 CMake 工程，构建与运行期数据/配置/日志/单实例锁全部分开，互不干扰；
等 C++ 版验收通过后再替换旧版（最后一步，尚未发生）。

## 现状（M2b-2：图片附件、文件解读、会话缺失自愈，2026-12-23）

- **角色动画**：直接解 `assets/characters/dafeiyu/videos/<分类>/*.webm`（VP9 + alpha，
  640×360 @24 fps），保留透明通道；按 0.72 缩放绘制（窗口 461×259）。
  `facing=right` 时水平镜像（绘制与透明区命中同步镜像）。
  解码在后台线程（FFmpeg `libvpx-vp9`，单线程），GUI 线程按素材 fps 取帧。
- **交互**：
  - 左键只在角色不透明像素（alpha ≥ 16）上生效；透明区不响应；
  - 拖动（位移 ≥ 5px）= 移动窗口 + 播拖拽悬空动画，松开回待机并保存位置；
  - **拖拽物理**（`drag_physics`，默认关）：开时窗口以过阻尼弹簧跟随鼠标
    （k=200 / c=30，16 ms tick）并记录 0.15 s 轨迹；松手按 `throw_strength`
    （gentle 3600 / standard 4800 / strong 7200 / crazy 9000 px/s 软上限）
    估算初速，≥500 px/s 进入抛掷：重力 1400 px/s²、边界反弹（恢复 0.68）、
    地面摩擦 2.5/s、低速截止，落地静止后保存位置并回待机；低于死区原地放下；
  - 点击（未移动）= 随机播一条 `click/` 回应 + `assets/sounds/click.wav` 音效
    （winmm waveOut 按样本缩放 `click_sound_volume` 0–100，真正生效）；
    可开 `click_show_self_talk` 再弹头顶气泡（默认台词五句、时长 3.2s）；
  - **点击互动门禁**：点击回应未结束（动画没播完 或 气泡还在屏上）时再次点击忽略；
- **待机行为链**（待机动画每播完一圈掷骰，概率与旧 Python 版一致）：
  30% 待机 / 10% 转向（`turn/` 播完才翻转朝向）/ 40% 随机动作（`random/` 一次性）/
  20% 自动走动（`move/`）。待机/转向按中线滞回带（可达界宽 × 7%）纠正朝向——
  朝向只跟随移动与转向，不由随机数翻转；`no_move` 跳过移动分支（概率并入动作）。
  走动：按屏幕可用区与角色 `body_box` 算身体可达界，按边缘可达性选方向，
  目标位移 [60, 240]px 且不越界；步幅取 `videos/move_strides.json`（缺省
  120px × 0.72 缩放）做整圈量化，位置由解码帧号与圈内逐帧位移曲线驱动
  （移动速度 = 步态速度，不打滑），到位保存位置。
- **自动自言自语**：`self_talk_enabled` 时按 [min, max] 秒随机排程（5–3600，
  max ≥ min），到点（可见、非点击/拖拽/抛掷中且门禁空闲）弹一条随机台词气泡，
  下次间隔追加气泡时长；配置重载/显示时重新排程，隐藏时停表。
- **设置页**（托盘或右键菜单「设置…」）：角色、点击音效开关/音量、点击自言自语、
  自动自言自语（开关/最小最大间隔/气泡时长/台词编辑，留空回退默认五句，单句
  截 120 字去重）、拖拽物理/甩出力度/禁止自动走动；保存原子写回
  `cpp-config.json` 并实时应用到主窗（窗口位置/朝向以主窗实时值为准，不被
  设置页打开期间的旧快照覆盖）；保存失败弹窗显式提示。
- **DSH 连接与对话（M2b-1）**：
  - 配置 `chat.dsh`（嵌套形状与旧 Python `config.json` 同形）：`enabled` /
    `base_url`（默认 `http://127.0.0.1:3001`，旧默认 `:3080` 自动迁移）/ `token` /
    `entry`（默认 `pet-ai`）；`chat.enabled` 为总开关。未启用时对话入口显式提示
    「还没连接 DSH：请先到「设置 → DSH 连接」打开「启用 DSH 原生后端」」，无本地模型回退。
  - `core/DshProtocol.*`（纯函数）：SSE 增量帧解析（`event:`/`data:` + 空行成帧、
    CRLF 容忍、注释丢弃、跨切片缓冲）、事件映射（`token` 正文增量 / `tool` 活动行 /
    `done` 回合结束 / `error` 显式失败）、历史投影（跳过 tool/空行、附件 `[图片 名]` 占位）、
    地址与入口归一化、HTTP 错误消息提取（优先插件 `{ok:false,error:{code,message}}`）。
  - `core/DshClient.*`（Qt Network 异步）：`POST /pet/v1/sessions` 解析并缓存入口会话
    （返回 sessionId / 标题 / 档名 / 角色卡名）；`POST /pet/v1/sessions/{id}/messages` 发
    最新一条用户文本（`client_msg_id` 幂等键）并消费 SSE；`GET .../messages` 拉历史；
    `cancelStream()` 主动停止（不算故障）；重复发送（JSON `{duplicate:true}`）按
    `streamFinished("duplicate")` 处理；无 `done` 断流、HTTP 错误、连接失败全部显式报错。
  - `ui/ChatWindow.*` 对话窗（托盘 / 右键菜单「打开对话…」）：标题栏显示连接状态与
    「档 · 角色 · 会话标题」，转写区呈现历史/用户消息/流式回复/工具活动行/错误提示，
    输入框 Enter 发送、忙时禁用并显示「停止」；打开即拉历史（正在回复时不覆盖）。
  - 设置页新增「DSH 连接」区：启用开关、地址、口令（密码框）、对话入口；保存归一化
    并实时更新客户端连接（改地址/口令会清空会话缓存）。
- **M2b-2（图片附件、文件解读、会话缺失自愈）**：
  - **图片附件**：对话窗可拖入图片文件（png/jpg/jpeg/webp/gif）、「图片…」按钮选择、
    Ctrl+V 粘贴剪贴板图片，最多 5 张、单张 ≤10 MB；显示「已附加图片：…」，发送时
    逐张 `POST /pet/v1/sessions/{id}/attachments` 上传后把引用随 `messages.attachments`
    发出（纯图消息文本兜底「请看看这张图片。」——插件要求 text 非空）。
  - **文件解读**：拖文本类文件到对话窗或桌宠主窗（或「图片…」选文本文件）→ `core/FileInterpret.*`
    有界读取并拼装「文件清单 + 代码块内容 + 解读指令」，固定发到 `pet-files` 入口（D126，插件
    单列「桌宠·文件识别」会话）；正文预算 18,000 字（插件 `MAX_TEXT` 20,000 的余量），超预算/读不出
    的文件显式提示未读取；`file_interpret.enabled` 开关（设置页 DSH 连接区）。
  - **会话缺失自愈**：发消息或拉历史遇到 404 /「会话不在 pet 映射中」时，走两段式
    `POST /pet/v1/admin/bindings {op:forget-session}`（自动带 confirmCode 重发）重置该入口会话映射，
    清缓存后重新解析并重试一次；仍失败才显式报错。
  - **真实插件对齐**：真实插件 `POST /pet/v1/sessions` 的 `slot` 是 id 字符串（不是对象），
    档名改由 `GET /pet/v1/sessions` 总览补查；按入口分别缓存标题/档名/角色卡名，
    切换入口（pet-ai ↔ pet-files）时标题栏随之切换。
- **气泡**：`SpeechBubble`（圆角白底 + 小尾巴，自动换行、贴屏内、跟随桌宠），
  自带 `holdAutoHide()` / `releaseAutoHide()` 暂停/恢复自动隐藏剩余倒计时——
  4.4.83 的「语音生成/朗读期间气泡不先消失」机制保留，M3 语音直接接。
- **配置**：`<dataDir>/cpp-config.json` 新增 `drag_physics`、`throw_strength`、
  `no_move`、`self_talk_min_interval`、`self_talk_max_interval`、`facing`
  （键名与旧 Python `config.json` 一致，便于最后切换导入；脏值回退默认/越界夹取）；
  M2b 起 `chat` / `chat.dsh` / `file_interpret` 也按旧版嵌套形状落盘。
- **日志**：`<dataDir>/pet-cpp-<pid>.log`；单实例：`<dataDir>/instance.lock`。
- `--self-test`：离屏自检 **64 项**（配置/行为字段、DSH 配置与旧端口迁移、SSE 帧/事件映射/历史投影/错误提取、文件解读拼装与图片附件限制、对话窗、素材索引与步幅、首帧解码/alpha、
  窗口 flags/尺寸、气泡显示/暂停/恢复、物理初速/抛掷静止、移动可达界/量化/曲线进度、
  自言自语排程、托盘图标、日志），退出码 0/1。
- 单元测试（Qt Test）：**36 项**（含 init/cleanup；M2a 新增 8 个用例：行为配置往返与脏值、
  移动步幅/曲线加载、物理初速估算与抛掷静止、移动可达界/量化/逐帧进度、主窗
  转向→随机动作→自动走动、自动自言自语到点弹气泡、拖拽物理快甩抛出/慢拖放下、
  设置页发回配置；DSH 协议/配置/假服务器端到端 SSE 与错误路径/对话窗/设置页 DSH 字段；
  M2b-2：图片上传与附件引用、会话缺失两段式自愈重试、文件解读拼装/预算/空文件、`file_interpret` 配置；
  另有 `PET_CPP_DSH_URL` 门控的真实 DSH 联调用例（默认跳过；设 `PET_CPP_DSH_SEND` 才真的发消息））。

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
  `avfilter`/`avdevice`。部署目录当前约 **158 MB**（Qt ~30 MB + FFmpeg ~126 MB）。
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

部署（M2b-2 已产出独立可运行目录约 158 MB，含 `Qt6Network.dll`）：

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
│  │  ├─ CharacterLibrary.*# 角色素材索引（idle/click/drag/turn/move/random、manifest、move_strides）
│  │  ├─ Physics.*         # 拖拽弹簧 / 松手初速估算 / 抛掷积分与边界反弹（纯函数）
│  │  ├─ DshProtocol.*     # DSH /pet/v1 纯协议：SSE 帧解析/事件映射/历史投影/地址归一化
│  │  ├─ DshClient.*       # DSH HTTP+SSE 客户端（Qt Network）：会话解析/发消息/附件上传/历史/取消/缺失自愈
│  │  ├─ FileInterpret.*   # 文件解读：文本后缀白名单/有界读取/预算拼装/图片类型判定
│  │  └─ Movement.*        # 漫游可达界 / 朝向滞回 / 步幅量化 / 逐帧位移进度（纯函数）
│  ├─ platform/
│  │  └─ SoundPlayer.*     # 音效播放（Windows winmm waveOut 直放 16-bit PCM WAV + 样本音量；其余平台回退）
│  ├─ ui/
│  │  ├─ PetWindow.*       # 透明置顶无边框主窗：动画/命中/点击/拖拽物理/待机动作池/自言自语
│  │  ├─ SpeechBubble.*    # 头顶气泡：自动隐藏 + hold/release 暂停恢复
│  │  ├─ SettingsDialog.*  # 设置页（角色/音效/自言自语/行为/DSH 连接）
│  │  └─ ChatWindow.*      # 对话窗（历史/流式回复/工具活动/错误提示/发送与停止/图片附件/文件拖放）
│  └─ app/
│     └─ AppController.*   # 配置 + 主窗 + 托盘 + 设置页 + 对话窗/DSH 客户端 + 位置/朝向保存
└─ tests/
   └─ test_core.cpp        # Qt Test 单测（36 项，含假 DSH 服务器与真实 DSH 门控用例）
```

## 路线图

| 里程碑 | 内容 | 状态 |
|---|---|---|
| M0 | 工程底座：CMake/Qt 6.12、配置/日志/单实例、透明置顶主窗、托盘、单测、部署冒烟 | ✅ 4.4.85 |
| M1 | 角色动画渲染（webm VP9+alpha / FFmpeg libvpx-vp9、后台线程解码、循环/一次性）、透明区命中、点击回应、拖拽悬空动画、点击互动门禁、头顶气泡（含 hold/release）、点击自言自语与点击音效（winmm） | ✅ 4.4.86 |
| M2a | 待机动作池（转向/随机动作/自动走动 + 漫游可达界与步幅量化/逐帧曲线）、拖拽惯性物理（弹簧跟随/初速估算/抛掷弹跳）、自动自言自语节奏、设置页（角色/音效音量/自言自语/行为）、点击音效按样本音量（winmm waveOut） | ✅ 4.4.87 |
| M2b-1 | DSH 连接配置（`chat.dsh`）、`DshProtocol`/`DshClient`（会话解析、SSE 流式、历史、取消、错误显式）、对话窗（档/角色/会话标题、流式回复、工具活动）、设置页 DSH 连接区、托盘/右键「打开对话…」 | ✅ 4.4.88 |
| M2b-2 | 图片附件上传（`/attachments` + `messages.attachments`，拖入/选择/粘贴）、文件解读（文本文件 → `pet-files` 入口流式解读，18,000 字预算）、会话缺失自愈（两段式 `forget-session` 重置后重试）、真实插件 `slot` 为 id 字符串的档名总览补查 | ✅ 4.4.89 |
| M3 | 语音：DSH TTS 主链 + **保留本地 edge 兜底（选 A：桌宠不依赖 DSH 在线；QtWebSockets + SSML + token）** + 音频播放（含音量、duck 音效）；**全局热键（Raw Input 主通道 + 旧通道回退，沿用 4.4.81/4.4.84 修法；动作：看看屏幕/截图提问/语音三件套）**；OCR（onnxruntime C++ + rapidocr 模型 `resources/rapidocr_models`）；报时/节日/每日一签/主动唤醒 | 待做 |
| M4 | 主动识屏与截屏（Win32 DXGI，后续平台层）、上下文/配置全量迁移（兼容导入旧 `config.json`）、三端打包（Windows Inno、Linux、macOS）与 CI（含精简 FFmpeg / 许可文件随包） | 待做 |

> 与 M0/M1 路线图的差异：原 M2 把「全局热键」和「档/会话/DSH 桥接」都列在一起。热键的五个动作
> （看看屏幕、截图提问、语音录音/发送/截图发送）全部依赖 M3 的语音与 OCR/截图能力，
> 所以在 M3 与动作一起接入；M2 拆成 M2a（行为、设置、音效）、M2b-1（DSH 连接/桥接/对话窗）与
> M2b-2（文件解读/图片附件/自愈）。档与角色卡本体由 DSH 插件管理，桌宠只显示 `sessions` 响应里的档名/角色卡名/标题。

### M2b-2 已知限制

- 文件解读/图片附件/会话自愈按旧 Python 口径对齐，但文件解读正文预算改为 18,000 字（插件 `MAX_TEXT`
  20,000；旧 Python 200,000 会被当前插件 `text-too-large` 拒收）；不支持 PDF/Word 等二进制文档。
- 对话窗只拉最近 50 条历史（未做上拉分页）；口令明文存 `cpp-config.json`（尚未接系统钥匙串）。
- 本机 DSH 若只监听局域网地址（如 `192.168.1.170:3001`），设置里的 DSH 地址要填该地址而不是默认
  `127.0.0.1:3001`（默认口径与旧 Python 版一致）。- 全局热键未接（随 M3 语音/OCR/截图动作一起）。
- 与真实 DSH 插件的真机联调尚未进行（协议按插件 `api.ts` 与旧 Python 客户端对齐，单测用假服务器覆盖）。
- 设置页是 Qt 原生控件的朴素表单（未复刻旧 Python 设置页的分页/主题/搜索），无热键页。
- 抛掷边界按整窗矩形限制在屏幕可用区（旧 Python 版按角色身体框）；未接弹弓与「静止放手下落」开关。
- 走动/动作位置只由解码帧推进（无帧间补点外推）；`events/` 不进主宠。
- 点击音效仅支持 PCM WAV（8/16-bit，单/双声道）；`assets/sounds/duck/*.mp3` 与多音效池未接。
- 设置页是 Qt 原生控件的朴素表单（未复刻旧 Python 设置页的分页/主题/搜索），无热键页。
- 隐藏到托盘时停表并收气泡；隐藏期间若正在走动/动作会中止（恢复显示时回待机）。
- 包体 158 MB 中 FFmpeg 占 126 MB，M4 打包前评估精简自编译或换 libvpx 直连。

## 约束

- **不动旧 Python 版**：并存期间 `pet/`、`tests/`、Python 打包脚本保持原样；改 C++ 只在本目录。
- 平台专属代码一律收敛到 `src/platform/`，核心保持可跨平台（Linux/macOS 后续出包）。
- 新增第三方二进制/库需同步 `THIRD_PARTY_NOTICES.md` 与打包脚本。
- 涉及 fork 行为的改动按桌宠仓纪律记入 `docs/fork-deltas-archive.md`（R32 起追加）并跑 `scripts/ledger_index.py`。
