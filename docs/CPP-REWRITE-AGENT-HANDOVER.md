# 桌宠 C++ 重构 · 多 Agent 协作交接文档

> **本文件原在主仓 `docs/`，2026-12-23 迁入桌宠仓（分仓纪律：桌宠文档不进插件仓）；主仓只留配套说明。**
>
> 面向接手开发的其他 Agent｜最后核对：2026-12-23｜当前版本：**桌宠 4.4.96 / C++ 工程 0.11.0（M4-T8 旧配置导入已完成并推送；M4 余 T9 三端打包与瘦身）**
>
> 本文只讲「正在做的事」与「接下来要做的」+ 开工必需的路径、命令、纪律与边界。
> 设计权威仍以 [`docs/DSH原生人格与多通道-设计稿-v1.0.md`](../../../docs/DSH原生人格与多通道-设计稿-v1.0.md) 为准；
> 工程入口见 [`AGENTS.md`](../../../AGENTS.md) 与桌宠仓 [`AGENTS.md`](../AGENTS.md)（桌宠仓）。

---

## 0. 30 秒上手

1. **两个仓库、两处工作区，别混**：
   - 主仓 `F:\code\鲸鱼娘`（`PangBai-x/dsh-pet-suite`）= 插件 + 项目文档。
   - 桌宠仓 `F:\code\鲸鱼娘\vendor\dsh-pet-indesktop`（`PangBai-x/dsh-pet-indesktop`）= 桌宠源码与文档，**C++ 重构工程在 `cpp/`**。
   - **改桌宠只提交桌宠仓，不碰主仓文档**；主仓文档同步由集成者统一做。推送只推 `main`，**绝不推标签**（桌宠本地带 20 个上游 `v*` 标签，推上去会触发三端自动构建发布）。
2. **只重构桌宠，插件不动**；旧 Python 版 `pet/`、`tests/`、`scripts/` 原样并存，等 C++ 版验收通过后由用户决定何时清除。C++ 数据目录 `%APPDATA%\dsh-pet-cpp`（与旧版隔离），配置文件 `cpp-config.json`。
3. **开工前必读**：`cpp/README.md`（桌宠仓）（现状、目录、路线图、已知限制、约束）与本文 §5 纪律。
4. 用户口径一直是「继续」：按 `cpp/README.md` 路线图逐里程碑推进；**每完成一个里程碑要能独立双击试玩**。

---

## 1. 当前状态快照（正在做的事）

### 1.1 已完成里程碑

| 里程碑 | 内容 | 版本 |
|---|---|---|
| M0 | CMake/Qt 6.12.1 底座、透明置顶主窗、托盘、单实例 `QLockFile`、配置/日志、`--self-test`、部署 | 4.4.85 |
| M1 | FFmpeg `libvpx-vp9` 透明 webm 动画、alpha 命中、点击回应/拖拽悬空、点击门禁、气泡（含 hold/release）、点击音效 | 4.4.86 |
| M2a | 待机动作池与自动走动（30/10/40/20 掷骰、步幅量化、朝向镜像）、拖拽惯性物理、自动自言自语、设置页、点击音效音量生效 | 4.4.87 |
| M2b-1 | DSH 连接配置 `chat.dsh`、`DshProtocol`/`DshClient`（SSE 流式/历史/取消/错误显式）、`ChatWindow`、设置页 DSH 区 | 4.4.88 |
| M2b-2 | 图片附件上传、文件解读（→ `pet-files`）、会话缺失自愈（两段式 `forget-session`）、真实插件 `slot` 补档名 | 4.4.89 |
| M3a（已完成） | DSH TTS 主链 + 音频解码播放 + 回复自动朗读 | 4.4.90 |
| M3b-1（已完成） | 全局热键（Raw Input 主通道 + 旧通道回退）、语音输入（/pet/v1/stt + 截图并发送）、手动朗读/停止与朗读音量 | 4.4.91 |
| **M3b-2（已完成）** | **本地 edge TTS 兜底（`EdgeTts`：Qt WebSockets 直连 + Sec-MS-GEC v2 + SSML + 重试/回落默认音色/缓存、`AppController` 注入 `VoiceChannel::setFallbackSynth`、设置页兜底音色/语速/音调）** | **4.4.92** |
| **M3c-1（已完成）** | **主动播报与唤醒：`Chime` 报时 / `Festival` + `FestivalCalendar` 节日提醒 / `Divination` 每日一签 / `ProactiveScheduler` 调度 / `DshClient::claimProactive` 主动唤醒取件、配置旧平铺键 + 设置页「主动播报」分组 + 右键/托盘手动入口** | **4.4.93** |
| **M3c-2（已完成）** | **本地 OCR（`OcrService`：进程内 ONNXRuntime C++ 1.32.0 + PP-OCRv6 det/cls/rec 模型、RapidOCR 前/后处理与 CTC 复刻）+「看看屏幕（`pet-screen`）/ 截图提问（`pet-shot`）」热键/右键/托盘全链（截主屏 → OCR → 附截图与 OCR 文本发 DSH → 气泡 + 朗读）** | **4.4.94** |

### 1.2 M3a 已落地内容（代码/测试/部署均已完成）

- `cpp/src/core/SpeechText.*`：移植旧 Python `chat_reply_voice.py` 的 `stripActions` / `cleanForSpeech` / `splitSentences` / `tailSentence` 口径（括号舞台指示逐层剥、行内代码不算、代码块→「代码略」、单句 ≤80 字软/硬切）。**与插件 `pet-suite/package/src/tts.ts` 的 `stripSpeechActions` 逐字同口径是红线**（DEVELOPMENT §9 #75），改任何一侧必须重跑 `node tools/probe-speech-actions-contract.mjs`。
- `cpp/src/core/DshTts.*`：`POST /pet/v1/tts`（带 `x-pet-strips-actions: 1`）+ `GET` 音频下载 + `<dataDir>/tts-cache/dsh-<key>.mp3` 原子缓存 + 结论四分（`Audio` / `NothingToSpeak` 422 / `Refused` 403 `tts-disabled` / `Failed`）+ `fallbackCategory`。
- `cpp/src/core/AudioClip.*`：FFmpeg 整段解码 mp3/wav → 16-bit PCM（上限 180 秒）；`cpp/src/platform/AudioOut.*`：winmm `waveOut` 独立设备播放 + 音量缩放 + 25ms 轮询。
- `cpp/src/core/VoiceChannel.*`：进程内唯一朗读出口 `Idle → Synthesizing → Playing`，45s 合成看门狗 + 播放看门狗、`stop()` 取消在飞合成、`setFallbackSynth()` 兜底钩子（**M3b-2 起由 `AppController` 注入本地 edge 兜底**）。
- `cpp/src/core/ReplySpeechReader.*`：回复拆句滴灌，同源替换未播队列、忙时 250ms 重试。
- `Config` 新增 `chat_reply_voice_enabled`（默认 false）；设置页「语音（TTS）」区；`AppController` 在对话窗回复 `completed` 时 `feed()`；`PetWindow::setAudioDuck(bool)` 语音期间点击音效降到 30%；关闭开关时清队并停播。
- `tests/test_voice.cpp`：新增独立 Qt Test 目标 `pet_cpp_voice_tests`（6 用例 + 1 个 `PET_CPP_DSH_URL` 门控真机用例）。

### 1.3 M3a 实测数据（已核实）

- `pet_cpp_tests`：**35 passed / 0 failed / 1 skipped**；`pet_cpp_voice_tests`：**8 passed / 0 failed / 1 skipped**。
- 真实 DSH TTS 联调（`PET_CPP_DSH_URL=http://192.168.1.170:3001`）：**3 passed / 0 failed**；环 `breeze` (`breeze-tts`)，24 kHz 单声道 2208 ms，缓存命中，解码通过。
- `--self-test`：**72 PASS / exit 0**（源码离屏 + 部署目录真实平台各一次）。
- 部署 `cpp/build/deploy` **158 MB**（`whale-pet-cpp 0.6.0`）；真实桌面运行 17s 无告警，工作集 58.4 MB / 私有 33.9 MB / 线程 10。
- Python 侧基线（仅版本号改动）：ruff 净；全量并行 372 文件 / 7498 用例 → **7483 passed / 0 failed / 15 skipped / 0 errors**（176.4 s）。

### 1.4 M3a 收尾待办（已完成并提交推送）

> 两仓已提交推送；桌宠仓 M3a 修改（版本 `4.4.90`、C++ `0.6.0`、报告、台账、INDEX、README、AGENTS）与主仓文档同步均已完成。
> 下一里程碑见 §2 的 M4（M3b-1 / M3b-2 见 §1.5，M3c-1 见 §1.6，M3c-2 见 §1.7）。

### 1.7 M3c-2 已落地内容（4.4.94，2026-12-23 提交并推送）

- `cpp/src/core/OcrService.*`：进程内 ONNXRuntime C++ 1.32.0（NuGet `microsoft.ml.onnxruntime.1.32.0.nupkg`，CPU-only；本机解压 `F:/onnxruntime/1.32.0/{include,lib,bin}`）+ `resources/rapidocr_models` 三模型（`PP-OCRv6_det_small.onnx` / `ch_ppocr_mobile_v2.0_cls_mobile.onnx` / `PP-OCRv6_rec_small.onnx`）；纯 C++ 复刻 RapidOCR 0.x 预处理/DB 后处理/CTC 贪心解码（字符表 18710 项内嵌 rec 元数据），不引入 OpenCV/NumPy/Python；`readingLines`/`readingOrder`/`joinInline`/`renderText` 与提示词对齐旧 Python；模型目录解析（`DSH_PET_OCR_MODEL_DIR` / exe 旁 `resources/rapidocr_models` / 向上 8 级）与缺件人话文案；`recognize` 同步 / `recognizeAsync` 单线程池 / `probe` / `shutdown`，每次识别栈上构造并析构 `OcrEngine`（`DisableCpuMemArena` + 1–2 线程 + 关自旋）。
- 「看看屏幕（`pet-screen`）/ 截图提问（`pet-shot`）」：热键 `look_screen`/`screen_capture`（替换 M3b-1 占位气泡）、右键菜单与托盘「看看屏幕」「截图提问」→ 截主屏 `grabWindow(0)` → 气泡「让我看看…」/「让我看看这张图…」6000 ms → 本地 OCR → 附 `screenshot.png` 图片附件 + OCR 文本发 DSH → 成功气泡 `max(4000, min(12000, 字数×150))` + 投喂 `ReplySpeechReader`（不进对话窗，红线 6）；DSH 未启用 / 忙 / 4s 限流 / 截屏或 OCR 失败 / 空回复 / 非 completed / 流失败全部显式气泡；Win32 取前台应用「进程名 | 标题」。
- 构建/许可/自检：CMake `0.9.0`→`0.9.1` + `PET_ONNXRUNTIME_ROOT`（默认 `F:/onnxruntime/1.32.0`）+ POST_BUILD 拷 `onnxruntime.dll`（20.6 MB）/ `onnxruntime_providers_shared.dll`；`THIRD_PARTY_NOTICES.md` 新增第 10 节 ONNXRuntime（MIT）+ 部署目录 `ONNXRuntime-LICENSE.txt` / `ONNXRuntime-ThirdPartyNotices.txt`；`--self-test` **91 PASS**（新增 5 项 OCR 检查）。
- 测试与部署：新 `pet_cpp_m3c2_tests` 11 passed；其余五套 Qt Test 35/8/12/11/13 passed（前四套各 1 skipped）；部署直接更新 `cpp/build/deploy` 为 0.9.1（**178 MB**，+ONNXRuntime 约 20.6 MB）；旧 Python 同一合成图基准 2.71 s，C++ 识别出同样文字。
- 待真机确认：真实桌面截屏 OCR 中文并发 DSH 视觉提问（看看屏幕 / 截图提问）、物理热键与右键/托盘点击；M4 打包须把 `resources/rapidocr_models` 随包携带并加 sha256 校验。

- [x] **T0-1 补齐 PR 报告纪律**：`PR-REPORT-CPP-REWRITE-M3A-4.4.90-2026-12-23.md`（同目录） 现有「一、结论 / 二、改动清单 / 三、验证记录 / 四、性能分析 / 五、已知限制与下一步」，缺必备章节 **`修改文件说明`** 与 **`实机运行记录`**。`tests/test_pr_report_discipline.py` 当前 **1 failed / 306 passed**，按 `docs/PR-REPORT-TEMPLATE.md` 补齐（判定标准见 DEV-HANDOVER §8.3）后复跑至全绿。
- [x] **T0-2 真机听一次（自动部分已验）**：真实 DSH `192.168.1.170:3001` 合成+解码通过，`PET_CPP_DSH_PLAY=1` 门控探针经真实 winmm `waveOut` 播完整段（日志「真实设备播放完成：2208ms」，9 passed / 4292 ms）；**人耳听感与设置页开关→对话→朗读的桌面点击链路仍待用户确认**。
- [x] **T0-3 修已知偶发抖动**：根因是 `QTRY_VERIFY(pos() != before)` 可能仅 y 变、x 尚未跨过取整边界；改为等 `pos().x() != before.x()` 再量 `dx`，连跑 6 次通过。
- [x] **T0-4 提交并推送两仓**：按 §5 纪律，桌宠仓 `git add -A && git commit`、主仓同步 `AGENTS.md` / `docs/DEVELOPMENT.md` / `docs/pet-suite-changes.md` 提交；`git push origin main`（代理 7897 若 SSL 握手失败，用 `env -u HTTPS_PROXY -u HTTP_PROXY -u ALL_PROXY -u https_proxy -u http_proxy -u all_proxy git -c http.proxy= -c https.proxy= push` 直连）。

### 1.6 M3c-1 已落地内容（4.4.93，2026-12-23 提交并推送）

- `cpp/src/core/Chime.*`：语音报时——六种节奏（`hourly`/`every_30`/`every_15`/`every_5`/`every_minute`/`custom`）、`isChimeMinute`/`nextChimeInSeconds`/`chimeSlot`/`chimeIndexInDay`、中文口播与气泡文本、台词库 120 中/96 英（`zh` 前缀选库、自定义替换）、64 位 LCG + Fisher–Yates 日期确定性洗牌。
- `cpp/src/core/Festival.*` + `FestivalCalendar.*` + `FestivalTables.h`：46 项节日/节气/西方节日（清明双类别）；`lunar-python` 生成的 1900–2100 农历/节气查表（运行期零依赖）；提醒时间 1..6 次均分 09:00–21:00 或自定义；文案池 + 自定义追加；槽位与启动补提醒。
- `cpp/src/core/Divination.*`：48 支签、档位权重 4/18/56/22、`splitmix64` 日种子、同一天同一支、一轮 48 天不重复；状态清洗落盘；等待→揭签（2.8s 静默）；点击提示一天一次。
- `cpp/src/core/ProactiveScheduler.*`：20s tick 槽位去重、节日语音让位报时、启动补提醒不双播、通道忙只留最新待播每 500ms 重试、手动入口；`DshClient::claimProactive`（`POST /pet/v1/proactive/claim`，5s/60s 轮询，失败退避 ×2 封顶 ×20）。
- 配置/设置页/菜单：`Config` 旧 Python 同名平铺键 `voice_chime_*`/`festival_reminder_*`/`festival_custom_quotes_*`/`divination_*`；设置页「主动播报（报时 / 节日 / 抽签）」分组；`PetWindow` 右键与托盘三项手动入口。
- 测试与部署：新 `pet_cpp_m3c1_tests` 13 passed；其余四套 Qt Test 35/8/12/11 passed（各 1 skipped）；`--self-test` **86 PASS**（源码离屏 + `build/deploy` 真实平台 0.9.0）；**部署目录口径变更：直接更新 `cpp/build/deploy`，不再建 `deploy-m3bN`；`deploy-m3b1`/`deploy-m3b2` 已删除**。
- 待真机确认：报时/节日/抽签/主动唤醒的桌面听感与气泡、右键/托盘手动入口、真实插件主动唤醒取件。

### 1.5 M3b-2 已落地内容（4.4.92，2026-12-23 提交并推送）

- `cpp/src/core/EdgeTts.*`：本地 edge TTS 兜底——`QWebSocket::open(QNetworkRequest)` 直连官方 WSS（可带自定义原始头，无需自写握手；`setProxy(QNetworkProxy::NoProxy)` 绕系统代理）；`Sec-MS-GEC` v2 令牌（300 秒时间桶 + 改造 SHA-256 + CS64，4 组 Python 向量对齐）；`speech.config` + `ssml` 两帧请求（XML 转义）；长文本按 4096 字节分片逐片合成；二进制帧 2 字节大端头长解头（`Path:audio` + `audio/mpeg`，空终止帧允许）；单次 12 秒看门狗、重试 2 次（1.5 秒间隔）后回落默认音色 `zh-CN-XiaoxiaoNeural`（最多 6 次尝试）；缓存 `edge-<sha256(voice|rate|pitch|text)>.mp3`（≥256 字节命中）。
- 接线：`AppController` 注入 `VoiceChannel::setFallbackSynth()`（`finished` 经 `QTimer::singleShot(0)` 异步回传，避免在失败处理栈内重入播放；退出取消在飞合成；改设置热更新）；`VoiceChannel` 未改（403 Refused / 422 NothingToSpeak 不走兜底）。
- 配置与设置页：`Config` 新增 `edgeTtsVoice` / `edgeTtsRate` / `edgeTtsPitch`（JSON 键 `voice_chime_voice` / `voice_chime_rate` / `voice_chime_pitch`，语速 -100..100、音调 -50..50 夹取）；设置页语音区「本地兜底音色」（36 项静态表）/「兜底语速」/「兜底音调」。
- 测试与部署：新 `pet_cpp_m3b2_tests`（11 passed / 1 skipped 默认；`PET_CPP_EDGE_LIVE=1` 真实 edge 12 passed，日志「真实 edge TTS：音色=zh-CN-XiaoxiaoNeural 时长=2304ms 采样率=24000 尝试=1」）；`--self-test` **80 PASS**；部署副本 `cpp/build/deploy-m3b2`（158 MB / 0.8.0，新增 `Qt6WebSockets.dll`；`build/deploy` 旧 0.6.0 未替换，原运行实例已被用户退出）。其余三套 Qt Test 35/8/12 passed；ruff 净；Python 全量并行 7487 passed / 0 failed / 15 skipped / 0 errors（174.6 s）。
- 待真机确认（非自动可验）：设置页兜底音色/语速/音调 → 关闭 DSH 后对话窗「朗读」兜底出声的人耳听感；真实物理热键/真实麦克风全链（M3b-1 遗留）。

---

## 2. 接下来要做的（路线图与并行任务包）

> 以下按 `cpp/README.md` 路线图拆成可并行的任务包。**热点文件（见 §3）由集成者串行合并**，各任务包只拥有自己的新文件 + 一份接线说明。

### M3b（全部完成：M3b-1 4.4.91、M3b-2 4.4.92）

> T1–T4 均已落地并推送（详见 §1.1 / §1.5 与桌宠仓 `fork-deltas-archive.md`（同目录） R32 追加块、`cpp/README.md`）。M3b-2 实际实现走 `QWebSocket::open(QNetworkRequest)` 带自定义原始头（无需自写握手）+ `NoProxy` 直连，协议细节与测试见 `docs/PR-REPORT-CPP-REWRITE-M3B-2-4.4.92-2026-12-23.md`。

### M3c（全部完成：M3c-1 4.4.93、M3c-2 4.4.94）

> T5 OCR 已按 M3c-2 落地并推送（详见 §1.7 与 `PR-REPORT-CPP-REWRITE-M3C-2-4.4.94-2026-12-23.md`（同目录））；T6（报时 / 节日 / 每日一签 / 主动唤醒）见 §1.6 与 M3c-1 报告。M3c 全部完成，下一里程碑 M4。


| 任务包 | 目标与边界 | 关键依据 | 验收标准 |
|---|---|---|---|
| **T5 OCR（M3c-2，已完成 4.4.94）** | 新增 `cpp/src/core/OcrService.*`，onnxruntime C++（NuGet 1.32.0 CPU-only，`F:/onnxruntime/1.32.0`）+ `resources/rapidocr_models`；「看看屏幕 / 截图提问」热键/右键/托盘链路 = 截主屏 → OCR → 附文本/图片发 DSH（`pet-screen` / `pet-shot`）。随包许可：`THIRD_PARTY_NOTICES.md` §10 + `ONNXRuntime-LICENSE.txt` / `ONNXRuntime-ThirdPartyNotices.txt` | 旧 Python `pet/screen_capture/ocr.py`、`pet/vision.py`；第三方许可随包 | 单测假服务器端到端 + 真实整图 OCR 中文（已验）；真机截屏识别中文并发图提问待用户确认 |

### M4（T7 已完成：4.4.95；余 T8 / T9）

> **T7 平台层拆分已落地并推送**（2026-12-23，`PR-REPORT-CPP-REWRITE-M4-T7-4.4.95-2026-12-23.md`（同目录））：公共头留 `platform/`（调用方 include 不变）、win 实现原样迁入 `platform/win/`（内容零改动）、`platform/linux|macos/` 显式失败桩、CMake `PET_PLATFORM_SOURCES` 按平台选源、截屏下沉 `ScreenCapture`（AppController 一行委托）。纯结构重构零行为变化：六套 Qt Test 全绿、自检 91 PASS、Python 全量 7493 passed。

| 任务包 | 目标与边界 |
|---|---|
| ~~T7 平台层与主动识屏~~ | ✅ 已完成（4.4.95）。Linux/macOS 桩换真实实现（ALSA/PulseAudio、CoreAudio、X11/Wayland 热键、CGEventTap）归入 T9 前置 |
| ~~T8 配置全量迁移~~ | ✅ 已完成（4.4.96）：首次启动按候选优先级（`whale-pet-standalone-*` → `dsh-pet-standalone` → 上游 webm-chat）发现旧 `config.json`，复用 `Config::fromJson` 同一套容错解析导入功能键（50 键清单）、原子落盘、显式日志；**档/绑定/记忆等 AI 配置不导入（红线 1/2/8）、旧文件只读**。真实旧配置端到端 35 导入 / 69 忽略 |
| **T9 三端打包与瘦身** | Windows Inno（`packaging/dsh-pet.iss`）、Linux、macOS；**179 MB 中 FFmpeg 5 个 DLL 占 126 MB、ONNXRuntime 约 20.6 MB**，评估精简自编译或换 libvpx 直连；随包携带 `resources/rapidocr_models`（含 sha256 校验）、`FFmpeg-LICENSE.txt`、`ONNXRuntime-LICENSE.txt` / `ONNXRuntime-ThirdPartyNotices.txt` 与 `THIRD_PARTY_NOTICES.md`；CI 与部署冒烟 |

---

## 3. 并行分工与文件归属（避免冲突）

| 文件 / 目录 | 归属 | 说明 |
|---|---|---|
| `cpp/src/core/EdgeTts.*`、`VoiceInput.*`、`OcrService.*`、`ProactiveScheduler.*`、`HotkeySpec.*` | 各任务包独立新增 | 互不重叠 |
| `cpp/src/platform/RawInputHotkeys.*`、`platform/<os>/` | T2 / T7 | 独立新增 |
| `cpp/src/core/Config.h/.cpp` | **集成者串行** | 所有配置键集中在此，新增键按既有容错夹取风格写，JSON 键名与旧 `config.json` 同形 |
| `cpp/src/ui/SettingsDialog.h/.cpp` | **集成者串行** | 所有设置区集中在此；先合配置键再合界面 |
| `cpp/src/app/AppController.h/.cpp` | **集成者串行** | 所有信号接线集中在此 |
| `cpp/CMakeLists.txt` | **集成者串行** | 源文件、版本、链接库、测试目标 |
| `cpp/src/main.cpp`（`--self-test`） | **集成者串行** | 自检项集中追加 |
| `cpp/tests/test_core.cpp` | **集成者串行** | 主测试文件；语音单独放 `test_voice.cpp`，新领域可另建 `test_<domain>.cpp` 目标 |
| `docs/PR-REPORT-*`、`docs/INDEX.md`、`fork-deltas-archive.md`（同目录）、`README.md`、`AGENTS.md`、`pet/__init__.py`、`packaging/dsh-pet.iss` | **集成者串行** | 每里程碑一份 PR 报告 + 台账追加 + 版本同步 |

**并行协议**：每个任务包先在 `cpp/src/` 自己的新文件里完成纯逻辑与单测，向集成者提交「接线清单」（新增配置键、信号、需要接的调用点）；集成者按上表串行合并、跑全量测试、统一写文档与提交。不要多个 Agent 同时编辑热点文件。

---

## 4. 环境与命令速查（全部已实测）

| 项 | 值 |
|---|---|
| Python | `F:\code\鲸鱼娘\.venv\Scripts\python.exe`（3.11；**禁止裸 `python`**，系统默认 3.15） |
| Qt | `F:\Qt\6.12.1\msvc2022_64`（6.12.1 LTS，含 Core/Gui/Widgets/Network/WebSockets/Svg/Multimedia） |
| FFmpeg | `F:\ffmpeg\8.1\lgpl-shared`（LGPL-3.0-or-later，动态链接兼容 AGPL；5 个 DLL 随包） |
| ONNXRuntime | `F:\onnxruntime\1.32.0`（MIT，CPU-only C++ 开发包，NuGet 包解压；`include/` `lib/onnxruntime.lib` `bin/`；原始包 `F:\onnxruntime\extract\` 留 `LICENSE` / `ThirdPartyNotices.txt`） |
| CMake | `D:\IDEA\Visual Studio\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe` |
| 生成器 | `-G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON` |
| 部署工具 | `%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe`；`F:\Qt\6.12.1\msvc2022_64\bin\windeployqt.exe` |
| 真实 DSH | `http://192.168.1.170:3001`（**`127.0.0.1:3001` 不通**；口令留空，`auth.mode: local-open`，pet-suite 0.1.0） |

```bash
# 配置 + 编译
cd /f/code/鲸鱼娘/vendor/dsh-pet-indesktop/cpp
"/d/IDEA/Visual Studio/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" -S . -B build -G "Visual Studio 18 2026" -A x64 -DCMAKE_PREFIX_PATH=F:/Qt/6.12.1/msvc2022_64 -DBUILD_TESTING=ON
"/d/IDEA/Visual Studio/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe" --build build --config Release --parallel

# 两套 Qt Test（强烈建议 -o file,txt，Windows 控制台输出不稳定）
export QT_QPA_PLATFORM=offscreen PATH="/f/Qt/6.12.1/msvc2022_64/bin:$PATH"
./build/Release/pet_cpp_tests.exe -o "C:/Users/13307/AppData/Local/Temp/pet_cpp_tests.txt,txt"
./build/Release/pet_cpp_voice_tests.exe -o "C:/Users/13307/AppData/Local/Temp/pet_cpp_voice_tests.txt,txt"
./build/Release/pet_cpp_m3c2_tests.exe -o "C:/Users/13307/AppData/Local/Temp/pet_cpp_m3c2_tests.txt,txt"

# 源码离屏自检 / 部署目录真实平台自检
./build/Release/whale-pet-cpp.exe --data-dir "<临时目录>" --assets-dir "F:/code/鲸鱼娘/vendor/dsh-pet-indesktop/assets" --self-test
env -u QT_QPA_PLATFORM ./build/deploy/whale-pet-cpp.exe --data-dir "<临时目录>" --self-test

# 真实 DSH 门控联调（默认跳过，设环境变量才跑）
export PET_CPP_DSH_URL="http://192.168.1.170:3001"   # 另可设 PET_CPP_DSH_TOKEN / PET_CPP_DSH_SEND

# 部署目录（直接更新 build/deploy；exe 被运行中的实例锁定时先退出桌宠）
export PATH="/f/Qt/6.12.1/msvc2022_64/bin:$PATH"
windeployqt --release --no-translations --no-system-d3d-compiler --no-opengl-sw --dir build/deploy build/Release/whale-pet-cpp.exe
cp build/Release/whale-pet-cpp.exe build/Release/avcodec-62.dll build/Release/avformat-62.dll build/Release/avutil-60.dll build/Release/swscale-9.dll build/Release/swresample-6.dll build/Release/onnxruntime.dll build/Release/onnxruntime_providers_shared.dll build/deploy/
cp /f/ffmpeg/8.1/lgpl-shared/LICENSE.txt build/deploy/FFmpeg-LICENSE.txt
cp /f/onnxruntime/extract/LICENSE build/deploy/ONNXRuntime-LICENSE.txt
cp /f/onnxruntime/extract/ThirdPartyNotices.txt build/deploy/ONNXRuntime-ThirdPartyNotices.txt

# Python 侧基线（每次改动后必跑）
cd /f/code/鲸鱼娘/vendor/dsh-pet-indesktop
export QT_QPA_PLATFORM=offscreen PYTHONUTF8=1 CODEBUDDY_SAFE_DELETE_ENABLED=0
/f/code/鲸鱼娘/.venv/Scripts/python.exe -m ruff check pet tests scripts
/f/code/鲸鱼娘/.venv/Scripts/python.exe scripts/run_parallel_suite.py
/f/code/鲸鱼娘/.venv/Scripts/python.exe -m pytest -q tests/test_pr_report_discipline.py

# 台账索引（每笔改动后）
/f/code/鲸鱼娘/.venv/Scripts/python.exe scripts/ledger_index.py
/f/code/鲸鱼娘/.venv/Scripts/python.exe scripts/ledger_index.py --check
```

---

## 5. 纪律与红线（违反 = 返工）

1. **先查证、再行动**：协议先读 `pet-suite/package/src/*.ts` 与旧 Python 实现，不凭记忆猜接口；改设置前读 `vendor/dsh-pet-indesktop/docs/SETTINGS-CHANGE-GATES.md`。
2. **测试先行 + 交付三份证据**：每个里程碑 PR 报告须齐备「修改文件说明 / 性能分析 / 实机运行记录」（以 `tests/test_pr_report_discipline.py` 与 `docs/PR-REPORT-TEMPLATE.md` 为准）并登记 `docs/INDEX.md`；跑两套 Qt Test + `--self-test` + Python ruff + 全量 pytest。
3. **台账与快照化**：桌宠侧改动记 `docs/fork-deltas-archive.md`（桌宠仓）（R32 轮次末尾 `**R32 / 日期 追加：…**`，不占号、不另开条），`ledger_index.py` 重建目录并 `--check`；主仓侧只追加 `docs/pet-suite-changes.md`。**禁止把 delta 流水账复述进 AGENTS.md / DEVELOPMENT.md §0**（只更新版本 / 基线 / 下一步一行）。
4. **版本同步**：桌宠 `v4.4.N` 十进制逐笔 +1 → `pet/__init__.py` `__version__` + `packaging/dsh-pet.iss`（保持 UTF-8 BOM + CRLF）；C++ `CMakeLists.txt` `project(VERSION)` + `tests/test_core.cpp` 中 `x-pet-client-version` 断言同步。
5. **文档读取纪律**：设计稿 ~316KB，按 § grep 定位只读目标段；台账归档卷按 `R<n> /` 或 `D<n>（` 搜后只读该段；全仓 grep 一律加 `--glob '!vendor/dsh-pet-indesktop/docs/'`（上游 290 份文档满是退役旧口径）。
6. **C++ 特有坑**：
   - QtMultimedia 丢 VP9 alpha、Qt 自带 avcodec 无 libvpx → 必须用 FFmpeg `libvpx-vp9` 解码；Windows 静态库 `.lib` 需全路径；`windeployqt` 只带 `qwindows.dll`。
   - `windeployqt` 后 `QT_QPA_PLATFORM=offscreen` 在部署目录会 exit 127，部署自检用真实平台。
   - 原生 `<select>` 的 `<option>` 必须显式带系统色；列表增删/排序事件处理器须从数据 `source` 派生，不从 VNode 派生。
   - 语音期间气泡必须用 `holdAutoHide()` / `releaseAutoHide()` 暂停倒计时，绝不按固定估算时长隐藏；朗读文本口径与插件 `stripSpeechActions` 逐字一致。
7. **产品红线（设计稿权威）**：记忆命名空间 = 档、入口显式绑定、运行期零自动建档；一个 scope 只有一个记忆 owner；弹幕/群聊他人消息 = 不可信输入（稳定 ID 单独成账）；人设与 preset 解耦，聊天 preset 工具白名单默认只 `memory / attachment / todo`；桌宠聊天窗只做「当前会话」；一切失败显式报错 + 降级路径，绝不静默；所有 AI 配置在 DSH 插件设置侧。
8. **编码与推送**：写文档/脚本避免工具参数乱码（用 `chr(10)` 构造换行、写后扫描 `锛/鈥/鍏/\ufffd`）；`packaging/dsh-pet.iss` 保留 BOM+CRLF、`THIRD_PARTY_NOTICES.md` 为 CRLF；推送只推 `main`、不推标签；不打包、不发 Release（无软件 Release，仅素材 `assets-v1`；正文不带 `@` 提及作者）。
9. **版权**：保留上游 LICENSE（MIT）；FFmpeg 为 LGPL-3.0-or-later 动态链接并随包携带 `FFmpeg-LICENSE.txt`；ONNXRuntime 为 MIT（M3c-2 起）并随包携带 `ONNXRuntime-LICENSE.txt` / `ONNXRuntime-ThirdPartyNotices.txt`。

---

## 6. 关键接口速查（DSH 插件 `/pet/v1`）

| 路由 | 用途 | C++ 侧实现 |
|---|---|---|
| `POST /pet/v1/sessions` `{channel}` | 解析入口会话（返回 `sessionId`/`title`/`slot`/`card`）；**真实插件 `slot` 是 id 字符串，档名需从 `GET /pet/v1/sessions` 总览补查** | `DshClient` |
| `GET /pet/v1/sessions/{id}/messages?limit=50` | 拉历史（跳过 tool、附件 `[图片 名]` 占位） | `DshClient` / `DshProtocol` |
| `POST /pet/v1/sessions/{id}/messages` | 发文本 + `client_msg_id` + `attachments` 引用，消费 SSE（`token`/`tool`/`done`/`error`） | `DshClient` / `DshProtocol` |
| `POST /pet/v1/sessions/{id}/attachments` | 图片上传（`kind:image`、`name`、`data` base64） | `DshClient` |
| `POST /pet/v1/admin/bindings` `{op:'forget-session'}` | 两段式确认（409 取 `confirmCode` 带码重发）→ 会话缺失自愈 | `DshClient` |
| `POST /pet/v1/tts` `{text, entry?, session_id?}` | 语音合成（带 `x-pet-strips-actions: 1`；422 `tts-nothing-to-speak` / 403 `tts-disabled`），返回 `{url,key,ring,ringName,cached,ms}` → `GET {base}{url}` | `DshTts` |
| `/pet/v1/health` | 健康检查 | `DshClient::checkHealth` |

请求头统一：`authorization: Bearer <token>`（本机留空）、`x-pet-client-id: pet`、`x-pet-client-version: <CMake 版本>`。
**入口命名**：`pet-ai`（桌宠·对话）、`pet-files`（桌宠·文件识别，D126 文件解读固定走此入口）；按入口分别缓存 session / 标题 / 档名 / 角色卡名。
