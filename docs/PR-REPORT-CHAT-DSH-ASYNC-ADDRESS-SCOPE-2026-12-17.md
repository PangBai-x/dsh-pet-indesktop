# PR 报告 · AI 对话 DSH 同步不卡界面 + 会话按 DSH 地址隔离（4.4.58）

- 日期：2026-12-17
- 版本：`4.4.57` → `4.4.58`
- 台账：工作区 `docs/fork-deltas-archive.md` R23 / 2026-12-17 追加

## 一、核心行为

用户口径：
1. 即便 DSH 地址是错的或 DSH 没启动，打开 AI 对话也不该卡死；此时里面应该没有对话；
2. 地址换成另一个有效地址后，`127.0.0.1:3001` 的对话应消失，显示新地址的对话。

- 打开 AI 对话窗口立即返回，不再在 GUI 线程做任何 DSH HTTP 请求；DSH 元数据
  （会话映射 / 绑定档 / 历史 / 换档探测）全部在后台线程预取，GUI 线程只应用结果。
- 连不上 DSH（地址错 / 没启动 / 超时）时：只展示**当前 DSH 地址**曾经成功缓存过的
  对话（离线降级，红线 7 不静默）；换过的新地址 / 从没连过的地址没有同地址缓存 →
  显式空态「DSH 未连接，暂时没有对话 + 连接失败原因」，不拿旧地址缓存充数。
- 在设置里改 DSH 地址（或口令/启用开关）：旧地址的投影与当前展示立即作废，连接中
  显示「正在连接 DSH…」；连上后侧栏只列新地址会话、当前会话绑到新地址当前档；
  换回旧地址时旧地址缓存仍保留在磁盘，不删除。

## 二、修改文件说明

- `pet/chat/dsh_sync.py`（新增，~170 行）：后台预取工具——
  `DshPrefetch`（记录调用结果/异常）、`live_session_ids`、`prefetch_sync`（开窗/刷新：
  list_sessions → resolve(force=False) → fetch_history(bound)，必要时补 force 路径）、
  `prefetch_slot_check`（换档探测：resolve(force=True) + 换档后的 resolve/历史/映射）、
  `PrefetchedDshProvider`（把预取结果伪装成 provider，GUI 回放零网络，未预取的调用
  显式抛 `DshBackendError` 绝不补发网络）。
- `pet/chat/widgets.py`（+约 280 行）：
  - `_sync_from_dsh()` 拆成调度器 + `_sync_from_dsh_now()`；真实 `DshProvider`
    （`uses_network=True`）走后台线程预取，完成信号 `_dsh_prefetch_done` 回 GUI 后
    用 `PrefetchedDshProvider` 复用原同步逻辑；测试/本地替身仍同步执行。
  - `_check_slot_change()` 同上拆成调度器 + `_check_slot_change_now()`；发送路径
    `send_message()` 在后台换档探测未完成时记 `_slot_check_send_pending`，探测完
    自动 `_send_message_now()` 续发。
  - `refresh_settings()` 检测 DSH 连接指纹（enabled/base_url/token/entry）变化：
    作废旧投影/在飞快照、立即切到新地址缓存视图，避免把旧地址对话留在屏上。
  - 空态/降级：`_dsh_degraded()`、`_dsh_scope()`、`_dsh_scoped_cached()`、
    `_dsh_gate_text()`；`_load` / `_refresh_sessions` / `_apply_session_controls`
    按「当前地址缓存」展示，空则显式空态；`_show_dsh_unavailable` 只清展示不删缓存。
- `pet/chat/models.py`（+8 行）：`ChatSession` 新增持久化字段 `dsh_base_url`
  （仅非空时落盘，纯本地旧文件格式不变），本地缓存副本按 DSH 地址归属。
- `pet/chat/dsh_backend.py`（+2 行）：真实 `DshProvider` 增加类属性
  `uses_network = True`，供聊天窗区分真实 HTTP 后端与测试替身。
- `pet/config_write_lock.py`（+约 15 行）：`_open_lock_fd` 在 Windows 上对并发首次
  创建锁文件的瞬时 `PermissionError`（EACCES，另一方刚 `O_CREAT` 完）重试 3 次
  （5ms 间隔），仍失败才按 `ConfigWriteError` 上报 `lock-unavailable`；修复分片
  全量里 `test_pet_profiles` 两条真并发用例偶发 `lock-unavailable`（打开锁文件即
  死、未进入等锁轮询）。
- `pet/__init__.py`（+1/−1）：`4.4.57` → `4.4.58`。
- 测试：新增 `tests/test_chat_dsh_async_sync.py` 5 条（构造聊天窗不阻塞 GUI 且失败
  空态不展示旧缓存；换有效地址旧对话消失、显示新地址对话、换连不上地址为空；真实
  provider 带 `uses_network` 标记；同地址离线仍显示该地址缓存、从未连过的新地址为空；
  发送前换档探测异步完成后自动续发到新档会话）；`tests/test_config_write_lock.py`
  增 1 条（Windows 锁文件首次创建 EACCES 重试）；`tests/test_pet_profiles.py`
  活跃集合缺失默认改为空（4.4.56/4.4.57 遗留同树改动）。

## 三、实现要点

- **卡死根因**：旧 `ChatWindow.__init__` 在 GUI 线程同步调用 `_sync_from_dsh()` →
  `list_sessions` + `resolve_session` + `fetch_history`，单请求超时 30s；Windows 回环
  拒绝连接约 2s/次，日志实测 03:36:29→31→33→35 连续两组（构造 + 首次激活）共约
  16s 无响应；窗口激活/发送前换档探测还会再堵。
- **不重写原同步语义**：后台线程只负责按原调用顺序预取结果，GUI 线程在
  `PrefetchedDshProvider` 上原样跑 `_sync_from_dsh_now` / `_check_slot_change_now`，
  分支、日志、落盘、迁移行为保持一致，仅把网络调用拿掉。
- **地址隔离**：会话缓存原先按 `dsh_session_id` 全局匹配，离线降级会列出所有本地
  缓存（含旧地址对话）。现在每条 DSH 缓存副本带 `dsh_base_url`；投影按当前地址过滤
  live id，离线降级只列当前地址缓存，当前地址没有缓存即空态。升级后旧缓存首次成功
  连接时由 `_sync_sessions_from_dsh` 自动补打当前地址标记。
- **不删用户数据**：换地址/连不上只清内存展示，磁盘旧会话文件保留（红线 6）。
- **异步发送**：换档探测改成后台后，发送入口先挂起（输入框内容保留、显示「正在确认
  当前会话…」），探测完成自动继续发送；测试替身仍同步返回，原有断言不变。

## 四、性能分析

- GUI 线程网络调用从「开窗 2–3 次串行 HTTP + 激活 1–2 次」降为 **0 次**；最坏情况
  （地址不可达、30s 超时）下开窗耗时从 ~30–90s 降到窗口构造本身（测试实测
  <0.05s，阻塞假 provider 用例 <1s 阈值通过），后台线程 daemon 不阻塞退出。
- 后台预取仍为一次开窗 2–4 个请求（list → resolve → history，必要时补 force 路径），
  请求总量与旧实现持平；同后端在飞同步有合并，重复激活不叠加请求。
- 地址隔离只增加会话读过滤与一个 JSON 字段写入（数百字节级），无额外线程/常驻内存。
- 验证：新增 5 passed；聊天/DSH 相关切片 `test_chat_*.py test_dsh_*.py
  test_file_interpret.py test_screen_capture_ask_dialog.py test_proactive.py
  test_requested_regressions.py` **655 passed / 2 skipped**；`test_chat_subsystem +
  test_chat_voice_buttons + test_chat_timeline_scroll + test_chat_themes`
  **177 passed / 1 skipped**；`test_chat_session_cache_compat + test_chat_dsh_backend +
  test_chat_service + test_config_instance + test_chat_window_lifecycle` **89 passed**；
  `test_settings_process_isolation + modern_settings* + config_instance + quick_chat*`
  **54 passed**；`test_config_write_lock.py` **21 passed**；`test_pet_profiles.py`
  **98 passed**（两条真并发用例连续 6 轮均过）；ruff 净。
- 分片全量（`scripts/ci_shards.py`，4 片）：首轮 shard 1 **1827 passed / 4 skipped**、
  shard 2 **1349 passed / 6 skipped**、shard 3 **2 failed / 2088 passed / 3 skipped**
  （失败即上述两条 Windows 锁文件创建竞态）、shard 4 **1867 passed / 2 skipped**；
  修复锁竞态并补测试后重跑 shard 3：**2090 passed / 3 skipped**（exit 0）。合计
  **7134 passed / 15 skipped / 0 failed**（含新增的 6 条测试；`test_config_write_lock.py`
  新增 1 条计入 shard 1）。

## 五、实机运行记录

- 环境：Windows 10 x64、Python 3.11.9（项目 `.venv`）、PySide6、`QT_QPA_PLATFORM=offscreen`。
- 异步不阻塞：`test_open_chat_does_not_block_gui_and_unreachable_shows_empty` 用
  带 `threading.Event` 的假后台卡住 `list_sessions`，构造 `ChatWindow` 耗时 <1s 且
  立即返回；`_dsh_pending=True` 时侧栏 0 条、空态显示「正在连接 DSH…」；放行并抛
  `DSH 连接失败` 后：侧栏 0 条、0 气泡、空态含「DSH 未连接」，磁盘旧缓存文件仍在。
- 换地址：`test_switch_dsh_address_replaces_conversations_and_unreachable_is_empty`
  从 A 地址（显示「来自 A 的对话」）改到 B 地址（`refresh_settings`）→ 连接期间旧
  内容立即收起，完成后当前会话 `s-b`、气泡「来自 B 的对话」；再改到连不上的 3999
  端口 → 侧栏 0 条、0 气泡、空态「DSH 未连接」。
- 同地址离线：`test_same_address_offline_shows_scoped_cache_but_wrong_address_is_empty`
  3001 同步成功后模拟 DSH 停止（同地址失败）→ 离线仍显示「来自 3001 的对话」；
  改为从未连过的 3999（同样失败）→ 空态，不拿 3001 缓存充数。
- 真机手测待用户重启桌宠到 4.4.58 验证：未启动 DSH 时右键打开 AI 对话应立即弹出、
  不再转圈卡死；启动 DSH 后应显示 3001 会话；在设置里改地址到另一台有效 DSH 后
  应切换为新地址会话。

## 六、已知限制

- 经典聊天窗（`chat_ui_style=classic`）与快速对话气泡不参与 DSH 四入口会话投影，
  仍沿用本地会话缓存；本次只改现代 AI 对话窗口（默认样式）。
- 4.4.58 之前的旧本地缓存没有 `dsh_base_url` 标记：升级后需要成功连接一次当前
  地址才会自动补标，之后同地址离线才会显示该地址缓存；未补标前离线显示为空。
