# PR 报告：桌宠 C++（Qt 6.12）重构 M3b-1——全局热键、语音输入与手动朗读（4.4.91）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/` 与版本号；旧 Python 版与插件未动）
- 版本：`4.4.90` → `4.4.91`（C++ 工程 `0.6.0` → `0.7.0`；未打包、未发 Release）
- 用户口径：「继续」（M3a 收尾后按 `cpp/README.md` 路线图进入 M3b；M3b 拆为 M3b-1 全局热键/语音输入/手动朗读与音量 + M3b-2 本地 edge TTS 兜底）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

M3b-1 落地：**全局快捷键（Raw Input 主通道 + 旧通道回退）+ 语音输入（录音→`/pet/v1/stt`→发消息/截图→朗读回答）+ 对话窗手动朗读/停止朗读 + 朗读音量设置**。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 全局快捷键 | `core/HotkeySpec` 文本口径（`Ctrl+Alt+P`，裸键仅 F1..F24）；`platform/RawInputHotkeys` Raw Input（`RIDEV_INPUTSINK` + 稳定隐藏窗 WndProc）主通道，失败自动回退 `RegisterHotKey` + `WH_KEYBOARD_LL`；五个动作：看看屏幕 / 截图提问 / 语音输入·录音开关 / 发送 / 截图并发送（前两个显式提示待 M3c OCR 接入） |
| 2 | 语音输入 | 录音开关双击确认（600ms 防误触，录音中再按取消）；`AudioIn` winmm `waveIn` 16k 单声道 s16 → WAV；静音/短录音判定（不发 STT 防幻觉）；`DshClient::transcribe` `POST /pet/v1/stt`；`send` 热键结束录音→转写→发对话窗；`capture_send` 发送那刻截全屏（PNG 附件随消息）；录音/识别期间气泡 `holdAutoHide` 常驻；失败保留录音待重试（pending），普通发送无内容显式提示「无可发送内容」，截图并发送无录音只发截图 |
| 3 | 手动朗读 / 音量 | 对话窗新增「朗读」「停止朗读」按钮（朗读最近一条 AI 回复，不受自动朗读开关限制，`ReplySpeechReader::speakNow`）；`chat_reply_voice_volume`（0–100 默认 100）设置页可调，`VoiceChannel` 按样本音量播放；语音输入触发的回复完成时强制朗读回答 |
| 4 | 设置与配置 | `Config` 新增 `chat_reply_voice_volume` 与五个 `hotkey_*` 键（旧 Python 同名键，默认空/不绑，脏值归一/夹取）；设置页新增「语音（TTS）」音量与「全局快捷键」区（录制/清除） |

**红线 / 不变量**：

- 所有失败显式报错（红线 7）：录音设备失败、DSH 未启用/正忙、STT 403/503/502/422、热键注册失败、截图失败都冒泡气泡/日志/对话窗提示，不静默。
- 桌宠只录音+上传，STT 与 TTS 全在 DSH core（红线 8）；不引入本地模型。
- 全局热键只监听不吞键；原生窗口类 `lpfnWndProc` 注册后不变（沿用 4.4.84 修法），重装 100 次无崩溃。
- 旧通道回退自动生效；非法组合键（裸字母/无主键/非 ASCII）在配置与设置页归一为空。

## 二、修改文件说明

基线 `157ddc1`（M3a / 4.4.90）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/HotkeySpec.h/.cpp` | +48 / +303（新） | 快捷键纯文本口径：`parse` / `canonical` / `normalize` / `display`（与旧 Python `hotkey_spec.py` 同表：修饰键顺序 Ctrl/Alt/Shift/Win、命名键/数字键盘/F1..F24 裸键例外、非 ASCII 拒绝、`num+` 归一）；`fromKeyEvent` 供设置页录制；`actions` / `actionLabel` / `configKey` |
| `cpp/src/core/VoiceInput.h/.cpp` | +62 / +114（新） | 录音参数常量（16k 单声道 s16、60s、静音阈值）；`pcmToWav`（44 字节 RIFF 头）；`wavHasSpeech`（≥100ms 且峰值 ≥200，防 STT 静音幻觉）；`VoiceStateMachine`（idle/recording/pending/sending，移植旧 Python 口径） |
| `cpp/src/platform/AudioIn.h/.cpp` | +42 / +173（新） | winmm `waveIn` 录音（4×100ms 缓冲 + 30ms 轮询、WHDR_DONE 回收重挂）；`stop()` 返回 WAV、`cancel()` 丢弃；设备占用/无麦克风/非 Windows 显式失败 |
| `cpp/src/platform/RawInputHotkeys.h/.cpp` | +94 / +440（新） | 全局热键服务：进程级静态 `hotkeyWndProc` + `QHash<HWND, owner>` 按句柄派发（类回调不变）；`RIDEV_INPUTSINK` Raw Input 主通道（维护按下集合算修饰键、自动重复过滤、250ms 去重）；失败回退 `RegisterHotKey` + `WH_KEYBOARD_LL`（稳定静态钩子回调）；`apply` 全量重设、`clear`、`activeBindings`、失败项列表；测试接缝 `simulateRawKey` / `simulateLegacyKey` / `simulateHotkeyId` |
| `cpp/src/core/Config.h/.cpp` | +9 / +18 | 新增 `chatReplyVoiceVolume`（`chat_reply_voice_volume`，默认 100，夹 0–100）与 `hotkeyLookScreen`/`hotkeyScreenCapture`/`hotkeyVoiceRecord`/`hotkeyVoiceSend`/`hotkeyVoiceCapture`（旧键名，`hotkey::normalize` 归一） |
| `cpp/src/core/DshClient.h/.cpp` | +10 / +65 | 新增 `transcribe(wav, entry)`：`POST /pet/v1/stt` `{audio: base64 WAV, entry, session_id?}`（沿用 `makeRequest` 客户端头/超时/鉴权），解析 `{ok,text}` → `transcribed`；403/503/502/422 等错误体 → `transcriptionFailed`（插件 message 透出） |
| `cpp/src/core/VoiceChannel.h/.cpp` | +4 / +5 | 新增 `setVolume(percent)` / `volume()`（0–100），播放时传给 `VoicePlayer::play`（此前固定 100） |
| `cpp/src/core/ReplySpeechReader.h/.cpp` | +4 / +19 | 新增 `speakNow(text, sessionId, entry)`：手动朗读无视自动朗读开关（`m_manual` 直到队列排空/stop），`feed` 仍受开关约束 |
| `cpp/src/ui/ChatWindow.h/.cpp` | +14 / +40 | 新增「朗读」「停止朗读」按钮（底部行）、`lastAssistantText()`（历史/流式增量累积）、`setReadingState(bool)`、`readAloudEnabled()/stopReadEnabled()` 与 `readAloudRequested` / `stopReadRequested` 信号 |
| `cpp/src/ui/PetWindow.h/.cpp` | +6 / +17 | 新增 `showBubbleNotice(text, hold, durationMs)` / `releaseBubbleHold()`（录音/识别期间气泡常驻，新内容替换收尾） |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +8 / +136 | 语音区新增「朗读音量」SpinBox；新增「全局快捷键」区五行（`HotkeyEdit` 录制框：只读、点录制按组合键捕获、Esc/失焦取消、清除；显示五个动作中文名） |
| `cpp/src/app/AppController.h/.cpp` | +36 / +417 | 接线：创建 `RawInputHotkeys`（`applyHotkeys` 随启动/设置变更）、`AudioIn` + 60s 录音定时器；热键动作分派（语音三件套接入，看看屏幕/截图提问显式提示待 M3c）；录音双击确认/取消/到上限丢弃、`/stt` 转写、语音发送（可附全屏截图 PNG）、失败 pending 重试、回复强制朗读；对话窗手动朗读/停止/按钮状态；应用音量设置 |
| `cpp/src/main.cpp` | +33 / −0 | `--self-test` 增加 4 项（快捷键文本口径、未设置/Qt 按键转换、语音/热键默认配置、WAV 封装/静音判定/状态机）；**76 PASS** |
| `cpp/CMakeLists.txt` | +22 / −2 | 工程版本 `0.6.0` → `0.7.0`；加入 M3b-1 源文件；Windows 链接 `user32`；新增 `pet_cpp_m3b_tests` 目标与 CTest 项 |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_m3b.cpp` | +382（新） | 独立 Qt Test 可执行（`pet_cpp_m3b_tests`，12 用例 + 1 个 `PET_CPP_DSH_URL` 门控真实 STT 用例）：HotkeySpec 解析/归一/录制转换；WAV 封装/静音判定/状态机；Config 音量与热键往返/脏值；ChatWindow 手动朗读按钮与流式回复累积；SettingsDialog 音量/热键往返；RawInputHotkeys 应用/派发/自动重复过滤/重装 100 次/非法项/清空；旧通道强制回退派发；DshClient 假服务器 STT 成功与 403 错误体；ReplySpeechReader `speakNow` 绕过自动开关；AudioIn 真实录音或显式失败 |
| `cpp/tests/test_core.cpp` | +1 / −1 | `x-pet-client-version` 断言随 0.7.0 更新 |

### 文档与版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/__init__.py` | +1 / −1 | `__version__` `4.4.90` → `4.4.91` |
| `packaging/dsh-pet.iss` | +1 / −1 | `#define MyAppVersion "4.4.91"`（UTF-8 BOM + CRLF 保留） |
| `README.md` | +N | 变更日志新增 v4.4.91 条目 |
| `AGENTS.md` | +N | 现状快照改 4.4.91 / C++ 0.7.0 / M3b-1 |
| `cpp/README.md` | +N | 现状、目录、路线图（M3b 拆 M3b-1 ✅ / M3b-2 待做）、测试与限制同步 |
| `docs/INDEX.md` | +1 | 登记本报告 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +N | R32 追加 M3b-1 条目；`ledger_index.py` 重建 |
| `docs/PR-REPORT-CPP-REWRITE-M3B-1-4.4.91-2026-12-23.md` | 新增 | 本报告 |

### 未改动（故意没动）

- 旧 Python 版 `pet/`（除版本号）、`tests/`、`scripts/`；插件 `pet-suite/`。
- 本地 edge TTS 兜底（`VoiceChannel::setFallbackSynth()` 钩子保持空）→ M3b-2。
- OCR/识屏（看看屏幕/截图提问热键动作已分派但显式提示未实现）→ M3c。

## 三、实机运行记录

**本机真实环境**：Windows 11 26H2（10.0.26300）x86_64、Qt 6.12.1、FFmpeg 8.1 LGPL、真实 DSH `http://192.168.1.170:3001`（pet-suite 0.1.0）。

| 项目 | 命令 / 现场 | 结果 |
|---|---|---|
| Qt Test `pet_cpp_tests` | `QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_tests.exe -o ...txt` | **35 passed / 0 failed / 1 skipped**（8351 ms） |
| Qt Test `pet_cpp_voice_tests` | 默认 | **8 passed / 0 failed / 1 skipped**（1874 ms） |
| Qt Test `pet_cpp_m3b_tests` | 默认 | **12 passed / 0 failed / 0 skipped**（780 ms；其中 `audioInStartStopOrExplicitError` 走真实 winmm `waveIn` 设备录音 200ms 并校验返回 RIFF WAV；`rawInputHotkeysApplyReinstallAndDispatch` 日志 `[Raw Input]` 生效、重装 100 次无崩溃；`rawInputHotkeysLegacyFallback` 日志 `[旧通道]` 生效） |
| 真实 DSH STT 门控用例 | `PET_CPP_DSH_URL=http://192.168.1.170:3001 ./build/Release/pet_cpp_m3b_tests.exe -o ...txt` | **13 passed / 0 failed / 0 skipped**（834 ms）；日志 `真实 DSH STT：转写=。`（静音 WAV 经 `/pet/v1/stt` 真实链路返回） |
| 真实 DSH STT 路由探针 | `curl -X POST .../pet/v1/stt -d '{"audio":"AAAA"}'` | `{"ok":false,"error":{"code":"invalid-audio","message":"audio 不是合法 WAV（桌宠录音直进 16k 单声道）"}}`（错误体透出） |
| `--self-test`（源码离屏） | `QT_QPA_PLATFORM=offscreen ./build/Release/whale-pet-cpp.exe --data-dir <tmp> --assets-dir .../assets --self-test` | **76 PASS / exit 0** |
| `--self-test`（部署目录真实平台） | `./build/deploy-m3b1/whale-pet-cpp.exe --data-dir <tmp> --self-test`（原 `build/deploy` 的 exe 被正在运行的 0.6.0 实例锁定，按交接文档建 `deploy-m3b1` 拷贝） | **76 PASS / exit 0**（`whale-pet-cpp 0.7.0 启动`；部署 158 MB） |
| Python 侧基线 | `ruff check pet tests scripts` + `scripts/run_parallel_suite.py` | 见 §四/收尾：ruff 净；全量并行 **372 文件 / 7502 用例 → 7487 passed / 0 failed / 15 skipped / 0 errors** |

**无法自动验证的能力（如实登记）**：

- **真实按键触发全局热键**（物理按下 `Ctrl+Alt+P` 经 Raw Input 收到）：单测覆盖了 Raw Input 注册成功、`simulateRawKey` 派发、旧通道回退与重装 100 次；未用真实键盘在管理员权限游戏里按键验证（需要人工操作）。
- **真实麦克风说话 → 识别 → 发送 → 朗读的完整桌面链路**：单测覆盖了 AudioIn 真实设备录音、STT 真实路由、假服务器发送链路与状态机；完整热键+说话+朗读需用户真机操作与听感确认。
- **「看看屏幕 / 截图提问」热键**：M3c OCR/识屏尚未接入，按下后只显示显式气泡提示（不静默）。
- 真实桌面运行中的 0.6.0 实例未重启替换（避免打断用户正在运行的桌宠）；新 0.7.0 部署副本 `build/deploy-m3b1` 自检通过。

## 四、性能分析

- 全局热键：Raw Input 通道只在按键事件到达时执行 `GetRawInputData` + 表匹配（无轮询、无后台线程）；隐藏消息窗常驻开销可忽略；重装 100 次仅注销/重建绑定表，不重建窗口类。
- 录音：仅录音期间每 30ms 轮询一次 `waveIn` 缓冲（4×100ms），60 秒上限自动取消；停止后即释放设备；PCM 内存上限约 1.9 MB（60s×32KB/s）。
- 语音输入网络：每次发送 1 次 `POST /pet/v1/stt`（base64 WAV；60s 录音约 2.5MB base64，单次上传）；无后台常驻请求；失败保留 pending 重试不重复录音。
- 手动朗读/音量：复用 M3a 语音通道与缓存，无新增网络/线程；`VoiceChannel` 播放仅把 100 改为配置音量（按样本缩放，同 `AudioOut` 既有实现）。
- 测试耗时：`pet_cpp_m3b_tests` 780 ms（默认）/ 834 ms（含真实 STT）；`--self-test` 76 项 < 1 s；无回归。

## 五、已知限制与下一步

- 本地 edge TTS 兜底未接（M3b-2：`EdgeTts` WebSocket/SSML/Sec-MS-GEC v2 接入 `VoiceChannel::setFallbackSynth()`）；DSH 未启用或失败时仍只出文字并显式提示。
- 热键动作「看看屏幕 / 截图提问」仅分派并显式提示，OCR/识屏能力在 M3c；截图并发送当前用 Qt 主屏 `grabWindow(0)`（M4 平台层再换 DXGI）。
- 语音输入依赖 DSH 插件配置的 STT 链（本机真实 DSH 已可用）；录音设备/权限异常显式报错；非 Windows 平台录音/热键未实现（M4）。
- 手动朗读只覆盖对话窗最近一条 AI 回复；其他入口（点击回应、主动消息）未接。
- 真实麦克风说话全链路与真实物理热键在管理员游戏中的表现需用户真机确认。

下一步：M3b-2（本地 edge TTS 兜底）；之后 M3c（OCR + 报时/节日/每日一签/主动唤醒）。
