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
| 十二套测试总耗时（258 passed / 0 failed / 3 skipped；初稿误写 248，M4-T82 更正） | ≈ 42 s（核心套件 23.6 s，新增两个用例占 ≈ 5 s：两次真实翻页 + 3.3 s 暂停等待） | 测试期，不进运行期 |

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
| 十二套测试总耗时（260 passed / 0 failed / 3 skipped；初稿误写 250，M4-T82 更正） | ≈ 43 s（核心套件 23.6 s；两个新用例 ≈ 1.5 s，主要是 200 次气泡上屏的性能留痕） | 测试期，不进运行期 |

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

**自检**（`./build/Release/whale-pet-cpp.exe --self-test`，真实桌面平台）：

```
[self-test] PASS events/ 进动作池（余额 6 段）、text_clips 六段不镜像
[self-test] OK        （107 PASS / 0 FAIL）
```

**未能自动验证的**：朝右时含文字动画的真实观感（offscreen 只能断言 `frameMirrored()` 的判定）。
**未打包、未发 Release**。
