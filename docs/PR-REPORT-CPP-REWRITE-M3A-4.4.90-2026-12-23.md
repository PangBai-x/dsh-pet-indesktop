# PR 报告：桌宠 C++（Qt 6.12）重构 M3a——语音朗读基础（4.4.90）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/` 与版本号；旧 Python 版与插件未动）
- 版本：`4.4.89` → `4.4.90`（C++ 工程 `0.5.0` → `0.6.0`；未打包、未发 Release）
- 用户口径：「继续」（M2b-2 完成后按 `cpp/README.md` 路线图进入 M3；M3 拆为 M3a 语音朗读基础 + M3b 本地 edge 兜底/热键/语音输入 + M3c OCR/报时节日一签主动唤醒）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

M3a 落地：把「AI 回复念出来」这条链在 C++ 版打通——回复正文按句拆开、逐句经 DSH 插件
`/pet/v1/tts` 合成、下载音频、FFmpeg 整段解码为 PCM、winmm `waveOut` 独立设备播放；
失败 / 插件档关闭语音 / 无可念内容 / 音频不可播 / 解码失败 / 未连接 DSH 全部显式区分；
本地 edge 兜底在 `VoiceChannel::setFallbackSynth()` 留好接入点（M3b 接）。

- 真机实测（本机 DSH `http://192.168.1.170:3001`，pet-suite 0.1.0）：`POST /pet/v1/tts` 返回
  环 `breeze`（`breeze-tts`），音频 24kHz 单声道 2208ms，下载 + 缓存 + FFmpeg 解码 + 真实
  winmm 设备播放完成通过。
- 自动朗读只走对话窗回复（`chat_reply_voice_enabled`，默认关，设置页「语音（TTS）」区打开）；
  语音播放期间点击音效自动降到 30%（duck），念完恢复。

## 二、修改文件说明

基线 `58bd7ec`（M2b-2 / 4.4.89）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/SpeechText.h/.cpp` | +34 / +238（新） | 移植旧 Python `chat_reply_voice.py` 口径：`stripActions`（全角/半角括号舞台指示、嵌套逐层剥、不配对保留、行内代码里的括号不算、括号后接英文补空格）、`cleanForSpeech`（代码块→「代码略」占位、去图片、链接留文字、去标题/引用/列表/表格分隔线与强调记号、去尖括号标签、折叠空行）、`splitSentences`（按 `。！？!?；;…` 切句、单句上限 80 字按就近标点软切/硬切、纯标点碎片丢弃）、`tailSentence` |
| `cpp/src/core/DshTts.h/.cpp` | +106 / +358（新） | Qt Network 异步客户端：`POST /pet/v1/tts` `{text, entry?, session_id?}` + `x-pet-strips-actions: 1` / `authorization` / `x-pet-client-*`；响应 `{url, key, ring, ringName, cached, ms}` → `GET {base}{url}`；`key` 匹配 `^[0-9a-f]{8,64}$` 缓存为 `<cacheDir>/dsh-<key>.mp3`（QSaveFile 原子写、同键已有完整文件不再下载）；音频准入（≥256 字节且 MP3/WAV 魔数）；结论 `Audio` / `NothingToSpeak`（422）/ `Refused`（403 `tts-disabled`）/ `Failed`（其余）+ `fallbackCategory` 归类 |
| `cpp/src/core/AudioClip.h/.cpp` | +27 / +230（新） | FFmpeg（libavformat/libavcodec/libswresample，已随包）把 mp3/wav 整段解码为 16-bit 交错 PCM（声道 1/2，采样率与原文件一致）；>180 秒拒绝；失败写显式原因 |
| `cpp/src/core/VoicePlayer.h` | +27（新） | 播放后端接口（单测可注入假播放器，不依赖真实音频设备） |
| `cpp/src/core/VoiceChannel.h/.cpp` | +95 / +215（新） | 进程内唯一朗读出口：`Idle → Synthesizing → Playing`；忙时 `speak()` 返回 false；信号 `speechStarted / speechFinished / speechFailed / speechRefused / speechSkipped / speakingChanged`；合成 45s、播放（时长+8s）看门狗；`stop()` 取消在飞合成并停播（不发 finished）；`setFallbackSynth()` 兜底钩子（M3b 接入点） |
| `cpp/src/core/ReplySpeechReader.h/.cpp` | +66 / +79（新） | 回复朗读器：`feed(text, sessionId, entry)` 拆句 → 替换未播同源队列 → 通道空闲时送下一句，忙则 250ms 重试；`enabled` 热读；`stop()` 清队 |
| `cpp/src/platform/AudioOut.h/.cpp` | +45 / +186（新） | winmm `waveOut` 独立设备播放 S16 PCM：`waveOutOpen/PrepareHeader/Write` + 25ms 轮询 `WHDR_DONE` 发 `finished()`；按样本缩放音量 0–100；换格式自动重开设备；析构释放 |
| `cpp/src/core/Config.h/.cpp` | +2 / +3 | 新增 `chatReplyVoiceEnabled`（JSON 键 `chat_reply_voice_enabled`，默认 false，脏值回退） |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +2 / +15 | 新增「语音（TTS）」区：`念出回复（自动朗读 AI 回复）` 开关，读值写入配置 |
| `cpp/src/ui/PetWindow.h/.cpp` | +5 / +6 | 新增 `setAudioDuck(bool)`；点击音效按 duck 状态降到配置音量的 30% |
| `cpp/src/app/AppController.h/.cpp` | +10 / +57 | 创建 `AudioOut` + `VoiceChannel`（缓存目录 `<dataDir>/tts-cache`）+ `ReplySpeechReader`；累积 `DshClient::tokenReceived` 为 `m_replyText`，`completed` 且开关打开时 `feed(text, cachedSession(entry), entry)`；`speechFailed` / `speechRefused` 在对话窗 `appendNotice` 显式提示；`speakingChanged` → `PetWindow::setAudioDuck`；设置保存时更新通道连接；关掉「念出回复」清朗读队列并停止当前朗读；`aboutToQuit` 停止朗读与语音通道 |
| `cpp/src/main.cpp` | +110 / −0 | `--self-test` 增加 8 项（默认开关、剥括号、清洗+切句+纯动作、音频准入+失败归类、WAV 解码、回复朗读器滴灌/忙不丢句、stop 清队、语音通道未连接显式失败）；**72 PASS** |
| `cpp/CMakeLists.txt` | +27 / −2 | 工程版本 `0.5.0` → `0.6.0`；加入 M3a 源文件；链接 `swresample`（Windows 全路径 `.lib`）；新增 `pet_cpp_voice_tests` 目标与 CTest 项 |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_voice.cpp` | +552（新） | 独立 Qt Test 可执行（`pet_cpp_voice_tests`）：6 个用例 + 1 个 `PET_CPP_DSH_URL` 门控真实 TTS 合成+解码用例（内置假 HTTP 服务、假播放器、测试 WAV 生成）；门控用例在 `PET_CPP_DSH_PLAY=1` 时再用真实 `AudioOut` 设备播完整段并断言 `finished` |
| `cpp/tests/test_core.cpp` | +5 / −2 | 版本断言 `x-pet-client-version` 随 0.6.0 更新；`petWindowAutoTurnAndMove` 改为等**水平位移**出现再量 `dx`（只等 `pos() != before` 时首帧可能仅 y 变、x 尚未跨过取整边界，是此前偶发 `dx != 0` 失败的直接原因） |

### 文档与版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/__init__.py` | +1 / −1 | `__version__` `4.4.89` → `4.4.90` |
| `packaging/dsh-pet.iss` | +1 / −1 | `#define MyAppVersion "4.4.90"`（UTF-8 BOM + CRLF 保留） |
| `README.md` | +8 / −0 | 变更日志新增 v4.4.90 条目 |
| `AGENTS.md` | +12 / −5 | 现状快照改 4.4.90 / 7483 passed / 7498 收集 / C++ M3a |
| `cpp/README.md` | +69 / −26 | 现状、目录、路线图（M3 拆 M3a ✅ / M3b / M3c）、测试与限制同步 M3a |
| `docs/INDEX.md` | +1 / −0 | 登记本报告 |
| `docs/fork-deltas-archive.md` | +11 / −1 | R32 追加 M3a 条目（32 轮 / 253 段） |
| `docs/fork-deltas.md` | +2 / −2 | `scripts/ledger_index.py` 重建的目录/时间线 |
| `docs/PR-REPORT-CPP-REWRITE-M3A-4.4.90-2026-12-23.md` | 新增 | 本报告 |

### 未改动（故意没动）

- 旧 Python 版 `pet/`（除版本号）、`tests/`、`scripts/`：只重构桌宠，旧版原样并存。
- 插件 `pet-suite/`：本轮不动；`SpeechText` 与插件 `tts.ts` 的 `stripSpeechActions` 保持同口径（DEVELOPMENT §9 #75），改任一侧需重跑契约探针。
- 未引入 QtMultimedia / 新第三方库；未改部署脚本（`swresample-6.dll` 本就在随包 5 个 FFmpeg DLL 内）。

## 三、实机运行记录

**本机真实环境**：Windows 11 26H2（10.0.26300）x86_64、Qt 6.12.1、FFmpeg 8.1 LGPL 动态库、真实 DSH 插件 `http://192.168.1.170:3001`（pet-suite 0.1.0，`auth.mode: local-open`）。

| 项目 | 命令 / 现场 | 结果 |
|---|---|---|
| 真实 DSH health | `curl http://192.168.1.170:3001/pet/v1/health` | `{"ok":true,"plugin":"dsh-pet-suite","version":"0.1.0","coreReady":true,"rows":["core"],"auth":{"mode":"local-open"},"revision":6,...}` |
| Qt Test `pet_cpp_tests` | `QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_tests.exe -o ...txt` | **35 passed / 0 failed / 1 skipped**（6757 ms；跳过的是默认不跑的真实 DSH 发送门控用例；`x-pet-client-version` 断言随 0.6.0 更新） |
| Qt Test `pet_cpp_voice_tests` | 默认（不设 `PET_CPP_DSH_URL`） | **8 passed / 0 failed / 1 skipped**（1950 ms；6 个用例 + init/cleanup；跳过真实 TTS 门控用例） |
| 真实 DSH TTS 门控用例 | `PET_CPP_DSH_URL=http://192.168.1.170:3001 ./build/Release/pet_cpp_voice_tests.exe -o ...txt` | **9 passed / 0 failed / 0 skipped**（1921 ms）；日志：`语音来源：DSH 插件语音合成 · 环「breeze」(breeze-tts) · 插件缓存命中 · 归属 入口 pet-ai`、`真实 DSH TTS：环=breeze key=73fa9c9e63fdcdab7a6af442d3c39a6e 时长=2208ms 采样率=24000 声道=1 缓存=插件命中` |
| 真实设备播放探针（T0-2 自动可验证部分） | `PET_CPP_DSH_URL=http://192.168.1.170:3001 PET_CPP_DSH_PLAY=1 ./build/Release/pet_cpp_voice_tests.exe -o ...txt` | **9 passed / 0 failed**（4292 ms，较不播放多约 2.4 s = 2208 ms 音频）；日志：`真实设备播放完成：2208ms`（winmm `waveOut` 真设备播完发 `finished`）。**听感需人耳确认**：本机无法代替用户判断实际音量/音色（已把播放探针留在门控用例里，用户可自行开 `PET_CPP_DSH_PLAY=1` 复听） |
| `--self-test`（源码离屏） | `QT_QPA_PLATFORM=offscreen ./build/Release/whale-pet-cpp.exe --data-dir <tmp> --assets-dir .../assets --self-test` | **72 PASS / exit 0** |
| `--self-test`（部署目录真实平台） | `env -u QT_QPA_PLATFORM ./build/deploy/whale-pet-cpp.exe --data-dir <tmp> --self-test` | **72 PASS / exit 0**（`whale-pet-cpp 0.6.0 启动`；部署 `build/deploy` 158 MB） |
| 真实桌面冒烟（既有记录） | 部署版运行 17 s | `whale-pet-cpp 0.6.0 启动`、托盘可用、DSH 对话窗就绪、无告警；t+6s 工作集 **58.4 MB** / 私有 **33.9 MB** / 线程 **10**，t+14s 持平 |
| 偶发抖动回归（T0-3） | `pet_cpp_tests.exe petWindowAutoTurnAndMove` 连跑 6 次 | 6/6 通过（654–2490 ms/次）；改前在离屏高并发下偶发 `dx != 0` 失败 |
| Python 侧基线 | `ruff check pet tests scripts` + `scripts/run_parallel_suite.py` | ruff `All checks passed!`；全量并行 **372 文件 / 7500 用例 → 7485 passed / 0 failed / 15 skipped / 0 errors**（171.5 s，旧 Python 只改版本号） |
| PR 报告纪律 | `pytest -q tests/test_pr_report_discipline.py` | 通过（本报告补齐三必备章节并登记 `docs/INDEX.md`） |

**无法自动验证的能力（如实登记）**：

- **真实人耳听感**（音量、音色、是否与 `dsh-web` 朗读听感一致）：自动化只能验证「真实 DSH 合成 → 解码 → 真实 winmm 设备播完」，不能代替用户听；已用 `PET_CPP_DSH_PLAY=1` 探针提供可复现的播放入口。
- **对话窗触发自动朗读的完整点击链路**（设置页打开开关 → 与 DSH 对话 → 回复念出）：由单测/自检覆盖配置、文本清洗、通道状态机、朗读器与接线，但未在真实桌面用鼠标点一遍（需要用户环境交互与听感确认）。

## 四、性能分析

- 常驻内存（部署版真实桌面运行）：t+6s 工作集 **58.4 MB** / 私有 **33.9 MB** / 线程 10；t+14s 持平。
  比 M2b-2（57.8 / 33.6 MB）增约 0.6 MB，对应语音通道/朗读器/播放器对象；无后台线程新增（解码在 GUI 线程整段解，单句几毫秒）。
- 部署体积 **158 MB** 不变（FFmpeg `swresample-6.dll` 本就在随包 5 个 DLL 内；无新增第三方依赖、未引 QtMultimedia）。
- 网络：仅在「念出回复」开启且有 AI 回复时发生——每句 1 次 `POST /pet/v1/tts` + 首次下载 1 次 `GET`（同 key 命中本地/插件缓存时只发 POST）；
  关闭开关后无任何语音请求。真实 DSH 合成耗时约 1.7 s（新合成）/ 缓存命中毫秒级；音频 2.2 s 对应整段解码 + 播放。
- 文本处理/解码开销：`SpeechText` 为纯字符串遍历（单句级，微秒量级）；FFmpeg 整段解码 2.2 s mp3 实测包含在 4292 ms 门控用例内（含启动与其它用例），单句解码为毫秒级；播放期间 25ms 轮询一次 `WHDR_DONE`（≈40 次/秒，仅语音播放时）。
- 磁盘：新增 `<dataDir>/tts-cache/dsh-<key>.mp3` 缓存，按插件返回 key 复用；不新增其他落盘文件。

## 五、已知限制与下一步

- 本地 edge 兜底未接（M3b 接入 `setFallbackSynth()`）；DSH 未启用/失败时只出文字并在对话窗显式提示。
- 自动朗读仅对话窗回复；语音输入回答气泡、主动消息、直播回复未接；无手动朗读/停止按钮。
- 播放仅 Windows winmm `waveOut`；语音音量固定 100%（点击音效语音期间 duck 到 30%）。
- 全局热键、OCR、报时/节日/每日一签/主动唤醒未接（M3b/M3c）。
- `petWindowAutoTurnAndMove` 偶发抖动已修（等水平位移再断言）；`pet_cpp_voice_tests` 的真实设备播放探针默认关闭（`PET_CPP_DSH_PLAY=1` 才播）。

下一步：M3b（本地 edge 兜底 + Raw Input 热键 + 语音输入），之后 M3c（OCR + 报时/节日/一签/主动唤醒）。
