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
| 十二套测试总耗时 | ≈ 42 s（核心套件 23.6 s，新增两个用例占 ≈ 5 s：两次真实翻页 + 3.3 s 暂停等待） | 测试期，不进运行期 |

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
