# PR 报告：桌宠 C++（Qt 6.12）重构 M2a——待机动作池、拖拽惯性物理、自动自言自语与设置页（fork 4.4.87，2026-12-23）

## 一、问题与范围

用户确认 M1 后要求「继续」——按 `cpp/README.md` 路线图做 **M2**。原 M2 把「全局热键 + 设置页 + 档/角色/会话 + AI 对话与文件解读 + DSH HTTP/SSE 桥接 + 移动/转向/随机动作池与拖拽物理 + 自动自言自语节奏」算作一个里程碑，但其中：

- 全局热键的五个动作（看看屏幕、截图提问、语音录音/暂停/发送、截图并发送）全部依赖 **M3 的语音与 OCR/截图**，现在注册热键没有可派发的动作（不能做成静默空转）；
- 「档/角色/会话 + AI 对话与文件解读 + DSH 桥接」是桌宠聊天窗的一整块，独立于桌宠本体行为。

因此把 M2 拆成 **M2a（本笔，4.4.87）** 与 **M2b（待做）**，热键随 M3 动作一起接入；`cpp/README.md` 路线图同步改写并注明原因。**只重构桌宠**：旧 Python `pet/`、`tests/`、打包脚本与插件 `dsh-pet-suite` 均未改（仅版本号 `4.4.86`→`4.4.87`）。

**M2a 落地内容**（行为口径对齐旧 Python 版 `pet/sprite_behavior.py`、`pet/predictive_prewarm.py`、`pet/movement.py`、`pet/physics.py`、`pet/window_alerts.py`、`pet/window.py`）：

1. **待机动作池与自动走动**：待机动画每播完一圈按旧版概率掷骰——30% 待机 / 10% 转向 / 40% 随机动作 / 20% 自动走动。待机/转向按中线滞回带纠正朝向（朝向只跟随移动与转向）；转向播完才翻朝向（`facing` 落盘）；随机动作一次性播完回待机；走动按屏幕可用区与角色 `body_box` 算身体可达界，按边缘可达性选方向，目标位移 [60, 240] px，步幅取 `videos/move_strides.json`（缺省 120 px × 0.72 缩放）做整圈量化，位置由解码帧号与圈内逐帧位移曲线驱动（速度 = 步态速度，不打滑），到位落盘；`no_move` 跳过移动分支（概率并入动作）。
2. **朝向镜像**：`facing=right` 时绘制水平镜像、透明区命中同步镜像；朝向在转向播完或走动起步时翻转并落盘。
3. **拖拽惯性物理**（`drag_physics` 默认关）：客户端从 `pet/physics.py` 逐公式移植——过阻尼弹簧跟随（k=200 / c=30，16 ms tick）、0.15 s 轨迹、松手初速估算（0.12 s 窗口端点均速 + 0.5 峰值加权 + 末段加速增益封顶 0.6 + 软上限 `cap*(1-e^(-s/cap))`，cap 由 `throw_strength` 档位决定 3600/4800/7200/9000 px/s）、死区 500 px/s；超过死区进入抛掷：重力 1400 px/s²、边界反弹恢复 0.68、侧墙低速截止 60 px/s、落地小跳截止 120 px/s、地面摩擦 2.5/s，静止判定后落盘位置并回待机；未超死区则原地放下。
4. **自动自言自语节奏**：`self_talk_enabled` 时按 `[self_talk_min_interval, self_talk_max_interval]`（默认 20–60 s，夹 5–3600，max ≥ min）随机排程；到点时仅在可见、非点击/拖拽/抛掷中且点击门禁空闲才弹一条随机台词气泡；显示后下次间隔追加气泡时长；配置重载/显示时重排，隐藏时停表。
5. **设置页**（托盘与右键菜单新增「设置…」）：角色下拉（扫描 `assets/characters` 读 manifest 显示名）、点击音效开关/音量、点击回应时弹自言自语、自动自言自语（开关/最小最大间隔/气泡停留/台词多行编辑：去空行、去重、单句截 120 字、留空回退默认五句）、拖拽物理/甩出力度（轻/标准/强/疯狂，随开关启用）、禁止自动走动。保存原子写回 `cpp-config.json` 并实时应用到主窗；窗口位置/朝向以主窗实时值为准（不让打开设置页期间的旧快照覆盖）；保存失败弹窗显式报错。
6. **点击音效音量真正生效**：`SoundPlayer` 从 `PlaySoundW`（无单次音量）改为 Windows `winmm waveOut` 直放 16-bit PCM WAV（8-bit 转 16-bit；单/双声道；按样本缩放 0–100 音量后 `waveOutWrite` 异步播放；新声顶旧声前先 `Reset` + `Unprepare` + 释放旧缓冲；进程退出析构释设备）。不引入 QtMultimedia（避免再带一套精简 FFmpeg 与随包 FFmpeg 版本冲突）。格式不支持/打不开/设备失败返回 false 并记日志。
7. **配置键扩展**（与旧 `config.json` 同名）：`drag_physics`、`throw_strength`、`no_move`、`self_talk_min_interval`、`self_talk_max_interval`、`facing`；全部容错（脏类型回默认、越界夹取、`max<min` 收成 `min`）。

## 二、修改文件说明

### 新增（`cpp/`）

| 文件 | 说明 |
|---|---|
| `cpp/src/core/Physics.h/.cpp` | 拖拽物理纯函数（移植 `pet/physics.py` 并保留常量口径）：`springVelocity`、`estimateReleaseVelocity`（短段合并 `SEG_MIN_DT=0.008`、尖峰加权、加速增益、软上限）、`throwStep`（重力/左右墙/顶/地面反弹 + 摩擦 + 低速截止）、`isAtRest`、`softClampSpeed`、`throwSpeedCap` / `normalizeThrowStrength` |
| `cpp/src/core/Movement.h/.cpp` | 移动驱动纯函数（移植 `pet/movement.py`）：`bodyReach`（身体中心可达界）、`chooseMoveDirection`（单侧可达不掷骰、双侧掷骰、都不可达返回 0）、`inwardFacing`（中线滞回带 7%）、`quantizeMove`（整圈量化、越界递减圈数、单圈仍越界夹到 room）、`moveProgressAtFrames`（有 curve 按圈内逐帧曲线 / 无 curve 线性 / 末拍强制 1.0）、`wanderTargetY`（±25%、至少 ±40 px）；随机源可注入 |
| `cpp/src/ui/SettingsDialog.h/.cpp` | 设置页（见 §一.5）；`accept()` 校验最小间隔 ≤ 最大间隔（不满足弹警告不关闭），收集并发出 `settingsApplied(Config)` |

### 修改（`cpp/`）

| 文件 | 修改 |
|---|---|
| `cpp/src/core/Config.h/.cpp` | `Config` 新增 `dragPhysics` / `throwStrength` / `noMove` / `selfTalkMinInterval` / `selfTalkMaxInterval` / `facing` 及 JSON 键读写与容错（`fromJson` 夹取 5–3600、`max≥min`、力度白名单、朝向只认 `right` 否则 `left`） |
| `cpp/src/core/CharacterLibrary.h/.cpp` | 新增 `MoveMotion{stridePx, curve}`；加载 `videos/move_strides.json`（忽略非对象/无正 `stride` 项；`curve` 需全为数字且 ≥2 点）；`moveStride()` 缺省 120、`moveCurve()` 无数据返回空 |
| `cpp/src/platform/SoundPlayer.h/.cpp` | 改为 `playWav(path, volumePercent)`：RIFF/WAVE 解析（`fmt ` / `data`，偶数字节对齐，块长度越界按实际剩余截取）、PCM 8/16-bit 转 16-bit、样本按音量缩放、单路 `waveOut` 异步播放、`shutdown()` 收口；非 Windows 返回 false |
| `cpp/src/ui/PetWindow.h/.cpp` | 状态机扩展为 `Mode{Idle, Click, Drag, Turn, Move, Action, Thrown}`；新增待机掷骰（`onIdleRollTimeout` / `rollNextAction`）、`beginTurn()` / `beginRandomAction()` / `beginMove()`（可 public 供测试）、逐帧走动推进与到位落盘、朝向镜像绘制与命中、拖拽弹簧/抛掷 tick（16 ms）、自动自言自语排程与到点弹泡、`facingChanged` / `settingsRequested` / `selfTalkShown` 信号、`interruptAutoBehavior`（点击/拖拽打断走动/动作/抛掷）、隐藏时停表并中止走动；右键菜单新增「设置…」 |
| `cpp/src/app/AppController.h/.cpp` | 托盘菜单新增「设置…」；`openSettings()`（单实例非模态设置页，`WA_DeleteOnClose`）；`applySettings()`（以主窗实时位置/朝向覆盖快照 → 写盘 → 失败 `QMessageBox::warning` + 日志 → 应用主窗）；`saveFacing()` 监听朝向翻转落盘；析构调用 `SoundPlayer::shutdown()`；托盘提示改「鲸鱼娘 · C++ 重构版」 |
| `cpp/src/main.cpp` | 自检扩到 **51 项**：新增默认行为配置/回读、步幅表 220 px 与曲线加载、初速估算（快甩 >500 px/s / 停顿=0）、抛掷 3000 步内弹跳静止且不越界、步幅量化/可达界/朝内方向/逐帧线性进度、自动自言自语排程与关闭后不排程；描述改「M2a」 |
| `cpp/CMakeLists.txt` | 工程版本 `0.2.0`→`0.3.0`；新增 `Physics` / `Movement` / `SettingsDialog` 源文件 |
| `cpp/tests/test_core.cpp` | 新增 8 个用例（共 25 项含 init/cleanup）：`configBehaviorFieldsRoundTripAndClamp`、`characterLibraryMoveMotions`、`physicsReleaseVelocityAndThrow`、`movementReachQuantizeProgress`、`petWindowAutoTurnAndMove`（转向→随机动作→自动走动 + 朝向跟随）、`petWindowSelfTalkOnTimeout`、`petWindowDragPhysicsThrow`（真实鼠标快甩断言进入 `Thrown` 并落地回 `Idle`、位置不越界；慢拖低于死区原地放下并落盘）、`settingsDialogEmitsAppliedConfig` |
| `cpp/README.md` | 现状改写为 M2a（行为链/物理/自言自语/设置页/音效音量）；构建部署体积 157→158 MB；目录结构补 `Physics` / `Movement` / `SettingsDialog`；路线图拆 M2a ✅ / M2b 待做 / M3 含热键；M1 已知限制换成 M2a 已知限制 |

### 文档与版本（桌宠仓）

| 文件 | 修改 |
|---|---|
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.86`→`4.4.87`（Python 行为未改；iss 保留 BOM/CRLF） |
| `README.md` | 顶部新增 v4.4.87 条目（M2a 内容、实测数据、已知限制） |
| `AGENTS.md` | 状态快照：版本 4.4.87、pytest 基线回填、C++ 进度 M2a、下一步与报告清单 |
| `docs/INDEX.md` | 登记本报告 |
| `docs/fork-deltas-archive.md` + `docs/fork-deltas.md` | R32 追加 4.4.87 段；`scripts/ledger_index.py` 重建并 `--check` |
| `docs/PR-REPORT-CPP-REWRITE-M2A-4.4.87-2026-12-23.md` | 本报告 |

### 主仓（`dsh-pet-suite`）同步

`AGENTS.md` / `docs/DEVELOPMENT.md` 快照由 4.4.86 改 4.4.87（注明 C++ M2a）；`docs/pet-suite-changes.md` 追加 2026-12-23 段。旧 Python 源码与插件 `pet-suite/` 代码均未改。

## 三、性能分析

| 项 | 实测（2026-12-23 本机） |
|---|---|
| 部署目录 | `du -sh` **158 MB**（Qt 运行时约 30 MB + FFmpeg 5 DLL 约 127 MB；与 M1 的 157 MB 同量级，新增代码 <0.1 MB） |
| 常驻内存（部署版真实桌面运行采样） | t+5 s 工作集 **55.6 MB** / 私有 **33.0 MB** / 线程 10；t+11 s **55.8 MB** / **33.1 MB** / 线程 10（待机走动着也保持 10 线程：解码 worker 单线程，物理 tick 在 GUI 线程定时器） |
| Qt Test | `pet_cpp_tests.exe` **25 passed / 0 failed / 0 skipped / 0 blacklisted，5768 ms**（含真实 webm 解码、真实鼠标点击/拖拽/快甩抛掷/慢拖放下、设置页 `accept`、自动自言自语到点弹泡） |
| 程序自检 | `--self-test` 源码目录离屏 **51 PASS / exit 0**；部署目录真实 qwindows 平台 **51 PASS / exit 0** |
| 真实桌面自动走动 | 01:32:13 启动 → 01:32:23.985 待机掷骰命中移动（`漂浮踏步`，左，2 圈，位移 130 px，目标 1905,860）→ 01:32:44.236 到位并保存位置（2 圈 × ~10.1 s / 圈，逐帧推进无跳变）；`cpp-config.json` 回读字段齐全 |
| 物理/移动纯函数吞吐 | 均为 O(1) / O(轨迹点数≤10) 纯算术，16 ms tick 与帧驱动各一次调用，无分配热点；抛掷 3000 步上界单测 1 ms 量级 |
| 已知取舍 | 抛掷按整窗矩形边界（比身体框保守，避免窗口越出可用区）；走动无帧间补点外推（24 fps 下速度由曲线控制，最多 42 ms 位置步进） |

## 四、实机运行记录

1. **构建**：`cmake -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON`（0.4 s）→ `cmake --build build --config Release --parallel`：`pet_cpp_core` / `whale-pet-cpp` / `pet_cpp_tests` 全过，`/W4` 无警告；首轮仅 `QByteArray::compare` 重载不匹配一处已修。
2. **单测**：`QT_QPA_PLATFORM=offscreen pet_cpp_tests.exe -o file,txt` → **25 passed / 0 failed**（5768 ms）；首轮 `wall.px` 断言因起始点太远未撞墙失败一次已改起点。
3. **自检**：`QT_QPA_PLATFORM=offscreen whale-pet-cpp.exe --self-test` → 51 PASS / exit 0；部署目录 `build/deploy-m2a/whale-pet-cpp.exe`（真实平台，不带 offscreen）→ 51 PASS / exit 0。
4. **部署**：`windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --dir build/deploy-m2a build/Release/whale-pet-cpp.exe` + 拷 exe / 5 个 FFmpeg DLL / `FFmpeg-LICENSE.txt` → **158 MB**。
   - **如实登记**：当前 `build/deploy` 被 01:22:39 由用户启动的 M1 实例（pid 17016，`%APPDATA%\dsh-pet-cpp` 默认数据目录）占用，exe 被锁无法覆盖、目录也无法改名；因此本次新构建落在 `build/deploy-m2a/`，**尚未换入 `build/deploy`**。两者默认数据目录相同（`instance.lock` 互斥），试玩 M2a 前需先退出旧实例（托盘/右键「退出」），之后可把 `deploy-m2a` 内容覆盖进 `deploy` 或直接运行 `deploy-m2a/whale-pet-cpp.exe`。
5. **真实桌面冒烟**：`build/deploy-m2a/whale-pet-cpp.exe --data-dir <temp>` 运行约 40 s：日志显示启动、托盘可用、10 s 后自动命中移动、~20 s 后到位并落盘位置；无告警/错误行；采样两次内存/线程（见 §三）后结束自建进程。
6. **Python 侧基线**：`ruff check pet tests scripts` → `All checks passed!`；`scripts/run_parallel_suite.py` → 372 文件 / 7494 条用例，**7479 passed / 0 failed / 15 skipped / 0 errors**（174.1 s）；中间轮曾因本报告尚未登记 `docs/INDEX.md` 命中 `test_pr_report_discipline` 一条失败，登记后复跑清零。Python 行为未改（仅 `__version__` 与 `dsh-pet.iss` 版本号），基线应与 4.4.86 一致（7477 passed；本轮多 1 条来自本报告的登记校验）。
7. **未在本机自动验证项（如实登记）**：设置页的真实桌面点击流程（托盘/右键打开 → 修改 → 保存 → 配置落盘/主窗即时生效）只覆盖了 widget 级构造与 `accept` 信号；`waveOut` 点击音效在无声卡/音量下的听感未人工确认（`clickSoundEnabled=false` 跑的单测）；拖拽物理在真实鼠标下的手感（弹簧跟手、抛掷力度档位）需用户试玩确认；Linux/macOS 未构建（平台代码仍隔离在 `src/platform/`，`waveOut` 非 Windows 返回 false）。

## 五、结论与下一步

- M2a 已把桌宠本体行为补齐到与旧 Python 版同口径的「会转向/会随机做动作/会自己走/可甩出/会定时自言自语/能在设置页改配置」；新增逻辑全部有纯函数单测或 widget 级用例锁住；点击音效音量不再是空开关。
- **下一步（M2b）**：档/角色/会话、AI 对话与文件解读（桌宠聊天窗）、DSH HTTP/SSE 桥接；之后 **M3** 做语音 / OCR / 报时节日一签 / 主动唤醒与全局热键（Raw Input 主通道 + 旧通道回退，沿用 4.4.81 / 4.4.84 修法）。
- 版本 `4.4.86`→`4.4.87`；C++ 工程版本 `0.3.0`；**未打包、未发 Release**（当前无软件 Release，仅素材 `assets-v1`）。
