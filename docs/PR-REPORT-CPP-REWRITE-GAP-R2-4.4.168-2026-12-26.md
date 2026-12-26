# 桌宠 C++（Qt 6.12）重构 · 旧版差距二轮修复（R36）——交付证据

> **基线**：`baf92d34`（M4-T79，4.4.167）　**分支**：`main`　**日期**：2026-12-26
> **范围**：第二轮差距审计（用户口径「排查现在还差哪些旧版（不包含被删过的）的功能」→「做吧」）
> 的 12 项差距，按任务逐节追加（M4-T80 起）；台账见 [`fork-deltas-archive.md`](fork-deltas-archive.md) R36。
> **关联**：[`PR-REPORT-SPEECH-BUBBLE-HOLD-4.4.83-2026-12-22.md`](PR-REPORT-SPEECH-BUBBLE-HOLD-4.4.83-2026-12-22.md)
> （暂停自动隐藏——本报告 M4-T80 复用其接口，不改语义）。

审计口径：逐文件对照仍在仓内的 Python 旧版（`pet/`，冻结于 4.4.82）与 C++ 重构版（`cpp/`），
**已删除的功能不重做**（子宠 / overlay / 多开、灵动岛、余额、harness、本地 LLM、音乐、本地 TTS 引擎…），
frameseq 素材有意不供、Python 架构专属的性能与诊断项不算差距。

---

## 一、核心特性（M4-T80 · 4.4.168 · 气泡长文本）

**解决什么**：C++ 头顶气泡此前把整段文字交给 Qt 折行、没有行数上限——一条几百字的回复在桌宠头顶
撑成一根长条，把桌面挡掉一大块。旧版 `speech_bubble_text.py` 的「规整 → 逐字换行（避头尾）→ 行数上限
→ 分页翻着看 → 列宽自适应」整套口径没有搬过来。

**用户看到的变化**：长回复按页翻着看（每页至多 6 行，短文案 3 行），底部圆点页码 `● ○ ○`；行首不再
出现「，」「！」这类闭标点；模型味 Markdown（`##`、`-`、`**`）收成纯文本；列宽随文案长度从 240 放宽到
360px；常驻提醒与带按钮的气泡仍是一页全文。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 逐字换行 + 避头尾 | 闭标点落行首时把上一行末字拉下来同行；代理对（emoji）不拆 |
| 2 | 行数上限 + 分页 | 每页 ≤ `maxLines`（≤40 字 3 行、否则 6 行），不丢内容；末页孤行匀行（6+2 → 5+3） |
| 3 | 逐页停留 | 1200ms + 60ms/字，钳 2500–8000ms；末页 +800ms；总时长 = max(入参, 逐页之和) |
| 4 | 列宽自适应 | ≤60 字 240px，之后线性放宽到 360px；随「气泡文字大小」等比缩放 |
| 5 | 单页例外 | 常驻（sticky）与带按钮气泡强制单页：全文换行、不分页 |

**红线 / 不变量**：`SpeechBubble::text()` 始终返回原文——提醒队列 `pumpAlerts` 与点击门禁按它对账；
暂停 / 恢复自动隐藏（4.4.83）语义不变，翻页照走、收起与否只看总倒计时。

## 二、修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/BubbleText.h` | 新增 83 行 | 纯函数接口与常量（列宽 / 余量 / 逐页停留 / 回首页停顿）；不认识任何控件 |
| `cpp/src/core/BubbleText.cpp` | 新增 222 行 | `normalize`（3 个静态 `QRegularExpression` 去围栏 / 标题号 / 列表符 / 强调记号）、`maxLines`、`columnForText`、`wrapLines`、`elide`、`truncate`、`paginate`、`singlePage`、`pageDwellMs`、`pageDwellsMs`、`pageDots` |
| `cpp/src/ui/SpeechBubble.h` | +44 / −7 | `showText` 增 `sticky` 形参；新增 `displayText` / `pageCount` / `pageIndex` / `pageDotsText` / `setFixedPageDwellMs`；成员拆成原文 / 当前页 / 页表 / 逐页停留 / 页码 / 翻页计时器 |
| `cpp/src/ui/SpeechBubble.cpp` | +134 / −25 | `layoutForText(preservePaging)`：单页或分页、尺寸按全部页量、页码行；`startPageTimer` / `onPageTimeout` 翻页且末页停住；`showText` 按 `m_totalMs` 起倒计时；`showImage` / `dismiss` / `hideEvent` 同时停翻页；绘制逐行照画（`lineSpacing` 行高），不再让 Qt 二次折行 |
| `cpp/src/ui/PetWindow.h/.cpp` | +8 / −3 | `showBubbleNotice` 增第 4 参 `sticky`（默认 false）：`hold` 只暂停倒计时，长文照旧分页 |
| `cpp/src/app/AppController.cpp` | +1 / −1 | `pumpAlerts` 把 `item.sticky` 同时传给 hold 与 sticky |
| `cpp/src/main.cpp` | +34 / −0 | `--self-test` 增 5 条：规整 / 分页不丢内容且每页 ≤6 行 / 页码圆点 / 首页就位不撑长条 / 总时长 |
| `cpp/CMakeLists.txt` | +3 / −1 | 源列表加 `BubbleText.{cpp,h}`；`0.15.67 → 0.15.68` |
| `pet/__init__.py` | +1 / −1 | `4.4.167 → 4.4.168` |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +173 / −1 | `bubbleTextPagingAndElide`（规整 / 行数上限 / 列宽 / 避头尾 / 分页重平衡 / 省略 / 截断 / 逐页停留 / 页码 + 性能留痕）、`speechBubblePaginatesLongText`（真实控件翻页 / 尺寸不变 / 两页像素有差异 / 暂停 / 常驻与带按钮单页 / 缩放保持分页）；客户端版本断言 `0.15.68` |

### 文档

`AGENTS.md`（快照版本与里程碑）、`cpp/README.md`（现状 / 路线图表 / 收尾版本）、
`docs/fork-deltas-archive.md`（开 R36 轮 + M4-T80 段）、`docs/fork-deltas.md`（生成器重生成）、本报告、`docs/INDEX.md`。

### 未改动（故意）

- `packaging/dsh-pet.iss`：旧 Python 安装包的兜底版本号，自 4.4.106 起不再逐里程碑维护（版本由 CI 从 CMake 注入）。
- `ui/QuickChatBubble`：快捷对话有自己的气泡，不走头顶气泡的分页。
- `core/BubbleStyle`：定位 / 配色预设不变；分页只改气泡自身的尺寸计算。

## 三、实现要点

- **逐字量宽而不是 `QFontMetrics::boundingRect(TextWordWrap)`**：旧实现让 Qt 自己折行再量高；一旦要
  「每页 N 行」就得拿到行本身，所以改成自己逐字累加 `horizontalAdvance` 得到行列表，绘制时逐行照画。
  两者混用会差一个字（整数累加 vs 分数宽度），行尾被切——所以绘制侧禁止再折行。
- **尺寸按全部页量**：宽取各页最长行 + 余量（夹在列宽内）、高取最多行数的那页——翻页不改尺寸，气泡不跳。
- **总时长**：多页时 `max(入参, 逐页停留之和)`；末页停住等总倒计时；`holdAutoHide` 暂停的是总倒计时，
  翻页计时照走（暂停态下翻到末页就一直停在那）。
- **`hold` 与 `sticky` 分家**：旧版语音绑定气泡是「普通分页气泡 + begin_click_interaction」，
  如果把 `hold` 当 `sticky`，长回复会被压成一整页高柱。为 M4-T81（对话窗 ↔ 桌宠联动）留口。
- **`setFixedPageDwellMs`**：翻页节奏是 2.5–8 s，单测不等——用它压到几十毫秒。

## 四、性能分析

**方法（可复现）**：`QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_tests.exe bubbleTextPagingAndElide`
（Qt 6.12.1 msvc2022_64，Release，Windows 11，20 次取最小值；数字由 `qInfo` 打出）
环境：`F:\code\鲸鱼娘\vendor\dsh-pet-indesktop\cpp`，MSVC 2022，`--config Release`。

| 指标 | 实测 | 归属 |
|---|---|---|
| `bubbletext::paginate` 300 字（3 页） | 0.85 ms | 新增路径；每次气泡上屏 / 文字缩放重排各 1 次 |
| `bubbletext::paginate` 3000 字（23 页） | 8.9 ms | 同上的量级上限（真实回复一般 < 1000 字） |
| 长文气泡高度（300 字） | 164 px（改前 ≈ 14 行 × 行高，一根长条） | 用户可见 |
| 十二套测试总耗时（258 passed / 0 failed / 4 skipped；passed 初稿误写 248，M4-T82 更正；skipped 初稿误写 3，M4-T90 更正） | ≈ 42 s（核心套件 23.6 s，新增两个用例占 ≈ 5 s：两次真实翻页 + 3.3 s 暂停等待） | 测试期，不进运行期 |

逐条回答：

- **稳态开销**：无。没有常驻计时器；翻页 `QTimer` 是 single-shot，只在气泡可见时每页起一次。
- **新增路径成本与触发频率**：每次 `showText` 一次规整 + 一次逐字量宽（0.85 ms / 300 字）；
  自言自语 / 点击回应 / 提醒都是每次上屏一次，量级在 60fps 一帧（16.7 ms）之内。
- **系统调用 / 网络 / 磁盘 / 线程**：无新增。
- **内存**：页表与逐页停留表与原文同量级（几百字的回复多占几 KB，气泡收起后保留到下次覆盖）；
  逐字累加的临时字符串随函数返回释放。`columnForText` 里 `normalize(text).size()` 会把原文再规整一遍
  （300 字多一次正则，含在上面的 0.85 ms 内）。
- **对照**：改前整段 `boundingRect` 一次；改后多出的就是上面两行。

## 五、实机运行记录

**构建**：`cmake --build build --config Release --parallel`（`cpp/`）。版本号一改触发全量重编；
第一次前台构建被 600 s 超时掐掉（`pet_cpp_core` 的 obj 已全部编完），后台续跑后 `BUILD_EXIT=0`，
我的文件零警告（仅有既有的 `MenuLayoutEditor.cpp` C4458）。

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，各套 `-o <file>,txt`）：

```
pet_cpp_tests            Totals: 111 passed, 0 failed, 1 skipped, 0 blacklisted, 23578ms
pet_cpp_voice_tests      Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1943ms
pet_cpp_m3b_tests        Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 893ms
pet_cpp_m3b2_tests       Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4895ms
pet_cpp_m3c1_tests       Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1976ms
pet_cpp_m3c2_tests       Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6771ms
pet_cpp_weather_tests    Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 141ms
pet_cpp_todo_tests       Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 7ms
pet_cpp_proactive_tests  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 110ms
pet_cpp_agent_link_tests Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 119ms
pet_cpp_hdr_tests        Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 61ms
```

改前（实现未落地时）这两个新用例不存在；实现中途两处是测试自身写错（`truncate` 默认后缀、固定翻页
时长下总时长断言）与一处断言写错（单页气泡的 `displayText` 含换行），修正后全绿；既有 109 个用例全程未红。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，非 offscreen）：

```
[self-test] PASS 长文分页不丢内容、每页 ≤6 行：3 页
[self-test] PASS 页码圆点 ● ○ …
[self-test] PASS 长文气泡首页就位、不撑成一根长条（高 164）
[self-test] PASS 多页气泡总时长 = max(入参, 逐页停留之和)
[self-test] OK        （104 PASS / 0 FAIL）
```

**截图核对**：`PET_CPP_TEST_SHOT=<dir>` 跑核心套件落盘 `bubble-long-page1.png` / `bubble-long-page2.png`
（offscreen，300 字，380×146）：每页 6 行、行首无闭标点、页码 `● ○ ○ → ○ ● ○`、两页尺寸一致。

**未能自动验证的**：桌宠动画中气泡尾巴跟随锚点与系统 DPI 缩放下的真实观感——offscreen 平台没有真实
屏幕与缩放；定位算法（`bubblestyle::bubbleRectForAnchor`）沿用 M4-T56 既有单测，本项未改。需要人工看一眼。
**未打包、未发 Release**（按约定不主动打包）。

---

## 六、第二轮追加 · M4-T81（4.4.169）· 对话窗 ↔ 桌宠联动

> **基线**：`86f5439e`（M4-T80，4.4.168）　**分支**：`main`　**日期**：2026-12-26
> **范围**：实现 10（`core/ChatLink` 新增）、构建 7、测试 1、文档 6

### 6.1 核心特性

**解决什么**：C++ 对话窗发消息后，桌宠头顶没有任何回应——旧版 `pet/chat/pet_link.py` 与
`window_alerts.show_speech_bound_bubble`（4.4.69）整套都没搬：思考泡、流式状态泡、回复全文上屏、
语音绑定、失败泡、「对话完成 / 生成失败」桌面通知。

**用户看到的变化**：发出消息 → 头顶冒「正在想怎么回答…」→ 出字后换成截 60 字的状态泡 → 完成后回复
全文上屏（M4-T80 的分页照常生效）；开了「念出回复」时气泡与语音同寿命——最后一句念完才收，期间点桌宠
不出新互动；对话窗不在前台时右下角弹「对话完成 · AI 已回复完成，点击查看。」，失败弹「生成失败」
（认证类是「需要授权」，点通知打开设置）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 思考 / 流式状态泡 | 2.2s；流式截 60 字，150ms 节流（首字立即） |
| 2 | 回复全文上屏 | 不念：4s + 150ms/字（≤20s）；文件解读带「解读完成：」前缀、下限 6s，不再截 300 字 |
| 3 | 语音绑定 | 会念的回复：暂停倒计时 + 锁点击互动；兜底 4s + 300ms/字（8s–180s）；尾句按朗读口径对上才收 |
| 4 | 桌面通知 | 仅对话窗不在前台；点通知跳回对话窗 / 打开设置 |

**红线 / 不变量**：识屏 / 截图问答 / 快捷对话 / 文件解读进度心跳的气泡口径不变；提醒（审批 / 提问）占着
气泡位时不覆盖；仅 hold（录音 / 识屏先兆）不锁点击；收气泡只收「当前气泡仍是这条回复」的。

### 6.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/ChatLink.h` | 新增 115 行 | 纯协调器接口：回调类型（气泡 / 收起 / 恢复倒计时 / 点击锁 / 通知 / 会不会念 / 还有没有要念的）与事件方法 |
| `cpp/src/core/ChatLink.cpp` | 新增 164 行 | 文案与时长口径；`replyStarted` / `replyDelta` / `replyFinished` / `replyFailed`；语音绑定的绑 / 收 / 解绑；尾句匹配（`speech::tailSentence` 后去空白与句末标点） |
| `cpp/src/app/AppController.h` | +5 / −0 | `setupChatPetLink()` 与成员 `m_chatLink` |
| `cpp/src/app/AppController.cpp` | +98 / −18 | `setupChatPetLink()` 接线；`onChatSend` 思考泡与早退失败泡；`tokenReceived` 流式泡；`streamFinished` 主路径 / 文件解读走 `replyFinished`（解读不再截 300 字）；`streamFailed` 走 `replyFailed`；语音通道四个信号与五处停止朗读接解绑 |
| `cpp/src/ui/PetWindow.h/.cpp` | +16 / −1 | `lockClickInteraction` / `clearClickInteractionLock` / `clickInteractionLocked`；`triggerClickReaction` 与自言自语让路 |
| `cpp/src/core/ClientVersion.h.in` | 新增 8 行 | 生成头模板（`PET_CPP_VERSION`） |
| `cpp/CMakeLists.txt` | +9 / −2 | `configure_file` 生成 `build/generated/core/ClientVersion.h` 并加进 include 路径，移除 `target_compile_definitions(PET_CPP_VERSION)`；源列表加 `ChatLink` / `ClientVersion.h.in`；`0.15.68 → 0.15.69` |
| `cpp/src/core/DshClient.cpp` / `DshTts.cpp` / `Updater.cpp` / `ui/SettingsDialog.cpp` / `main.cpp`（版本头部分） | +6 / −4 | 各加一行 `#include "core/ClientVersion.h"`；`SettingsDialog` 的 `#ifndef PET_CPP_VERSION` 兜底删除 |
| `cpp/src/main.cpp`（自检部分） | +31 | `--self-test` 增 2 条：思考 → 流式 → 全文上屏并绑定；最后一句念完才收、解锁 |
| `pet/__init__.py` | +1 / −1 | `4.4.168 → 4.4.169` |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +210 / −1 | `chatPetLinkPresentsRepliesAndBindsSpeech`（文案 / 时长 / 认证判定；假回调记下整条呈现链：思考 / 流式 / 普通 vs 绑定 / 中间句不收 / 尾句才收 / 没念出来解绑 / 新回复顶旧绑定 / 用户停止 / 气泡位被占 / 失败两类通知 / 窗在前台不通知 / 文件解读前缀 / 节流；性能留痕）、`petWindowClickLockedWhileSpeechBound`；客户端版本断言 `0.15.69` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T81 段）、`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 未改动（故意）

- `core/ReplySpeechReader`：不加信号，解绑时机由控制器在既有语音信号与停止点上调。
- `ui/QuickChatBubble`：快捷对话与主聊天窗隔离（M4-T77），不接这套联动。
- `packaging/dsh-pet.iss`：同 M4-T80。

### 6.3 实现要点

- **纯协调器 + 回调注入**：口径与时序全在 `ChatPetLink`，气泡位 / 点击锁 / 通知 / 朗读器是注入的
  lambda——不建窗口就能把整条链测到底（`AppController` 此前没有任何测试直接构造它，`start()` 会装
  托盘与全局热键）。
- **一个头顶气泡位**：每次上屏前先 `abortBound()`——放行点击、恢复旧气泡倒计时；新绑定顶掉旧的，
  旧尾句再念完也只清账不收别人的气泡（`DismissFn` 带 `boundText`，控制器比对当前气泡）。
- **锁跟着气泡内容走**：`clickInteractionLocked()` 要求「气泡还在 + 还是这条文本 + 仍处于暂停态」，
  气泡被新内容顶掉 / 收起 / 恢复倒计时自动解锁，不需要谁记得来清。
- **判据问在用的朗读器**：`willSpeak` = 朗读器在 ∧ 通道在 ∧（语音输入强制念 ∨ 开关开）∧ 拆得出句子。
- **版本号生成头**：`target_compile_definitions` 一变，目标里每个编译单元的命令行都变——改一次版本号
  全量重编（M4-T76–T80 实测每次约 20 分钟）。换成 `configure_file` 生成的 `ClientVersion.h` 后只有
  包含它的 5 个文件重编。打包脚本按正则读 `project(... VERSION)`，不受影响。

### 6.4 性能分析

**方法（可复现）**：`QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_tests.exe chatPetLinkPresentsRepliesAndBindsSpeech`
（数字由 `qInfo` 打出；Windows 11 / Qt 6.12.1 msvc2022_64 / Release）。

| 指标 | 实测 | 归属 |
|---|---|---|
| `ChatPetLink::replyDelta` 节流命中 | 1000 次取最小 0 ns（低于 `QElapsedTimer` 分辨率，即 < 1 µs） | 新增；`tokenReceived` 每个 token 一次 |
| `SpeechBubble::showText` 60 字状态泡 | 200 次取最小 159 µs | 新增；节流放行时每 150ms 至多一次 |
| 十二套测试总耗时（260 passed / 0 failed / 4 skipped；passed 初稿误写 250，M4-T82 更正；skipped 初稿误写 3，M4-T90 更正） | ≈ 43 s（核心套件 23.6 s；两个新用例 ≈ 1.5 s，主要是 200 次气泡上屏的性能留痕） | 测试期，不进运行期 |

逐条回答：

- **稳态开销**：无。没有新增常驻计时器——节流用 `QElapsedTimer` 只读时钟。
- **新增路径成本与触发频率**：每个 token 一次节流判断（< 1 µs）；放行时一次气泡重排（159 µs / 60 字），
  每 150ms 至多一次，远在 16.7 ms 一帧之内。
- **系统调用 / 网络 / 磁盘 / 线程**：无新增。桌面通知沿用既有 `NotificationPopup`。
- **内存**：协调器只多一个绑定文本；气泡分页数据见 M4-T80。
- **构建时长**：本笔移除编译定义，是一次性全量重编（后台 ≈ 20 分钟）；bump 版本的实际收益在下一笔
  （M4-T82）实测后补记。

### 6.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`）：

```
pet_cpp_tests            Totals: 113 passed, 0 failed, 1 skipped, 0 blacklisted, 23553ms
pet_cpp_voice_tests      Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1842ms
pet_cpp_m3b_tests        Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 853ms
pet_cpp_m3b2_tests       Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 5020ms
pet_cpp_m3c1_tests       Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1980ms
pet_cpp_m3c2_tests       Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6727ms
pet_cpp_weather_tests    Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 132ms
pet_cpp_todo_tests       Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 8ms
pet_cpp_proactive_tests  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 110ms
pet_cpp_agent_link_tests Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 142ms
pet_cpp_hdr_tests        Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 78ms
```

编译期三处错都是接线笔误（私有 `dismissBubble` → 改走公开的 `bubble()->dismiss()`；`ChatPetLink` 少写一层
`chatlink` 命名空间），修正后零警告、两个新用例首跑即绿。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，offscreen 与真实桌面平台各一次）：

```
[self-test] PASS 思考 → 流式（截 60 字）→ 回复全文上屏并与语音绑定
[self-test] PASS 语音绑定气泡：最后一句念完才收、解锁点击
[self-test] OK        （106 PASS / 0 FAIL）
```

**未能自动验证的**：真实 DSH 一问一答的真机观感（思考泡 → 流式泡 → 全文、念完才收、通知点击跳回）。
原因：需要可用宿主且会产生真实模型调用——本机约定不重启宿主、不拿用户凭据调付费接口。口径由纯协调器
单测锁定，控制器接线是逐行直连。**未打包、未发 Release**。

---

## 七、第二轮追加 · M4-T82（4.4.170）· 素材规则对齐旧版

> **基线**：`abbfd69b`（M4-T81，4.4.169）　**分支**：`main`　**日期**：2026-12-26
> **范围**：实现 2、测试 1、文档 6；另更正前两节的十二套合计（T80 = 258、T81 = 260）

### 7.1 核心特性

**解决什么**：三条旧版素材规则没搬——① 含文字的动画朝右时被水平镜像，字是反的；② `videos/` 下
`events/` 这类非固定分类目录被无视（内置 6 段「余额-」动画进不了动作池）；③ `move/` 里名字带「原地」的
素材会带着窗口跑（当前内置素材无命中，规则补齐）。

**用户看到的变化**：朝右时「写福字」「是啊，吃什么」等 6 段动画字不再反；随机动作池与「播放动画」菜单多出
「余额」一族 6 段（旧版通用规则「未知目录进池」；与余额功能已删无关，不想要就删素材目录）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | `no_mirror` | `text_clips.json` 登记的片段朝右不镜像；绘制与命中判定共用 `frameMirrored()` |
| 2 | 未知分类进动作池 | `videos/` 非固定分类目录递归收集、同名只留第一条；角色包索引未知分类同理 |
| 3 | 「原地」降级 / `idle_turn` 兼容 | 不位移、进动作池；旧结构按关键词拆回待机 / 转向 |

**红线 / 不变量**：关闭 / 未登记片段的镜像行为不变（朝右镜像、朝左不镜像）；内置素材的 idle / click / drag /
turn / move 列表不变。

### 7.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/CharacterLibrary.h` | +15 / −1 | `noMirror()`；`appendRandom` / `demoteInPlaceMoves` 声明；类注释补目录约定 |
| `cpp/src/core/CharacterLibrary.cpp` | +118 / −0 | `listWebmRecursive` / `nameMatches` / `loadNoMirror`；`load()` 读 `idle_turn`、扫未知分类目录、降级原地、读 `text_clips.json`；`loadFromPack` 未知分类进池 + 降级；`loadPackSidecars` 读包根 `text_clips.json` |
| `cpp/src/ui/PetWindow.h/.cpp` | +16 / −5 | `m_currentClipName`（`playClip` 记片段名）；`frameMirrored()`；四处镜像判定改走它 |
| `cpp/src/main.cpp` | +11 / −0 | `--self-test` 增 1 条（内置素材 6 段余额进池 + 6 段不镜像） |
| `cpp/tests/test_core.cpp` | +133 / −5 | 新增 `characterLibraryPoolsUnknownFoldersAndNoMirror`、`petWindowSkipsMirrorForTextClips`；`characterLibraryIndexesClips` 动作池 89 → 95；`characterPackAndFrameSeqPlayback` 扩到 8 条 clip（未知分类 events、原地 move）；版本断言 `0.15.70` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +1 / −1 各 | `0.15.69 → 0.15.70`、`4.4.169 → 4.4.170` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T82 段 + 更正前两段合计）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 7.3 性能分析

**方法**：素材索引领域读盘——用自检与单测里的真实素材目录计数；构建时长用 `date +%s` 包住整条
`cmake --build build --config Release --parallel`。环境：Windows 11 / Qt 6.12.1 msvc2022_64 / Release / NVMe。

| 指标 | 实测 | 归属 |
|---|---|---|
| `CharacterLibrary::load(dafeiyu)` 多出的目录遍历 | 多递归一个 `events/`（2 个子目录、6 个文件）；`random/` 89 → 95 条 | 启动 / 切角色各一次（此前只列 6 个固定目录） |
| `frameMirrored()` | 一次 `QSet<QString>::contains`（哈希查找，6 个元素） | 每次 `paintEvent` + 每次鼠标命中各一次 |
| 版本 bump 后的构建（M4-T81 生成头首次实测） | **86 s**，重编 11 个文件（版本头 4 个 + 本笔改动的 3 个 + mocs / 测试） | 此前每次 bump 全量重编 ≈ 20 分钟 |

逐条回答：

- **稳态开销**：无新增计时器 / 线程；绘制路径多一次集合查找（常数级）。
- **新增路径成本与触发频率**：目录遍历只在素材索引加载时发生（启动、切角色、装包），多扫一个目录树。
- **系统调用 / 网络 / 磁盘 / 线程**：多一次 `text_clips.json` 读取 + 一个目录的递归枚举（启动期，毫秒级）。
- **内存**：`noMirror` 6 个字符串；动作池多 6 条 `CharacterClip`。

### 7.4 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`；本轮起用 PowerShell 硬超时启动器跑——Git Bash 的 `timeout`
对天气套件偶发不回收已退出的进程，见下）：

```
pet_cpp_tests            Totals: 115 passed, 0 failed, 1 skipped, 0 blacklisted, 25403ms
pet_cpp_voice_tests      Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1835ms
pet_cpp_m3b_tests        Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 946ms
pet_cpp_m3b2_tests       Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4986ms
pet_cpp_m3c1_tests       Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1995ms
pet_cpp_m3c2_tests       Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 8851ms
pet_cpp_weather_tests    Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 185ms
pet_cpp_todo_tests       Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 10ms
pet_cpp_proactive_tests  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 133ms
pet_cpp_agent_link_tests Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 149ms
pet_cpp_hdr_tests        Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 99ms
```

两个新用例与两处改动过的既有用例首跑即绿；唯一「红」是既有断言 `randomClips().size() == 89`——这正是本笔
要改的行为，改成 `89 + 6`。

**天气套件「卡住」的排查**：本轮第一次跑十二套时，`timeout 600 ./pet_cpp_weather_tests.exe` 等了 17 分钟
没返回，而输出文件里早就是 `18 passed … Finished testing`、进程 `HasExited=True`。对照实验：暂存本笔源码、
按上一提交重建后同样的天气套件行为一致（本笔改动不涉及天气二进制的任何路径）；换成 PowerShell
`Start-Process` + `WaitForExit` 启动后 0.3 秒返回，其余十一套同样正常。结论：Git Bash `timeout` 对已退出
的原生进程偶发不回收（msys 等待假象，今天第一次跑十二套时该套就返回过异常码 127），不是产品问题；它留下的
两个僵尸进程对象占着旧的 `pet_cpp_weather_tests.exe`，已改名让链接器写新文件后删除。

> **更正（M4-T83，2026-12-26）**：上面这段结论**不成立**。当时启动器没有取到真实退出码，把「很快返回」当成了
> 「正常退出」。进程是真的留在退出阶段（僵尸）或以 `0xC0000409` / `0xC000041D` 结束，而且和 Git Bash 的
> `timeout` 无关。根因、对照实验与修复见第八节 8.4 与 M4-T84。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台）：

```
[self-test] PASS events/ 进动作池（余额 6 段）、text_clips 六段不镜像
[self-test] OK        （107 PASS / 0 FAIL）
```

**未能自动验证的**：朝右时含文字动画的真实观感（offscreen 只能断言 `frameMirrored()` 的判定）。
**未打包、未发 Release**。
---

## 八、第二轮追加 · M4-T83（4.4.171）· 关于页作者账号 + 框选前隐藏自家窗口

> **基线**：`1c902fa1`（M4-T82，4.4.170）　**分支**：`main`　**日期**：2026-12-26
> **范围**：实现 3（新增两对源文件 + 接线 1）、测试 1、文档 6；另更正 7.4 关于天气套件「卡住」的结论

### 8.1 核心特性

**解决什么**：审计 B1 / B3 两项。①「更新与关于」页只有「GitHub 项目页」一个按钮，旧版 `settings_about.build_author_section`
的作者账号分区没搬；②截图提问的冻结帧会把桌宠自己拍进去（对话窗 / 设置页开着时也一样），旧版抓屏前用 `WindowHider`
把自家窗口先藏掉。

**用户看到的变化**：「更新与关于」页底部多一张「作者账号」卡片——BiliBili @367752855（账号可点，另有「打开主页」）、
抖音 @64694387318（纯文本）、GitHub @PangBai-x、GitHub（原作者）@MerZlin；每行都能一键复制账号。截图提问时桌宠、
对话窗、设置页先从屏幕上消失，框选出结果后立刻回来；取消框选也回来。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 作者账号分区 | `core/AuthorAccounts` 一张表驱动；有主页 = 可点外链 +「打开主页」，抖音不做链接 |
| 2 | 搜索可达 | 账号标签 / 按钮 objectName 带行号；搜「PangBai」命中账号标签 + 两个按钮并翻到该页 |
| 3 | 抓屏前隐藏自家窗口 | `core/WindowHider` 账本（窗口，藏之前是否前台）；只藏原本可见的，只还原自己藏过的 |
| 4 | 四条收口路径 | 取消 / 抓屏失败 / 选区裁完 / 覆盖层被销毁都还原；采集中重复触发提示「上一轮截图还没收口」 |

**红线 / 不变量**：作者分区不是设置行——没有配置键、不参与重置写回、不写配置；用户手动藏起来的桌宠不因一次截图被唤出
（隐藏账本逐位对称）；识别 / 提问 / 翻译的后续流程不变。

### 8.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/AuthorAccounts.h/.cpp` | 新增 48 行 | `pet::authors`：`Account`（平台 / 账号 / 主页 / 备注）、`accounts()` 四行、`platformLabel()` |
| `cpp/src/core/WindowHider.h/.cpp` | 新增 105 行 | `kCaptureSettleMs`、`visibleTopLevelWindows()`、`WindowHider::hideAll / restoreAll / hiddenCount` |
| `cpp/src/ui/SettingsDialog.cpp` | +69 / −1 | `buildAuthorRow()`；「更新与关于」页第三张卡片「作者账号」 |
| `cpp/src/app/AppController.h/.cpp` | +42 / −0 | `startScreenshotSelection` 拆三步（藏 → 等 → 抓）；`showSelectionOverlay` / `restoreCaptureWindows`；账本成员 `m_captureHider` |
| `cpp/src/main.cpp` | +25 / −0 | `--self-test` 增 2 条（账号表四行与抖音不做链接 / 藏 1 还 1） |
| `cpp/tests/test_core.cpp` | +158 / −1 | 新增 `authorAccountsAndAboutSection`、`windowHiderHidesAndRestoresOwnOnly`；版本断言 `0.15.71` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +5 / −1、+1 / −1 | 源列表加两对源文件；`0.15.70 → 0.15.71`、`4.4.170 → 4.4.171` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T83 段）、`docs/fork-deltas.md`、本报告
（第八节 + 7.4 更正）、`docs/INDEX.md`。

### 8.3 性能分析

**方法**：窗口藏 / 还是顶层级 Qt 操作，按窗口数线性；框选延迟由一个固定常量决定。路径上没有循环、IO 或分配热点，
未另做微基准。

| 指标 | 实测 / 归属 |
|---|---|
| 框选启动 | **固定 +60 ms**（`kCaptureSettleMs`，给合成器一帧收走刚藏掉的窗口）；此前抓屏前不等待 |
| `visibleTopLevelWindows()` | 遍历 `QApplication::topLevelWidgets()`（通常 1–3 个），每次框选一次 |
| `hideAll()` / `restoreAll()` | 每个可见顶层窗口一次 `hide()` / `show()`，每轮截图各一次 |
| 作者账号卡片 | 4 个标签 + 7 个按钮，打开设置页时构建一次；复制按钮一个 1.8 s 单发定时器 |

逐条回答：

- **稳态开销**：无新增常驻计时器 / 线程；不截图、不开设置页时零开销。
- **新增路径成本与触发频率**：每次截图提问 +60 ms；设置页构造多 4 行控件。
- **系统调用 / 网络 / 磁盘 / 线程**：无。
- **内存**：账号表 4 个 `Account`；隐藏账本只在截图期间存在，收口即释放。

### 8.4 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器；本轮先取进程 Handle，**首次拿到真实退出码**）：

```
pet_cpp_tests            exit=0          Totals: 117 passed, 0 failed, 1 skipped, 0 blacklisted, 25563ms
pet_cpp_voice_tests      exit=0          Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1996ms
pet_cpp_m3b_tests        exit=0          Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 862ms
pet_cpp_m3b2_tests       exit=0          Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4914ms
pet_cpp_m3c1_tests       exit=0          Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1989ms
pet_cpp_m3c2_tests       exit=0          Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 7116ms
pet_cpp_weather_tests    exit=0xC000041D Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 158ms
pet_cpp_todo_tests       exit=0          Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 8ms
pet_cpp_proactive_tests  exit=0          Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 114ms
pet_cpp_agent_link_tests exit=0          Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 129ms
pet_cpp_hdr_tests        exit=0          Totals: 9 passed, 0 failed, 0 blacklisted, 0 blacklisted, 6ms
pet_cpp_uninstall_tests  exit=0          Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 73ms
```

十二套合计 264 passed / 0 failed / 4 skipped。两个新用例到绿之前的几处「红」：`findChild<QRegularExpression>` 与
`QAnyStringView` 重载二义（测试写法）、按旧文案断言「匹配」而状态栏实际是「找到 3 项 · 第 1/3 项」（测试写法），
以及第一版账号标签四行同名导致搜索只收进第一行——这一条是**实现缺陷**，改成行号后缀。

**天气套件进程退出异常**（用例全绿，退出码却不是 0；**既有问题，与本笔改动无关，M4-T84 修**）：

- 分组对照（同一二进制，用 QtTest「只跑指定用例」参数）：只跑 `settingsDialogWeatherRows`（套件里唯一建设置页的用例）
  再立刻退出，16 次里 9 次 `0xC0000409`、3 次卡死不散、4 次带 1–2 条 `QMutex: destroying locked mutex` 警告后退出；
  只跑 `serviceFetchSuccess`（天气服务 + 线程池）20/20 干净——**天气服务是清白的**，此前把它当嫌疑是错的。
- 时间窗：把 `QTEST_MAIN` 展开成手写 `main`，在 `qExec` 返回后立刻退出 → 16 次里至少 5 次卡死（其余为崩溃或带警告退出）；睡 5 ms → 6 次卡死；
  睡 50 / 500 / 1500 ms → 各 16/16 干净退出、零警告；等全局线程池 `waitForDone()` 不解决问题。
- `qExec` 返回那一刻进程里还有 8 条线程：主线程、4 条 Windows 线程池工作线程、1 条 UCRT 线程（`std::thread` 起的）、
  1 条 Qt 线程、1 条 Winsock 线程。
- 追到源头：`ui/PacksPanel.cpp` 在**构造函数里起分离 `std::thread`** 拉在线角色包清单（真实网络请求，单源超时 20 s），
  析构只置存活标志、不收线程。测试一建设置页它就在途，进程一退出就被硬杀在半路——产品里「打开设置页后清单还在拉
  时退出桌宠」是同一个隐患。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：

```
[self-test] PASS 作者账号表：机主三行 + 原作者一行，抖音不做链接
[self-test] PASS 抓屏前只藏可见窗口，事后只还原自己藏过的（藏 1 还 1）
[self-test] OK
```

109 条 PASS / 0 FAIL。

**未能自动验证的**：作者账号卡片的外观、链接点击（会打开外部浏览器）、真机上「框选时桌宠消失、选完回来」的观感——
offscreen 只能断言账本与对象关系。

**未打包、未发 Release**。
---

## 九、审计外追加 · M4-T84（4.4.172）· 进程关停安全：角色包后台线程归面板所有

> **基线**：`8eff5ae9`（M4-T83，4.4.171）　**分支**：`main`　**日期**：2026-12-26
> **范围**：实现 3（核心 1 + 面板 1 + 调用点 1）、测试 1、文档 6；另撤回一项未获证实的设想（见 9.3）

### 9.1 核心特性

**解决什么**：8.4 记录的关停异常，根因是 `ui/PacksPanel` 在**构造函数**里起一条**分离 `std::thread`** 去拉在线角色包清单
（真实网络请求，单源 20 s 超时），析构只置存活标志、不收线程。面板没了它还在跑；进程跟着退出时它被硬杀在网络栈半路，
Qt 静态析构随即撞上被占着的互斥量。测试里「建完设置页立刻退出」把它放大到约半数；产品里「打开设置页后清单还在拉时
退出桌宠」是同一个隐患。

**用户看到的变化**：功能不变。「角色与素材」页的在线清单改为**翻到这一页时**才开始拉（此前设置页一打开就在后台拉）；
关设置页 / 退出桌宠时，在途的清单请求与分件下载会被立刻撤回，并等线程收工。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 阻塞抓取可取消 | `packinst::Cancel` 谓词：进门看一眼，在途每 100 ms 轮询，命中 `abort()`；不换源、不重试 |
| 2 | 「已取消」可区分 | 统一写 `cancelledText()`，与「下载超时」/ 网络错误分开；半成品留给下次续传 |
| 3 | 后台线程归面板所有 | `m_workers` 账本；析构 = 翻存活标志（取消）+ 逐条 `join`，没有分离线程活过面板 |
| 4 | 清单露面才拉 + 出口可注入 | `showEvent` 首次触发；`RegistryFetch` 注入，测试不碰真实网络 |

**红线 / 不变量**：不给取消谓词时 `fetchRegistry` / `downloadPart` 的行为与此前相同（重试次数、换源、错误文案）；已收的
半成品不因取消而删除；清单地址白名单校验不变；取消不在 UI 上留「失败」提示（此时面板已在销毁）。

### 9.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/PackInstall.h` | +13 / −2 | `Cancel` / `cancelledText()`；`fetchRegistry` / `downloadPart` 增末位默认实参 |
| `cpp/src/core/PackInstall.cpp` | +62 / −11 | `fetchOne` 进门检查 + 100 ms 轮询中止；`fetchRegistry` 取消即返回；`downloadPart` 三处取消检查、默认抓取器带上谓词 |
| `cpp/src/ui/PacksPanel.h` | +34 / −1 | `RegistryFetch` 注入；`Worker` 账本、`spawnWorker` / `pruneFinished`；`showEvent` 重写；类注释写明线程归属 |
| `cpp/src/ui/PacksPanel.cpp` | +62 / −13 | 构造不再拉清单；析构取消 + join；两处 `.detach()` 改 `spawnWorker`；线程体把取消谓词喂给抓取 |
| `cpp/src/ui/SettingsDialog.cpp` | +1 / −1 | 构造调用点补上空的注入参数 |
| `cpp/src/main.cpp` | +14 / −0 | `--self-test` 增 1 条（已取消的分件下载立刻返回、不发请求） |
| `cpp/tests/test_core.cpp` | +149 / −1 | 新增 `packFetchCancelStopsPromptly`、`packsPanelOwnsWorkersAndFetchesWhenShown`；版本断言 `0.15.72` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +1 / −1 各 | `0.15.71 → 0.15.72`、`4.4.171 → 4.4.172` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T84 段）、`docs/fork-deltas.md`、本报告、
`docs/INDEX.md`。

### 9.3 实现要点与一次撤回

- **取消靠轮询而不是靠中断**：阻塞抓取是「栈上 `QNetworkAccessManager` + 局部 `QEventLoop`」，没有可打断的句柄；
  在途时起一个 100 ms 的 `QTimer` 看谓词、命中就 `reply->abort()`，`finished` 让事件循环退出。实测在途取消 332 ms 收口
  （取消位 300 ms 才翻转），不取消要等满 30 s 超时。
- **join 关死的是两个窗口**：① 进程退出时不再有线程被硬杀在半路；② 线程体 `invokeMethod(this, …)` 与面板析构赛跑的
  use-after-free——主线程卡在析构的 `join` 里时 `this` 必然还活着，排进来的调用随 `QObject` 析构一并丢弃。
- **撤回：退出期消息处理器**。排查途中提过「卸载日志后不还原 Qt 默认处理器，留一个只用 CRT 的极简处理器」。两个理由
  不做：① 实测 Qt 6.12 的 `qInstallMessageHandler(nullptr)` 会归一化成 Qt 自己的 `qDefaultMessageHandler`（非空），
  启动时记下的「上一级」就是它，这个设计在产品里不会生效；② 支撑它的假设「默认处理器在静态析构期打印会卡死」从未被
  单独验证——当时那组实验同时多了几十毫秒延迟，而时间窗实验（8.4）证明延迟本身就能让进程干净退出。

### 未改动（故意）

- `core/ProactiveWatcher.cpp:170`：主动识屏也是分离线程（截图 + dHash，本地短任务，无网络）。同一类写法，但前台窗口
  查询没有可注入出口，测不到它的析构路径，也未观察到由它引起的退出异常；记为后续项，不在这一笔里盲改。
- `core/Logging`：保持原样（见上）。

### 9.4 性能分析

**方法**：用测试里的留痕数字（`QINFO`）与退出码循环；没有微基准——路径上没有循环或热点。

| 指标 | 实测 / 归属 |
|---|---|
| 在途取消 → 抓取返回 | **332 ms**（取消位 300 ms 翻转、轮询 100 ms）；不取消 = 等 `kFetchTimeoutMs` 30 s | 用户关设置页 / 退出时的在途请求 |
| 面板析构（清单请求在途） | **4 ms**（假出口 5 ms 轮询取消位）；真实网络下 ≈ 100 ms 轮询 + 中止延迟 | 每次关设置页，仅当有在途请求 |
| 设置页打开 | **少一条**网络线程（清单等翻到「角色与素材」页才拉） | 每次打开设置页 |
| 轮询定时器 | 只在抓取在途期间存在，100 ms 一跳，随 `QEventLoop` 销毁 | 在途期间 |

逐条回答：

- **稳态开销**：无新增常驻计时器 / 线程；不碰角色包页时零开销，且比此前少一次后台联网。
- **新增路径成本与触发频率**：取消轮询只在抓取在途时发生；析构 join 只在有关闭时仍在途的请求时发生。
- **系统调用 / 网络 / 磁盘 / 线程**：网络请求次数不增反降；每次后台任务多一个 `std::thread` 账本条目，收工即回收。
- **内存**：`Worker`（一个 `std::thread` + 一个共享标志）按在途任务数，收工回收。

### 9.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 119 passed, 0 failed, 1 skipped, 0 blacklisted, 25372ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1898ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 927ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4938ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 2068ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 7208ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 148ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 11ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 161ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 128ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 79ms
```

十二套合计 266 passed / 0 failed / 4 skipped，**十二个进程退出码全部为 0**。两个新用例到绿之前唯一的「红」是测试写法
（`packreg::` 少写了外层命名空间 `pet::`）。先红后绿的留痕：临时恢复「构造即拉清单」后，
`packsPanelOwnsWorkersAndFetchesWhenShown` 在「构造不联网」处失败（started 1、期望 0）。

**退出码循环**（修复针对的那条路径）：

| 场景 | 修复前（M4-T83 记录，同一二进制） | 修复后 |
|---|---|---|
| 只跑 `settingsDialogWeatherRows` 再立刻退出 | 16 次：9 次 `0xC0000409`、3 次卡死不散、4 次带 `QMutex` 警告 | **40/40** 退出码 0，零警告 |
| 整套天气套件 | 用例全绿但进程退出码 `0xC000041D` | **20/20** 退出码 0，零警告 |

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：110 条 PASS / 0 FAIL，新增
「已取消的分件下载立刻返回，不发请求」。版本 `dsh-pet-cpp 0.15.72`。

**未能自动验证的**：产品真机上「打开设置页后清单在拉时退出桌宠，不再残留进程」——本机不启动第二个产品实例；
`ProactiveWatcher` 的同类分离线程（见上）。

**未打包、未发 Release**。
---

## 十、第二轮追加 · M4-T85（4.4.173）· 直播捕获兼容：气泡 / 快速对话并入主窗

> **基线**：`29922004`（M4-T84，4.4.172）　**分支**：`main`　**日期**：2026-12-26
> **范围**：审计 A6 项——实现 5（气泡 2 + 主窗 1 + 控制器 1 + 设置页提示 1）、自检 1、测试 1、版本 2、文档 6

### 10.1 核心特性

**解决什么**：开了「直播捕获兼容」之后桌宠主窗能被 OBS / 直播姬枚举到（M4-T63），但头顶气泡和快速对话仍是独立的
置顶 Tool 窗口——捕获主窗时拍不到它们（M4-T63 的已知限制里写明了这一条）。旧版（issue #62）在捕获模式下把这两个
气泡改成主窗子控件，并让主窗按需向上长出一截透明空间（`set_capture_headroom`），这套没有搬过来。

**用户看到的变化**：直播画面里桌宠说话的气泡、点开的快速对话都跟着桌宠一起出现。快速对话打开时桌宠窗口向上
多出一截透明空间让卡片长在头顶上方（角色脚底不动），关掉即收回；桌宠贴着屏幕上沿放不下时，快速对话落到桌宠下方。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 头顶气泡两种形态 | 独立置顶 Tool 窗口 ↔ 主窗子控件；子控件形态可用区收窄为主窗矩形 |
| 2 | 快速对话两种形态 | 同上；隐藏 / 切换形态不改变「原本可见才可见」 |
| 3 | 头顶余量 | 主窗头顶放不下 → 气泡向主窗申请透明余量（窗口向上长、脚底不动）；隐藏即收回 |
| 4 | 开关一次切换 | `setStreamCaptureMode` 同步气泡形态、收余量，并通知控制器同步快速对话 |

**红线 / 不变量**：直播捕获兼容关闭时（默认）气泡、主窗、落盘位置的行为与本笔之前逐项相同——帧原点为 0、
`contentRect()` 即整个窗口、位置提交的仍是窗口左上角；气泡在两种形态下同一锚点落在同一全局位置；没内容的气泡不会
因为重挂主窗而冒出来。

### 10.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/ui/SpeechBubble.h/.cpp` | +58 / −8 | `setCaptureCompat` / `captureCompat`；`moveAnchor` 按形态选可用区与坐标系；独立窗口旗标收成常量 |
| `cpp/src/ui/QuickChatBubble.h/.cpp` | +104 / −10 | `setCaptureCompat` / `setHeadroomRequester`；`showNear` 拆出 `place()`（申请余量的落位算法）；`hideEvent` 收回余量 |
| `cpp/src/ui/PetWindow.h/.cpp` | +146 / −58 | `setCaptureHeadroom` / `contentRect` / `framePos` / `frameOriginLocal`；帧绘制、像素命中、头顶锚点以帧原点为准；`setStreamCaptureMode` 同步气泡形态与焦点旗标；位置提交改用 `framePos()`；探头进入先收回余量 |
| `cpp/src/app/AppController.cpp` | +20 / −8 | 快速对话接上余量申请出口与形态；`showNear(contentRect())`；落盘用 `framePos()` / 画布尺寸 |
| `cpp/src/ui/SettingsDialog.cpp` | +4 / −1 | 复选框提示补上「气泡与快速对话并入主窗一起被捕获」 |
| `cpp/src/main.cpp` | +29 / −0 | `--self-test` 增 2 条（余量脚底不动并复原 / 气泡成为主窗子控件并恢复） |
| `cpp/tests/test_core.cpp` | +179 / −1 | 新增三条用例、扩 `collisionSettingsAndStreamCaptureMode`；版本断言 `0.15.73` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +1 / −1 各 | `0.15.72 → 0.15.73`、`4.4.172 → 4.4.173` |
| `AGENTS.md` | +2 / −2 | 版本快照 `v4.4.173`、C++ 重构行补 `M4-T85` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T85 段）、`docs/fork-deltas.md`、本报告、
`docs/INDEX.md`。

### 未改动（故意）

- `core/BubbleStyle`：定位算法 `bubbleRectForAnchor` 不动，只换喂给它的可用区。
- 探头姿态：进入探头时收回余量而不是叠加（探头窗口是旋转外接正方形）。

### 10.3 实现要点

- **余量只往上长**：`setCaptureHeadroom` 记下旧底边 → `setFixedSize(宽, 画布高 + 余量)` → `move(x, 旧底边 − 新高)`。
  主窗里「帧贴窗口底部」这件事收口在 `frameOriginLocal()` 一处：绘制、`alphaHit`、头顶锚点、`frameOriginOnScreen`
  都从它取原点；余量为 0 时它就是 (0, 0)，老路径零变化。头顶那截是纯透明区域，不算命中——否则透明头顶也能拖动桌宠。
- **落盘口径与余量解耦**：位置提交（拖动结束 / 抛掷落地 / 回角落）与 `moved` 一律给 `framePos()`（角色画布左上角）。
  否则快速对话开着时拖一下桌宠，记下的就是高了一截余量的窗口上沿，下次启动桌宠凭空上移。
- **余量由气泡申请、主窗执行**：`QuickChatBubble` 不认识 `PetWindow`，只持有一个 `std::function<bool(int)>`；主窗给
  什么矩形它就在什么矩形里落位。算法照旧版 `position_near_pet`：先按「桌宠头顶上方」算 y，落不进主窗就申请
  `主窗上沿 − (y − 4)`，申请成功用新矩形继续；想要的上沿高过屏幕就不申请。
- **捕获模式下主窗不再拒绝焦点**：气泡成了子控件，快速对话的输入框要靠主窗激活才能敲字；旧版直播捕获形态本来
  就不带 `WindowDoesNotAcceptFocus`。代价是点桌宠会抢一下前台——仅捕获模式，关闭即恢复。

### 10.4 性能分析

**方法**：全是常数级的窗口操作，没有循环、IO 或分配热点；以测试断言为准，未另做微基准。

| 指标 | 实测 / 归属 |
|---|---|
| 开 / 关一次余量 | 一次 `setFixedSize` + 一次 `move` + 重绘 | 快速对话显示 / 隐藏时，仅捕获模式 |
| 气泡落位 | 与此前同一次 `bubbleRectForAnchor`，只是可用区换成主窗矩形 | 每次气泡上屏 / 跟随 |
| 稳态开销 | 无新增计时器 / 线程；捕获模式关闭时所有新代码不执行 | — |

逐条回答：

- **稳态开销**：零。直播捕获兼容默认关闭，关闭时 `frameOriginLocal()` 恒为 (0, 0)，气泡走原路径。
- **新增路径成本与触发频率**：只在捕获模式下开快速对话时发生一次窗口缩放。
- **系统调用 / 网络 / 磁盘 / 线程**：无。
- **内存**：每个气泡多一个 `QPointer` 与一个 `std::function`。

### 10.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 122 passed, 0 failed, 1 skipped, 0 blacklisted, 27728ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1902ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 919ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4977ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 2006ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 7245ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 151ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 8ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 122ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 122ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 84ms
```

十二套合计 269 passed / 0 failed / 4 skipped，进程退出码全部为 0。到绿之前的「红」有两处：一处是测试写法
（`dismissBubble` 是私有成员、lambda 漏捕获、offscreen 顶层窗的 `pos()` 是边框上沿——夹具里混用了边框 y 与客户区高度，
差 2px）；另一处是**实现缺陷**——隐藏着的快速对话换形态时也会去落位，从而替主窗申请了头顶余量；新断言
`requests.isEmpty()` 先失败，改成「原本可见才重落位」后通过。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：112 条 PASS / 0 FAIL，新增
「头顶余量：窗口向上长 60px、角色原地不动、收回复原」「直播捕获兼容：头顶气泡成为主窗子控件，关闭后恢复独立窗口」。
版本 `dsh-pet-cpp 0.15.73`。

**未能自动验证的**：OBS / 直播姬真机的捕获效果（本机无直播软件、不启动第二个产品实例）；捕获模式下快速对话的
键盘输入（主窗激活 + 子控件焦点）只能在真机上确认。

**已知限制**：捕获模式下点桌宠会抢前台焦点；快速对话卡片 360px 宽，桌宠缩得很小、主窗更窄时右侧会被主窗裁掉
（旧版同）；探头姿态会把余量收回，正在头顶的快速对话要等下一次落位；余量在位时主窗整窗（含透明头顶）受屏幕上沿
钳制（`clampDragTarget` 按窗口矩形算），桌宠暂时拖不到贴顶位置——按代码推断，未单写用例。

**未打包、未发 Release**。
---

## 十一、第二轮追加 · M4-T86（4.4.174）· 菜单项图标 + 编辑器自定义图标

> **基线**：`f54ab2f0`（M4-T85，4.4.173）　**分支**：`main`　**日期**：2026-12-26
> **范围**：审计 A3 项——新模块 2、实现 5（布局域 / 右键菜单 / 托盘 / 菜单 QSS / 编辑器）、自检 1、测试 1、版本 2、文档 6

### 11.1 核心特性

**解决什么**：旧版右键菜单每一行都有单色描边的小图标，布局里每个节点还能单独换图标；
C++ 版此前只有「播放动画」的叶子有缩略图，动作行、子菜单标题全是纯文字，布局里的 `icon`
字段读进来就丢，编辑器也没有换图标的入口。

**用户看到的变化**：右键菜单的「AI 对话」「退出」「拖动物理」等按旧版默认图标显示；开关项
（语音报时、节日提醒、拖动物理…）的勾选状态变成右侧的蓝底白勾——图标占左侧槽位。设置 →
菜单 → 菜单编排里选中一项后点「图标…」：换内置图标（20 选 1）、选一张本地图片（≤5 MB，
完整显示 / 裁切填满）、或恢复默认名称与图标；左侧树和右侧预览立刻跟着变。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 动作默认图标 | 按旧版建造器那张表；没画图标的三项（彩蛋入口 / Agent 联动 / 主动识屏）保持没有 |
| 2 | 节点图标覆写 | `none` / 内置图标名 / 本地图片（`contain` / `cover`）；图片失效回落默认 |
| 3 | 右侧勾选圈 | 原生勾选框压成 1px，蓝底白勾画在每行右侧；右键菜单全树 + 托盘菜单 |
| 4 | 编辑器换图标 | 「图标…」弹出菜单四项；树与预览同步上图标；按节点 id 直接改的接口 |

**红线 / 不变量**：没写 `icon` 的节点序列化后不长出这个键（默认布局 JSON 逐字不变）；
图标覆写不同 = 布局不同（`nodesEqual`）；回默认后与内置布局等价 → 不写覆写；分割线不能
设图标；不合规的本地图片不改动布局。

### 11.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/MenuIcons.h/.cpp` | +340（新） | 25 枚内置矢量图标 + 兜底圆圈；本地图片校验 / 出图；`resolveIcon` |
| `cpp/src/core/MenuLayout.h/.cpp` | +201 / −35 | `IconOverride`、`Node::hasIcon/icon`、JSON 清洗、`nodesEqual` 比图标、默认图标表、候选表 |
| `cpp/src/ui/MenuCheckLayer.h/.cpp` | +99（新） | 右侧勾选圈图层；`install` / `installRecursive` |
| `cpp/src/ui/MenuLayoutEditor.h/.cpp` | +279 / −4 | 「图标…」弹出菜单与六项接口；树 / 预览上图标；局部变量 `data` 改名（C4458） |
| `cpp/src/ui/PetWindow.cpp` | +20 / −4 | 构建菜单时给动作与子菜单标题上图标；exec 前装勾选圈 |
| `cpp/src/app/AppController.cpp` | +3 / −0 | 托盘菜单装勾选圈（QSS 压掉原生勾选框后它也需要） |
| `cpp/src/ui/UiTheme.cpp` | +6 / −3 | 角色主题 QSS 补 `icon-size: 18px` 与 indicator 压制 |
| `cpp/src/main.cpp` | +38 / −0 | `--self-test` 增 2 条（图标画得出 + 校验文案 / 图标覆写往返） |
| `cpp/tests/test_core.cpp` | +627 / −1 | 新增四条用例；版本断言 `0.15.74` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +5 / −1、+1 / −1 | 新源文件入构建；`0.15.73 → 0.15.74`、`4.4.173 → 4.4.174` |
| `AGENTS.md` | +2 / −2 | 版本快照 `v4.4.174`、C++ 重构行补 `M4-T86` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T86 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异 / 口径更正

- **「切换角色用桌宠头像」写错了**：旧版 `build_character_menu` 用的是通用「角色」线稿；
  `icons.py` 里的 `pet_avatar_menu_icon` 没有任何调用方（死代码），桌宠头像只用在「播放动画」
  叶子的缩略图上（C++ M4-T29 / M4-T34 已有）。本次按旧版实际行为实现，审计条目的描述作废。
- **两张默认表**：旧版建造器各自写死一枚图标，`ACTION_ICONS` 另有一张且三处不一致
  （`quit` 建造器画叉、注册表写 `quit` 落到兜底圆圈；`agent_link` / `proactive_screen` 建造器
  不画、注册表画）。用户平时看到的是建造器那张，C++ 只留它，「回默认图标」也回到它。
- **`"default"`**：旧版把这个字符串当图标名 → 未知名 → 兜底圆圈；C++ 按字面回默认图标。
- **未移植**：候选表里的「余额」（功能已删）；`icons.py` 其余设置窗 / 聊天窗图标（不在范围）。

### 11.3 实现要点

- **图标一次出图、挂在 QAction 上**：`showContextMenu` 里 `buildAction` 返回后统一
  `setIcon`，子菜单标题在 `fill` 里给 `menuAction()` 上；彩蛋入口是 `QWidgetAction`、自带
  头像，跳过。本地图片每次现读现解码，失败回落默认图标（旧版 `MenuActionRegistry.icon` 口径）。
- **勾选圈为什么要跟着来**：图标和原生勾选框抢的是同一列。旧版的办法是 QSS 把 indicator 压成
  1px、另画一层 `ModernCheckLayer` 在右侧。C++ 照搬：图层是菜单的子控件、对鼠标透明，
  `aboutToShow` 后下一帧按菜单几何显示，`aboutToHide` 收起；开关项的 `toggled` 触发重画。
  这顺带补上一个既有缺口——浅 / 深 / 跟随系统三支早已压掉原生勾选框，却没有任何东西画勾。
- **勾选圈要装到托盘菜单**：托盘菜单用的是同一份 QSS。只改 QSS 不装图层 = 托盘里的
  当前角色 / 鼠标穿透 / 开机自启全部看不到勾选状态，所以 `AppController` 也调一次
  `installRecursive`。
- **编辑器接口分成两层**：弹出的对话框（`QInputDialog` / `QFileDialog`）只负责收集输入，
  校验与写入在 `setSelectedFileIcon` 等不弹窗的方法里；校验失败返回 false 且不改动布局，
  错误文案由调用方取 `customIconFileError` 再弹。自动化因此可以覆盖到底。
- **像素比**：矢量图标按 `menu.devicePixelRatioF()` 出图并设 `setDevicePixelRatio`；
  `QIcon::pixmap(size)` 不带像素比时按屏幕像素比取图（测试里显式传 2.0 才拿得到 2 倍图元）。

### 11.4 性能分析

**方法**：没有微基准框架；用同一 Qt 光栅引擎在 PySide6 里按同参数量了绘制耗时作为**上界**
（C++ 不会比它慢），结论以量级为准。

| 指标 | 实测 / 归属 |
|---|---|
| 一整张菜单的矢量图标（33 枚） | ≈0.24 ms（PySide6 上界） | 每次右键打开菜单，同步 |
| 一枚本地图片图标（1000×1000 PNG） | ≈6 ms（读 + 解码 + 缩放） | 仅配了本地图片的项，不缓存 |
| 稳态开销 | 零：无计时器 / 线程；勾选圈图层随菜单存在，菜单隐藏时不画 | — |

逐条回答：

- **稳态开销**：零。图标只在 `showContextMenu` 构建菜单时画。
- **新增路径成本与触发频率**：每次右键 ≈30 枚 18px 矢量图标（亚毫秒级）+ 每枚本地图片
  图标数毫秒。用户动作触发，不在任何循环里。
- **系统调用 / 网络 / 磁盘 / 线程**：矢量图标无；本地图片图标每次打开菜单读一次文件。无网络、无线程。
- **内存**：每枚图标一张 18×18（高 DPI 按像素比平方）ARGB 位图，挂在 QAction 上，随菜单销毁。

### 11.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 126 passed, 0 failed, 1 skipped, 0 blacklisted, 25464ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1796ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 883ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4942ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1992ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 7196ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 154ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 9ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 165ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 161ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 6ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 110ms
```

十二套合计 273 passed / 0 failed / 4 skipped，进程退出码全部为 0。到绿之前：

- **实现缺陷（测试抓到）**：`memory_trim` 的默认图标「清除」漏画——默认表里有这个名字、
  `drawGlyph` 里没有对应分支，`hasGlyph` 断言直接失败；补上垃圾桶图形。
- **勾选圈反证**：右键菜单那条像素断言是一次通过的，所以临时注掉 `installRecursive` 重跑——
  「勾选的开关行右侧应出现蓝底白勾」变红（exit 1），还原后变绿。断言确实咬得住。
- **测试自身的错（三处）**：把规整前的值拿去比「写出去不变」；抗锯齿边缘的 8 位预乘量化偏差
  （实测 ±6，三个通道相等）被阈值 4 误判，改成「实心处贴色、边缘三通道相等 + ±12」；
  `QIcon::pixmap(size)` 不带像素比时按屏幕像素比取图（offscreen = 1），显式传 2.0。
- **编译期**：`MenuLayoutEditor.cpp` 局部变量 `data` 遮住 `QWidget::data`（C4458，两处，
  其中一处是旧代码）→ 改名 `itemData`。构建零警告。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：114 条
PASS / 0 FAIL，新增「菜单图标：内置矢量图标画得出、本地图片不合规会报原因」「菜单布局：
图标覆写写入再读回保持不变」。版本 `whale-pet-cpp 0.15.74`。

**未能自动验证的**：高像素比屏幕上的观感（测试在 offscreen 像素比 1 下跑，自检只验「画得出」）；
编辑器「选择内置图标…」「选择图片文件…」两个模态对话框本身的交互（自动化止于底层接口）；
托盘菜单的勾选圈（代码路径与右键菜单同一个 `install`，但测试只打开了右键菜单）。

**已知限制**：本地图片图标每次打开菜单重新解码、不缓存（旧版同），配多了耗时线性叠加；
「播放动画」叶子的缩略图沿用 M4-T34 的绑定器（≤20px、不随像素比出图），本次未动；
勾选圈在菜单显示后的下一帧才出现（旧版同）。

**未打包、未发 Release**。
---

## 十二、第二轮追加 · M4-T87（4.4.175）· 设置页「已修改」标记 / 默认值小字 / 单项「改回默认」

> **基线**：`056191d0`（M4-T86，4.4.174）　**分支**：`main`　**日期**：2026-12-26
> **范围**：审计 A4 项——新模块 1、实现 1（设置窗）、自检 1、测试 1、版本 2、文档 6

### 12.1 核心特性

**解决什么**：旧版设置页里，每一项只要和出厂默认不一样，行里就会亮「· 已修改」、在说明
末尾写一行「默认：X」，旁边给一枚「改回默认」。C++ 版此前完全没有这一套——改过的设置项和
没改过的看上去一模一样，想恢复某一项只能整个「恢复默认」。

**用户看到的变化**：打开设置，凡是和出厂值不同的项，下面多出一行小字「· 已修改 · 默认：X」
和一枚「改回默认」；点它，这一项立刻回到默认值（其余项不动），标记随之收起；再手动改又会出现。
恢复后点「保存」才写回配置，直接关窗不保存。

> **范围说明**：本报告记录的十二套测试结果出自标记行落地后的最终源码；其间为量性能临时加过
> 一条基准用例（`zzDefaultMarksBench`），量完即删，未入库——最终构建已回到不含它的状态。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 已修改标记 | 控件当前值 ≠ 出厂默认 → 该行下面亮「· 已修改」 |
| 2 | 默认值小字 | 同一行写「默认：开 / 关」「默认：XX %」「默认：跟随角色主题」「默认：（空）」 |
| 3 | 单项改回默认 | 只把控件设回默认值；控件被禁用时按钮不亮 |
| 4 | 登记表 | 116 个控件 ↔ 出厂默认值；默认值只取 `Config::defaults()`，表里不写死 |

**红线 / 不变量**：默认值只有一个来源（`Config::defaults()`），不出现第二份会漂移的默认值表；
只认四类控件（开关 / 下拉 / 整数框 / 单行文本），其余整行不参与、不报错；单项重置不碰
`Config`、不新增写回路径；出厂默认配置打开设置窗必须零标记。

### 12.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/ui/SettingsDefaultMarks.h/.cpp` | +129（新） | 控件侧四个适配器：取值 / 比较 / 默认值文案 / 写回 |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +328 / −2 | 登记表 + `installDefaultMarks` / `refreshDefaultMarks` / `defaultMarkRow`；搜索索引跳过标记行 |
| `cpp/src/main.cpp` | +23 / −0 | `--self-test` 增 1 条（开关 / 下拉的取值、比较、文案、写回） |
| `cpp/tests/test_core.cpp` | +201 / −1 | 新增 `settingsDefaultMarks`；版本断言 `0.15.75` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +3 / −1、+1 / −1 | 新源文件入构建；`0.15.74 → 0.15.75`、`4.4.174 → 4.4.175` |
| `AGENTS.md` | +2 / −2 | 版本快照 `v4.4.175`、C++ 重构行补 `M4-T87` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T87 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- **默认值小字的位置**：旧版追加在行说明（hint）末尾；C++ 的行说明是独立的表单行、不与控件
  一一对应，所以放进标记行本身。
- **重置后的落盘**：旧版即时生效型开关（点击音效等）重置后立刻写盘；C++ 设置窗没有逐项即时
  写盘的开关，统一在点「保存」时写回——重置因此也只改控件值。
- **登记范围**：按 C++ 现有控件。没有可比默认值的不登记：凭据（DSH 口令）、UI 记忆（专属文案
  对象）、功能模块激活（状态在激活门里）、由别的字段派生的下拉项（点击音效音源 / 对话背景 /
  角色下拉）。

### 12.3 实现要点

- **为什么是一张表而不是改 148 处 `addRow`**：C++ 设置窗的行是构造时临时拼的，没有旧版
  `SettingRow` 那样的统一行对象。所以把「哪个控件对应哪个出厂值」收成一张登记表，在构造末尾
  （搜索索引建立之前）一次性走一遍：找到控件所在的 `QFormLayout` 与它的锚点行（控件自己，或
  装着它的复合行），在锚点行后面插一行标记；下一行若是整行的灰说明，就排到说明后面。
- **默认值的换算与构造期逐字相同**：下拉的默认值不在选项里时构造期会落到兜底下标
  （`comboData`），整数框有钳制（`qBound`）、文件识别间隔是 double 取整、快捷键过
  `hotkey::normalize`、音色过 `EdgeTts::normalizeVoice`——登记表全部复用这些表达式，
  只是把 `current` 换成 `Config::defaults()`。哪一处换算不一致，「出厂配置零标记」的用例
  当场就红。
- **标记行常驻、默认隐藏**：`QFormLayout` 不给隐藏的行留高度（用例里单独验了这一条），所以
  默认态的表单与改动前逐像素同高；标记亮起时那一行变高，和旧版「说明多一行」一致。
- **为什么整体刷新**：有的控件会连带改兄弟行的可用态（节日提醒「按次数 / 自定义时间点」
  切换时，次数框与时间点输入框互相启用 / 禁用），「改回默认」按钮亮不亮取决于控件此刻是否
  可用——所以任一受支持控件改动都刷新全部 116 行（实测一次全量刷新 ≈0.01 ms）。
- **搜索索引跳过标记行**：索引把每张卡片的 `settingHint` 文本并进可搜索文本；标记行的小字
  随控件值变、不是设置项，两个循环都按属性 `defaultMarkRow` 与 objectName 跳过。

### 12.4 性能分析

**方法**：临时用例（已删除，不入库）在 offscreen 下构造 20 次设置窗取平均、对同一窗全量刷新
500 次取平均；真实桌面下数值会不同，以量级为准。

| 指标 | 实测 | 归属 |
|---|---|---|
| 构造一次设置窗（含 116 行标记） | ≈106 ms | 打开设置时一次 |
| 全量刷新 116 行标记 | ≈0.010 ms | 任一受支持控件改动时 |
| 稳态开销 | 零：无计时器 / 线程；标记行隐藏时不参与布局 | — |

逐条回答：

- **稳态开销**：零。
- **新增路径成本与触发频率**：构造时多建 116 个容器行（各 3 个子控件）；用户每改一项刷新
  一次，亚毫秒级。
- **系统调用 / 网络 / 磁盘 / 线程**：无。
- **内存**：116 行标记各 4 个控件，随设置窗销毁。

### 12.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 127 passed, 0 failed, 1 skipped, 0 blacklisted, 29321ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1814ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 938ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 5004ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 2054ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 9346ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 231ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 16ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 220ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 172ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 7ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 98ms
```

十二套合计 274 passed / 0 failed / 4 skipped，进程退出码全部为 0。到绿之前：

- **语义修正（用例抓到）**：`QVariant::operator==` 会把 `"0.5"` 和 `0.5` 判等，原实现先走
  `current == default` 再走数值分支，等于字符串能和数字互认；改成「同为数字才按数值比，
  否则同类型再比」。
- **编译期**：文件识别间隔是 double、整数框按构造期同一表达式取整；迭代器的键是 const 指针。
- **反证**：`settingsDefaultMarks` 一次通过，所以临时把登记表里「禁止自动走动」的默认值取反
  重跑——出厂配置下多亮 1 行（`visibleMarkCount` 实际 1、期望 0），用例变红；还原后变绿。
  登记表确实是这张用例在看守。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：115 条
PASS / 0 FAIL，新增「设置页标记：开关 / 下拉的取值、比较、默认值文案与写回」。
版本 `whale-pet-cpp 0.15.75`。

**未能自动验证的**：标记行在真机上的观感（间距、「改回默认」按钮大小、是否把窄窗口挤出
滚动条）；下拉类重置后的联动（如菜单主题切回「跟随角色主题」）在真机上的呈现。

**已知限制**：复合行里的多个控件（「点击音效 + 音量」「报时节奏 + 开关」）各有一行标记，都改过
时那一行下面会有两行；控件可用态只在受支持控件改动或外部调用 `refreshDefaultMarks()` 时重算。

**未打包、未发 Release**。
---
## 十三、第二轮追加 · M4-T88（4.4.176）· 组描述 + 经典对话窗独立背景键

> **基线**：`9aaddd55`（M4-T87，4.4.175）　**分支**：`main`　**日期**：2026-12-26
> **范围**：审计 B6 项——新模块 1、实现 5（配置 / 导入 / 对话背景 / 设置窗 / 控制器）、素材面板 1、自检 1、测试 1、版本 2、文档 6

### 13.1 核心特性

**解决什么**：旧版设置页每个分区的标题下面有一句「这里是什么」的人话（`settings_page_guide.py`），
C++ 的卡片只有标题，头一回打开只能靠行标题猜。另一个是旧版两种对话窗口各存一套背景
（小手机窗 `chat_background*`、宽屏窗 `modern_chat_background*`），设置页的背景控件跟着所选
窗口走；C++ 只有一套键，还写成了「modern 为空就借用经典键」——经典窗根本没有自己的背景。

**用户看到的变化**：每张设置卡片的标题下多一行灰色小字说明这个卡片是干什么的；角色包页的
两块、截图翻译的每家供应商小卡也各有一句。搜说明里的词（比如「缩回去」）能直接跳到对应卡片。
在「对话窗外观」里切换「对话窗口」，下面的背景图 / 不透明度 / 填充方式会换成那种窗口自己
的一套，各改各的、互不影响；「裁切取景」的行标题会写明当前调的是哪种窗口，裁切框的形状
也跟着那种窗口走（经典窗是竖长的）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 组描述 | 33 个分区标题各一句人话；「供应商 N · XX」这类动态标题走前缀兜底 |
| 2 | 说明进搜索索引 | 搜说明里的词能落到那张卡片；说明行自身不算可搜索控件 |
| 3 | 经典窗独立背景键 | `chat_background*` 三键归经典窗，与 `modern_chat_background*` 互不回退 |
| 4 | 背景控件跟随窗口风格 | 切风格先收回再载入；保存两套各写各的键 |
| 5 | 裁切选区形状跟随窗口风格 | 经典窗 430×780、现代窗 1:1（旧版 `CHAT_UI_VIEW_ASPECT` 口径） |

**红线 / 不变量**：组描述只有一个来源（`settingsguide` 静态表），文案不在别处复制；带标题却
没登记说明的分区会让用例变红；配置键集合与旧版一致（经典三键同名同义），`knownKeys()` =
`toJson()` 写出的键全集这条不变量不变；取景 `chat_bg_crops` 仍按背景值两套共用。

### 13.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/ui/SettingsSectionGuide.h/.cpp` | +157（新） | 标题 → 说明查表（33 条 + 「供应商 」前缀）、`makeDescriptionLabel` |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +123 / −29 | `makeCard` 挂说明；背景两套状态 + `captureChatBg` / `loadChatBg` / `onChatUiStyleChanged`；裁切行标题与编辑器纵横比；供应商小卡说明；搜索索引收说明 |
| `cpp/src/ui/PacksPanel.cpp` | +6 / −0 | 「已安装的角色包」「可下载的角色包」两块标题下挂说明 |
| `cpp/src/ui/UiTheme.cpp` | +2 / −1 | `settingSectionDesc` 并入 `settingHint` 的小灰字规则 |
| `cpp/src/core/Config.h/.cpp` | +49 / −21 | `classicChatBackground*` 三字段、读写旧版三键、去回退、`chatWindowBackgroundFor` |
| `cpp/src/core/LegacyConfigImport.cpp` | +5 / −1 | 三个经典键补进已识别清单 |
| `cpp/src/core/ChatBackground.h/.cpp` | +10 / −0 | `viewAspectFor(uiStyle)` |
| `cpp/src/app/AppController.cpp` | +5 / −3 | 对话窗 / 快速气泡背景按窗口风格取生效的那套 |
| `cpp/src/main.cpp` | +25 / −0 | `--self-test` 增 1 条（查表 / 独立键往返 / 按风格取 / 纵横比） |
| `cpp/tests/test_core.cpp` | +267 / −6 | 新增 `settingsSectionGuide`；`chatBackgroundSettingsAndConfig` 改口径并扩写；版本断言 `0.15.76` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +3 / −1、+1 / −1 | 新源文件入构建；`0.15.75 → 0.15.76`、`4.4.175 → 4.4.176` |
| `AGENTS.md` | +2 / −2 | 版本快照 `v4.4.176`、C++ 重构行补 `M4-T88` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T88 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- **「消息卡片不透明度」行**：旧版只在现代风格下显示（经典窗不生效）；C++ 两种窗口共用同一条
  气泡管线、都生效，所以两种风格都显示，仍只有一个键 `modern_chat_card_opacity`。
- **保存的粒度**：旧版按风格脏标记只回写动过的风格（防另一个设置窗口并发改磁盘）；C++ 设置窗
  在保存时整体写回一份快照、没有并发写盘方，两套都从状态写回，没动过的那套 = 打开时读到的值。
- **快速气泡**：旧版快速气泡不带背景；C++ 自 M4-T32 起与对话窗共用同一套背景，本次保持——
  用的是当前所选窗口风格那套。
- **裁切纵横比的现代值**：旧版现代窗默认 960×700，C++ 现代窗默认 700×700，所以现代保持 1:1，
  只给经典窗补 430×780。
- **折叠组**：旧版高级组折叠时描述照常显示；C++ 没有折叠组，说明恒在标题下。

### 13.3 实现要点

- **为什么说明行挂在 `makeCard` 而不是每张卡自己写**：31 张卡片都经 `makeCard` 出来，在那里
  统一查表挂一行最省事也最不容易漏；角色包页两块（`PacksPanel` 自建卡框）和供应商小卡
  （按配置动态生成）不走 `makeCard`，所以把「建说明行」收成 `settingsguide::makeDescriptionLabel`，
  三处各调一次，没有登记的标题返回 nullptr、调用方不用判文案。
- **前缀兜底而不是逐条登记**：供应商小卡标题是「供应商 1 · 百度通用文本翻译」这类动态串，静态表
  按标题逐字对不上；用「供应商 」前缀兜一句通用的，加一家供应商不用回来补表。
- **切换风格「先收后放」**：控件只有一个，背后是两套状态。切风格时先把控件上的值收回「刚才
  那种窗口」（用的是记下来的当前风格，不是下拉已经变过去的新值），再把新选那种窗口的状态载入
  控件；载入期间四个控件全部静音，程序化赋值不会触发任何「改了背景」的副作用。保存时同样先
  收回当前这套，再两套各写各的键。
- **去回退 = 回到旧版口径**：M4-T32 当初写回退是为了「旧小手机用户导入后现代窗仍能沿用背景」，
  但旧版两种窗口本来就是各存一套；现在经典窗有了自己的键，回退只会让两套串掉。
- **搜索索引**：索引把每张卡片的标题与行说明并进可搜索文本；说明行同样并进去，但在「可搜索
  控件」那一轮按 objectName 跳过——命中落在卡片的控件上，而不是说明行自己。
- **「已修改」标记**（M4-T87）对背景三控件比较的是控件当前显示的那套；两套默认值相同
  （100 % / 填充裁剪 / 纯色），所以登记表不用改。

### 13.4 性能分析

| 指标 | 实测 / 估算 | 归属 |
|---|---|---|
| 组描述 | 构造设置窗时 33 次查表 + 33 个 QLabel，微秒级 | 打开设置时一次 |
| 背景两套状态 | 两个 3 字段结构体，切换风格 1 次收 + 1 次放 | 用户切风格时 |
| 稳态开销 | 零：无计时器 / 线程 / 磁盘 | — |

逐条回答：

- **稳态开销**：零。
- **新增路径成本与触发频率**：设置窗构造多 33 个标签（随设置窗销毁）；切风格、保存各一次
  状态拷贝。
- **系统调用 / 网络 / 磁盘 / 线程**：无。`applyChatAppearance` 与改动前一样只解析一次背景。
- **内存**：可忽略。

### 13.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 128 passed, 0 failed, 1 skipped, 0 blacklisted, 26657ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1839ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 869ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4912ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1998ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6698ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 136ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 8ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 103ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 116ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 70ms
```

十二套合计 275 passed / 0 failed / 4 skipped，进程退出码全部为 0。到绿之前：

- **测试先行**：先写用例后实现，首次构建在编译期就红（缺 `classicChatBackground` /
  `viewAspectFor` / `settingsguide::description`）。
- **首轮运行抓到的两处口径缺口**（都在测试里先暴露）：角色包页「已安装的角色包」
  「可下载的角色包」两块和截图翻译的供应商小卡也带分区标题，但不走 `makeCard`，用例按「每个
  分区标题下都要有说明」判红——旧版对这两处同样有组描述（供应商走前缀兜底），一并补上。
- **测试自身的错**：裁切选区的纵横比断言一开始按归一化宽高直接比，实际应按像素比
  （宽 × 图宽高比 ÷ 高），改对后变绿；一处测试数据把 75 % 写进了另一个 JSON。
- **编译期**：`QLatin1Char('（')` 截断（全角括号不是 Latin-1）→ 改 `QStringLiteral`。
- **反证**：组描述不进搜索索引 → 搜「缩回去」变「未找到匹配的设置」；切风格不回收控件值 →
  另一种窗口的改动丢失（期望 65、实际 100）；`chatWindowBackgroundFor` 去掉经典分支 →
  经典窗取不到自己的背景；三处都变红，还原后变绿。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：116 条
PASS / 0 FAIL，新增「组描述查表 / 经典对话窗独立背景键 / 裁切选区形状跟随窗口风格」。
版本 `whale-pet-cpp 0.15.76`。

**未能自动验证的**：组描述在真机上的观感（标题与说明的间距、窄窗口下的换行）；「裁切取景
（肥鱼牌小手机）」行标题与裁切编辑器里竖长选区的实际观感；经典窗背景在真机上的呈现。

**行为变化**：此前「只有经典键有值、modern 键为空、窗口风格选现代」的配置，现代窗会借用经典
背景；现在现代窗按自己的键显示（空 = 纯色）。这与旧版口径一致；本机旧版配置两套都是出厂值，
无实际影响。

**已知限制**：「已修改」标记对背景三控件比较的是控件当前显示的那种窗口的值，另一种窗口若
改过、要切过去才看得到标记。

**未打包、未发 Release**。
---
## 十四、第二轮追加 · M4-T89（4.4.177）· 对话窗关闭即销毁

> **基线**：`8b056f73`（M4-T88，4.4.176）　**分支**：`main`　**日期**：2026-12-26
> **范围**：审计 B5 项——新模块 1、实现 1（控制器）、自检 1、测试 1、版本 2、文档 6

### 14.1 核心特性

**解决什么**：旧版的聊天窗「关闭即销毁」——关掉就把窗口树还给系统，下次打开按需重建；当年
写这条是因为用户反馈「AI 对话窗口关闭后占用的内存不返还」。C++ 版此前是常驻单例：启动时
建好、关闭只隐藏，控件树 + 背景位图 + 会话气泡一直占到进程结束。

**用户看到的变化**：对话窗关掉（X / Esc 都一样）后，只要没有正在进行的回合，窗口下一轮
就销毁、内存归还；回合还在进行时先留着，等回合结束再销毁。下次从菜单 / 托盘 / 通知再打开
时重建，重建后自带一次历史与会话总览同步。快捷对话气泡不受影响（本来就不常驻成问题）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 按需建窗 | 启动不再建对话窗；第一次要用才建（旧版 `open_chat` 同款） |
| 2 | 空闲即销毁 | 收起后下一轮事件循环同步销毁 |
| 3 | 在飞回合挂起 | 窗上有回合在跑就等它结束再销毁（旧版「不许带着在飞 worker 一起死」） |
| 4 | 重开撤回 | 挂起期间又被要用，撤回销毁、复用同一扇窗 |
| 5 | 接线集中到建窗之后 | 顺带修掉 M4-T55 起四条接到空指针的死连接（置顶 / 跟随不落盘、麦克风与重试按钮没反应） |

**红线 / 不变量**：对话窗只是视图，单一真相仍在 DSH（红线 6：本地历史只读缓存，不回写）；
控制器的账（会话清单 / 钉选 / 在飞回合 / 历史缓存）不随窗走；销毁不在 `finished` 的调用栈
里发生；带窗口上下文的 lambda 捕的是窗本身，窗没了就不再被调。

### 14.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/ui/ReleaseOnCloseHost.h/.cpp` | +108（新） | 关窗即销毁的窗口宿主（`ensure` / `releaseIfIdle` / `releasePending`） |
| `cpp/src/app/AppController.h/.cpp` | +378 / −226 | `m_chat` 换 `QPointer`；`ensureChatWindow` / `wireChatWindow` / `applyChatWindowState` / `applyPetSessions` / `setChatBusy`；164 处引用逐个判空或按需建窗；总览回包与快捷对话流式接线改挂控制器 |
| `cpp/src/main.cpp` | +19 / −0 | `--self-test` 增 1 条（收起后空闲即销毁、要用时重建；不弹窗） |
| `cpp/tests/test_core.cpp` | +163 / −1 | 新增 `releaseOnCloseHost`；版本断言 `0.15.77` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +3 / −1、+1 / −1 | 新源文件入构建；`0.15.76 → 0.15.77`、`4.4.176 → 4.4.177` |
| `AGENTS.md` | +2 / −2 | 版本快照 `v4.4.177`、C++ 重构行补 `M4-T89` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T89 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- **挂起销毁的理由不同**：旧版 `ChatService` 住在窗里，带着在飞 worker 销毁会直接崩；C++
  的请求住在控制器，销毁窗本身是安全的——仍照旧版挂起，是为了重开时流式气泡 / 忙碌态还在。
- **没有打字机**：旧版关窗时「模型已完成、打字机还在排空」要先落库；C++ 回复落账在控制器
  的 `streamFinished`，与窗无关。
- **后台回合的本地标记**：旧版窗销毁后，文件解读 / 识屏的本地标记行（「【文件解读】…」、
  识屏同步标记）不会再有地方放；C++ 同口径——没窗就不建窗去摆它们，重开后看到的是 DSH
  的记录。此前 C++ 的常驻隐藏窗会把这些标记攒着。
- **快速对话气泡**：两版都是常驻单例，不动。

### 14.3 实现要点

- **为什么销毁要「延一轮同步 delete」**：`finished` 是在 `QDialog::done()` 里发的，发完之后
  `done()` 还要用 `this` 收尾，当场 delete 是释放后使用。常规答案是 `deleteLater()`，但如果
  同时把指针置空，从 `deleteLater` 到真正销毁之间会有一段「指针已空、对象还活、以它为上下文
  的连接还在」的缝——期间 DSH 的信号进 lambda 就踩空。所以宿主在下一轮事件循环里先判
  「关过且空闲」再同步 delete；指针在整个过程里始终有效，直到对象真正消失（控制器侧是
  `QPointer`，自动变空）。
- **为什么挂起的是「窗上的回合」而不是「有没有请求」**：识屏 / 快捷对话的请求不写对话窗，
  窗关了照跑、回包进来一律判空跳过视图；只有把正文写进窗的回合（发送 / 文件解读 / 语音 /
  截图）才把窗标忙，这期间关窗才挂起。回合结束走 `setChatBusy(false)`，顺带问一句「关过窗
  的现在能销毁了吗」。
- **「窗一定在」的隐性前提**：此前对话窗启动就在，所以不少代码用 `if (m_chat == nullptr)
  return;` 当摆设。按需建窗后这些判断变成真的会走到，逐个看过：从窗里发起的回合改为先
  `ensureChatWindow()`；后台回合判空跳过视图；流开始时记 `m_replySessionId` 不再以窗存在
  为前提；总览回包与快捷对话流式接线从「以窗为上下文」改挂控制器（否则窗没建 / 已销毁
  时这些回包整段丢掉，快捷气泡收不到字）。
- **重建后怎么恢复**：不把状态从旧窗搬进新窗，而是让新窗走冷启动首次打开的同一条路径——
  套上当前配置与控制器已有的账（钉选、上次总览），再同步一次历史与总览。所以
  `showChatWindow(false)` 对刚重建的窗也会同步一次。
- **死连接的来龙去脉**：M4-T55 把「置顶 / 跟随 / 麦克风 / 重试」四条 `connect` 加在
  `PetWindow::moved` 那一段旁边，位置在 `m_chat = new ChatWindow(...)` 之前；Qt 6.12 的
  `connect` 遇到空 sender 只打一行 `qt.core.qobject.connect` 告警并返回无效连接，不崩，
  所以一直没人发现。现在所有接线只存在于 `wireChatWindow()`，它只在 `ensureChatWindow()`
  建窗之后被调。

### 14.4 性能分析

**方法**：临时用例（已删除，不入库）在 offscreen 下预热 3 次、构造 / 销毁各 12 次取平均。

| 指标 | 实测 | 归属 |
|---|---|---|
| 构造一扇对话窗 | ≈1.5 ms | 每次打开（此前启动时一次） |
| 销毁一扇对话窗 | ≈0.26 ms | 每次关闭后的下一轮 |
| 稳态开销 | 零：无计时器 / 线程；关着的时候窗不存在 | — |

逐条回答：

- **稳态开销**：零；反而比之前少了一份常驻的控件树与背景位图。
- **新增路径成本与触发频率**：每次开窗多一次构造（毫秒级）+ 一次历史 / 总览同步（原本
  `openChat` 路径就有）。
- **系统调用 / 网络 / 磁盘 / 线程**：无新增；重建后的首次同步多一次历史与总览请求，只在
  「窗是刚重建的」时发生。
- **内存**：关窗后对话窗整棵树归还。

### 14.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 129 passed, 0 failed, 1 skipped, 0 blacklisted, 26603ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1884ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 925ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4941ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1993ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 7011ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 157ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 12ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 110ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 112ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 69ms
```

十二套合计 276 passed / 0 failed / 4 skipped，进程退出码全部为 0。到绿之前：

- **空 sender 的行为实测**：先写了一条临时用例确认 Qt 6.12 对 `connect(nullptr, …)` 是
  「告警 + 无效连接」而不是崩溃，据此判定旧接线是死的；用例量完即删。
- **测试自身的错两处**：(1) 对已经关过（隐藏）的窗再 `close()` 不会收口（`QDialog::closeEvent`
  对不可见的窗只 accept、不走 reject），用例补上「重新 show 再关」；(2) 新建的窗可能复用刚
  释放的地址，用「新指针 != 旧指针」判断是否重建会偶发失败，改成用计数。
- **反证**：销毁时不看在飞回合 → 「还在飞：留着」变红；复用时不撤回销毁 → 「重开撤回」变红；
  建窗后不接 `finished` → 「关过窗」变红；还原后变绿。
- **编译期**：一次漏加头文件（`ReleaseOnCloseHost` 只有前置声明）；测试里局部变量重名（C4456）。

**真机冒烟**（独立临时数据目录、`--data-dir` 指过去、只结束自己拉起的进程）：新构建拉起
7 秒不崩，日志 12 行、0 WARNING / 0 ERROR；对照 2026-12-25 的 `0.15.61` 冒烟日志，启动段
原有的四行 `QObject::connect(pet::ChatWindow, pet::AppController): invalid nullptr parameter`
不再出现。冒烟只走到启动，没有点开对话窗。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：117 条
PASS / 0 FAIL，新增「对话窗关闭即销毁：收起后空闲即销毁、要用时重建」（用 `reject()` 收口，
自检不弹窗）。版本 `whale-pet-cpp 0.15.77`。

**未能自动验证的**：控制器这套接线与销毁路径（`ensureChatWindow` → `wireChatWindow` →
`showChatWindow` → 关窗销毁）需要真人点一次——开对话窗、发一条、Esc 关掉、再点开；切一次
「置顶」，重启后还在；点一次麦克风 / 重试按钮有反应。这部分只做过逐行复核，没有实跑。

**行为变化**：(1) 启动不再预建对话窗，第一次打开多一次构造（≈1.5 ms）与一次历史 / 总览同步
（原本 `openChat` 路径就有）。(2) 没开对话窗时，文件解读 / 识屏不再往视图里补本地标记行，
重开后看到的是 DSH 的记录。(3) 置顶 / 跟随现在会落盘、麦克风与重试按钮恢复工作。

**已知限制**：重开回到配置入口会话，不记得关窗前看的是哪条（旧版同理）；输入框草稿随窗
销毁。

**未打包、未发 Release**。
---
## 十五、第二轮追加 · M4-T90（4.4.178）· 桥接安装坏依赖自动修正

> **基线**：`9d73b2f5`（M4-T89，4.4.177）　**分支**：`main`　**日期**：2026-12-26
> **范围**：审计 B4 项（本轮最后一项）——实现 1（`core/DshBridge`）、自检 1、测试 1、版本 2、文档 6

### 15.1 核心特性

**解决什么**：dsh profile 的 `package.json` 里可能带着指向本地磁盘的依赖（`link:` / `file:` /
裸路径），路径里嵌着会变的东西——打包构建目录名、文件名里的版本号。目录改名或版本升级后，
那条 spec 指向不存在的路径，`pnpm add` 就一直失败；旧版现场是「package.json 指着不存在的
0.12.80，磁盘上是 0.13.6」。C++ 这边的报错只说「pnpm add 失败」加一段 pnpm 输出尾巴，看不出
是哪条依赖在拦路，更不会自己修。

**用户看到的变化**：安装桥接失败时，报错末尾多一句「依赖路径缺失：某某 指向不存在的路径：
…（疑似应改为 …）」，一眼看得出是哪条。能找到替代路径的（同目录的新版本包、改名后的构建
目录下的同一相对位置），装不上时会自动改写掉、原 `package.json` 先备份成
`package.json.bak-<时间戳>`，然后重试一次；装成功后结果里写明改了什么。启动时刷新陈旧
link 走同一条路，不会再每次都在同一处静默失败。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 体检 | 指向不存在路径的本地依赖逐条列出，能找到替代的带上「疑似应改为」 |
| 2 | 报错拼提示 | 失败信息末尾带体检结果（最多 2 条，其余并成「另有 N 条」） |
| 3 | 自动修正 + 重试 | 只改找得到替代路径的；改前备份、只留 5 份；改完重试一次 |
| 4 | 刷新 link 同款 | 启动时刷新陈旧 link 也先修正再重试 |

**红线 / 不变量**：只在安装 / 刷新的恢复动作里改用户的 `package.json`（旧版注释：用户此刻
的意图就是「装上」）；找不到替代路径的一律不动（宁可不修，不可乱改）；备份不了就不改、
写不回去返回空表原文件保留；lockfile 不碰；远端 / 版本型规格永不当成路径。

### 15.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/DshBridge.h/.cpp` | +298 / −17 | 体检 / 提示 / 修正 / 重试四个入口 + 替代路径探测；`pathSpecTarget` 换成旧版口径；安装与刷新两条路径接上 |
| `cpp/src/main.cpp` | +44 / −0 | `--self-test` 增 1 条（体检提示 + 备份后修正，不跑 pnpm） |
| `cpp/tests/test_core.cpp` | +226 / −1 | 新增 `dshBridgeRepairDependencySpecs`；版本断言 `0.15.78` |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +1 / −1、+1 / −1 | `0.15.77 → 0.15.78`、`4.4.177 → 4.4.178` |
| `AGENTS.md` | +2 / −2 | 版本快照 `v4.4.178`、C++ 重构行补 `M4-T90` |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T90 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- **写回格式**：C++ 用既有的原子写（`QSaveFile`、4 空格缩进），旧版是 2 空格的
  `json.dumps`——与 C++ 其它写 manifest 的地方一致。
- **盘符前多斜杠**：`file:///C:/x`、`/C:/x` 这类写法 C++ 先剥掉多余斜杠再解析；旧版这条
  按代码推断会解析到盘符下的错误路径（pathlib 把它当成无盘符的根相对路径）。
- **输出顺序**：C++ 的依赖按名字排序（QJsonObject 键序），旧版按 JSON 里的书写顺序。
- **备份时间戳**：两版都是秒级，同一秒内两次修正写进同一份备份。

### 15.3 实现要点

- **为什么修正只敢动「找得到替代路径」的**：用户的 `package.json` 可能有任何形状的坏
  spec，自动乱改比不改更糟。所以体检是全量的（看得见问题在哪），修正是保守的（只有探测
  到唯一候选才改写）；探测给不出候选的，原样留在报错里让人自己处理。
- **替代路径的两类场景**：(1) 文件名里带版本号——在同一个目录里找「前缀 + 版本 + 后缀」
  对得上的兄弟，按数字段挑最新的（字符串排序会把 0.9.9 排到 0.13.6 后面，所以单独写了
  版本键）；(2) 上层目录改名——失效路径往上最多 5 层，每层祖先的各个子目录里拼同一段相对
  尾巴，存在就算候选，取 mtime 最新的。祖先路径用 `QFileInfo::absolutePath` 纯词法往上数：
  失效路径的中间几层本来就可能已经不在了，用 `cdUp()` 会在第一层不存在的地方就断掉。
- **读句柄先关再写回**：Windows 上原 `package.json` 还开着读句柄时，`QSaveFile` 的原子替换
  会失败——备份用的 `QFile` 放在独立作用域里，读完就关。旧版 `read_text()` 天然是这样。
- **有界扫描**：目录列举封顶 200 项、往上最多 5 层——这套探测跑在「安装失败的报错文案」
  路径上，不能被一个超大目录卡住。
- **`staleLinks` 的解析换掉**：`pathSpecTarget` 原来是一份简化解析——`link:` 之外，以 `.` /
  `/` / `\` 开头或带 `:/` 的规格都当路径（`file:` 前缀不认，远端 URL 反被当成路径），
  `staleLinks` 会把远端 URL 型的桥接依赖算成一个不存在的路径、误判成陈旧 link。换成旧版
  口径后远端规格直接跳过（「版本型 spec 视为用户有意为之，不动」那条注释这才名副其实）。

### 15.4 性能分析

| 指标 | 估算 | 归属 |
|---|---|---|
| 一次体检 | 每条坏依赖最多 5 层 × 200 项目录列举（`entryInfoList`） | 只在 pnpm 失败后 / 报错拼提示时 |
| 一次修正 | 一次备份写 + 一次原子写 | 只在失败且找得到替代路径时 |
| 稳态开销 | 零：安装 / 刷新成功时与改动前完全一样，无计时器 / 线程 | — |

逐条回答：

- **稳态开销**：零。
- **新增路径成本与触发频率**：只在「安装失败」这条本来就罕见的路径上多一次体检；pnpm
  成功时与改动前完全一样。
- **系统调用 / 网络 / 磁盘 / 线程**：失败路径上多若干次目录列举与至多两次文件写；无网络、
  无线程。重试多跑一次 pnpm（旧版同款）。
- **内存**：可忽略。

### 15.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 130 passed, 0 failed, 1 skipped, 0 blacklisted, 26511ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1879ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 906ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4971ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 2038ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6864ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 154ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 12ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 104ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 114ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 69ms
```

十二套合计 277 passed / 0 failed / 4 skipped，进程退出码全部为 0。4 条跳过都是需要真实服务的
探针（未设 `PET_CPP_DSH_URL` / `PET_CPP_EDGE_LIVE` 时跳过）：`TestCore::dshRealServerProbe`、
`TestVoice::dshTtsRealServerProbe`、`TestM3b::dshTranscribeRealServerProbe`、
`TestM3b2::edgeTtsLiveProbe`。到绿之前：

- **测试自身的错**：3b 段一开始从「装成功后的 manifest」去造「只有修不了的坏依赖」那份，
  但上一段装的本来就是可修正的版本、根本没带那条——补上那条才成立。
- **实现上的两处**（都是用例先红）：(1) 祖先路径用 `QDir::cdUp()` 往上数，第一层目录不存在
  就断，改名场景找不到替代 → 改成 `QFileInfo::absolutePath` 纯词法；(2) 备份用的 `QFile`
  读句柄没关就写回，Windows 上原子替换失败（「依赖路径修正写入失败」）→ 读句柄收进独立
  作用域。
- **编译期**：`fromPercentEncoding` 在 `QByteArray` 上；测试里替身 pnpm 的局部对象少了
  `const` 以致不能 `insert`；`QTemporaryDir` 当 `QDir` 用。
- **反证**：版本挑选用字典序 → 选到 0.9.9 变红；修正时不备份 → 备份数量变红；失败后不
  重试 → 安装失败变红；还原后变绿。既有的 `dshBridgeInstallAndUninstall` 不受解析口径
  变化影响，照常绿。
- **stderr 上的解码器噪声**：`pet_cpp_tests` / `pet_cpp_voice_tests` 的 stderr 只有 FFmpeg 解码
  测试素材时的提示行（145 行 libvpx 版本、6 行 mp3 探测），与断言无关，不是失败信号；
  没有 Qt 告警。

**全文更正（skipped 笔误）**：本报告第四节起各处「十二套合计」写的 skipped 数是 3，而逐套
`Totals` 行相加一直是 4——M4-T78 起各套的跳过点没有变过（逐提交核对 `QSKIP` 调用点：
`test_core` 1、`test_voice` 1、`test_m3b` 1 条用例、`test_m3b2` 1，后三套源码自 M4-T78 起
未改）。passed / failed 数字不受影响。本次把报告里的 9 处与台账 R36 各段的 10 处一并改正。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：118 条
PASS / 0 FAIL，新增「桥接坏依赖路径：体检提示 + 备份后修正」（临时目录里造一个旧版本号
的 `file:` 依赖与两个新版本包，不跑 pnpm）。版本 `whale-pet-cpp 0.15.78`。

**未能自动验证的**：真实 pnpm 遇到坏 spec 的现场——用例用替身 pnpm 模拟「manifest 里只要
还有指向不存在路径的本地依赖就失败」，真 pnpm 的实际表现与报错文案未对过；修正说明在
设置页结果提示里的换行呈现。

**已知限制**：替代路径探测只认两类场景（同目录换版本、上层目录改名），其它形状的坏路径
只报不修；备份时间戳秒级，同一秒内两次修正共用一份备份。

**未打包、未发 Release**。
---
## 十六、第三轮追加 · M4-T91（4.4.179）· 设置保存前读盘 + 保存失败留在窗口

> **基线**：`ecce2c8e`（M4-T90，4.4.178）　**分支**：`main`　**日期**：2026-12-26
> **范围**：第三轮差距审计（用户口径「排查现在还差哪些旧版（不包含被删过的）的功能」）确认缺口 1/3
> **关联**：旧版 `pet/settings_close_flow.py`、`pet/modern_settings_dialog.py`（D90 保存语义）

### 16.1 核心特性

**解决什么**：设置窗打开期间，托盘 / 右键开关会直接写盘（鼠标穿透、全屏自动隐藏、切换角色…）。
C++ 设置窗点「保存」时拿打开时的旧快照整份覆盖，把这些外部改动回滚掉；保存失败时只弹一句
警告、窗口照关，改动直接丢。旧版 `_write_config` 保存前先从磁盘重读（未暴露字段取磁盘新值、
暴露字段以对话框为准），保存失败走 `settings_close_flow`：「继续编辑」（默认）或「放弃未保存的
改动并关闭」。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 保存前读盘 | 以磁盘配置为底再写入对话框暴露字段；读不到 / 坏 JSON 退回打开时快照 |
| 2 | 保存失败留在窗口 | 落盘失败回滚内存配置，弹「继续编辑 / 放弃未保存的改动并关闭」 |
| 3 | 明确放弃出口 | 放弃只关窗、不写盘、不应用、不发 `settingsApplied` |

**红线 / 不变量**：`settingsApplied` 仍在保存成功后发出（独立构造的设置窗测试照旧）；
口令框的值照旧由控件写回（`dshToken` 不进 JSON）。

### 16.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/ui/SettingsDialog.h` | +8 / −0 | `setSaveHandler`、`m_saveHandler`、`<functional>` |
| `cpp/src/ui/SettingsDialog.cpp` | +33 / −1 | accept() 保存前读盘 + 保存失败框（继续编辑 / 放弃并关闭） |
| `cpp/src/app/AppController.h` | +7 / −0 | `applySettingsFromDialog` / `applySettingsInternal` |
| `cpp/src/app/AppController.cpp` | +21 / −4 | 落盘失败分支（fromDialog：回滚 + 返回 false）；openSettings 注入保存回调 |
| `cpp/src/main.cpp` | +29 / −0 | 自检 +1（保存前读盘） |
| `cpp/tests/test_core.cpp` | +81 / −1 | 新增 `settingsSaveRereadsDiskAndKeepsDialogOnFailure`；版本断言 0.15.79 |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +1 / −1、+1 / −1 | 0.15.78 → 0.15.79、4.4.178 → 4.4.179 |
| `AGENTS.md` | +2 / −2 | 版本快照 v4.4.179、M4-T91 |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T91 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- 旧版保存失败框按类别给不同文案（写盘失败 / 布局无效 / 自启失败 / 档案过期）；C++ 这条出口只
  覆盖「写盘失败」——C++ 的布局校验与自启失败各有自己的提示，不走这条。
- 旧版保存前 `reload()` 后合并；C++ 直接以磁盘配置为底（`Config::fromJson`），效果同口径。

### 16.3 实现要点

- **为什么以磁盘配置为底而不是字段合并**：`Config` 有一百多个字段，手写「哪些字段是对话框
  暴露的」清单会漂移；以磁盘为底、再把 accept() 里已有的逐项赋值跑一遍，暴露字段自然覆盖、
  未暴露字段自然保留——语义与旧版 `_write_config` 相同，且不需要维护第二份字段表。
- **保存失败为什么回滚内存**：`applySettings` 先 `m_config.config() = next` 再 `save()`；
  对话框路径落盘失败若留着新配置，运行期与磁盘就分叉了。回滚到 `previous` 并返回 false，
  由设置窗让用户选继续编辑还是放弃。
- **失败框不阻塞测试**：用 `QTimer::singleShot(0)` 在模态框事件循环里点按钮（`activeModalWidget`）。

### 16.4 性能分析

| 指标 | 估算 | 归属 |
|---|---|---|
| 一次保存 | 多读一次 ≤ 数十 KB 的配置文件 + 一次 JSON 解析 | 只在点「保存」时 |
| 稳态开销 | 零 | — |

- **稳态开销**：零（无计时器 / 线程）。
- **新增路径成本与触发频率**：只在点「保存」时多一次本地文件读 + 解析。
- **内存**：可忽略。

### 16.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 131 passed, 0 failed, 1 skipped, 0 blacklisted, 27949ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1822ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 909ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4932ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1982ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6551ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 137ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 7ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 104ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 119ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 68ms
```

十二套合计 278 passed / 0 failed / 4 skipped（4 条跳过都是需要真实服务的探针），进程退出码全部为 0。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：119 条 PASS /
0 FAIL，新增「设置保存前读盘：未暴露字段取磁盘新值、暴露字段以对话框为准」。版本 `whale-pet-cpp 0.15.79`。

**未能自动验证的**：真实保存失败现场（磁盘写不进去）下弹框与「继续编辑 / 放弃并关闭」的桌面点击
链路——用例用替身保存回调（返回 false）覆盖了弹框分支；真机保存失败未构造。

**未打包、未发 Release**。
---
## 十七、第三轮追加 · M4-T92（4.4.180）· 对话窗发图回显缩略图 + 点击放大查看

> **基线**：`f0380d48`（M4-T91，4.4.179）　**分支**：`main`　**日期**：2026-12-26
> **范围**：第三轮差距审计确认缺口 2/3
> **关联**：旧版 `pet/chat/widgets.py`（`ChatImageThumb` / `ChatImageViewer`，4.4.69）

### 17.1 核心特性

**解决什么**：C++ 对话窗把发出去的图片只写成一行「内容（附 N 张图片）」文字，气泡里看不到图、
更点不开。旧版 4.4.69 起把发送的图片复制进会话、气泡里显示缩略图，点开是原尺寸可滚动的大图。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 缩略图回显 | 用户气泡正文下挂一行 96px 等比缩略图（手形光标、悬停「点击查看大图」） |
| 2 | 点击放大 | 非模态查看器，原尺寸可滚动，初始尺寸按屏幕 80% 封顶 |
| 3 | 两种关闭 | 点击图片任意处 / Esc；`WA_DeleteOnClose` 关闭即销毁 |
| 4 | 三个发图出口都接上 | 普通带图发送、语音带截图、纯截图发送 |

**红线 / 不变量**：转写行（`transcriptPlainText`）内容不变；`appendUserMessage` 旧签名默认空图，
既有调用方零改动。

### 17.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/ui/ChatWindow.h` | +13 / −4 | `appendUserMessage` 增图片参数；`makeBubbleRow` / `addBubble` 透传；`openImageViewer`；`<QImage>` |
| `cpp/src/ui/ChatWindow.cpp` | +79 / −6 | 缩略图行、放大查看器、`eventFilter` 两条分支 |
| `cpp/src/app/AppController.cpp` | +25 / −3 | `imagesFromAttachments` 助手；三个发图出口传图 |
| `cpp/src/main.cpp` | +37 / −0 | 自检 +1（缩略图 + 点击放大 + 关闭销毁） |
| `cpp/tests/test_core.cpp` | +60 / −1 | 新增 `chatUserImageEchoAndViewer`；版本断言 0.15.80 |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +1 / −1、+1 / −1 | 0.15.79 → 0.15.80、4.4.179 → 4.4.180 |
| `AGENTS.md` | +2 / −2 | 版本快照 v4.4.180、M4-T92 |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T92 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- 旧版把发送的图片复制到会话附件目录并随消息落盘（会话缓存带 `images` 路径，重开窗还在）；
  C++ 的历史消息来自 DSH（图片行只有 `[图片 名]` 占位），缩略图只在本条气泡里、窗关即随窗销毁
  （M4-T89 关闭即销毁口径）。DSH 投影架构下的取舍，未改会话缓存格式。
- 旧版查看器按图片原始像素建滚动区；C++ 相同，只是初始窗口尺寸按屏幕 80% 封顶。

### 17.3 实现要点

- **不在会话缓存里落图**：C++ 的历史来自 DSH 历史接口，本地再存一份会与 DSH 的 `[图片 名]`
  占位两套口径打架；缩略图数据挂在控件属性上（`QVariant::fromValue(QImage)`），随气泡生灭。
- **事件过滤而不是新 QObject 子类**：`ChatWindow::eventFilter` 已经装着输入框的粘贴处理；
  缩略图按 objectName 认、查看器按属性 `chatImageViewerClose` 认，避免为一个小控件加
  `Q_OBJECT` 类与 moc 文件。

### 17.4 性能分析

| 指标 | 估算 | 归属 |
|---|---|---|
| 发一张图 | 一次 `QImage::fromData` 解码 + 96px 缩放（已有附件字节） | 只在发图时 |
| 稳态开销 | 零 | — |

- **稳态开销**：零（无计时器 / 线程）。
- **新增路径成本与触发频率**：只在带图发送时多一次解码 + 缩放（图片本来就要上传，字节已在内存）。
- **内存**：每张缩略图按 96×96 计；原图随查看器关闭释放。

### 17.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 132 passed, 0 failed, 1 skipped, 0 blacklisted, 26113ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1950ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 874ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4915ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 1976ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6583ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 139ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 8ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 97ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 115ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 70ms
```

十二套合计 279 passed / 0 failed / 4 skipped（4 条跳过都是需要真实服务的探针），进程退出码全部为 0。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：120 条 PASS /
0 FAIL，新增「对话窗发图回显缩略图 + 点击放大查看（原尺寸、关闭即销毁）」。版本 `whale-pet-cpp 0.15.80`。

**未能自动验证的**：真机桌面上带图对话的缩略图观感（96px 大小是否合适）、大图滚动手感与窗口
初始尺寸；用例在 offscreen 下验的是控件与查看器行为。

**未打包、未发 Release**。
---
## 十八、第三轮追加 · M4-T93（4.4.181）· 旧版数据目录已装角色 / 角色包发现

> **基线**：`65a5c4f5`（M4-T92，4.4.180）　**分支**：`main`　**日期**：2026-12-26
> **范围**：第三轮差距审计确认缺口 3/3
> **关联**：旧版 `pet/catalog.py`（`external_character_dirs` / `character_dir_names` / `list_available_characters` / `resolve_character_video_dir`）

### 18.1 核心特性

**解决什么**：旧版 Python（打包变体 / 源码运行）把角色包装在
`%APPDATA%/whale-pet-standalone-<变体>/characters/` 或 `%APPDATA%/dsh-pet-standalone/characters/`；
C++ 数据目录是 `%APPDATA%/dsh-pet-cpp`，只认自己的 `characters/` 与内置素材库。升级到 C++ 后，
旧版装好的角色（如 xiaoke）与活动角色包（如 dafeiyu 2.0.0）在「切换角色」菜单 / 设置页角色
下拉里全部消失，配了旧版角色包的角色直接回退内置素材。旧版发现链 `external_character_dirs()`
覆盖：变体数据目录、共享目录、上游变体兜底（外加 exe 旁 / cwd 的 `characters/`）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 旧版角色根发现 | `charroots::legacyRoots(baseDir)`：`whale-pet-standalone-*/characters`（按名排序）→ `dsh-pet-standalone/characters` → `dsh-pet-standalone-webm-chat/characters`，只返回存在的目录（与 `legacy::candidatePaths` 同序） |
| 2 | 角色加载接入 | `CharacterLibrary::load(..., legacyRoots)`：搜索顺序 用户目录 → 旧版根 → 内置素材库；旧版根支持活动包指针 / 包根 `character.json` / 传统 `videos` 树与旧 id 目录名 `shenshen`；旧版根里的坏包 / 残缺素材不阻塞回退内置（旧版回退口径），用户目录与内置素材库仍失败关闭 |
| 3 | 角色列表统一发现 | `CharacterLibrary::discoverCharacterIds(assetsDir, userDataDir, legacyRoots)`：内置 → 用户目录 → 旧版根，只收有 webm/gif 或包索引的目录，旧 id 归一；右键「切换角色」（桌宠 / 托盘）与设置页角色下拉（旧版根角色带 `[旧版]` 标记）都用它 |
| 4 | 控制器接线 | `AppController::start()` 启动时发现一次 `m_legacyCharacterRoots` 并传 `PetWindow` / `SettingsDialog`；默认空 `legacyRoots` = 不扫旧版目录（测试 / 老调用方不受本机 APPDATA 影响） |

**红线 / 不变量**：旧版目录只读发现、不迁移不写回；C++ 自己的 `<dataDir>/characters` 优先级最高；
不传 `legacyRoots` 时行为与 M4-T92 完全一致。

### 18.2 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/CharacterRoots.h/.cpp` | 新增 +110 / −0 | `legacyRoots` / `characterDirNames` / `isUsableCharacterDir` |
| `cpp/src/core/CharacterLibrary.h/.cpp` | +124 / −40 | load 增 `legacyRoots` 与候选循环；`discoverCharacterIds`；`loadWebmTree` 抽出 |
| `cpp/src/ui/PetWindow.h/.cpp` | +16 / −18 | 构造增 `legacyRoots`；三处 `load` 传入；「切换角色」子菜单走 `discoverCharacterIds` |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +26 / −15 | 构造增 `legacyRoots`；`collectCharacters` 扩旧版根 + `[旧版]` 标记 + 可用性过滤；角色下拉 `characterCombo` objectName |
| `cpp/src/app/AppController.h/.cpp` | +16 / −14 | `m_legacyCharacterRoots` 启动发现；菜单走 `discoverCharacterIds`；传 `PetWindow` / `SettingsDialog` |
| `cpp/src/main.cpp` | +31 / −0 | 自检 +4（旧版角色根 / 加载 / discoverCharacterIds） |
| `cpp/tests/test_core.cpp` | +199 / −1 | 新增 `legacyCharacterRootsDiscovery`；版本断言 0.15.81 |
| `cpp/CMakeLists.txt` / `pet/__init__.py` | +3 / −1、+1 / −1 | CharacterRoots 进 core 源；0.15.80 → 0.15.81、4.4.180 → 4.4.181 |
| `AGENTS.md` | +2 / −2 | 版本快照 v4.4.181、M4-T93 |

### 文档

`AGENTS.md`、`cpp/README.md`、`docs/fork-deltas-archive.md`（R36 追加 M4-T93 段）、
`docs/fork-deltas.md`、本报告、`docs/INDEX.md`。

### 与旧版的差异

- 旧版 `external_character_dirs()` 还扫 exe 旁 / cwd 的 `characters/`：旧 Python 的 exe 目录与
  C++ 不同（扫 C++ 自己的 exe 旁不恢复旧数据）、cwd 对桌面应用不可靠，C++ 不扫这两处；
  数据目录三类根（变体目录 / 共享目录 / 上游变体兜底）全覆盖。
- 旧版 `list_available_characters` 内置在前、外部根在后；C++ 同序（assets → userData → 旧版根），
  设置页下拉沿用内置在前。
- 旧版角色包页「已安装」只扫自己变体的用户数据目录（`characters_root()`）；C++ `PacksPanel`
  同样只扫 `<dataDir>/characters`（旧版根里的包按 active.json 参与加载与角色列表，不列进「已安装」）。
- 旧版启动时收口旧版根里的未完成安装事务（`character_pack_pending_dirs`）；C++ 只在
  `<dataDir>/characters` 做 `recoverInstalls`（不写旧版目录）。

### 18.3 实现要点

- **为什么 `legacyRoots` 显式传参而不是 `load()` 内部读 APPDATA**：测试 / 自检默认不传即空，
  不受本机 `%APPDATA%` 里真实旧版角色影响（本机 `dsh-pet-standalone/characters` 就装着 dafeiyu
  活动包与 xiaoke）；生产接线只有 `AppController::start()` 一处，与配置导入
  `legacy::candidatePaths(legacy::roamingBaseDir())` 同构。
- **为什么旧版根失败回退、用户目录 / 内置失败关闭**：旧版 `resolve_character_video_dir` 外部
  加载失败会回退内置；用户目录与内置保持 C++ 原口径（坏包不静默回退，如实报错）。
- **每根 × 每个目录名逐个试**：`characterDirNames` 给出 `[dafeiyu, shenshen]`，同一根下
  `dafeiyu` 坏了还能试 `shenshen`（旧版 `character_pack_active` 逐个目录名找指针的口径）。

### 18.4 性能分析

| 指标 | 估算 | 归属 |
|---|---|---|
| 启动一次 | 3 类旧版数据目录的存在性检查 + 一次 `entryInfoList` | 启动一次（`AppController::start`） |
| 角色列表 / 菜单打开 | 每次扫 1–3 个角色根，仅目录列举 + 浅层探测 | 打开菜单 / 设置窗时 |

- **稳态开销**：零（无计时器 / 线程）。
- **新增路径成本与触发频率**：`discoverCharacterIds` 只在打开右键「切换角色」子菜单 / 设置窗
  角色下拉 / 包安装后刷新时调用；`load` 只在启动 / 切角色时多试几个不存在的根（`exists()` 失败即跳过）。
- **内存**：可忽略。

### 18.5 实机运行记录

**十二套测试**（`QT_QPA_PLATFORM=offscreen`，PowerShell 硬超时启动器，记录真实退出码）：

```
pet_cpp_tests            exit=0  Totals: 133 passed, 0 failed, 1 skipped, 0 blacklisted, 26052ms
pet_cpp_voice_tests      exit=0  Totals: 9 passed, 0 failed, 1 skipped, 0 blacklisted, 1829ms
pet_cpp_m3b_tests        exit=0  Totals: 12 passed, 0 failed, 1 skipped, 0 blacklisted, 856ms
pet_cpp_m3b2_tests       exit=0  Totals: 11 passed, 0 failed, 1 skipped, 0 blacklisted, 4906ms
pet_cpp_m3c1_tests       exit=0  Totals: 13 passed, 0 failed, 0 skipped, 0 blacklisted, 2032ms
pet_cpp_m3c2_tests       exit=0  Totals: 11 passed, 0 failed, 0 skipped, 0 blacklisted, 6555ms
pet_cpp_weather_tests    exit=0  Totals: 18 passed, 0 failed, 0 skipped, 0 blacklisted, 134ms
pet_cpp_todo_tests       exit=0  Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 7ms
pet_cpp_proactive_tests  exit=0  Totals: 15 passed, 0 failed, 0 skipped, 0 blacklisted, 98ms
pet_cpp_agent_link_tests exit=0  Totals: 27 passed, 0 failed, 0 skipped, 0 blacklisted, 113ms
pet_cpp_hdr_tests        exit=0  Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 5ms
pet_cpp_uninstall_tests  exit=0  Totals: 10 passed, 0 failed, 0 skipped, 0 blacklisted, 67ms
```

十二套合计 280 passed / 0 failed / 4 skipped（4 条跳过都是需要真实服务的探针），进程退出码全部为 0。

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台，退出码 0）：124 条 PASS /
0 FAIL，新增 4 条「旧版角色发现：…」。版本 `whale-pet-cpp 0.15.81`。

**本机现场**：`%APPDATA%/dsh-pet-standalone/characters/` 下有 `dafeiyu/2.0.0-base-640x360`
（带 `active.json`）与 `xiaoke/1.0.0-base-640x360`；`%APPDATA%/dsh-pet-standalone-webm-chat/characters/shenshen/2.0.0-base-640x360`
也在。用例按同一布局（包目录 + `character.json` + `active.json`）在临时目录里验证；**未启动
C++ 桌宠真机确认**（本机有运行中的桌宠进程，未重启 / 未动 `%APPDATA%`）。

**未能自动验证的**：真机上 C++ 桌宠从 `%APPDATA%` 旧版目录加载角色包后的画面 / 菜单观感；
旧版 `whale-pet-standalone-*` 变体目录本机不存在（用例用临时目录覆盖）。

**未打包、未发 Release**。
