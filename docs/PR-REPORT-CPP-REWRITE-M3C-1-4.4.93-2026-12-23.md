# PR 报告：桌宠 C++（Qt 6.12）重构 M3c-1——主动播报与唤醒（报时 / 节日提醒 / 每日一签 / 主动唤醒取件）（4.4.93）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/` 与版本号；旧 Python 版与插件未动）
- 版本：`4.4.92` → `4.4.93`（C++ 工程 `0.8.0` → `0.9.0`；未打包、未发 Release）
- 用户口径：「继续吧，之后打包就还用deploy，删除m3b1、m3b2」（M3b-2 收尾后按 `cpp/README.md` 路线图推进 M3c；M3c 拆 M3c-1 主动播报与唤醒 + M3c-2 OCR；部署目录以后直接更新 `build/deploy`，不再建 `deploy-m3bN` 副本）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

M3c-1 落地：**主动播报（语音报时 / 节日提醒 / 每日一签）与主动唤醒取件**，全部走进程内唯一语音通道 `VoiceChannel`（结构上不叠音），并接上 `PetWindow` 气泡与托盘/右键手动入口。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 语音报时 `core/Chime.*` | 对齐旧 Python `pet/voice_chime.py`：六种节奏 `hourly` / `every_30` / `every_15` / `every_5` / `every_minute` / `custom`；`isChimeMinute` / `nextChimeInSeconds` / `chimeSlot = YYYY-MM-DDTHH:MM#模式` / `chimeIndexInDay`；中文口播（「现在是上午九点整」/「现在上午九点05分」）与阿拉伯数字气泡（「现在下午 15:45」）；台词库中文 120 条 / 英文 96 条（按音色 `zh` 前缀选库，自定义非空整体替换），64 位 LCG + Fisher–Yates 按日期确定性洗牌（跨进程同日一致），气泡 8000 ms |
| 2 | 节日提醒 `core/Festival.*` + `core/FestivalCalendar.*` + `core/FestivalTables.h` | 对齐旧 Python `pet/festival/`：46 项（中国 14 + 24 节气 + 西方 8；清明 id `qingming` 名「清明节」同时带 `solar_term` 与 `cn` 类别；西方为情人节/愚人节/复活节/母亲节/父亲节/万圣节/平安夜/圣诞节，不含感恩节、小年）；农历/节气用 `lunar-python` 一次性生成 1900–2100 查表（春节表 + 农历年信息表 + 24 节气日表），不引入 C++ 历法库；复活节 Anonymous Gregorian、`nthWeekday`；命中排序 中国节日 → 节气 → 西方节日 → 同类按名字；提醒时间 `times` 模式 1..6 次在 09:00–21:00 均分（1→09:00；2→09:00/21:00；3→09:00/15:00/21:00）、`custom` 模式自定义时间点（空回落 09:00）；`buildFestivalText`「今天是X、Y。文案」；文案池 中国/节气 `QUOTES_CN`（38 节 199 条）+ 自定义追加、西方公有领域 + 电影 + 游戏 + 歌曲（8 节 48+35+22+10 条）+ 自定义追加；`pickQuote = (dayOrdinal + index) % len`；槽位 `YYYY-MM-DDTHH:MM` 与启动补提醒 `YYYY-MM-DD#startup`（已过首个提醒点才补）；无节日手动文案「今天没有特别的节日或节气。」 |
| 3 | 每日一签 `core/Divination.*` | 对齐旧 Python `pet/divination/`：48 支签（签号 = 下标 + 1 只增）；档位 `上上/上/中平/下` 权重 4/18/56/22；`splitmix64` 种子 = `_splitmix64(toordinal × 0x2545F4914F6CDD1D)`；按剩余档位加权选档（`(seed>>11)%total`）+ `splitmix64(seed ^ tierIndex) % len(candidates)` 选签（不用 `hash(tier)`）；同一天必得同一支、一轮 48 天不重复、走满清空开新一轮；状态 `{date, quote_id, hint_date, drawn[]}` 清洗落盘；气泡两行〔档〕签题 + 解签，详版签头 + 四句 + `解签：…`，播报「今日X签，签题。签文：…。解签：…」；「抽签中...」等待文案；点击提示「今日的签还没看 · 右键点「抽支签」」一天一次 |
| 4 | 主动播报调度 `core/ProactiveScheduler.*` | 20 秒 tick 统一驱动报时/节日（槽位去重，同一分钟只播一次）；报时与节日语音同分钟撞车时报时让位（与旧 Python `should_speak_at` 同口径）；节日启动补提醒并盖戳本分钟槽位（不双播）；每日一签：当天锁定、先冒/念「抽签中...」→ 等通道空闲（150 ms 轮询、6 s 上限）→ 静 2.8 s 揭签（气泡 card_lines + 按 `divination_speak` 播报），揭签期间重入拒绝；点击桌宠触发 `hintOnInteraction`；手动入口 `sayChimeNow` / `remindFestivalNow` / `drawDivinationNow` 无视总开关（抽签受 `divination_enabled` 门控）；语音通道忙时只留最新一条待播（后来的覆盖前面的），每 500 ms 重试，不叠音 |
| 5 | 主动唤醒取件 `DshClient::claimProactive` + 调度 | R26 口径：`POST /pet/v1/proactive/claim` body `{}` → `{ok, enabled, items:[{id,text,createdAt,entry,slotId}]}`，空 text 丢弃；插件 `enabled=true`（有桌宠对话开着主动唤醒）5 秒快轮询，否则 60 秒慢轮询；失败指数退避 ×2 封顶 ×20、成功归 1；取到件由 `AppController::onProactiveItems` 冒气泡 8000 ms 并按「念出回复」开关投喂 `ReplySpeechReader`（聊天窗不动，红线 6）；取件开关 = DSH 启用 ∧ 对话启用 |
| 6 | 配置 / 设置页 / 菜单 | `Config` 新增旧 Python 同名平铺键 `voice_chime_*`（8 项）、`festival_reminder_*`（10 项）、`festival_custom_quotes_cn/west`、`divination_enabled/speak/hint/state`（缺字段默认、类型不对忽略、越界夹取）；设置页新增「主动播报（报时 / 节日 / 抽签）」分组（报时节奏+开关、自定义时间点、弹气泡/附台词、节日开关+语音播报、提醒范围中国/节气/西方/附文案、提醒方式 times/custom + 次数 + 时间点联动启用、每日一签+点击提示+抽签朗读联动启用）；`PetWindow` 右键菜单与托盘菜单新增「报时一下」「今日节日」「抽支签」；抽签状态变更经 `divinationStateChanged` 实时写回 `cpp-config.json` |

**红线 / 不变量**：

- 主动唤醒取件只在 DSH 启用且对话启用时运行；DSH 未启用时 `claimRequested` 直接以 `enabled=false` 回调走慢轮询，不静默。
- 主动唤醒消息只冒气泡 + 按「念出回复」朗读，不写聊天窗本地历史（红线 6）。
- 报时 / 节日 / 抽签都走 `VoiceChannel` 唯一通道；通道忙时排队覆盖不叠音；语音不可用时显式日志「本次只出文字」（红线 7）。
- 不新增任何 AI 配置（红线 8）；节日/报时/抽签配置均为旧 Python 同名非 LLM 键，便于最后切换导入。
- 抽签确定性、节日历法、台词洗牌全部用旧 Python 向量锁定（测试与自检逐项比对）。

## 二、修改文件说明

基线 `156cac8`（M3b-2 / 4.4.92）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/ProactiveData.h` | +29（新） | 台词库/节日文案/抽签数据接口：`chimeQuotesZh/En()`、`festivalQuotes*`（按 festival id）、`RawDivinationQuote{tier,title,verses[4],reading}` + `divinationQuotes()` |
| `cpp/src/core/ProactiveData.cpp` | +376（新） | 从旧 Python `voice_chime_quotes.py` / `festival/quotes_*.py` / `divination/quotes.py` 生成的数据表（中文 120 / 英文 96 / 节日文案 / 48 支签） |
| `cpp/src/core/FestivalTables.h` | +267（新） | `lunar-python` 一次性生成的 1900–2100 查表：`kSpringFestival`（春节 month*32+day）、`kLunarYearInfo`（闰月 + 月大小 + 闰月大小）、`kSolarTermDays[201][24]` |
| `cpp/src/core/FestivalCalendar.h/.cpp` | +36 / +158（新） | `LunarDate`；`solarTerms()`、`solarToLunar`（按春节切农历年、闰月 `isLeap`）、`lunarToSolar`、`solarTermOn`、`springFestival`、`newYearEve`、`easter`、`nthWeekday` |
| `cpp/src/core/Chime.h/.cpp` | +68 / +280（新） | `ChimeConfig`；节奏键/标签、清洗函数（时间点/台词 120 字去重/音量 0..100/语速 −100..100/音调 −50..50）；`chimeConfigFrom`（音色/语速/音调取 `edgeTts*`，空音色回落晓晓）；调度判定、槽位、日内序号、`quoteDayOrder`、`pickChimeQuote`、中文口播/气泡文本/完整句 |
| `cpp/src/core/Festival.h/.cpp` | +77 / +334（新） | `FestivalKind`、`Festival`、46 项定义表、`festivalById`；`FestivalConfig`、清洗/启用类别/命中排序 `festivalsOn`、`festivalReminderTimes`、`festivalQuotePool`、`pickFestivalQuote`、`buildFestivalText`、`festivalReminderSlot`、`festivalStartupSlot`、`noFestivalText` |
| `cpp/src/core/Divination.h/.cpp` | +62 / +214（新） | `DivinationQuote`、48 支签、档位与概率、`splitmix64`、`divinationSeedForDay`、`drawDivinationForDay`、`DivinationConfig`、`DivinationState` 清洗/序列化、等待/提示文案、气泡/详版/播报文本 |
| `cpp/src/core/ProactiveScheduler.h/.cpp` | +152 / +397（新） | 主动播报调度：报时/节日 tick 与槽位去重、启动补提醒、报时让位、每日一签等待→揭签流程、点击提示、主动唤醒轮询与退避、通道忙待播覆盖重试；可注入时钟与各类时序（测试）；观察计数与信号 |
| `cpp/src/core/Config.h/.cpp` | +26 / +58 | 新增报时/节日/抽签配置字段与 `divinationState`；`toJson`/`fromJson` 按旧 Python 平铺键读写，缺省/脏值/越界容错 |
| `cpp/src/core/DshClient.h/.cpp` | +17 / +66 | 新增 `ProactiveItem` 与 `claimProactive()`（未启用/忙返回 false）；`onClaimFinished` 解析 `{ok, enabled, items}`、过滤空 text、错误走 `dsh::errorMessageFromHttp` 或显式消息；析构 abort 列表补 `m_claimReply` |
| `cpp/src/ui/SettingsDialog.h/.cpp` | +18 / +161 | 新增「主动播报（报时 / 节日 / 抽签）」分组与全部控件、联动启用逻辑；`accept()` 写回配置（保留 `m_base` 里的抽签状态与自定义文案） |
| `cpp/src/ui/PetWindow.h/.cpp` | +4 / +10 | 右键菜单新增「报时一下」「今日节日」「抽支签」与对应信号 `chimeNowRequested` / `festivalNowRequested` / `divinationDrawRequested` |
| `cpp/src/app/AppController.h/.cpp` | +6 / +76 | 创建 `ProactiveScheduler` 并接 `VoiceChannel`、气泡处理器、抽签状态持久化、取件请求/结果、`onProactiveItems`（气泡 + 投喂 `ReplySpeechReader` + 日志）、右键/托盘三项手动入口、点击提示、取件开关随 DSH/对话开关、`aboutToQuit` 停止调度 |
| `cpp/src/main.cpp` | +82 | `--self-test` 增加 6 项（农历查表/报时文本/调度槽位/节日命中与排序/每日一签向量/默认配置）；**86 PASS** |
| `cpp/CMakeLists.txt` | +25 / −1 | 工程版本 `0.8.0` → `0.9.0`；`pet_cpp_core` 加入 6 个新模块源文件；新增 `pet_cpp_m3c1_tests` 目标与 CTest 项 |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_m3c1.cpp` | +1101（新） | 独立 Qt Test 可执行（`pet_cpp_m3c1_tests`，11 用例 + init/cleanup = **13 passed**）：① 报时文本/气泡/六种节奏判定/`nextChimeInSeconds`/槽位/日内序号/自定义时间点与台词清洗/确定性洗牌（旧 Python 向量）/中英文与自定义台词/`showQuote=false`；② 农历查表向量（2025 闰六月、2026 春节/清明/跨年、闰月往返、非法日期）、2026 全年 24 节气逐一比对、复活节/母亲节/父亲节；③ 46 项节日 id 快照、多命中排序（2026-04-05 清明+复活节、2026-06-21 夏至+父亲节）、除夕、类别开关、文案与文案池（中国 5 条/西方 14 条/自定义追加）、提醒时间 1..6 次与自定义回落、槽位/启动补提醒/无节日文案；④ 48 支签、档位概率、`splitmix64`/日种子向量、10 天抽签向量、排除已抽（32/36）、48 天一轮不重复、走满重抽、状态清洗与 JSON 往返、气泡/详版/播报文本；⑤ 新配置默认值、toJson/fromJson 脏值夹取、ConfigStore 往返；⑥ 设置页回读写回与抽签状态保留；⑦ 假 HTTP 服务器 `claimProactive` 解析/空 text 过滤/500 显式失败/未启用不发请求；⑧ 调度报时槽位去重与跨小时、节日语音让位、启动补提醒不双播、手动入口无视总开关；⑨ 抽签提示一天一次、当天锁定重现、跨天新签、等待→揭签气泡与状态信号、关闭后拒绝；⑩ 主动唤醒慢/快轮询、失败退避 ×2 封顶 ×20、恢复归 1、停用后不再请求、带件发 `proactiveItemsArrived`；⑪ 真实 `VoiceChannel` + 假 TTS 服务器 + 假播放器：报时念出、通道忙待播覆盖补播、主动唤醒消息经 `ReplySpeechReader` 受「念出回复」开关控制 |
| `cpp/tests/test_core.cpp` | +1 / −1 | `x-pet-client-version` 断言随 0.9.0 更新 |

### 文档与版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/__init__.py` | +1 / −1 | `__version__` `4.4.92` → `4.4.93` |
| `packaging/dsh-pet.iss` | +1 / −1 | `#define MyAppVersion "4.4.93"`（UTF-8 BOM + CRLF 保留） |
| `README.md` | +1 | 变更日志新增 v4.4.93 条目 |
| `AGENTS.md` | +N | 现状快照改 4.4.93 / C++ 0.9.0 / M3c-1；变更历史加 4.4.93 条 |
| `cpp/README.md` | +N | 现状、M3c-1 特性、自检 86 项、五个测试可执行、目录树、路线图拆 M3c-1 ✅ / M3c-2 待做、M3c-1 已知限制、部署直接更新 `build/deploy` |
| `docs/INDEX.md` | +1 | 登记本报告 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +N | R32 追加 M3c-1 条目；`ledger_index.py` 重建 |
| `docs/PR-REPORT-CPP-REWRITE-M3C-1-4.4.93-2026-12-23.md` | 新增 | 本报告 |

### 未改动（故意没动）

- 旧 Python 版 `pet/`（除版本号）、`tests/`、`scripts/`；插件 `pet-suite/`。
- `VoiceChannel` / `ReplySpeechReader` / `EdgeTts` / `DshTts` 未改（M3c-1 只做调用方）。
- 主动识屏（旧 `pet/proactive`）与 OCR（看看屏幕 / 截图提问）→ M3c-2；平台层/配置全量迁移/三端打包 → M4。

## 三、实机运行记录

**本机真实环境**：Windows 11 26H2（10.0.26300）x86_64、Qt 6.12.1、FFmpeg 8.1 LGPL。

| 项目 | 命令 / 现场 | 结果 |
|---|---|---|
| 编译 | `cmake --build build --config Release --parallel` | 全绿（`whale-pet-cpp.exe` + 5 个测试可执行） |
| Qt Test `pet_cpp_tests` | `QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_tests.exe -o ...txt` | **35 passed / 0 failed / 1 skipped**（6935 ms） |
| Qt Test `pet_cpp_voice_tests` | 默认 | **8 passed / 0 failed / 1 skipped**（1880 ms） |
| Qt Test `pet_cpp_m3b_tests` | 默认 | **12 passed / 0 failed / 1 skipped**（735 ms） |
| Qt Test `pet_cpp_m3b2_tests` | 默认 | **11 passed / 0 failed / 1 skipped**（4839 ms） |
| Qt Test `pet_cpp_m3c1_tests` | 默认 | **13 passed / 0 failed / 0 skipped**（1911 ms） |
| `--self-test`（源码离屏） | `QT_QPA_PLATFORM=offscreen ./build/Release/whale-pet-cpp.exe --self-test` | **86 PASS / exit 0** |
| `--self-test`（部署目录真实平台） | 覆盖 `build/deploy/whale-pet-cpp.exe` 后 `./build/deploy/whale-pet-cpp.exe --data-dir <tmp> --assets-dir .../assets --self-test` | **86 PASS / exit 0**（`whale-pet-cpp 0.9.0 启动 \| Windows 11 … \| Qt 6.12.1`） |
| 部署目录 | `build/deploy` 直接更新 exe（0.8.0 → 0.9.0）；`build/deploy-m3b1`、`build/deploy-m3b2` 已删除 | 158 MB，无新增 DLL |
| Python 侧基线 | `ruff check pet tests scripts` + `scripts/run_parallel_suite.py --jobs 4` | ruff 净（All checks passed）；全量并行 **372 文件 / 7506 用例 → 7491 passed / 0 failed / 15 skipped / 0 errors**（224.2 s）；`tests/test_pr_report_discipline.py` **313 passed**（3.24 s） |

**无法自动验证的能力（如实登记）**：

- **报时 / 节日 / 抽签 / 主动唤醒的桌面听感与气泡**：单测与自检覆盖文本、调度、通道念出（假播放器）与 TTS 假服务器；真实桌面人耳听感、托盘/右键菜单点击链路待用户确认（右键「报时一下 / 今日节日 / 抽支签」即可现场试）。
- **真实 DSH 主动唤醒取件**：单测用假 HTTP 服务器验证协议与退避；真实插件侧主动唤醒生成与 `enabled` 切换待有额度时联调。
- 真实物理热键、真实麦克风完整链路（M3b-1 遗留）仍待用户真机确认。

## 四、性能分析

- 报时/节日 tick 20 秒一次（`QTimer` 单定时器），每次只做字符串/查表判定；农历查表 O(1)（春节表 + 农历年信息位运算 + 节气日表）；节日命中只遍历 46 项（春节/节气等按表判定），无网络、无磁盘。
- 每日一签：抽签为纯整数运算（`splitmix64` 数次 + 候选遍历 48 支），微秒级；揭签等待 150 ms 轮询（上限 6 秒）+ 2.8 秒静默间隔，只在用户触发抽签时短暂存在；状态写盘只在抽签/提示时一次（`cpp-config.json` 原子写）。
- 主动唤醒：默认慢轮询 60 秒（插件无桌宠对话时），有对话时 5 秒一次 `POST /pet/v1/proactive/claim`（本地/局域网 JSON，极小）；失败指数退避至最多 20× 间隔，不会打爆插件；无请求并发（`m_claimReply` 在飞时拒绝重入）。
- 语音：报时/节日/抽签共用 `VoiceChannel` 单通道；通道忙时只保留一条待播（覆盖旧请求）+ 500 ms 重试，不排队堆积、不叠音。
- 内存/包体：新增数据表约 1.2 万行静态文本（`ProactiveData.cpp` 376 行 + `FestivalTables.h` 267 行，编译进静态库约数百 KB）；未引入任何第三方 C++ 库（农历表在构建期用 Python `lunar-python` 生成，运行期零依赖）；部署目录体积不变（158 MB，无新增 DLL）。
- 测试耗时：`pet_cpp_m3c1_tests` 1.9 s；其余四套 Qt Test 与自检无回归。

## 五、已知限制与下一步

- C++ 版主动播报未接「免打扰 / quiet_mode」与系统通知降级（旧 Python 版有）：当前到点直接冒气泡 + 走语音通道；如需免打扰可后续加开关。
- 主动唤醒的 `enabled` 判定完全依赖插件返回；插件未启动/DSH 未启用时保持 60 秒慢轮询（DSH 未启用时甚至不发请求，只本地回调走慢轮询）。
- 报时/节日语音使用 `VoiceChannel` 的 DSH TTS 主链 + 本地 edge 兜底（沿用 M3a/M3b-2），没有按所属档单独绑定 TTS（C++ 版尚无档绑定概念，与旧 Python 口径差异记录在此）。
- 抽签气泡用换行展示 card_lines（旧 Python 版有专门卡片样式）；抽签期间重入被拒绝，跨天自动解锁。
- 节日表与农历查表范围 1900–2100；范围外返回空/无效（不崩）。
- 真实桌面听感、托盘/右键手动入口、真实插件主动唤醒取件待用户真机确认。
- 下一步 **M3c-2（T5 OCR）**：`resources/rapidocr_models`（PP-OCRv6 det/rec + cls）已就位，但本机只有 Python 版 `onnxruntime`（无 C++ 头文件/lib），需先解决 onnxruntime C++ 开发包来源与随包许可，再接「看看屏幕 / 截图提问」热键链路；之后 M4（平台层/配置全量迁移/三端打包）。
