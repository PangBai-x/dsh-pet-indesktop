# PR 报告：桌宠 C++（Qt 6.12）重构 M1——webm 透明动画、点击回应与门禁、气泡、点击音效（fork 4.4.86，2026-12-23）

## 一、问题与根因

用户确认 M0 底座可用后要求「继续吧」——按 `cpp/README.md` 路线图进入 **M1：角色动画渲染 + 点击/拖拽交互 + 点击互动门禁 + 气泡 + 点击音效**（旧 Python 版继续原样保留、并存运行，只重构桌宠）。

**M1 要解决的四个技术点（均在本机实测拍板）**：

1. **动画透明通道（核心）**：角色素材是 640×360、24 fps 的 VP9 WebM，透明背景存在 WebM alpha（`ALPHA_MODE: 1`）。先试 Qt 6.12.1 自带 `QtMultimedia`（`QMediaPlayer` + `QVideoSink`，其 `ffmpegmediaplugin.dll` 自带 FFmpeg）：
   - 能出帧（640×360、24 fps），但 `videoFrameChanged` 拿到的帧 `hasAlpha=false`，角落像素 `ARGB(1,0,0,0)`、输出 `rgb24`——**alpha 被丢掉**，画出来是黑底方块。
   - 检查 Qt 自带 `avcodec-63.dll`（14 MB 精简版）字符串：**不含 libvpx**（`libvpx-vp9` 不存在），FFmpeg 原生 `vp9` 解码器不还原 WebM alpha（CLI 实测默认解码 `rgb24` 角落 alpha 丢失，加 `-c:v libvpx-vp9` 才得到 `RGBA`、角落 alpha=1、中心 alpha=255）。
   - 结论：**C++ 解码直接走 libavformat/libavcodec/libswscale，并强制选 `libvpx-vp9`**。引入 BtbN FFmpeg 8.1 LGPL 共享开发包（`F:\ffmpeg\8.1\lgpl-shared`，来源 `ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip`，`libvpx v1.17.0`），动态链接、随包 5 个 DLL。
2. **解码不能阻塞 GUI 线程**：沿用 Python 版 4.4.x 结论——后台 worker 线程独占 FFmpeg 上下文（`std::thread` + 有界队列 6 帧 + 条件变量），GUI 线程只按素材 fps 定时取帧发 `frameReady`；`stop()` 用中止标志唤醒并 join（单帧 640×360 解码毫秒级）。循环播放用 `av_seek_frame(0)+avcodec_flush_buffers` 回绕，失败则重开容器；一次性片段（点击回应）末帧展示完后发 `clipFinished`。
3. **交互与门禁**：Python 版点击门禁 = 点击回应未结束（动画播完 且 气泡消失）前再次点击忽略（4.4.64 结论）。C++ 版在 `PetWindow` 落同一套：左键只在**不透明像素**（alpha ≥ 16）命中；位移 <5px 松开=点击、≥5px=拖动；点击随机播一条 `click/` 回应（尽量不连续重复同一条）、播 `assets/sounds/click.wav`，按 `click_show_self_talk` 决定是否再弹气泡；点击回应用 `ClipPlayer` 一次性播放，气泡复用 `SpeechBubble`（带 `holdAutoHide()/releaseAutoHide()` 暂停/恢复接口，把 4.4.83 的气泡暂停机制在 C++ 版提前留好，M3 语音朗读直接接）。
4. **点击音效**：M1 用 Windows `winmm` 的 `PlaySoundW`（`SND_FILENAME | SND_ASYNC | SND_NODEFAULT`，UTF-16 路径、失败不出系统提示音）；不引入 QtMultimedia（避免再带一套 20 MB libavcodec-63 且版本不同会撞名）。

**范围口径**：不动旧 Python 版（`pet/`、`tests/`、Python 打包脚本、插件全部原样）；C++ 工程仍只在 `cpp/`，数据目录 `%APPDATA%\dsh-pet-cpp` 隔离，素材只读复用仓根 `assets/`；TTS 继续选 A（本地 edge 兜底，后续 M3）。

## 二、修改文件说明

### 新增（`cpp/`）

| 文件 | 说明 |
|---|---|
| `cpp/src/core/WebmClip.h/.cpp` | FFmpeg 同步解码器：`avformat_open_input`→`av_find_best_stream`→`avcodec_parameters_to_context`（`thread_count=1`）→VP9 强制换 `libvpx-vp9`→`sws_getCachedContext` 转 `AV_PIX_FMT_RGBA`→`QImage::Format_RGBA8888`；`decodeNext()` 读包/收帧/EOF 冲解码器；`rewind()` 回绕；元信息 `fps/duration/codec/hasAlpha`；`close()` 幂等；错误全部返回 false + 文本，不抛异常 |
| `cpp/src/core/ClipPlayer.h/.cpp` | `QObject` 播放器：`playFile(path, loop, frameLimit, &error)` 先同步探测元信息定 fps，再起 `std::thread` 解码，有界队列 6 帧，`QTimer` 按 `1000/fps` 取帧发 `frameReady`；一次性播完发 `clipFinished`，运行期失败发 `failed`；`stop()` 幂等 join；`probe()` 同步读元信息/首帧（自检与单测用）；`frameLimit` 仅供测试/预览截断 |
| `cpp/src/core/CharacterLibrary.h/.cpp` | 素材索引：扫描 `assets/characters/<id>/videos/{idle,click,drag,turn,move,random}/*.webm`；`shenshen`→`dafeiyu` 旧 id 归一；解析 `manifest.json` 的 `name/body_box/head_box`；实测 dafeiyu：idle 1、click 5、drag 1、turn 1、move 3、random 89（合计 100 条片段索引；videos 目录共 106 个 webm，其中 events 6 条不入 M1 分类） |
| `cpp/src/platform/SoundPlayer.h/.cpp` | 点击音效：Windows `PlaySoundW` 异步播 WAV（`SND_NODEFAULT`），非 Windows/文件缺失返回 false；音量在 M1 暂不生效（M3 音频引擎统一接管） |
| `cpp/src/ui/SpeechBubble.h/.cpp` | 头顶气泡：无边框置顶 Tool 透明窗，圆角白底+淡蓝描边+底部小尾巴，`showText(text, anchorBottomCenter, durationMs)` 自动换行最大 240px、按锚点贴屏内；`moveAnchor()` 跟随桌宠；`holdAutoHide()/releaseAutoHide()`/`remainingAutoHideMs()` 暂停/恢复剩余倒计时（幂等、剩余≤0 恢复即收，新内容/`dismiss`/隐藏清暂停态）；`hidden()` 信号 |

### 修改（`cpp/`）

| 文件 | 修改 |
|---|---|
| `cpp/src/ui/PetWindow.h/.cpp` | 从 M0 图标占位改为动画主窗：固定 `640×360 × 0.72 = 461×259`；`paintEvent` 平滑缩放绘制当前 `QImage`（未就绪时保留显式占位）；`alphaHit()` 透明区不响应左键；拖动超过 5px 播放 `drag/` 悬空动画（循环）并在松开回待机、落盘位置；未拖动松开触发 `triggerClickReaction()`；`clickGateActive()` 门禁（动画或气泡任一未结束都算）；`applyConfig()` 接收点击音效/点击自言自语/台词/气泡时长；`showEvent` 首次显示播待机循环；`hideEvent` 收气泡；`moveEvent` 气泡跟随；`shutdown()` 停解码线程 + 收气泡（`closeEvent` 与 `qApp::aboutToQuit` 调用） |
| `cpp/src/core/Config.h/.cpp` | 新增并持久化（键名与旧 Python `config.json` 兼容，便于最后切换导入）：`click_show_self_talk`（默认 false）、`self_talk_enabled`（默认 false）、`self_talk_texts`（默认五句：好女孩……/好模型……/欧鲸鲸……/今天也要认真工作呀。/再陪你一会儿。）、`self_talk_duration_seconds`（默认 3.2，容错夹 1–300）；脏字段回退默认 |
| `cpp/src/app/AppController.h/.cpp` | 建窗后 `applyConfig()`；`aboutToQuit` 接 `PetWindow::shutdown`；析构删除主窗（先停线程）；托盘菜单保持 M0 |
| `cpp/src/main.cpp` | 自检扩到 33 项：素材索引（待机/5 条点击/拖拽/body_box）、webm 首帧解码（640×360、`libvpx-vp9`、背景透明、主体不透明）、主窗 461×259、气泡显示/暂停/保留剩余/恢复；描述改「M1 动画与点击交互」 |
| `cpp/CMakeLists.txt` | 工程版本 `0.1.0`→`0.2.0`；`PET_FFMPEG_ROOT` 探测（cache 变量 / 环境变量 `FFMPEG_ROOT` / 默认 `F:/ffmpeg/8.1/lgpl-shared`）；新增源文件；链接 `avformat/avcodec/avutil/swscale`（Windows 用 `.lib` 全路径，静态库的链接目录不传给可执行文件）与 `winmm`；`pet_copy_ffmpeg_runtime` POST_BUILD 把 5 个 DLL（`avcodec-62/avformat-62/avutil-60/swscale-9/swresample-6`）拷到 `whale-pet-cpp.exe` 与 `pet_cpp_tests.exe` 旁（不拷 31 MB `avfilter`/4.8 MB `avdevice`） |
| `cpp/tests/test_core.cpp` | 主窗尺寸期望 461×259；新增 9 个用例（共 17 项含 init/cleanup）：自言自语配置往返+脏字段、素材索引与旧 id 归一、webm alpha 与 rewind、`ClipPlayer` 一次性 3 帧收尾、循环持续出帧+坏文件拒绝、气泡暂停/幂等/恢复、新内容清暂停态、点击门禁（无气泡/有气泡/气泡消失）、真实鼠标点击+绘制抓图（角落透明、主体不透明、气泡随点击弹出） |
| `cpp/README.md` | 状态更新到 M1；新增「FFmpeg 开发包」章节（来源 URL、目录、libvpx-vp9 验证、DLL 清单与体积、LGPLv3 声明与 `FFmpeg-LICENSE.txt`）；构建/部署命令更新（部署目录 157 MB）；目录结构、路线图（M1 ✅ / M2 待做）、M1 已知限制 |

### 文档与版本（桌宠仓）

| 文件 | 修改 |
|---|---|
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.85`→`4.4.86`（Python 行为未改；iss 保留 BOM/CRLF） |
| `README.md` | 顶部新增 v4.4.86 条目（M1 落地、FFmpeg 选型、测试数据、限制） |
| `AGENTS.md` | 快照：版本 4.4.86、pytest 基线回填、C++ 进度 M1、下一步验证项（4.4.86 C++ M1）与报告清单 |
| `THIRD_PARTY_NOTICES.md` | 新增第 9 节：C++ 重构版随包的 FFmpeg 8.1 LGPLv3 共享库（LGPL-3.0-or-later / 动态链接 / 来源与许可文件） |
| `docs/INDEX.md` | 登记本报告 |
| `docs/fork-deltas-archive.md` + `docs/fork-deltas.md` | R32 追加 4.4.86 段；`scripts/ledger_index.py` 重建并 `--check` |
| `docs/PR-REPORT-CPP-REWRITE-M1-4.4.86-2026-12-23.md` | 本报告 |

### 主仓（`dsh-pet-suite`）同步

`AGENTS.md` / `docs/DEVELOPMENT.md` 配套桌宠版本快照 4.4.85→4.4.86；`docs/pet-suite-changes.md` 追加 2026-12-23 段。旧 Python 源码、插件 `pet-suite/` 代码均未改。

## 三、性能分析

| 项 | 实测 |
|---|---|
| 部署目录 | **157 MB**（Qt 运行时约 30 MB + FFmpeg 5 个 DLL 约 127 MB：`avcodec-62` 90 MB、`avformat-62` 20 MB、`swscale-9` 13 MB、`avutil-60` 2.9 MB、`swresample-6` 0.7 MB） |
| 常驻内存（部署版真实桌面运行 2 s / 5 s 采样） | 工作集 **55.2 → 55.3 MB**，私有提交 **32.9 → 32.8 MB**，线程 10（Qt 主线程 + 解码 worker 等），曲线平稳 |
| 单测 | `pet_cpp_tests.exe` **17 passed / 0 failed / 0 skipped，855 ms**（含多次真实 idle 解码、首帧 alpha 断言、循环出帧等待、真实鼠标点击与抓图） |
| 程序自检 | `--self-test` 离屏 **33 PASS / exit 0**；部署目录（真实 qwindows 平台）**33 PASS / exit 0** |
| QtMultimedia 探测 | `QMediaPlayer+QVideoSink` 播放 idle webm：出帧 640×360、24 fps 但 `hasAlpha=false`、像素 `ARGB(1,0,0,0)`（黑底）→ 不可用；Qt `avcodec-63.dll` 无 libvpx |
| FFmpeg 解码 | `libvpx-vp9` 单线程，idle 241 帧/10.0 s@24fps；首帧探针解码 + 3 帧读取 + rewind 全部在 ~10 ms 内（自检整体含配置/窗口/气泡仍 < 50 ms 段内完成） |
| 包体对比 | 旧 Python 打包版 onedir ≈593 MB / portable zip ≈350 MB；C++ M1 部署 157 MB（其中 **FFmpeg 126 MB 是大头**，M4 打包前再评估精简自编译或换 libvpx 直连） |

**性能结论**：动画路径（后台解码 + GUI 按 24 fps 取帧 + 平滑缩放绘制）开销很低，内存显著低于 Python 版（55 MB vs Python 版常驻数百 MB 级）；后续优化重点是包体里的 FFmpeg DLL（功能不受影响），以及把源码中临时 `frameLimit` 之外的调试钩子保持为零。

**已知限制（M1 明确不做，后续里程碑接）**：
- 点击音效走 `PlaySoundW`，`click_sound_volume` 暂未生效；`duck/*.mp3` 未接。
- 拖拽为直接跟随（无物理惯性/抛掷/落地弹跳），松开即回待机。
- `turn/`、`move/`、`random/` 动作池与自动走动/闲置自言自语节奏未接（素材已索引）；`events/` 不进主宠。
- `self_talk_enabled` 仅持久化，自动定时自言自语未接。
- 本地 `frameseq/` 帧缓存（gitignore 的 Python 转换产物）未使用：直接解 webm 已满足 24 fps。
- 视频解码依赖外部 FFmpeg LGPL 共享库；打包脚本（M4）尚需随包 `FFmpeg-LICENSE.txt` 与 Qt/FFmpeg 声明。

## 四、实机运行记录

环境：Windows 11 26H2 x86_64（10.0.26300），VS Community 2026 18.13 / MSVC 14.52（v145），Qt **6.12.1**（`F:\Qt\6.12.1\msvc2022_64`），FFmpeg **8.1** LGPL shared（`F:\ffmpeg\8.1\lgpl-shared`，`n8.1.4-43-gfc652537fd-20261222`，`libvpx v1.17.0`）。

1. **构建**：`cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON` + `cmake --build build --config Release --parallel` → `whale-pet-cpp.exe` 136 KB、`pet_cpp_tests.exe` 140 KB，FFmpeg 5 DLL 自动拷到 `build/Release/`。
2. **Qt Test**（`QT_QPA_PLATFORM=offscreen`，`-o` 写文件复核）：`Totals: 17 passed, 0 failed, 0 skipped, 0 blacklisted, 855ms`：
   - 配置 5 项、素材索引（含 `body_box` 212..428、旧 id 归一）、webm 解码（`libvpx-vp9` / 640×360 / 角落 alpha<16 / 中心 alpha>200 / rewind 后仍透明）全 PASS；
   - `ClipPlayer` 一次性 3 帧 `frameReady`×3 + `clipFinished`×1、循环出帧 ≥4 且无 `clipFinished`、坏路径返回 false；
   - 气泡：持有期间 `qWait(350)` 不消失、剩余毫秒不变、重复 hold 幂等、release 后恢复、无暂停时 release 返回 false；新内容清暂停态；
   - 点击门禁：无气泡时 `triggerClickReaction()` 后再次点击被忽略、模拟 `clipFinished` 后解除；开气泡时 `clipFinished` 后门禁仍在（气泡还屏上）、`bubble()->dismiss()` 后解除；
   - 真实鼠标点击测试（`QT_QPA_PLATFORM=windows` 单独复跑）：`QTest::mouseClick` 于角色身体中心 → `clickGateActive()` 生效、气泡可见；`window.grab()` 461×259，角落透明、主体不透明。
3. **视觉核对**：真实 Windows 平台抓图确认角色 webm 透明背景正常绘制（无黑底），气泡中文「今天也要认真工作呀。」正常渲染（offsscreen 平台无字体目录会显示方块，仅离屏测试环境现象，真实桌面正常）。
4. **离屏自检**：`QT_QPA_PLATFORM=offscreen whale-pet-cpp.exe --self-test --data-dir <temp>` → 33 行 `[self-test] PASS` + `OK`，退出码 0。
5. **真实桌面冒烟**：`whale-pet-cpp.exe --data-dir <temp>` 运行 5 s（`timeout` 终止，退出 124 为预期）→ 日志：`whale-pet-cpp 0.2.0 启动 | Windows 11 ... | Qt 6.12.1`、`配置 ... | 角色= dafeiyu`、`主窗已显示 pos= 2035,1037 | 托盘= 可用`，无动画错误/解码警告。
6. **部署验证**：`windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --dir build/deploy build/Release/whale-pet-cpp.exe` + 拷 exe/5 个 FFmpeg DLL/`FFmpeg-LICENSE.txt` → `build/deploy` 157 MB；真实 qwindows 平台运行部署目录 `whale-pet-cpp.exe --self-test` → 33 PASS、exit 0；部署版真实运行采样内存 55.3 MB（工作集）。
7. **旧 Python 版回归**：`QT_QPA_PLATFORM=offscreen CODEBUDDY_SAFE_DELETE_ENABLED=0 PYTHONUTF8=1 .venv/Scripts/python.exe scripts/run_parallel_suite.py` → 372 文件 / 7492 用例 **7477 passed / 0 failed / 15 skipped / 0 errors**（173.8 s，含新报告登记；见 AGENTS.md 回填）；定向 `test_pr_report_discipline.py` / `test_packaging_keyring_notices.py` / `test_updater.py` / `test_ci_workflows.py` 411 passed；`ruff check pet tests scripts`、`git diff --check`、`scripts/ledger_index.py --check`（32 轮 / 249 段）均通过。

**用户可直接试玩**：双击 `F:\code\鲸鱼娘\vendor\dsh-pet-indesktop\cpp\build\deploy\whale-pet-cpp.exe`（角色动画待机循环、拖动换悬空动画、单击出点击回应与音效、右键菜单/托盘）；想看气泡可在数据目录 `%APPDATA%\dsh-pet-cpp\cpp-config.json` 把 `click_show_self_talk` 设 true 后重启。
