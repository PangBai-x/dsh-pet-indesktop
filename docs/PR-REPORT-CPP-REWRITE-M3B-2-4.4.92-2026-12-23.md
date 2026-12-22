# PR 报告：桌宠 C++（Qt 6.12）重构 M3b-2——本地 edge TTS 兜底（4.4.92）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/` 与版本号；旧 Python 版与插件未动）
- 版本：`4.4.91` → `4.4.92`（C++ 工程 `0.7.0` → `0.8.0`；未打包、未发 Release）
- 用户口径：「继续」（M3b-1 提交推送后按 `cpp/README.md` 路线图完成 M3b 最后一块：本地 edge TTS 兜底）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

M3b-2 落地：**本地 edge TTS 兜底（`EdgeTts`）接入 `VoiceChannel::setFallbackSynth()`**——DSH 未启用或合成失败（`Failed`）时自动改用微软 edge 在线音色念出，`Refused`（档关闭语音）/`NothingToSpeak`（全是括号动作）不触发；真机联调已念出中文（24 kHz 单声道 2304 ms）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 协议移植 | 对齐 Python `edge_tts` 7.3.1：`wss://speech.platform.bing.com/.../edge/v1?TrustedClientToken=…&ConnectionId=<32hex>&Sec-MS-GEC=<token>&Sec-MS-GEC-Version=2-143.0.3650.75`；`Sec-MS-GEC v2`（CS64 + 改造 SHA-256，逐行移植 `drm.py`，Python 时间戳向量锁定）；请求头 `Pragma` / `Cache-Control` / `Origin: chrome-extension://…` / `User-Agent`（Edg/143）/ `Accept-Language` / `Cookie: muid=<32hex>;` |
| 2 | 传输与帧 | `QWebSocket::open(QNetworkRequest)`（Qt 6.12 支持自定义原始头，实测假服务器逐项校验）；`QWebSocket::setProxy(NoProxy)` **直连绕开本机系统代理**（旧 Python 版历史坑）；文本帧 `Path:speech.config` + `Path:ssml`；二进制帧前 2 字节大端头长（含自身）→ `Path:audio` / `Content-Type: audio/mpeg` + mp3；`turn.end` 收口；无音频 / 不可播 / 未知帧显式失败 |
| 3 | 文本与分片 | 去不可见控制字符（0-8/11-12/14-31→空格，Tab/LF/CR 保留）；XML 转义 `& < >`；SSML `<speak><voice><prosody pitch rate volume>`；超 4096 字节按 UTF-8 字符边界分片（实体不拆），每片一轮 WS 连接后拼接音频 |
| 4 | 重试与音色回落 | 每个候选音色 2 次、间隔 1.5 s；主音色失败退默认 `zh-CN-XiaoxiaoNeural` 再试 2 次；每次尝试 12 s 看门狗（最坏 4×12+3×1.5≈52.5 s < `VoiceChannel` 兜底 60 s 看门狗）；结果带 `attempts` / `fallbackVoice` / `voice` |
| 5 | 缓存与配置 | `<dataDir>/tts-cache/edge-<sha256>.mp3`（键 = `音色|语速|音调|文本`；≥256 字节命中不联网；QSaveFile 原子写，失败不留半截）；`Config` 新增 `voice_chime_voice` / `voice_chime_rate` / `voice_chime_pitch`（旧 Python 同名键，默认 `zh-CN-XiaoxiaoNeural` / 0 / 0，越界夹取）；设置页「语音（TTS）」区新增本地兜底音色下拉 + 语速/音调 SpinBox |
| 6 | 接线 | `AppController` 创建 `EdgeTts` 并注入 `VoiceChannel::setFallbackSynth()`（兜底回调 `done(ok, audioPath, error)`；`EdgeTts::finished` 异步回传，避免在 `VoiceChannel::handleFailure` 栈内重入）；设置保存实时更新选项；退出取消在飞合成；日志记录「语音来源：本地 edge 兜底 · 音色 · 新合成/缓存命中 · 尝试次数」 |

**红线 / 不变量**：

- 失败显式报错（红线 7）：连不上 / 超时 / 被拒（403）/ 连接中断 / 没返回音频 / 音频不可播 / 缓存写入失败均有归类与中文消息，经 `VoiceChannel::speechFailed` 冒泡对话窗；绝不静默。
- `VoiceChannel` 兜底口径未变：只有 DSH 未启用或 `Failed` 退兜底；`Refused`（403 `tts-disabled`）与 `NothingToSpeak`（422）仍只出文字/跳过，不绕过插件档设置。
- 所有 AI 配置仍以 DSH 插件为主（红线 8）；本地兜底只保留旧 Python 版就有的音色/语速/音调三项非 LLM 配置。
- 直连（NoProxy）：本机系统代理环境下真机联调通过（1 次尝试、1170 ms 内完成）。

## 二、修改文件说明

基线 `49838b2`（M3b-1 / 4.4.91）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/EdgeTts.h` | +150（新） | `EdgeTtsOptions`（voice/rate/pitch/endpoint 覆盖）、`EdgeTtsResult`（Audio/Failed + audioPath/message/category/voice/cached/fallbackVoice/attempts）、`EdgeTts` 类：`synthesize(text, cacheDir)` / `cancel()` / `setRetryPolicy(times, delayMs)`；纯函数 `generateSecMsGec` / `buildSsml*` / `buildCommandRequest` / `buildSsmlRequest` / `timestampText` / `cleanText` / `escapeXml` / `splitForSsml` / `cacheKey` / `rateArg` / `pitchArg` / `normalizeVoice` / `voiceOptions`（36 音色同旧 Python） |
| `cpp/src/core/EdgeTts.cpp` | +808（新） | 移植 `edge_tts/drm.py`（改造 SHA-256 轮/扩展/初始化 + CS64 摘要 → `<16hex>-<64hex>` 令牌）；`QWebSocket` 连接/帧收发状态机（Idle/Connecting/Streaming/Retrying/Finishing，generation 防陈旧回调）；12 s 单次看门狗；两候选音色 × 2 次重试；4096 字节分片；`DshTts::looksPlayableAudio` 准入；`QSaveFile` 原子写 `edge-<key>.mp3`；NoProxy 直连；失败归类（连不上 / 被服务拒绝（403）/ 请求超时 / TLS 握手失败 / 连接被中断 / 服务端响应异常 / 没返回音频 / 写入失败） |
| `cpp/src/core/Config.h/.cpp` | +4 / +13 | 新增 `edgeTtsVoice` / `edgeTtsRate` / `edgeTtsPitch`（JSON 键 `voice_chime_voice` / `voice_chime_rate` / `voice_chime_pitch`，旧 Python 同名；空串回退默认、音色截 64 字、语速夹 −100..100、音调夹 −50..50） |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +4 / +39 | 「语音（TTS）」区提示更新（说明 DSH 主链 + 本地 edge 兜底）；新增「本地兜底音色」下拉（`EdgeTts::voiceOptions()`，未知音色保留为一项）、「兜底语速 / 音调」SpinBox；`accept()` 写回配置 |
| `cpp/src/app/AppController.h/.cpp` | +6 / +54 | 新增 `EdgeTts *m_edgeTts` 与 `m_voiceFallbackDone` 回调槽；启动时按配置建 `EdgeTts`、接 `finished` → 调用兜底回调、`setFallbackSynth` 调 `synthesize`（忙/失败立即 `done(false)`）；`applySettings` 同步选项；`aboutToQuit` 取消在飞合成并清回调 |
| `cpp/src/main.cpp` | +23 | `--self-test` 增加 4 项（Sec-MS-GEC v2 向量、SSML 参数/转义、默认音色/语速/音调配置、缓存键确定性）；**80 PASS** |
| `cpp/CMakeLists.txt` | +16 / −3 | 工程版本 `0.7.0` → `0.8.0`；`find_package` 与 `target_link_libraries` 增加 `Qt6::WebSockets`；加入 `EdgeTts` 源文件；新增 `pet_cpp_m3b2_tests` 目标与 CTest 项 |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_m3b2.cpp` | +912（新） | 独立 Qt Test 可执行（`pet_cpp_m3b2_tests`，10 用例 + 1 个 `PET_CPP_EDGE_LIVE` 门控真实 edge 用例）：① Sec-MS-GEC 与 Python `edge_tts` 4 组时间戳向量逐一相等 + 300 s 桶/格式；② 控制字符清洗、XML 转义、rate/pitch 参数、SSML 结构、4096 字节分片（不拆实体/UTF-8、拼回一致）、command/ssml 帧头、UTC 时间串格式、缓存键敏感性；③ 配置键往返/脏值夹取/设置页回读；④ 假 WebSocket 服务端端到端：URL 动态参数（ConnectionId 32hex / Sec-MS-GEC / Version）、6 个请求头（Origin 仅一次、Cookie muid 32hex 大写）、speech.config 输出格式、SSML 音色/文本/时间戳、两帧音频拼接、终止空帧、`turn.end`、落盘内容与缓存命中不联网；⑤ 握手失败 → 无音频 → 默认音色成功的重试/音色回落序列（3 次连接、2 次 SSML、`fallbackVoice=true`）；⑥ 端口无人监听显式失败、空/纯控制字符拒绝、不可播音频失败不留缓存、`cancel()` 不发信号；⑦ 长文本 4500 字节分 2 片两轮合成并拼接音频；⑧ `VoiceChannel` + 真 `EdgeTts` + 假 WS（DSH 未启用）→ 兜底念完（真实 WAV 经 FFmpeg 解码播放，120 ms）；⑨ 假 DSH 服务器 403/422/502：`Refused` / `NothingToSpeak` 不触发兜底，`Failed` 才触发；⑩ 真实 edge 门控用例（`PET_CPP_EDGE_LIVE=1`） |
| `cpp/tests/test_core.cpp` | +1 / −1 | `x-pet-client-version` 断言随 0.8.0 更新 |

### 文档与版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/__init__.py` | +1 / −1 | `__version__` `4.4.91` → `4.4.92` |
| `packaging/dsh-pet.iss` | +1 / −1 | `#define MyAppVersion "4.4.92"`（UTF-8 BOM + CRLF 保留） |
| `README.md` | +1 | 变更日志新增 v4.4.92 条目 |
| `AGENTS.md` | +N | 现状快照改 4.4.92 / C++ 0.8.0 / M3b-2 |
| `cpp/README.md` | +N | 现状、特性、目录、路线图（M3b-2 ✅）、部署说明（`Qt6WebSockets.dll`）、测试与限制同步 |
| `docs/INDEX.md` | +1 | 登记本报告 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +N | R32 追加 M3b-2 条目；`ledger_index.py` 重建 |
| `docs/PR-REPORT-CPP-REWRITE-M3B-2-4.4.92-2026-12-23.md` | 新增 | 本报告 |

### 未改动（故意没动）

- 旧 Python 版 `pet/`（除版本号）、`tests/`、`scripts/`；插件 `pet-suite/`。
- `VoiceChannel` 兜底语义与看门狗未改（M3a/M3b-1 已有）；`DshTts` 未改。
- OCR/识屏、报时/节日/每日一签/主动唤醒 → M3c；平台层/配置全量迁移/三端打包 → M4。

## 三、实机运行记录

**本机真实环境**：Windows 11 26H2（10.0.26300）x86_64、Qt 6.12.1（含 `Qt6WebSockets`）、FFmpeg 8.1 LGPL。

| 项目 | 命令 / 现场 | 结果 |
|---|---|---|
| Qt Test `pet_cpp_tests` | `QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_tests.exe -o ...txt` | **35 passed / 0 failed / 1 skipped**（6400 ms） |
| Qt Test `pet_cpp_voice_tests` | 默认 | **8 passed / 0 failed / 1 skipped**（1899 ms） |
| Qt Test `pet_cpp_m3b_tests` | 默认 | **12 passed / 0 failed / 1 skipped**（729 ms） |
| Qt Test `pet_cpp_m3b2_tests` | 默认 | **11 passed / 0 failed / 1 skipped**（4853 ms；`edgeTtsLiveProbe` 默认跳过） |
| 真实 edge 门控用例 | `PET_CPP_EDGE_LIVE=1 ./build/Release/pet_cpp_m3b2_tests.exe -o ...txt` | **12 passed / 0 failed / 0 skipped**（5934 ms）；日志 `真实 edge TTS：音色=zh-CN-XiaoxiaoNeural 时长=2304ms 采样率=24000 尝试=1`（FFmpeg 解码通过） |
| `--self-test`（源码离屏） | `QT_QPA_PLATFORM=offscreen ./build/Release/whale-pet-cpp.exe --self-test` | **80 PASS / exit 0** |
| `--self-test`（部署目录真实平台） | `./build/deploy-m3b2/whale-pet-cpp.exe --data-dir <tmp> --assets-dir .../assets --self-test` | **80 PASS / exit 0**（`whale-pet-cpp 0.8.0 启动 \| Windows 11 … \| Qt 6.12.1`） |
| 部署副本 | `build/deploy-m3b1` 复制为 `build/deploy-m3b2` + 新 exe + `Qt6WebSockets.dll` | 158 MB，含 `Qt6WebSockets.dll`；原 `build/deploy`（0.6.0）保留 |
| Python 侧基线 | `ruff check pet tests scripts` + `scripts/run_parallel_suite.py` | ruff 净；全量并行 **372 文件 / 7502 用例 → 7487 passed / 0 failed / 15 skipped / 0 errors**（174.6 s） |

**无法自动验证的能力（如实登记）**：

- **设置页点选兜底音色/语速/音调 → 真机听感**：单测覆盖配置往返、设置页回读、真实 edge 合成与 FFmpeg 解码；人耳听感与桌面点击链路待用户确认（可用 `PET_CPP_EDGE_LIVE=1` 复跑探针，或在关闭 DSH 后点对话窗「朗读」）。
- **真实桌面运行**：本轮期间用户误触退出了运行中的旧 0.6.0 实例（原锁定 `build/deploy/whale-pet-cpp.exe` 的进程已退出）；新 0.8.0 部署副本 `build/deploy-m3b2` 自检通过，未替用户启动桌面实例。
- 真实物理热键、真实麦克风完整链路（M3b-1 遗留）仍待用户真机确认。

## 四、性能分析

- 令牌计算：Sec-MS-GEC v2 只做 1 个 SHA-256 块 + 一次 CS64 摘要（纯 32 位整数运算，微秒级）；每次连接现算，无缓存/无后台线程。
- 网络：仅在 DSH 不可用/失败时触发；默认每句 1 次 WSS 连接（真机 1.17 s 内完成合成 + 2304 ms 音频解码）；缓存命中（`tts-cache/edge-<sha256>.mp3`）零网络；长文本每 4096 字节多一轮连接；无轮询、无常驻连接。
- 失败预算：单次尝试 12 s 看门狗；2 音色 × 2 次重试 + 3 次 1.5 s 间隔最坏约 52.5 s，小于 `VoiceChannel` 兜底 60 s 看门狗；`cancel()` 立即断开并停止定时器。
- 内存：音频累计上限 20 MB；常规单句 mp3 数十 KB；`QWebSocket` 与定时器均为 `EdgeTts` 子对象，随对象销毁释放。
- 依赖/包体：新增 `Qt6WebSockets.dll`（约 0.1 MB 级，部署目录仍 158 MB）；未引入额外第三方库。
- 测试耗时：`pet_cpp_m3b2_tests` 4.85 s（默认，含 1.5 s 重试用例的 5 ms 测试策略）/ 5.93 s（含真实 edge 1.2 s）；其余三套 Qt Test 与自检无回归。

## 五、已知限制与下一步

- 未处理 edge 服务 403 时钟偏移校正（Python 版用响应 `Date` 头调 skew）：本机时钟正常，真机 1 次通过；若系统时钟偏差过大需手工校时（失败会归类「被服务拒绝（403）」并显式提示）。
- 兜底固定直连（NoProxy，绕开本机系统代理）；需要走代理才能访问外网的环境暂不支持（后续可按配置加代理项）。
- 单次尝试 12 s 看门狗偏保守：极长分片在慢网下可能超时重试；超长文本建议在 `SpeechText` 切句层保持短句（当前单句 ≤80 字）。
- 未做在线音色表刷新（沿用旧 Python 内置 36 音色；微软下架音色时会自动退默认音色，但设置页仍会列出旧项）。
- 真实桌面运行 0.8.0 的人耳听感、关闭 DSH 后对话窗「朗读」兜底出声、设置页改动后即时生效的桌面链路待用户确认。
- M3b 全部完成；下一步 **M3c**：OCR（onnxruntime C++ + rapidocr 模型）、报时/节日/每日一签/主动唤醒（接语音通道与气泡 hold/release）；之后 M4（平台层/配置全量迁移/三端打包）。
