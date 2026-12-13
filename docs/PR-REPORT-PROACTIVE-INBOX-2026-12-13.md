# PR 报告 · 主动唤醒桌宠半（取件轮询器 + 气泡 / 朗读呈现，whale.48）

- 日期：2026-12-13
- 版本：`4.4.0-whale.48`
- 基线：`0adf366f`（D135 一致性收口，whale.47）
- 前置：工作区设计稿决策表 **R26**（推翻 D7「主动搭话不做」）；插件侧同轮改动（`pet-suite` 的 `src/proactive.ts`、`POST /pet/v1/proactive/claim`）
- 台账：工作区 `docs/fork-deltas-archive.md` R26
- 命名辨析：上游说的 `proactive` 是「主动识屏」；本报告的「主动唤醒」是另一回事，桌宠侧文件名带 `proactive_inbox`，不恢复上游的 `pet/proactive/`

## 一、核心特性

在 DSH 插件设置「鲸鱼娘 → 聊天配置 → 主动唤醒」里勾选的桌宠对话，隔一阵她会主动说一句。
**调度与生成都在 DSH（唯一大脑）**：到期时插件在该对话自己的会话里让她说一句，桌宠对话的那一句进插件的「待取件」。
桌宠侧只做两件事——**取件**（`POST /pet/v1/proactive/claim` 轮询，取走即从插件侧移除）与**呈现**（头顶气泡 + 按需朗读投喂）。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 取件轮询器 | 有桌宠对话开着主动唤醒时 5s 一次，没有时 60s 一次；失败翻倍退避（20 倍封顶）并留痕 |
| 2 | 呈现 | 头顶气泡 8s + 来源徽标「主动搭话」；投喂现有朗读队列（受桌宠「念出回复」开关控制） |
| 3 | 双闸 | `chat` 模块激活 ∧ DSH 启用才建；同步点与 live 轮询器逐一对应（启动 / 设置页关闭 / 外部配置热更新三处） |

**红线 / 不变量**：聊天窗不动（红线 6：不写本地历史、不往开着的窗里插话）；配置全在插件（红线 8：桌宠不新增设置项）；已取到却没呈现的消息必须留痕（红线 7）。

## 二、修改文件说明（6 文件改动 + 3 新文件）

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/proactive_inbox.py` | 新增 273 行 | 取件器主体：`ProactiveInbox`（`poll_cycle` / `drain` / `start` / `stop` / `discard_pending`）、`_ProactivePollWorker`、`_coerce_items`、卡住线程的残留名单 `_STUCK_WORKERS` 与 `_reap_stuck_workers`。实现要点见第三节 |
| `pet/chat/dsh_backend.py` | +24 | `DshProvider.claim_proactive()`：POST `/pet/v1/proactive/claim`，回 `{enabled, items}`（非字典项丢弃）；HTTP 404（旧版插件没有这个端点）当作没开、不抛 |
| `pet/app.py` | +87 | `_proactive_inbox_wanted()`（双闸）、`_ensure_proactive_inbox()`、`_release_proactive_inbox()`、`_sync_proactive_inbox()`、`_present_proactive()`；三处同步点紧跟 live 轮询器（`start()` / `_modern_settings_finished` / `_apply_external_config_change`），构造函数里与 live 同样按双闸直接建；退出路径与测试收口各释放一次 |
| `pet/live_relay.py` | +30 / −2 | **顺带修的既有缺陷**（与主动唤醒无关，评审时可单独取舍）：`stop()` 等不到轮询线程时不再 `deleteLater()`，与取件器同一份修法；`STOP_WAIT_MS`、`_STUCK_WORKERS`、`_reap_stuck_workers`。缺陷与证据见第三节末、第四节 3 |
| `pet/__init__.py` | 1 / 1 | `4.4.0-whale.48` |
| `README.md` | +2 | whale.48 说明 |
| `tests/test_proactive_inbox.py` | 新增 448 行 | 19 条，清单见第六节 |
| `tests/test_chat_dsh_backend.py` | +46 | 假服务端加 claim 路由；+3 条（取件回包 / 404 当没开 / 缺键形状） |
| `tests/test_live_relay.py` | +96 / −1 | +2 条，守 `pet/live_relay.py` 那处顺带修（卡住的线程不被析构 / 在运行中的事件循环里停机） |
| `scripts/bench_proactive_inbox.py` | 新增 254 行 | 性能实测脚本（第四节数字的来源，同一条命令可复测） |

**未改动（看起来相关但故意没动）**：`pet/settings*.py`（红线 8）；`pet/chat/` 的聊天窗与本地历史（红线 6）；功能模块卡（挂在现有 `chat` 模块下，不新增卡）；live 轮询器的轮询请求超时仍是通用 30s（见第七节）。

## 三、实现要点

- **线程模型照 live 轮询器**：`ProactiveInbox`（QObject，住 GUI 线程）持轮询逻辑与队列；`_ProactivePollWorker`（QThread）只做「周期调 `poll_cycle()`」，有货时经 `arrived` 信号交回 GUI 线程 `drain()`——气泡与朗读必须在主线程。`poll_cycle` / `drain` 可同步驱动，测试不起线程、不出网。
- **快 / 慢轮询由插件决定**：响应里的 `enabled`（= 插件那边有桌宠对话开着主动唤醒）决定下一轮 5s 还是 60s。桌宠侧不读任何主动唤醒配置。
- **连接配置变了就地重建 provider**（保存连接后一轮内生效），与 live 轮询器同口径。
- **取件请求自带 `x-pet-client-id`，本身就是桌宠在线心跳**——插件据此判断「桌宠在线才为她生成」，所以取件器不看总开关、常驻。
- **终审自查修掉的缺陷（停机时析构在跑的线程；两个轮询器都有）**：`stop()` 原样照抄 live 轮询器——`worker.wait(3000)` 之后不管结果就 `deleteLater()` 并返回。取件 / 轮询请求的超时是通用 30s，连接被黑洞时线程会卡在请求里远超 3s；而延后删除在**事件循环的下一拍**执行，析构一条还在跑的线程触发 Qt 致命断言，进程中止。真机上的触发场景：宿主连接被黑洞时关 DSH 开关（设置页的槽函数里调 `stop()`，事件循环继续转）。修法：等不到就不 `deleteLater()`、不丢引用，把线程挂到模块级名单 `_STUCK_WORKERS` 上，请求返回后它自己退出，下一次 `stop()` 收走；同时留一条告警。取件器另补一处红线 7：停机之后才回来的那次取件若带回了消息，没机会呈现了，必须留痕并清掉。
- **复现这条的坑（留给后来者）**：`stop()` 之后不跑真正的事件循环是复现不出来的——丢掉线程的最后一个 Python 引用、让解释器直接收尾、调一次 `processEvents()`，三种写法进程都活着。只有在**正在运行的事件循环内部**停机（或之后的会话收尾把延后删除派发出去）才会中止。所以守这条的用例用 `QEventLoop` 实转（且必须先有 `QApplication`，否则主线程没有事件派发器、`exec()` 变成空转）。

## 四、性能分析与验证（三份证据）

**方法（可复现）**：

```
cd vendor/dsh-pet-indesktop
QT_QPA_PLATFORM=offscreen python scripts/bench_proactive_inbox.py
```

环境：Windows 10（10.0.26300）x64 / Python 3.11.9 / PySide6 6.12.0 / 宿主无界面；脚本自己清掉代理环境变量（`DshProvider` 走全局 `urlopen`、遵守 `http_proxy`，不清的话回环请求会绕道代理——实测带着代理 p50 是 2.85ms，清掉后 0.74ms）。

| 指标 | 实测 | 归属 |
|---|---|---|
| 空响应解析 `_coerce_items([])` | p50 0.2µs / p99 0.5µs（n=200,000） | 新增 |
| 单条解析 `_coerce_items([1 条])` | p50 0.8µs / p99 1.7µs（n=200,000） | 新增 |
| 一轮空轮询 `poll_cycle()`（进程内，不出网） | p50 0.8µs / p99 2.1µs（n=100,000） | 新增 |
| 一轮取件 + 呈现 1 条（`poll_cycle()`+`drain()`） | p50 2.3µs / p99 7.3µs（n=50,000） | 新增 |
| `claim_proactive()` 真实 HTTP 往返（本机桩服务，直连） | p50 0.74ms / 均值 1.49ms / p99 11.9ms（n=300） | 新增 |
| 每次请求体积 | 约 171 字节（请求体 `{}`） | 新增 |
| 操作系统线程数：起前 / 运行中 / 停后 | 5 / 6 / 5 | 新增 1 条 QThread，停后回收 |
| `stop()` 耗时 | 199.3ms | 新增 |
| 队列 1000 条消息的峰值内存 | 345,666 B（≈ 346 B/条，含构造这 1000 条响应字典本身，是上界） | 新增 |
| 模块导入自耗时（`-X importtime`，5 次取最小） | 1.87ms（只算模块体；PySide6 与 dsh_backend 桌宠启动时已加载） | 新增 |

**结论**：

1. **稳态开销**：之前为 0（没有这个轮询器）；现在 DSH 启用且 `chat` 模块开着时常驻——没开主动唤醒 60 次/小时，开着 720 次/小时。CPU 每轮进程内不到 2.1µs（p99），其余是等网络；按慢桩 p99 11.9ms × 720 次 ≈ 8.6 秒/小时，平均不到单核 0.25%（真实宿主是 Node，比 Python 桩快，属上界）。
2. **新增路径的绝对成本与触发频率**：一次取件 = 一次回环 HTTP POST（约 171 字节请求、约 50 字节空响应），每 5s 或 60s 一次；一条消息的呈现成本与 live 回复同阶（同一个气泡宿主、同一条朗读队列）。
3. **系统调用 / 网络 / 磁盘 / 线程**：+1 条常驻 QThread（停后回收）；网络 = 每 5s/60s 一次 HTTP POST；磁盘 = 无（不写任何文件）。
4. **内存与缓存**：建取件器前后 RSS 变化在 0.5MB 内（噪声量级）；队列每条 ≈ 346 B，且插件侧每条对话同一时刻最多 1 条待取件（上一条没取走不会再生成），队列长度 ≤ 勾选的桌宠对话数（≤ 4），不会堆积。

### 1. 单测 + 受影响面

```
tests/test_proactive_inbox.py                          19 passed
tests/test_live_relay.py                               35 passed
tests/test_chat_dsh_backend.py                         50 passed
三份合跑（-p no:cacheprovider）                         104 passed in 15.67s
ruff check（pet tests scripts）                        All checks passed
```

### 2. 全量回归（清空本机代理变量后，最终树）

```
env -u http_proxy -u https_proxy -u all_proxy QT_QPA_PLATFORM=offscreen python -m pytest -q
7073 passed, 15 skipped, 19 warnings in 836.01s (0:13:56)      exit 0
```

收集 7088。相对上一基线 7047 passed / 15 skipped 是 +26，逐项对得上：取件器 19 + DSH 后端 3 + live 轮询器 2 + PR 报告纪律 2（本报告带来两条参数化用例）；跳过数不变。这轮全量跑在最终树上（含本报告、INDEX 登记与性能脚本），跑完只回填了本节的数字。

### 3. 断言有效性（停机缺陷：新旧版本对照）

在**正在运行的事件循环里**停机、轮询线程卡在请求里（独立进程，各跑新旧两个版本）：

```
主动唤醒取件器  修复前：stop() returned after 3.00s
                        QThread: Destroyed while thread '' is still running      exit 127
                修复后：留痕告警 → stop() 3.00s 返回 → ALIVE ×5 → DONE            exit 0
live 轮询器     旧版（git HEAD 的模块）：同「修复前」                            exit 127
                修复后：同上                                                      exit 0
```

守这条的用例（两个文件各一条 `test_gate_close_inside_a_running_loop_survives_a_stuck_thread`）在新代码下通过；若回归，看到的不是 failed 而是 pytest 进程直接中止。

## 五、实机运行记录与待实机

**本机真实环境上的用户可见行为尚未验证**，原因：用户正在运行的桌宠是 17:19 启动的旧代码（早于本次改动），DSH Web 宿主里的插件也还没重启到新版；重启宿主 / 桌宠须用户操作，不擅自重启。以下是能自动给出的证据，全部是**离屏 / 本机桩**，不是真机：

```
离屏真实 AppShell(app, config) + 真实取件线程 + 本机桩服务端
（临时用例，未入库；系统钥匙串与朗读器换成替身——set_chat_settings 在口令为空时
 会删钥匙串里的 dsh/token，不替换就会动到真实口令）：
  [smoke] bubble host = _EmptyPetHost, stable = True
  [smoke] claims = 1
          shown = [('冒烟：这是一条主动消息', {'duration_ms': 8000, 'subtitle': '主动搭话'})]
          feeds = [{'text': '冒烟：这是一条主动消息', 'source': 'proactive:pet-ai'}]
  [smoke] 收尾后仍在跑的 QThread: []；取件器线程已结束: True
  1 passed in 1.03s                                                     exit 0
  DSH 关闭的外壳：proactive_inbox is None；_sync_proactive_inbox() 之后仍是 None
```

冒烟里的气泡宿主是 `_EmptyPetHost`：外壳只构造、没走 `start()`，此时 `_bubble_host()` 落在兜底宿主上；真机 `start()` 之后是 overlay 壳，`show_bubble` 契约相同（live 回复走同一个访问器）。朗读投喂在真实 `_present_proactive` 里走到了（`source` = `proactive:pet-ai`）。

待实机（重启 DSH Web 与桌宠后）：

- 勾选一条桌宠对话 → 几秒内冒泡（徽标「主动搭话」），「念出回复」开着时朗读；
- 设置里关掉 DSH 开关 → 取件线程停；再开 → 重建；
- 退出桌宠不留线程（任务管理器里 python 进程消失）；
- 宿主没开时启动桌宠：日志按退避节奏出现「主动唤醒取件失败」，不刷屏，桌宠其余功能照常。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed |
| 聚焦 | `pytest -q tests/test_proactive_inbox.py tests/test_live_relay.py tests/test_chat_dsh_backend.py` | 104 passed |
| 全量 | `QT_QPA_PLATFORM=offscreen python -m pytest -q` | 见第四节 2 |
| 报告纪律 | `pytest -q tests/test_pr_report_discipline.py` | 含于全量 |
| 断言有效性 | 独立进程对照脚本（新旧版本各一） | 见第四节 3 |

`tests/test_proactive_inbox.py`（19 条）：取到就入队且按序呈现 / 空响应静默 / `enabled` 切换快慢轮询 / 脏数据丢弃 / 单条呈现失败不丢队列 / 失败退避封顶并留痕、恢复后回正常 / DSH 未启用静默等待 / 连接配置变了重建 provider / 停机时没呈现的留痕 / 真线程起停 / **停机时卡住的线程不丢引用、自己退出后收走** / **在运行中的事件循环里停机不崩** / **停机后才取回的消息留痕并清掉** / 外壳双闸 / 气泡徽标 + 朗读投喂 / 没朗读器也冒泡 / 朗读失败不影响气泡 / 同步点跟双闸 / 同步点与释放点跟 live 轮询器逐一对应。

## 七、已知限制与后续

- **自动朗读不带会话号，用的是未指定档时的默认音色**（**已由 whale.49 解决**，见 `PR-REPORT-TTS-SLOT-CHAIN-2026-12-13.md`；下面是当时的事实）：「念出回复」这个进程级朗读器（`chat_reply_voice.py` 的 `ChatReplyReader`）把句子送进音频通道时调的是 `_speak_chat_reply(sentence)`，不带会话号，插件按「未绑定档」口径选 TTS 绑定——不是这条对话所属档的音色（D64 档级绑定只有聊天窗里手动点「朗读」那条路会带会话号，D98）。主动消息本身知道自己的会话；要按档的音色念，需要让朗读队列的句子带上会话号（连同普通回复、直播回复一起），未在本轮做。
- **聊天窗开着时不实时追加这一句**：重开窗时从 DSH 拉的历史里能看到（红线 6）。
- **30 分钟没来取，插件作废这条消息**（晚了再说就不对了）；桌宠离线期间不生成——插件在桌宠不在线时不起回合。
- **宿主连接被黑洞时，停轮询器会先等 3 秒再放行**（`STOP_WAIT_MS`）；卡住的那条线程随请求超时（通用 30s）自行退出，期间不析构它。这是修掉致命断言之后的取舍，两个轮询器同口径。
- **`chat` 模块是 pinned 模块**（`feature_activation.is_active("chat")` 恒 True），所以双闸在实际运行中由 DSH 开关单独决定；保留模块闸是为了与 live 轮询器同一口径，将来 `chat` 不再 pinned 时不用改这里。

## 八、风险与回滚

- **影响面**：+1 条常驻线程；DSH 启用时每 5s/60s 一次 HTTP POST。DSH 不可达时按退避节奏每次失败记一条 error 日志（60s×2ⁿ，封顶 20 分钟），不刷屏。
- **开关**：桌宠侧无新增设置项（随 DSH 开关与 `chat` 模块）；总开关、间隔、免打扰、勾选哪些对话全在插件设置。
- **配置迁移**：无新增键、无落盘状态（队列仅在内存）。
- **回滚**：`git revert` 本提交即可，无残留；插件侧已生成没人取的待取件 30 分钟后自行作废。`pet/live_relay.py` 那处顺带修是独立的一个文件改动，不要它就单独还原该文件与 `tests/test_live_relay.py` 的两条用例，不影响主动唤醒。
