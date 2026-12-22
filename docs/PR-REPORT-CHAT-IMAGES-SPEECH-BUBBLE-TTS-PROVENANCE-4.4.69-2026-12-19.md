# PR 报告：对话图片回显 / 语音绑定气泡 / 输入光标定位 / 音色对账（fork 4.4.69）

> **基线**：`0494167`（feat(pet): 程序/产物名统一 dsh-pet-standalone；数据目录保留旧名（4.4.68，R32））
> **分支**：`main`　**日期**：2026-12-19
> **范围**：实现 13 个文件 + 测试 6 个文件（其中新增 3 个）+ 版本 / 安装器 2 个文件 + 本报告与台账 / README / INDEX 文档
> **关联**：主仓 `dsh-pet-suite` 插件 0.2.3（`pet-suite/package/src/api.ts` / `tts.ts`、`test/tts-slot.test.mjs`，主仓提交另记）——第 7 项跨两端，桌宠半在本报告，插件半记主仓 `docs/pet-suite-changes.md`
> **追加修正（2026-12-19，推送 `a31df29` 后自查）**：语音绑定气泡的判据初版写成「任何在用的朗读器」——聊天窗那颗 🔊 的**手动**朗读器随窗口常驻且永远启用（只在按钮被点时才念），默认配置（「念出回复」关着）下只要聊天窗开着，每条 AI 回复的气泡都会被绑去等一个不会来的「念完了」（挂到兜底时长、期间不能点桌宠）。改为只认**订阅了「回复完成」的自动朗读器**（`start()` 登记、`stop()` 注销）；直播回复 / 主动消息直接投喂壳上那个朗读器，改问它一个（`reader_will_speak`）。顺带补齐：同宿主新气泡上屏即摘旧绑定；speak 句「受理但不会出声」的每个出口都回报（没有可用合成后端 / 起播前被静音闸丢弃 / 排队即丢弃 / 排队被顶掉）；关掉「念出回复」（设置应用路径）与聊天窗「停止朗读」都放行绑定气泡（`speech_bound_release_all`）。

## 一、核心特性

用户 2026-12-19 一次性提出 4 项（接在素材包 / 改名两项之后），本轮全部落地：

| # | 能力 | 说明 |
|---|---|---|
| 4 | AI 对话里显示已发送的图片，点击放大 | `ChatMessage.images` 持久化；发送时把附件图复制进会话专属目录；气泡正文下插缩略图（最长边 180、只缩不放、LRU 解码缓存），点击开原图查看器（滚动 / 点击或 Esc 关闭）——与 DSH Web 同一种「缩略图 → 点击放大」 |
| 5 | 语音念完气泡才消失，全程不可互动 | `window_alerts.show_speech_bound_bubble()`：这条回复**真的会被念**时，AI 对话回复 / 文件解读 / 直播回复 / 主动消息的气泡随语音寿命——上屏即进点击互动门禁，最后一句念完才收；尾句失败 / 被拒 / 静音丢弃照样回报，投喂异常即解绑 |
| 6 | AI 对话输入框光标可定位到字间 | `AttachmentTextEdit` 显式 `StrongFocus` + `mousePressEvent` 里按点击位置落 caret；快捷对话输入框事件过滤器同口径；Shift / Ctrl 在手时不抢 |
| 7 | 音色可对账（偶现音色与设定不一致） | 桌宠：TTS / STT 请求一直带入口、请求超时 30 → 35 s、每句记「语音来源」、退本地引擎时冒泡说明；插件：会话过期退入口、冷却分快慢失败、`ringName`、`/pet/v1/debug/tts-trace` 留痕 |

**红线 / 不变量**：

- 红线 7（失败显式、降级不静默）：退本地引擎出声时记 warning + 冒泡一次；插件环回退 / 冷却跳过有留痕 API。
- 红线 6（聊天窗只做当前会话、本地历史只读缓存）：`images` 只是界面回显用的本地路径，不进发给 DSH 的消息（发送时图片已转多模态块）。
- 红线 8（AI 配置全在插件）：桌宠没有新增任何 TTS 配置；本地 Edge 仍是既有兜底引擎。
- 不新增配置键；旧会话文件形状不变（`images` 为空不落盘，旧版本读到新文件只会忽略该键）。
- 插件既有设计不动：Edge 兜底（D179）保留；只是把「失败一次就冷却 60 秒」收窄为「慢失败才 60 秒」。

## 二、修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/chat/models.py` | +8 / −2 | `ChatMessage` 新增 `images`（本地路径）；`to_dict` 空不落盘、`from_dict` 兼容解析 |
| `pet/chat/widgets.py` | +208 / −9 | 新增 `ChatImageViewer`（`QDialog` + `QScrollArea`，原图，点击 / Esc 关闭）与 `ChatImageThumb`（缩略图，`clicked(path)`）；`_decode_thumb()` 带键 `(path, mtime_ns, size)` 的 64 张 LRU、**只缩不放**；`MessageBubble` 接 `images=` 并插缩略图行；`_send_message_now` 调 `_store_images_for_message` 复制进 `<配置目录>/chat_attachments/<session_id>/`；`_load` 回放 `message.images`；`AttachmentTextEdit` 改 `StrongFocus` + `mousePressEvent` 显式落 caret；`_complete_finished` 用 `reply_speech_pending` 判定是否绑定语音 |
| `pet/chat/pet_link.py` | +24 / −0 | `PetChatLink.reply(text, speech_pending=)`：绑定气泡或退回定时气泡 |
| `pet/chat_reply_voice.py` | +43 / −0 | 订阅着「回复完成」的自动朗读器弱引用登记（`start()` 登记、`stop()` 注销；聊天窗手动 🔊 的朗读器从不订阅，不算）；新增 `reply_speech_pending(text)` 与 `reader_will_speak(reader, text)` |
| `pet/window_alerts.py` | +120 / −0 | 新增 `show_speech_bound_bubble` / `speech_bound_finished` / `speech_bound_abort` / `speech_bound_release_all`（同宿主新气泡上屏即摘旧绑定）；兜底时长与语音输入回答气泡同口径（4 s + 300 ms/字，8–180 s） |
| `pet/app.py` | +71 / −16 | `_present_live_reply` / `_present_proactive` 按**各自投喂的朗读器**（`reader_will_speak`）走绑定气泡，投喂异常即 `speech_bound_abort`；`_on_voice_speech_finished` 先给绑定气泡收尾机会；`_release_chat_reply_reader` 回报是否摘掉了朗读器，设置应用路径与 `_stop_chat_speaking` 据此放行绑定气泡（`_release_speech_bound_bubbles`） |
| `pet/file_interpret/__init__.py` | +16 / −1 | 解读完成气泡同口径绑定语音 |
| `pet/quick_chat.py` | +16 / −0 | 快捷对话输入框事件过滤器：左键点击显式定位 caret |
| `pet/tts/dsh.py` | +66 / −13 | 请求一直带入口；`REQUEST_TIMEOUT_S` 30 → 35；新增 `fallback_category` / `DshTtsError`（带 `category`）；成功时记「语音来源」INFO |
| `pet/chat/dsh_backend.py` | +6 / −0 | `transcribe` 同口径带入口 |
| `pet/voice/chime_service.py` | +70 / −2 | `_TTSWorker` 记来源留痕（`_first_failure` / `fallback_reason` / `_note_source`）；`_fire` 存在飞的 worker、`_on_synthesized` 读留痕；退本地引擎时 `_announce_once` 冒泡；新增 `_end_unspoken_speech`（speak 句「受理但不会出声」的每个出口都回报：合成失败 / 被拒 / 缺依赖 / 静音丢弃 / 通道被占丢弃 / 无可用合成后端 / 排队即丢弃 / 排队被顶掉） |
| `pet/__init__.py` | +1 / −1 | `__version__ = '4.4.69'` |
| `packaging/dsh-pet.iss` | +1 / −1 | `MyAppVersion "4.4.69"` |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_chat_images.py` | +106（新增，4 条） | `images` 往返与旧格式不变；缩略图上屏 + 点击开查看器；发送时复制进会话目录；缩略图缓存（同文件命中、文件被覆盖不命中、读不到返回空、LRU 上限）与小图不放大 |
| `tests/test_speech_bound_bubble.py` | +414（新增，14 条） | 绑定 + 点击门禁；最后一句才收；没上屏不绑定；`PetChatLink.reply` 走绑定气泡；判据需**订阅着的自动**朗读器 + 拆得出句子（真实 `ChatWindow` 的手动 🔊 朗读器不算——回归）；直播 / 主动消息问各自投喂的朗读器；同宿主新气泡摘旧绑定；`speech_bound_release_all` 与壳上两条放行路径；`speech_bound_abort` 放行门禁不收气泡且迟到回报不误收；投喂失败解绑；speak 句每个「受理但不出声」的出口都回报 |
| `tests/test_chat_input_caret.py` | +56（新增，2 条） | AI 对话输入框 / 快捷对话输入框点击字间落 caret |
| `tests/test_tts_dsh.py` | +72 / −3 | 非结论失败带人话分类（超时 / 反代 502 / 空音频 / 连不上）；来源日志含环名 / 环 id / 缓存命中 / 归属；超时略长于插件单环；两处旧负载断言改成「会话 + 入口都带」 |
| `tests/test_tts_slot_chain_e2e.py` | +29 / −4 | 连不上时本地引擎接手且冒泡一次、日志留痕、同因不重复冒泡；两处旧负载断言同上 |
| `tests/test_chat_voice_buttons.py` | +2 / −0 | 转写请求带入口 |

### 未改动（故意没动）

- **报时 / 节日 / 自言自语 / 抽签 / 待办**：本就「只出声、不出回复泡」，点击门禁由各自既有路径管，不接绑定气泡。
- **语音输入回答气泡（D86）**：它本就按「念完才收」工作，这次只是在 `_on_voice_speech_finished` 里让绑定气泡先走一遍。
- **兜底时长口径**：绑定气泡沿用 D86 的 4 s + 300 ms/字（8–180 s）——TTS 失败 / 朗读器中途退出时气泡不会比语音先消失，也不会永久挂着。
- **档级 TTS 绑定 UI / 插件 Edge 兜底设计**：不改设计，只加留痕与收窄冷却。

## 三、实现要点

1. **图片回显**：composer 清附件时会删剪贴板临时图，所以发送那一刻把图复制进会话专属目录再记路径；缩略图用 `QImageReader`，但 PNG 解码器不支持缩放解码（实测预缩放与整图解码同耗时），因此解码结果按 `(path, mtime_ns, size)` 进 64 张 LRU——时间线重建（换主题 / 重开会话 / 翻页）不重复解码；`QSize.scaled` 是「适配到框内」会把小图放大，故只在任一边超过 180 时才缩。
2. **语音绑定气泡**：判据 `reply_speech_pending(text)` 问**订阅了「回复完成」的自动**朗读器（`start()` 登记、`stop()` 注销；聊天窗手动 🔊 的朗读器从不订阅，不算）且文本拆得出句子——不只看配置键；直播 / 主动消息是直接投喂壳上那个朗读器的，改问它一个（`reader_will_speak`）。通道侧 `VoiceChimeService` 在 `_speak` 角色的每个终态都回报：播完（既有）、播放器不可用（既有）、合成失败 / 插件拒判 / 缺依赖 / 静音丢弃 / 通道被占丢弃本次 / 没有可用的合成后端 / 排队即丢弃 / 排队被顶掉（本次新增 `_end_unspoken_speech`）；不会再有朗读时（关掉「念出回复」、聊天窗「停止朗读」）绑定气泡全部放行（`speech_bound_release_all`）。`speech_bound_finished` 只在尾句对得上时收气泡并解锁，中间一句失败不影响后面的句子接着念。
3. **光标**：offscreen 下 `QPlainTextEdit` 默认就能按点击位置落 caret，原始故障无法复现；判定为 Windows 首次点击 / 输入法激活态下事件没落成 caret 移动，于是防守式地在 `mousePressEvent` 之后显式 `setTextCursor(cursorForPosition(...))`——正常路径下是幂等的。
4. **音色对账**：三条路径分别收口——桌宠请求一直带 `entry` 且超时略长于插件单环超时（主环挂死时让插件自己按链退到下一环，整段回复同一把音色，而不是桌宠抢跑退本地）；非结论错误抛带 `category` 的 `DshTtsError`，worker 记 `fallback_reason`，服务层在 GUI 线程冒泡一次；插件侧会话过期退入口、快失败短冷却、留痕 API（`ctx.logger` 对 boot.log 不可见）。

## 四、性能分析

**方法（可复现）**：

```
cd vendor/dsh-pet-indesktop
# 缩略图解码：1920×1080 噪声 PNG（6.2 MB，PNG 压不动的上界）
QT_QPA_PLATFORM=offscreen .venv/Scripts/python.exe -c "…QImageReader.setScaledSize vs QImage+scaled…"
# 全量
.venv/Scripts/python.exe scripts/run_parallel_suite.py
```

环境：Windows（本机）、Python 3.11（`.venv`）、`QT_QPA_PLATFORM=offscreen`。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| 缩略图解码 `QImageReader` 预缩放（1920×1080 噪声 PNG，6.2 MB） | 10670 µs/call（20 次取最优） | 新增；仅在 GUI 线程、每个缩略图控件首次创建时一次，LRU 命中后为零 |
| 对照：整图解码再 `scaled` | 10772 µs/call | 说明 PNG 不支持缩放解码，预缩放省不了解码，故加缓存 |
| 发送时复制图片 `shutil.copy2`（6.2 MB） | 2682 µs/call | 新增；每次发送一张图一次，非热路径 |
| `reply_speech_pending`（无朗读器） | 8.4 µs/call | 新增；每条回复一次 |
| `fallback_category` | 0.6 µs/call | 新增；仅失败路径 |
| `REQUEST_TIMEOUT_S` 30 → 35 | 仅 DSH 挂死这条失败路径多等至多 5 s | 既有超时放宽 |
| 日志 | 每句合成多 1 行 INFO（`语音来源`） | 新增；文件日志一次写 |
| 全量并行套件 | 367 文件 / 7385 用例 → 7370 passed / 0 failed / 15 skipped，141.8 s | 既有基线（4.4.66 报告 179.2 s，机器负载不同不可直接比） |

**结论**：① 稳态无热路径开销：光标定位是每次鼠标点击一次 `cursorForPosition`；气泡绑定判定每条回复一次 `split_sentences`；② 新增绝对成本：缩略图首解约 10 ms/张（1080p 上界），LRU 命中后为零；③ 新增系统资源：无新线程 / 定时器 / 网络连接（点击门禁沿用既有 80 ms 轮询）；④ 内存：缩略图缓存 ≤ 64 × 180×180×4 ≈ 8 MB 上限，`images` 每条消息几个路径字符串，插件留痕 60 条小对象；无无界增长。

## 五、实机运行记录

**本机真实环境**（Windows 11，本工作区）：

- **全量并行套件（三轮）**：首跑 `7354 passed / 3 failed / 15 skipped`——`test_live_relay` / `test_proactive_inbox` 的最小替身朗读器没有 `enabled`，顺带暴露「只看配置键就去等念完了」等三处兜底缺失；修后第二轮 `7361 passed / 0 failed / 15 skipped`（146.1 s）；加缩略图缓存 + 只缩不放后第三轮（最终树）`[并行全量] 367 个文件 / 7377 条用例；并发 8 … 用时 142.0s；7362 passed, 0 failed, 15 skipped, 0 errors`（15 skipped 为 Linux/macOS 专属或非 win32 跳过用例）。推送 `a31df29` 后自查发现判据误认手动朗读器（见头部追加修正），修正后第四轮（最终树）`[并行全量] 367 个文件 / 7385 条用例；并发 8 … 用时 141.8s；7370 passed, 0 failed, 15 skipped, 0 errors`。
- **静态检查**：`.venv/Scripts/python.exe -m ruff check pet tests scripts` → `All checks passed!`。
- **聚焦切片**：live / 主动消息 / 绑定气泡 / 语音通道 / TTS e2e 等 13 文件 → `405 passed in 19.05s`；图片 / 时间线 / 光标 / 气泡等 11 文件 → `233 passed, 1 skipped in 20.64s`。
- **插件侧（主仓）**：`npm run build`（`tsc -p .`）无报错；`npm test` → `tests 660 / pass 660 / fail 0`（`tts-slot.test.mjs` +4）。
- **台账索引**：`scripts/ledger_index.py --check` → `32 轮、224 段` 一致。
- **配置实况核对（只读）**：本机 DSH 语音链 `breeze → mimo → Edge 兜底`，两个档均未绑 TTS——第 7 项的成因分析与收窄方向据此确定。

**无法自动验证的能力（如实登记）**：

- **第 6 项真机点击**：offscreen 复现是「默认行为正确」，修的是推断成因（Windows 首次点击 / 输入法激活态）。需用户在真机 AI 对话输入框点「今」字后面确认。
- **第 7 项在另一台电脑上的实际路径**：该机旧版桌宠不留痕，当时走的是插件冷却、桌宠退本地、还是归属过期三条中的哪条无法回溯。需重新打包并在该机升级后复现，再对账桌宠日志 `语音来源` 与 `GET /pet/v1/debug/tts-trace`。音色听感、冒泡提示的观感同理未在真机确认。
- **插件侧生效条件**：改动在宿主重启后才加载（本轮按约定不重启 3001 端口的宿主）。
- **图片放大查看器**：以单测验证打开 / 点击关闭路径；高 DPI 与超长图的观感未在真机肉眼确认。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed! |
| 聚焦（13 文件） | `pytest -q tests/test_live_relay.py tests/test_proactive_inbox.py tests/test_proactive.py tests/test_proactive_memory_concurrency.py tests/test_speech_bound_bubble.py tests/test_chat_reply_voice.py tests/test_voice_reply_bubble.py tests/test_file_interpret.py tests/test_chat_images.py tests/test_voice_chime_service.py tests/test_tts_slot_chain_e2e.py tests/test_click_self_talk_speech.py tests/test_overlay_chat_proactive.py` | 405 passed in 19.05 s |
| 聚焦（11 文件） | `pytest -q tests/test_chat_images.py tests/test_chat_subsystem.py tests/test_chat_window_lifecycle.py tests/test_chat_history_paging.py tests/test_chat_themes.py tests/test_chat_timeline_scroll.py tests/test_chat_markdown.py tests/test_chat_attachments.py tests/test_chat_composer_paste.py tests/test_chat_input_caret.py tests/test_speech_bound_bubble.py` | 233 passed, 1 skipped |
| 全量 | `python scripts/run_parallel_suite.py` | 367 文件 / 7385 用例 → 7370 passed / 15 skipped / 0 failed / 0 errors（141.8 s；追加修正后） |
| 台账索引 | `python scripts/ledger_index.py --check` | 32 轮、224 段一致 |
| 插件（主仓） | `npm --prefix pet-suite/package test` | 660 / 660 passed |

## 七、已知限制与后续

- **绑定气泡的兜底时长偏长**：TTS 整体不可用时，长回复的气泡按 4 s + 300 ms/字 估到两三分钟（与 D86 同口径，点击门禁随气泡）。这是「气泡不比语音先消失」与「不永久挂着」之间的既定折中；若真机觉得长，可把兜底改成固定上限。
- **退出路径不释放绑定气泡**：应用退出时 `_release_chat_reply_reader` 不调 `speech_bound_release_all`（退出期不碰窗口），只影响正在退出的那一刻。
- **放行只接了两条路**：设置应用路径（关掉「念出回复」/ voice 模块关掉）与聊天窗「停止朗读」；其它调用方若直接停掉整条音频通道，绑定气泡仍要等兜底时长才收。
- **插件快失败冷却 10 秒是经验值**：限流（429）窗口因供应商而异；可在 `/pet/v1/debug/tts-trace` 的 `cooldown` 里看到当前参数，后续按实测再调。
- **桌宠本地 Edge 与插件 Edge 兜底同是晓晓**：两边都退到 Edge 时听感相同——这正是「不知道是哪边的 TTS」的来源之一，现在靠日志与冒泡区分，而不是靠音色。

## 八、风险与回滚

- **影响面**：AI 对话窗（图片回显 / 光标 / 回复气泡）、文件解读气泡、直播与主动消息气泡、TTS 请求负载与超时、STT 请求负载；插件 `/pet/v1/tts`、`/pet/v1/stt` 的归属解析与冷却、新增只读诊断路由。
- **配置迁移**：无新增配置键。旧会话文件多了可选的 `images` 键——回滚到旧版本后旧代码忽略该键，图片不回显但会话可读；`chat_attachments/` 目录留着不碍事。
- **协议兼容**：桌宠多带的 `entry` 对旧插件无影响（旧插件有 `session_id` 时不看 `entry`）；新插件对旧桌宠无影响（不带 `entry` 即旧语义）。可两端分别回滚。
- **回滚**：`git revert` 本轮提交即可；无落盘状态需要清理（缩略图缓存在进程内存）。
- **未打包、未发 Release**：按用户口径，等确认后再打包。
