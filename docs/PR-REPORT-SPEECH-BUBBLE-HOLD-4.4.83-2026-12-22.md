# PR 报告：语音朗读期间气泡被固定时长提前收起（语音绑定气泡/点击自言自语/语音输入回答）+ 同类排查（fork 4.4.83，2026-12-22）

## 一、问题与根因

用户口径：「桌宠生成语音到读完期间不可互动遵守了，但气泡却先消失了。看下有没有其他地方有类似问题。」

**根因**：互动门禁（4.4.64/4.4.69）与气泡可见性是两条独立的时间轴——

- 门禁在语音未读完时一直守着（`_click_speech_busy` 读进程内唯一音频通道 `channel_idle`，合成中/排队/播放都算忙）；
- 气泡却按一个**固定/估算时长**启动 `PetSpeechBubble._hide_timer` 自动隐藏；TTS 合成往返（冷缓存/自建服务/网络抖动）加实际朗读时长一旦超过这个估算，气泡先被定时器收起，门禁仍在等语音，于是表现为「不能互动、但气泡没了」。

**同类排查结果（本次一并修/登记）**：

| # | 位置 | 受影响场景 | 问题 | 处置 |
|---|---|---|---|---|
| 1 | `window_alerts.show_speech_bound_bubble`（`_speech_bubble_ms`: 4s + 300ms/字，8s–180s） | AI 对话回复、文件解读、直播回复、主动唤醒消息（全部走这一口） | 兜底时长是估算值，语音更久时先收气泡；点击门禁却继续守着 | 进入门禁/绑定即暂停气泡自动隐藏，尾句念完/解绑后恢复剩余倒计时 |
| 2 | `window_alerts.show_click_self_talk` | 点击自言自语朗读（`self_talk_duration_seconds`，默认 **3.2s**） | 气泡只有 3.2s，TTS 冷合成常达数秒，朗读一开始气泡就已进入收尾倒计时；门禁等语音+气泡 | `begin_click_interaction(speech_pending=True)` 同样暂停；语音探针变空闲后恢复剩余倒计时（语音比原时长更久则立即收） |
| 3 | `AppShell._voice_reply_bubble` + `_voice_reply_speaker` | 语音输入发送后的回答气泡（D86） | 同 1 的按字数估算时长；语音慢时定时器先到期，播完回调才 hide，气泡已提前没了 | `speak()` 真正被通道接受后暂停气泡自动隐藏；`_on_voice_speech_finished` 匹配时释放并收起；`speak` 未接受/抛异常立即释放 |
| 4 | `window_alerts.speech_bound_finished` / `speech_bound_abort` 尾句匹配 | 回复原文带括号舞台指示/换行等 | 音频回报的是 `clean_for_speech` + `split_sentences` 后的句子；原实现拿原文尾巴比，带尾随动作（`（尾巴僵直）`）永远对不上 → 气泡不随语音收、挂到兜底时长 | 新增 `_speech_bound_tail` 按朗读口径清洗后取最后一句再比；`abort` 也走同口径 |
| 5 | 覆盖路径核对 | legacy `PetWindow` / overlay `OverlayShell` / 子宠 `_SpritePetHost` / `_SpriteSelfTalkHost` / `_SpriteServicePresenter` | 均落到同一个 `PetSpeechBubble`（或经 `_click_bubble_widget` 解析到跟随器气泡），hold/release 在控件层实现 | 一条修法覆盖全部拓扑；旧测试替身无 hold 方法时静默降级（守卫调用） |
| 6 | 独立播报类（报时 / 节日 / 每日一签 / 主动识屏先兆与回复） | 不参与点击互动门禁，各自固定 8s / 12s / 按字数 30s 上限 | 无「不可互动门禁」一致性要求；本次不改（已逐处核对，气泡由各自调用方管，不走 `show_speech_bound_bubble` / 点击门禁） | 登记不改，避免扩大范围 |

**红线 / 不变量**：
- 语音未读完 → 点击门禁保持（既有语义不变）；
- 语音在生成/朗读 → 绑定气泡暂停自动隐藏，**不先于语音消失**；
- 尾句念完 → 绑定气泡 dismiss、门禁放行；
- 解绑（投喂失败/关闭朗读/停止朗读/600s 门禁兜底）→ 恢复剩余倒计时，不永久挂气泡、不永久锁点击；
- 语音比原定气泡时长更久 → 剩余倒计时归零，恢复即收起（不额外补时长也不留窗口）；
- 中间句念完不会解除多句绑定的暂停（不在句间通道短暂空闲时误恢复）。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `pet/speech_bubble.py` | 新增 `_held_auto_hide_ms` 状态与 `hold_auto_hide()` / `release_auto_hide()`：暂停/恢复 `_hide_timer` 并保留剩余毫秒（剩余 ≤0 时恢复即 hide）；`show_text`/`show_image`/`dismiss`/`hideEvent` 清空暂停态，避免旧暂停作用到新内容 |
| `pet/window_alerts.py` | 新增 `_hold_bubble_auto_hide` / `_release_bubble_auto_hide` / `hold_current_bubble_for_speech` / `release_current_bubble_for_speech`；`begin_click_interaction` 在 `speech_pending` 时暂停当前气泡倒计时；`_poll_click_interaction` 对非文字绑定的点击自言自语在语音空闲后恢复剩余倒计时（文字绑定等尾句/解绑出口，避免句间空隙误恢复）；`_clear_click_interaction` 恢复暂停态；`show_speech_bound_bubble` 摘旧绑定时先恢复旧气泡；`speech_bound_finished`/`abort`/`release_all` 正确恢复；新增 `_speech_bound_tail` 按 `clean_for_speech` + `split_sentences` 口径做尾句匹配 |
| `pet/app.py` | `_voice_reply_speaker` 在 `speak()` 被接受前暂停当前回答气泡（仅当 `_voice_reply_bubble_text` 与文本一致），`speak` 返回 False 或抛异常时立即释放；`_on_voice_speech_finished` 安全收起时释放暂停态 |
| `tests/test_speech_bubble.py` | 新增 3 条：hold/release 往返与幂等、剩余 0 立刻收起、`show_text`/`dismiss` 清暂停态 |
| `tests/test_speech_bound_bubble.py` | 新增 4 条：真实 `PetSpeechBubble` 在语音绑定期间定时器暂停、尾句念完才收；`abort` 恢复剩余倒计时；带括号动作回复的尾句匹配与 abort 匹配 |
| `tests/test_voice_reply_bubble.py` | 新增 3 条：`speak` 成功暂停/播完释放并收起、`speak` 未接受/抛异常释放、气泡未上屏时不误暂停 |
| `tests/test_click_self_talk_speech.py` | 新增 1 条：点击自言自语语音期间暂停气泡倒计时、语音结束恢复剩余、气泡未消失仍挡点击 |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.82` → `4.4.83`（未打包、未发 Release） |
| `README.md`、`AGENTS.md`、`docs/fork-deltas-archive.md`、`docs/fork-deltas.md`、`docs/INDEX.md`、本报告 | 变更说明、现状快照、R32 追加段与报告登记 |

### 未改动

- `pet/voice/chime_service.py`、`pet/festival/service.py`、`pet/divination/service.py`、`pet/proactive/__init__.py` 的独立播报气泡：不与点击门禁耦合，本次只核对登记（见上表 #6）。
- 音频通道状态机、朗读切句/清洗算法、门禁时长上限（600s）不动；`speech_bound_finished` 的中间句过滤逻辑保持（仅换尾句口径）。
- 版本号文件两处同步；未改 `update.json`（当前无 Release 已删除，下次发版恢复）。

## 三、性能分析

- **运行期**：每次语音绑定/点击回应只多 1 次 `QTimer.stop()` + 记录剩余毫秒、语音结束/解绑时 1 次 `QTimer.start()`（或立即 hide）；无新增线程、无新增轮询定时器（复用既有 80ms 门禁轮询），O(1) 操作，开销可忽略。
- **尾句匹配**：每次音频通道汇报一段结束（每条回复 1–数句）懒 import 一次 `clean_for_speech/split_sentences` 并比较字符串；典型回复字符量几十到几百，耗时为毫秒级以下，仅发生在播报结束回调（非热路径）。
- **内存**：仅 `PetSpeechBubble` 增加一个 `int | None` 字段，`window_alerts` 未新增全局表（复用既有 `_SPEECH_BOUND_BUBBLES` 与 host 属性）。
- **回归风险**：旧测试替身气泡没有 `hold_auto_hide/release_auto_hide` 时自动 no-op，不改变既有调用契约；独立播报类零改动。

## 四、实机运行记录

- 2026-12-22 本机（Windows，venv Python 3.11，`QT_QPA_PLATFORM=offscreen`、`CODEBUDDY_SAFE_DELETE_ENABLED=0`）：
  - 受影响切片（`test_speech_bubble.py` / `test_speech_bound_bubble.py` / `test_voice_reply_bubble.py` / `test_click_self_talk_speech.py` / `test_click_self_talk_settings_open.py` / `test_flight_bubble_suppression.py` / `test_overlay_bubble_wiring.py` / `test_sprite_bubble.py` / `test_chat_reply_voice.py` / `test_updater.py` / `test_packaging_keyring_notices.py`）→ **202 passed / 0 failed**（5.31 s）。
  - 全量并行：`scripts/run_parallel_suite.py` → 371 文件 / 7483 用例，**7468 passed / 0 failed / 15 skipped / 0 errors**（172.3 s）。首跑暴露 `_voice_reply_speaker` 在无宿主/无气泡的旧壳单测替身上误调 `_bubble_host()`，已改为仅在「气泡文本匹配且能取到宿主」时暂停并复跑全绿。
- 静态：`ruff check pet tests scripts` 通过；`git diff --check` 通过；`ledger_index.py --check` 通过。
- 未做：未打包、未发 Release（当前仓库无软件 Release）；未实机听感验证（本机按代码/单测与真实 `PetSpeechBubble` 定时器回归验证，慢 TTS 实机表现待下次打包后确认）。
