# PR 报告 · 插件合成失败改退本地引擎——配合插件 0.2.4「一句话只认一环」（fork 4.4.70）

> **基线**：`2ef9bb2`（4.4.69 追加修正，R32）
> **分支**：`main`　**日期**：`2026-12-21`
> **范围**：14 个文件（实现 3〔其中 2 个只改注释 / 文档串〕、测试 3、版本 2、文档 6〔含本报告新建与一份生成〕）
> **关联**：用户口径「插件那边不再需要edga，删掉吧。如果档未绑定tts，就直接走语音合成链首，失败重试3次，还错就不再按供应商顺序逐个回退，直接走桌宠edga。如果档绑定了tts，那就档tts失败重试三次，回退桌宠edga，档绑定tts不再添加多个，只能设置一个即可。」；配套插件 0.2.4 记在兄弟仓 `dsh-pet-suite` 的 `docs/pet-suite-changes.md`（2026-12-21 段）；前情 = 4.4.69 的音色对账（[`PR-REPORT-CHAT-IMAGES-SPEECH-BUBBLE-TTS-PROVENANCE-4.4.69-2026-12-19.md`](PR-REPORT-CHAT-IMAGES-SPEECH-BUBBLE-TTS-PROVENANCE-4.4.69-2026-12-19.md)）。

## 一、核心特性

桌宠把「插件说这次合成失败」从**停链结论**改回**普通失败**：服务层照常退本地 edge 出声，并冒泡说明这句不是插件里配的音色。停链、只出文字的结论只剩一个——403 `tts-disabled`（这个档按设置关了语音生成 / 额度用完）。

为什么要改：4.4.69 把插件的 502 `tts-failed` 当成结论（当时的含义是「整条供应商链连 Edge 兜底都失败」，再退本地等于绕过用户的设置）。插件 0.2.4 起一句话只认一环（未绑档 = 语音合成里排第一的供应商，已绑档 = 档绑定的那一环）、同一环重试 3 次才回 502，Edge 也从插件里删了——用户裁定此时的去向就是「桌宠 edge」。不改这一处的话，插件重试耗尽后桌宠只出文字，本地引擎明明可用也不出声。

**根因测量**（本机，2026-12-21）：用户反馈「有时候出现的音色都不是这几个」。查 BreezeBlue 账号的合成历史（`GET /v1/history`，带音色 id 与耗时；4 次只读请求，密钥未落日志）——89 条请求里送去合成的音色 id 只有两个：`voc_u3nxkd5578wc`（大肥鱼·机灵版，12-06 22:44 → 12-19 09:50）和 `voc_8yud7hz7c9q2`（大肥鱼·迷糊版，12-19 11:06 起，与设置切换时间吻合）。**音色参数自始至终是对的**。83 条成功请求的延迟 p50 3.1 s / p90 10.8 s / p95 12.8 s / 最大 20.7 s，另有约 10 条卡满 30 秒。音色跳变来自插件逐环回退：旧实现一个环撞满 30 秒就换下一家，而桌宠 4.4.68 及以前的请求超时也是 30 秒——插件切到的下一环往往还没回，桌宠已经放弃、改用本地 Edge（晓晓）。「MiMo 从来没被用过」是对的：不是它失败，是桌宠没等到它。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 插件合成失败 → 退本地引擎 | 502 `tts-failed` / 503 `tts-unavailable` / 404 `tts-cache-miss` 抛 `DshTtsError`，服务层照常回退本地 edge |
| 2 | 退本地时说明原因 | `fallback_category` 新增「插件合成失败（重试后仍失败）」「插件里这家供应商刚失败过，冷却中」；冒泡与日志沿用 4.4.69 的留痕 |
| 3 | 停链结论收窄 | `VERDICT_CODES` 四个码 → 只剩 `tts-disabled`；服务层对不认识的结论码仍停链并明说（不替用户决定换后端） |
| 4 | 超时口径改写 | `REQUEST_TIMEOUT_S` 35 秒不动；注释改为「比插件一句话的总预算 30 秒略长」 |

**红线 / 不变量**：红线 7（失败显式、降级不静默）——退本地必冒泡一次并记 `语音来源：改用…`；两层都失败必冒「语音合成失败」；按设置不出声（`tts-disabled`）不冒「合成失败」的泡、也不许被本地引擎绕过（R24 追加的语义保持不变）。

## 二、修改文件说明

`git diff --numstat HEAD`（基线 `2ef9bb2`）：

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/tts/dsh.py` | +46 / −39 | `VERDICT_CODES` 改为只有 `tts-disabled`；`fallback_category` 先判「冷却中」再判 `tts-failed`（都在原来的 `HTTP (\d{3})` 正则之前）；模块文档串、`REQUEST_TIMEOUT_S` / `VERDICT_CODES` 注释、两处 `except HTTPError` 注释、来源留痕注释改到新口径。行为改动只有这两处，其余是文字 |
| `pet/tts/base.py` | +9 / −7 | 只改文档串：`TtsRefused` 的定义收窄为「用户自己的设置说了不出声」，写明上游的合成失败不是结论。无行为变化 |
| `pet/voice/chime_service.py` | +6 / −5 | 只改注释 / 文档串（`_TTSWorker._synthesize_attempts` 的 `except TtsRefused`、`_note_verdict`）。无行为变化 |
| `pet/__init__.py` | +1 / −1 | 版本 `4.4.69` → `4.4.70` |
| `packaging/dsh-pet.iss` | +1 / −1 | `MyAppVersion` 默认值同步 4.4.70（**未打包**） |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_tts_dsh.py` | +130 / −21 | 结论用例重写：`tts-disabled` 仍是 `TtsRefused`；新增参数化（502 / 503 / 404 → `DshTtsError` + 分类）、`VERDICT_CODES` 只剩一个码、冷却分类、worker 级 502 → 本地引擎接手（`fallback_reason`）；来源留痕夹具改用现版插件会返回的环；超时用例改名并改写说明（对的是插件总预算） |
| `tests/test_tts_slot_chain_e2e.py` | +38 / −12 | 「整条链连 Edge 都失败 = 只出文字」反转为「插件合成失败 → 本地引擎出声并冒泡」；新增「插件 + 本地都失败 = 只出文字 + 冒泡」；模块文档串 |
| `tests/test_voice_chime_service.py` | +10 / −5 | 服务层「其它结论码照常报告」用例改用假设码（现版插件不再给），断言消息订正 |

### 文档

| 文件 | 增删 | 内容 |
|---|---|---|
| `docs/PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md` | 新建 | 本报告 |
| `docs/fork-deltas-archive.md` | +11 / −1 | R32 追加一段（取证 / 改动 / 测试 / 实机 / 插件侧 / 遗留）；顶部时间线由生成器刷新（新增一行 + 「共 224 段」→ 225） |
| `docs/fork-deltas.md` | +2 / −2（生成） | `scripts/ledger_index.py` 刷新目录：R32 行的日期范围与段数（3 → 4）、总段数 224 → 225 |
| `docs/INDEX.md` | +1 | 「PR 报告存档」登记 |
| `README.md` | +1 | v4.4.70 版本条目 |
| `AGENTS.md` | +13 / −10 | 「Fork 现状快照」就地更新（版本 / 基线 / 下一步） |

### 未改动（故意）

- `pet/voice_chime.py` 的 `synth_attempts`（链序：DSH 在前、本地 edge 在后）——回退链本来就在，这次只是让 502 能走到它。
- `pet/voice/chime_service.py` 的服务层逻辑（`_note_verdict` / `fallback_reason` 冒泡）——4.4.69 已把「退本地要说明」做全，不需要新分支。
- `REQUEST_TIMEOUT_S` 的值（35 秒）——仍然大于插件 30 秒的总预算，有 5 秒余量。
- 配置里的 7 个无人读取的旧键（`voice_chime_doubao_speaker/_pitch`、`voice_chime_mimo_model/_voice/_style`、`voice_chime_sapi_voice/_rate`）——与本笔无关，不碰。

## 三、实现要点

**结论 vs 故障的分界线挪到「是不是用户自己的设置」**。`TtsRefused` 的意义是「再出声就绕过了用户在插件里的设置」，只有 `tts-disabled` 满足。插件自己的失败（重试耗尽 / 服务未就绪 / 取音频时缓存已被清）是故障，故障的归宿是回退链的下一环——现在那一环只有本地 edge。

**不认识的结论码仍停链**。`_note_verdict` 按前缀 `tts-disabled` 区分语气，其余带 `REFUSED_MARK` 的一律 warning + 冒泡、不换后端：将来插件若新增结论码而桌宠没跟上，宁可明说「没念出来，只出文字」，也不替用户决定换一个声音。

**冷却分类放在最前面**。插件冷却期内的回错也是 502 `tts-failed`，但这一次并没有重试过——先判「冷却中」给「插件里这家供应商刚失败过，冷却中」，再说「重试后仍失败」，气泡里的话才是实情。

**超时的相对关系写进测试**。`test_request_timeout_outlasts_the_plugin_total_budget` 断言 `30.0 < REQUEST_TIMEOUT_S <= 40.0`，并在文档串里指向插件的三个常量：改那边要同步这里的下界（两仓契约的复测命令见第五节）。

**备选方案（未采用）**：保留 502 停链、让插件在 502 之外另给一个「可回退」的新码——要两头同时升级、旧插件配新桌宠时行为不明；用户口径明确是「还错就直接走桌宠 edge」，直接收窄结论清单最简单，旧插件（0.2.3）配新桌宠也成立（那时 502 的含义是整条链含 Edge 都失败，退本地同样合理）。

## 四、性能分析

**方法（可复现）**：三组，环境 Windows 10.0.26300 x64 / Python 3.11.9（`.venv`）/ PySide6 6.12.0，2026-12-21 本机。

1. 改动前后的全链基准：`QT_QPA_PLATFORM=offscreen python scripts/bench_tts_slot_chain.py`——改前跑 `git archive HEAD pet scripts/bench_tts_slot_chain.py` 导出的 4.4.69，改后跑工作区 4.4.70，各 1 次。
2. 被改动表达式的微基准（`timeit.repeat` 5 组取最小）：`'tts-disabled' in VERDICT_CODES` × 1,000,000；`fallback_category(<一条 502 消息>)` × 100,000。
3. 回环契约探针的墙钟（第五节，每场景 1 次）。

| 指标 | 改前 4.4.69 | 改后 4.4.70 | 归属 |
|---|---|---|---|
| `code in VERDICT_CODES` | 18.9 ns | 18.6 ns | 失败路径（每个插件 HTTP 错误判一次） |
| `fallback_category(消息)` | 0.881 µs | 0.373 µs | 失败路径（每次回退本地算一次）；变快是因为命中 `tts-failed` 子串后不再跑 `HTTP (\d{3})` 正则 |
| A 缓存判定（问首环）p50 / p99 | 0.40 / 0.9 µs（n=200,000） | 0.40 / 1.1 µs（n=200,000） | 成功路径，代码未动 |
| A 结论记账 p50 / p99 | 0.30 / 0.7 µs（n=200,000） | 0.30 / 0.7 µs（n=200,000） | 成功路径，代码未动 |
| B 首次往返（POST + 下载）p50 / p99 | 12.84 / 25.72 ms（n=300） | 13.00 / 25.81 ms（n=300） | 成功路径，代码未动 |
| C 新句 speak → 起播 p50 / p99 | 6.85 / 26.73 ms（n=150） | 6.96 / 25.85 ms（n=150） | 成功路径，代码未动 |
| D 200 句前后线程数 / RSS 增量 | 7 → 7 / +0.37 MB | 7 → 7 / +0.34 MB | 成功路径，代码未动 |
| E `pet.tts.dsh` 导入自耗时 | 741 µs | 626 µs | 启动，差异在运行间抖动内 |
| 探针：首次卡、第二次好 → 桌宠拿到音频 | 不适用（插件 0.2.3 没有同环重试：撞满 30 秒就换下一家） | 12.34 s（n=1） | 失败后同环重试成功 |
| 探针：上游一直卡 → 桌宠拿到插件结论 | 4.4.69 + 插件 0.2.4：`TtsRefused` → 只出文字（单测复现，见第五节首条） | 30.01 s（n=1，< 35 s）→ 退本地 | 失败后回退本地 |
| 探针：上游秒失败 → 桌宠拿到回错 | 同上 | 0.02 s（n=1）→ 退本地 | 失败后回退本地 |

**结论**：① 稳态开销没有变化——成功路径（200 响应 → 下载 → 播放）一行代码没动，A–E 组的差异都在两次运行之间的抖动内；② 新增路径的绝对成本：每个插件错误响应多算一次 4 元素 → 1 元素集合的成员判断（约 19 ns），每次回退本地多两次子串查找（合计 0.37 µs），触发频率 = 插件合成失败的次数（本机历史上约每次卡死 1 次）；③ 没有引入新的系统调用 / 网络 / 磁盘 / 线程；④ 内存无增长（`VERDICT_CODES` 少三个常量字符串）。

## 五、实机运行记录

本机真实环境（不是 CI、不是 mock 的部分：真实的 `DshTtsProvider` + 真实 `urllib`、真实的插件 dist 路由 + 真实 TTS服务 + 真实 `fetch`、真实回环 HTTP；只有上游供应商是回环假服务器）。命令（兄弟仓 `dsh-pet-suite` 根目录，先 `npm run build`）：

```
$ node tools/probe-tts-fallback-contract.mjs
插件一句话总预算 TTS_TIMEOUT_MS = 30000 ms；上游 127.0.0.1:64477，插件 127.0.0.1:64478
  首次卡、重试恢复 → {"outcome":"audio","bytes":603,"elapsed_s":12.34,"request_timeout_s":35}；上游收到 2 次请求、被插件掐断 1 次
PASS  恢复：第二次尝试拿到音频  outcome=audio hits=2 bytes=603
PASS  恢复：总耗时落在首次 12 秒 + 一点余量内  12.34s
  秒失败 → {"outcome":"DshTtsError","code":"","category":"插件合成失败（重试后仍失败）","message":"DSH 语音合成返回 HTTP 502：合成失败（supplier-1，共试了 4 次）→ HTTP 500：{\"error\":{\"message\":\"upstream exploded\"}}（tts-failed）","elapsed_s":0.02,"request_timeout_s":35}
  冷却中 → {"outcome":"DshTtsError","code":"","category":"插件里这家供应商刚失败过，冷却中","message":"DSH 语音合成返回 HTTP 502：合成失败（「supplier-1」回错后冷却中，10 秒后再试）（tts-failed）","elapsed_s":0.02,"request_timeout_s":35}；上游共收到 4 次请求
PASS  秒失败：立即回错（DshTtsError），不空等  elapsed=0.02s hits=4
PASS  冷却：冷却期内不再碰上游  hits=4 category=插件里这家供应商刚失败过，冷却中
  上游卡死 → {"outcome":"DshTtsError","code":"","category":"插件合成失败（重试后仍失败）","message":"DSH 语音合成返回 HTTP 502：合成失败（supplier-1，共试了 4 次）→ TTS 服务超时（6 秒内没有返回音频）（tts-failed）","elapsed_s":30.01,"request_timeout_s":35}；上游收到 4 次请求、被插件掐断 4 次
PASS  卡死：插件问满 4 次（首次 + 重试 3 次）才放弃  hits=4 aborted=4
PASS  卡死：桌宠等到的是插件的结论（DshTtsError，不是自己超时）  outcome=DshTtsError category=插件合成失败（重试后仍失败）
PASS  卡死：桌宠耗时 < REQUEST_TIMEOUT_S  30.01s < 35s
  档关闭 → {"outcome":"TtsRefused","code":"tts-disabled","category":"","message":"当前档未开放此能力（tts）（tts-disabled）","elapsed_s":0.02,"request_timeout_s":35}；上游收到 0 次请求
PASS  档关闭：TtsRefused(tts-disabled) 停链，上游一次都没被问  outcome=TtsRefused code=tts-disabled

两条契约都成立。
```

- **根因 / 前提的现场复现**：改测试、未改实现时跑 `pytest tests/test_tts_dsh.py`——`pet.tts.base.TtsRefused: 合成失败（合成一号，共试了 4 次）→ 合成一号超时（tts-failed）`（502 被当成结论，1 failed / 8 passed，`-x` 停在第一条）。
- **用户可见行为的确认**：真实 `VoiceChimeService` + 真实 `_TTSWorker` 线程 + 真实 provider 的回环测试（`tests/test_tts_slot_chain_e2e.py::test_plugin_synthesis_failure_falls_back_to_the_local_engine_and_says_so`）——插件回 502 后本地引擎接手出声、气泡「DSH 语音合成没成功（插件合成失败（重试后仍失败）），这句改用本地语音」、日志 `语音来源：改用「edge」出声…`。**打包版桌宠 + 活宿主上的真人听感没有做**，原因见下。
- **边界与失败路径**：① 档关闭 → `TtsRefused(tts-disabled)`，上游 0 次请求（上面第 ④ 段）；② 插件与本地 edge 都失败 → `plays == 0`、冒「语音合成失败」（新增用例）；③ 冷却期内 → 0.02 秒回错、上游不再被问。
- **无法自动验证的能力**：真正的端到端（桌宠安装版 + 宿主里的插件 0.2.4）本轮没跑，排查证据与原因：① 运行中的宿主（3001）装载的是 0.2.3 的内存代码，重建 `dist/` 后必须重启才生效（兄弟仓 DEVELOPMENT §9 #66 的实测结论），而本轮约定不重启 3001、不动运行中的桌宠进程；② 4.4.70 未打包（用户未要求打包）。因此用上面这条「两头都是真实代码、只有上游是假服务器」的回环探针覆盖契约本身；真机听感留给打包 + 重启之后（清单见 `AGENTS.md`「Fork 现状快照」）。
- **探针排障中踩到的两个环境坑（如实记录，均已写进探针注释）**：① 本会话 shell 带 `HTTP_PROXY` / `ALL_PROXY` 等变量，Python `urllib` 连 `127.0.0.1` 也会送进系统代理（`proxy_bypass('127.0.0.1:3001') = False`；清掉变量后才走注册表里的 `127.*` 例外）——探针给子进程去掉代理变量；② 探针第一版用 `spawnSync` 起桌宠子进程，堵死了同进程里插件服务的事件循环（TCP 握手在内核成功、Node 永远不处理），表现酷似「对端卡死」；改成异步 `spawn` 后正常。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed |
| 聚焦（改测试、未改实现） | `pytest -q tests/test_tts_dsh.py tests/test_tts_slot_chain_e2e.py -x` | 1 failed / 8 passed——`TtsRefused …（tts-failed）`（预期红） |
| 聚焦（改实现后） | `pytest -q tests/test_tts_dsh.py tests/test_tts_slot_chain_e2e.py tests/test_voice_chime_service.py tests/test_architecture.py` | 198 passed（11.66 s） |
| 全量 | `python scripts/run_parallel_suite.py`（并发 8） | 367 文件 / 7390 条：**7375 passed / 0 failed / 15 skipped / 0 errors**（282.8 s） |
| 文档纪律 | `pytest -q tests/test_pr_report_discipline.py tests/test_fork_identity_isolation.py`；`python scripts/ledger_index.py --check`；全量之后补跑 37 个引用 README / AGENTS / 台账 / INDEX / 安装器脚本的测试文件（文档是在全量跑完后才写的） | 286 passed；32 轮 / 225 段一致；1445 passed / 1 skipped（164.4 s） |
| 两仓契约 | 兄弟仓 `node tools/probe-tts-fallback-contract.mjs` | 9/9，退出码 0 |
| 架构红线 | `tests/test_architecture.py`（含在聚焦与全量里） | passed |
| 受影响时序族满载 3 遍 | 未单独跑 | 本笔不新增线程 / 时序代码；回退线程路径由全量并行（满载）覆盖 |

## 七、已知限制与后续

- **本地 edge-tts 是现在唯一的兜底，而它在本机走系统代理会失败**：桌宠日志（`%APPDATA%\dsh-pet-standalone`，12-13 → 12-18）里有 32 次 `route=system_proxy` 失败。届时若「插件合成失败」之后只出文字，先查代理，再谈代码。建议单独一笔让本地 edge 直连。
- **冷却期内一律退本地**：插件慢失败后冷却 60 秒、快失败 10 秒，期间每句直接回错 → 本地音色。这是插件 0.2.3 就有的行为，本笔不改；嫌 60 秒太长的话改插件的 `TTS_RING_RETRY_MS`。
- 7 个无人读取的旧配置键仍在，需要的话单独清理。
- 真机听感（打包 + 重启宿主后）待做：供应商卡一次不换音色；供应商一直不行时退本地并冒泡；档关闭不出声。

## 八、风险与回滚

- **影响面**：只有「插件回 502 / 503 / 404」这一类失败的归宿——从只出文字变成退本地 edge 出声。成功路径、`tts-disabled` 停链、连不上回退均不变。
- **开关 / 配置迁移**：没有新键，没有迁移。
- **与旧插件的搭配**：配 0.2.3（502 = 整条链含 Edge 都失败）同样退本地，合理；配 0.2.4 即用户裁定的行为。
- **回滚**：`git revert` 这一个提交即可，无落盘状态残留（本笔不写任何新数据）。

---

# 第二轮修正（4.4.71）：`save()` 清掉盘上残留的旧语音引擎键

> **基线**：`cf5cf30`（4.4.70）　**日期**：`2026-12-21`　**用户口径**：「旧键也处理一下。」——指第一轮「已知限制」里登记的那 7 个无人读取的旧键。

## 一、第二轮核心特性

三个已摘除的本地语音引擎（豆包 / 旧版 MiMo / SAPI）留在 `config.json` 顶层的 7 个键，现在由 `Config.save()` 在保存时清掉；以后再有同类残留，只要桌宠保存一次设置就没了。现行键（`voice_chime_voice` / `voice_chime_rate` / `voice_chime_pitch` 等）原样保留。

**根因**（读代码 + 本机实测）：`reload()` 用白名单决定哪些键进内存，这 7 个键不在白名单里——所以它们对运行没有影响；但 `save()` 是以**盘上那份为底**做三方合并（`_merge_config_changes(baseline, local, latest)`），只对「内存里有的键」做增删，盘上多出来的键原样带过去，最后只按一份**退役键清单**删——清单里只有 SAPI 那两个，豆包和旧 MiMo 的五个从没进去过（引擎摘除时漏了这一处）。本机三份 `config.json`（12-17 / 12-18 由旧版写出）实测都还带着 7 个。

## 二、第二轮修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/config.py` | +14 / −2 | 新增模块级 `_RETIRED_VOICE_ENGINE_KEYS`（7 个键，放在 `_CHAT_RETIRED_KEYS` 旁边，注释写明为什么要在 save 里清）；`save()` 的退役键循环改为 `("chat_api_key", …, "voice_enabled", "hotkey_open_chat", *_RETIRED_VOICE_ENGINE_KEYS)`——SAPI 两个键从内联元组挪进新清单，其余条目一字未动 |
| `pet/__init__.py` | +1 / −1 | 版本 `4.4.70` → `4.4.71` |
| `packaging/dsh-pet.iss` | +1 / −1 | `MyAppVersion` 默认值同步 4.4.71（**未打包**） |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_config_instance.py` | +50 / −0 | `test_save_purges_retired_voice_keys_left_on_disk`，两参数：每宠档案已迁移 / 未迁移（本机两份配置属于「已迁移」，走的是另一条分支）；断言旧键读入时不进内存、`save()` 后盘上没有、4 个名字相近的现行键与值原样保留、重新加载后现行值还在 |

### 文档

| 文件 | 增删 | 内容 |
|---|---|---|
| `docs/PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md` | +101 | 本节（第二轮修正） |
| `docs/fork-deltas-archive.md` | +12 / −1 | R32 追加一段；顶部时间线由生成器刷新（225 → 226 段） |
| `docs/fork-deltas.md` | +2 / −2（生成） | `scripts/ledger_index.py` 刷新 R32 行的段数与总段数 |
| `docs/INDEX.md` | +1 / −1 | 本报告那一行补一句第二轮 |
| `README.md` | +1 | v4.4.71 版本条目 |
| `AGENTS.md` | +3 / −3 | 「Fork 现状快照」就地更新（版本 / 基线） |

### 未改动（故意）

- `reload()` 的白名单与 `_initial_data()`——不改读取面，运行期行为零变化。
- 盘上其余三十多个无人读取的顶层键（灵动岛 / 音乐 / 游戏帧率 / 余额档位 / `chat_memory_*` / 快速启动……）——见第七节，不在本轮范围。
- `hotkey_open_chat`、`voice_chime_tts_fallback`：本来就在退役清单里，代码没动；本机文件清理时顺带一起清了（见第五节）。

## 三、第二轮实现要点

**沿用它自己的规则，只是把漏掉的键补全**。D124 的注释已经立了规矩：「盘上还残留的退役键在这里按同一条读入即弃规则清掉……合并会以盘上那份为底，不清就写回」。这次没有另起机制，只是把三个已摘除引擎的键收成一份具名清单挂到同一个循环上。

**没有做「不认识的键一律删」**。能想到的更彻底的做法是让 `save()` 丢掉所有不在白名单里的顶层键；没做，原因是这些目录的身份不纯——`dsh-pet-standalone*` 同时是本 fork 源码运行的共享目录和上游版的数据目录名（v4.4.59 之前 fork 打包版也用它），盘上那些键可能是上游功能存的、用户换回上游时还要用的设置。删不删是用户的决定，留到第七节。

**测试先写错了一次**（如实记录）：第一版把带旧键的文件写到 `tmp_path/config.json`，而 `Config(base=…)` 读的是 `base/APP_DIR_NAME/config.json`——Config 根本没读到它，「旧键被清掉」是假通过。改成写到 `config.path` 之后才红在正确的地方（盘上还剩 5 个键）。

## 四、第二轮性能分析

**方法（可复现）**：把本机 `dsh-pet-standalone` 的 `config.json` + `config-slot-0.json` 复制进临时目录，`Config(base=…).save()` 计时，30 次取中位数；改前跑 `git archive HEAD pet` 导出的 4.4.70，改后跑工作区。另量退役键循环本身（`timeit.repeat` 5 组取最小，n=200,000）。环境 Windows 10.0.26300 x64 / Python 3.11.9，2026-12-21。

| 指标 | 改前 4.4.70 | 改后 4.4.71 | 归属 |
|---|---|---|---|
| `Config.save()` 中位数 / p90 / 最大（n=30） | 3.22 / 5.17 / 16.08 ms | 3.17 / 5.89 / 7.56 ms | 保存路径（用户改设置时） |
| 退役键循环耗时（每次 `save()` 一次） | 0.31 µs（10 个名字） | 0.50 µs（17 个名字） | 保存路径；真实改动是 12 → 17 个名字，约 +0.14 µs |

**结论**：① 稳态开销没有变化——`save()` 两次的中位数差 0.05 ms，小于各自的 p90 / 最大值波动；② 新增路径的绝对成本约 0.14 µs / 次保存，触发频率 = 用户保存设置的次数；③ 没有新的系统调用 / 网络 / 磁盘 / 线程（`save()` 原本就要写盘，这次只是多 5 次 `dict.pop`）；④ 内存无增长。

## 五、第二轮实机运行记录

- **真实数据 × 新代码（副本，不碰原文件）**：把三份真实配置（连同 `config-slot-0.json`）复制进临时目录，用工作区的 `Config.save()` 处理：

  ```
  dsh-pet-standalone:            顶层键 137 → 129 | 删除 8：hotkey_open_chat + 7 个语音引擎键 | 值有变化的现行键 0
  dsh-pet-standalone-webm-chat:  顶层键 140 → 131 | 删除 9：hotkey_open_chat, voice_chime_tts_fallback + 7 个语音引擎键 | 值有变化的现行键 2（agent_link / chat：既有的 D124 清理，与本笔无关）
  dsh-pet-standalone-webm:       顶层键 138 → 129 | 删除 9：同上 | 值有变化的现行键 0
  ```

  现行语音键 `voice_chime_tts_backend` / `voice_chime_voice` / `voice_chime_pitch` / `voice_chime_rate` / `voice_chime_volume` 三份都在。
- **本机三份真实文件的清理**（桌宠未运行——先确认没有 `dsh-pet-standalone*` / `whale-pet*` / `-m pet` 进程）：不启动桌宠去触发保存（那会连带跑一遍其它的归一化与迁移），而是**按行精确删除**——三份文件都是 UTF-8、CRLF、2 空格、一键一行，目标行形状恰好是 `"键": 值,`。先演练（dry run）再执行；每份先备份成同目录的 `config.json.bak-20261221-retired-keys`（已存在就中止），同目录临时文件 + `os.replace` 原子替换。结果：`6964 → 6654`、`8070 → 7723`、`6875 → 6528` 字节；**逐字节复核**「备份原文删掉那几行 == 现在的文件」三份均为 True，纯 CRLF 保持。清完的顶层键数（129 / 131 / 129）与上面「新代码处理副本」的结果一致。
- **边界与失败路径**：真实文件只做「按行删除」，不经过 `save()`（理由见上）——所以 `save()` 这条路的失败行为由测试覆盖：退役清单被清空时两条用例重新变红（第六节的「断言有效性」）；本机文件的失败保护 = 演练先行、备份已存在即中止、目标行形状对不上即中止、写入前后各校验一次。

## 六、第二轮测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed |
| 聚焦（先红） | `pytest -q tests/test_config_instance.py`（未改实现） | 2 failed——`AssertionError: 盘上的旧键被清掉 … Left contains 5 more items` |
| 聚焦（后绿） | 同上（改实现后） | 10 passed |
| 断言有效性 | 临时把 `*_RETIRED_VOICE_ENGINE_KEYS` 换成 `*()` 再跑，然后还原 | 注入缺陷：2 failed；还原：2 passed |
| 配置相关族 | `pytest -q tests/test_config_*.py tests/test_settings_reset_defaults.py tests/test_hotkeys.py` | 229 passed（30.9 s） |
| 全量 | `python scripts/run_parallel_suite.py`（并发 8） | 367 文件 / 7394 条：**7379 passed / 0 failed / 15 skipped / 0 errors**（282.0 s）；本笔新增 2 条 |
| 文档纪律 | 全量之后补跑：引用 README / AGENTS / 台账 / INDEX / 安装器脚本 / 版本号的 39 个测试文件 + `test_pr_report_discipline.py` + `test_config_instance.py`；`python scripts/ledger_index.py --check` | 1476 passed / 1 skipped（168.2 s）；32 轮 / 226 段一致 |

## 七、第二轮已知限制与后续

- **盘上还有一大批同类旧键，这次没动**。用同一套办法盘点三份真实配置（复制后 `Config` 加载，比较「盘上有、内存里没有」的顶层键）：清理前 `dsh-pet-standalone` 34 个、`-webm-chat` 43 个、`-webm` 35 个；本轮清掉其中 8 / 9 / 9 个，**还剩 26 / 34 / 26 个**。剩下的全是 fork 已退役的上游功能留下的：`dynamic_island` / `island_*` / `spawn_inherit_dynamic_island`（灵动岛）、`music_*` / `foobar_*`（音乐）、`game_fps_*`、`balance_tier_*` / `agent_cost_enabled` / `balance_refresh_minutes`（余额档位）、`chat_memory_*`（本地记忆，红线 2 已删）、`cursor_hidden_passthrough`、`harness_autostart` / `harness_launch_target`、`quick_launch_apps`、`spawn_scale` / `spawn_inherit_size`、`quiet_also_on_fullscreen`、`network_probe_interval_seconds`、`golden_spin_*`、`voice_chime_use_plugin_tts`。它们同样没人读、同样会被 `save()` 原样写回。**没有一并处理**：这些目录可能是上游版共用的，「不认识的键一律删」需要用户裁定；裁定后在 `save()` 里按白名单清理即可（实现点 = 第三节说的那条路）。
- 清理只对「保存」生效：从不打开设置保存的用户，旧键会一直留在盘上（无害，只是不干净）。

## 八、第二轮风险与回滚

- **影响面**：只有 `save()` 写出的内容多删 5 个键；读取面、内存视图、运行期行为零变化。
- **误删风险**：清单是 7 个确切的键名，相近的现行键有测试钉住。
- **回滚**：`git revert` 即可；已从本机文件删掉的键在各自的 `config.json.bak-20261221-retired-keys` 里，复制回去即可还原。
