# PR 报告：DSH 连不上时 AI 对话不再残留缓存对话 + 切换对话走后台拉历史不卡 GUI（fork 4.4.78）

> **基线**：`6ed9ce3`（docs(pet): 记录 v4.4.77 打包与 Release 发布（4 资产）…）
> **分支**：`main`　**日期**：2026-12-22
> **范围**：5 个文件（实现 4、测试 1）+ 本报告与台账/README/INDEX 文档
> **关联**：4.4.58 的 DSH 同步后台预取（`docs/PR-REPORT-CHAT-DSH-ASYNC-ADDRESS-SCOPE-2026-12-17.md`）

## 一、核心特性

用户反馈（2026-12-22）：「dsh在连不上时，AI对话里的对话还在，没有消失，在切换不同对话的时候会卡住不动甚至卡死」。

| # | 问题 | 修法 |
|---|---|---|
| 1 | DSH 连不上时侧栏仍列同地址缓存对话、消息区仍渲染缓存消息（与空态文案「DSH 未连接，暂时没有对话」自相矛盾） | `_refresh_sessions` 降级分支与 `_load` 降级分支一律清空/显式空态：侧栏清空、标题「暂无会话」、消息区只显示「正在连接 DSH…」/「DSH 未连接，暂时没有对话 + 原因」；磁盘缓存文件保留不删，重连后由投影恢复 |
| 2 | 切换对话卡住/卡死 | 根因：`select_session` 在 GUI 线程同步调用 `_apply_dsh_history` → `provider.fetch_history` → 真实 HTTP（`REQUEST_TIMEOUT = 30s`；Windows 回环拒绝也要约 2s），DSH 连不上或慢时整窗冻结。改为后台线程预取历史（`prefetch_history` + 新 `_session_fetch_token` + `_dsh_prefetch_done` 的 `history` 分支），GUI 线程零网络；离线时 `select_session` 直接返回（侧栏本就无会话可点） |

**红线 / 不变量**：

- 本地缓存文件只清展示、不删用户数据（红线 6）；重连后投影/历史会从 DSH 恢复。
- 真实 HTTP 后端（`uses_network=True`）GUI 线程零网络；测试/本地替身（无该标记）仍同步执行，既有测试语义不变。
- 连点/再切会话时旧历史结果按 `_session_fetch_token` 丢弃；连接面变更（`refresh_settings`）也作废在飞历史拉取。
- 拉取失败（DSH 刚掉线）立即切空态并后台重对齐一次（`_sync_from_dsh`），DSH 恢复后自动回来。

## 二、修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/chat/dsh_sync.py` | +10 / −0 | 新增 `prefetch_history(provider, session_id, page_size=50)`：把「切到某条会话拉历史」包成 `DshPrefetch`（与 `prefetch_sync` / `prefetch_slot_check` 同模式） |
| `pet/chat/widgets.py` | +100 / −18 | ① `__init__` 新增 `_session_fetch_token`；② `_refresh_sessions` 降级分支：清空侧栏 + `_show_dsh_unavailable()`（不再列同地址缓存）；③ `_load` 降级分支：不再按「有无缓存消息」分流，一律空态；④ `_on_dsh_prefetch_done` 新增 `kind == "history"` 分支（按 token + 当前 session 校验、回放 `_apply_dsh_history`，失败切空态并 `_sync_from_dsh()`）；⑤ `select_session` 降级直接返回 + 调 `_fetch_selected_history`；新增 `_fetch_selected_history` / `_schedule_history_fetch`（真实 HTTP 后端走后台线程，替身同步）；⑥ `refresh_settings` 连接变更时 `_session_fetch_token += 1`；⑦ 相关注释/文档串同步 4.4.78 口径 |
| `pet/__init__.py` | +1 / −1 | `__version__` 4.4.77 → 4.4.78 |
| `packaging/dsh-pet.iss` | +1 / −1 | `#define MyAppVersion "4.4.78"`（UTF-8 BOM + CRLF 保留） |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_chat_dsh_async_sync.py` | +74 / −3 | ① 改写 `test_same_address_offline_hides_conversations_and_recovers_on_reconnect`：在线展示 → DSH 停后侧栏 0 行、无气泡、空态含「DSH 未连接」、磁盘缓存仍在 → 离线 `select_session(cached_id)` 不发网络不切回 → 恢复后对话/侧栏回来 → 换从未连过的地址仍空；② 新增 `test_switching_session_fetches_history_in_background`：后端 `hold` 卡住时 `select_session` 立即返回（< 1s）、后台线程启动、放行后历史覆盖界面；③ 模块 docstring 补 4.4.78 口径 |

### 未改动（故意没动）

- `pet/chat/dsh_backend.py`：`REQUEST_TIMEOUT = 30.0` 与 HTTP 客户端未改（后台线程化后 GUI 不再被其阻塞；发送路径本就在 worker 线程）。
- `pet/chat/dsh_sync.py` 的 `prefetch_sync` / `prefetch_slot_check` / `PrefetchedDshProvider`：沿用既有预取回放机制，未改语义。
- 本地缓存文件格式与 `SessionStore`：未改；离线不删盘上文件。

## 三、实现要点

1. **离线一律空态**：`_dsh_degraded()`（DSH 启用且投影未成功）成立时，`_refresh_sessions` 不再走 `_dsh_scoped_cached` 列表，而是 `_clear_session_list()` + `_show_dsh_unavailable()`（内部清消息行、设空态文案 `_dsh_gate_text()`、标题「暂无会话」）；`_load` 开头同样直接空态返回。此前 `_load` 只在 `not self.session.messages` 时空态，缓存有消息时会把 `_show_dsh_unavailable` 刚清掉的界面又画回缓存对话——这是「对话还在，没有消失」的直接原因。
2. **切会话不阻塞 GUI**：`select_session` 仅对无 `uses_network` 的替身后端同步 `_apply_dsh_history`；真实 `DshProvider` 走 `_schedule_history_fetch`（daemon 线程、共用 `_dsh_net_lock` 串行网络、`prefetch_history` 记录结果、`_dsh_prefetch_done.emit(token, payload)`）。GUI 收到 `kind == "history"`：token 过期或当前会话已变则丢弃；否则用 `PrefetchedDshProvider` 回放 `_apply_dsh_history`（零网络），成功则 `_load/_refresh_sessions/_apply_session_controls/_reset`，失败则 `_show_dsh_unavailable` + `_refresh_sessions` + `_load` + `_sync_from_dsh()`。
3. **降级 guard**：`select_session` 在 `_dsh_degraded()` 时直接 return——即便有程序调用也不切回缓存会话、不发网络。

## 四、性能分析

**方法（可复现）**：`QT_QPA_PLATFORM=offscreen` + 本机 Python 3.11，假后端 `_RemoteFakeProvider` 在 `fetch_history` 里 `hold` 阻塞（模拟 DSH 慢/不可达），连续 5 次 `select_session` 计时（脚本临时运行，不入库）；另跑聚焦测试与全量并行套件。

环境：Windows（本机）、Python 3.11（`.venv`）、`QT_QPA_PLATFORM=offscreen`。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| 切会话 GUI 线程耗时（后端 `fetch_history` 卡住时，5 次） | **3.25 / 5.52 / 4.46 / 4.82 / 4.34 ms**（改前同步路径会阻塞到后端返回：真实 HTTP 连接拒绝约 2 s、不可达超时 30 s） | 新增（修复点） |
| 切会话后台线程数 | 每次切换 1 条 daemon 线程（`chat-dsh-history`），完成后即退；与 `chat-dsh-sync` 同机制 | 新增 |
| 聚焦测试（2 个 DSH 聊天文件） | 23 passed in 4.52 s | 既有 + 新增 |
| 全量并行套件 | 369 文件 / 7435 收集 → 7420 passed / 15 skipped / 0 failed / 0 errors，174.7 s（上轮 4.4.77 为 7434 收集 / 7419 passed / 189.2 s） | 既有基线 + 1 条新用例 |

**结论**：① 稳态热路径开销：未连上时 `_refresh_sessions`/`_load` 直接空态返回，省掉缓存列表构建与气泡渲染，开销更低；② 新增路径：切会话时一次后台 HTTP（与改前同样的请求，只是离开 GUI 线程），GUI 侧只做一次信号派发与历史覆盖，实测 3–6 ms；③ 新增系统资源：切换期间多一条短命后台线程，无新增网络请求次数（改前切会话本来也发一次 `fetch_history`）；④ 内存：无新增长期缓存，`_session_fetch_token` 为整数。

## 五、实机运行记录

**本机真实环境**（Windows 11，本工作区）：

- **全量并行套件**：`QT_QPA_PLATFORM=offscreen .venv/Scripts/python.exe scripts/run_parallel_suite.py` → `[并行全量] 369 个文件 / 7435 条用例；并发 8 … 用时 174.7s（2.9 分钟）；7420 passed, 0 failed, 15 skipped, 0 errors`。
- **静态检查**：`.venv/Scripts/python.exe -m ruff check pet tests scripts` → `All checks passed!`。
- **聚焦**：`pytest -q tests/test_chat_dsh_async_sync.py tests/test_chat_dsh_session_projection.py` → `23 passed in 4.52s`。
- **切会话计时**：如上表，假后端卡住时 `select_session` 3.25–5.52 ms 返回（改前同步阻塞）。
- **边界/失败路径**：离线 `select_session` 不发网络（断言 `provider.calls` 不变）、离线侧栏 0 行 / 0 气泡 / 空态文案、磁盘缓存保留、重连恢复、切从未连过的地址仍空、切会话后台拉取失败切空态（代码路径由 `_apply_dsh_history` 失败分支覆盖）。

**无法自动验证的能力（如实登记）**：

- 真实 DSH 进程停掉/网络断开时的窗口交互体感（本机以 `uses_network=True` 假后端 + 阻塞模拟；未连真实 DSH 服务做断网手工点测）。
- 真实 DSH 下「点侧栏切会话」的最终历史刷新延迟（本地回环应 < 100 ms，未单独实测）。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed! |
| 聚焦 | `pytest -q tests/test_chat_dsh_async_sync.py tests/test_chat_dsh_session_projection.py` | 23 passed in 4.52 s |
| 全量 | `QT_QPA_PLATFORM=offscreen python scripts/run_parallel_suite.py` | 369 文件 / 7435 用例 → 7420 passed / 15 skipped / 0 failed / 0 errors（174.7 s） |
| 台账索引 | `python scripts/ledger_index.py --check` | 见台账段（本报告登记后一致） |

## 七、已知限制与后续

- 离线期间发送消息仍走 `ChatService` worker → `DshProvider.stream` 报 `DSH 连接失败` 显式错误卡（红线 7），不阻塞 GUI；未在离线时禁用输入框（保持「失败显式报错」语义）。
- 切会话时先展示本地缓存页、后台拉到新历史后再刷新（非阻塞的取舍）；若希望切换瞬间清空旧页等新历史，可后续调整。
- 未对真实 DSH 断网场景做自动化端到端（见 §五）。

## 八、风险与回滚

- **影响面**：仅 `pet/chat/widgets.py` / `pet/chat/dsh_sync.py` 的 AI 对话窗离线展示与切会话路径；插件侧、发送流式路径、其它入口（看看屏幕/截图提问/文件解读的发送）未改。
- **配置迁移**：无新增配置键。
- **回滚**：`git revert` 本轮提交即可；无落盘格式变化，本地缓存文件不受影响。
