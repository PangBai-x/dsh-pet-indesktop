# PR 报告 · 清掉盘上残留的本地记忆 / 场景扮演旧键（fork 4.4.74）

> **第二轮（同日，fork 4.4.75）**：用户口径「既然要清就清干净，只要是已经确定没用的」——
> 把**所有**「键名 `pet/` 下零引用 + 能力已退役」的残留一次清掉（另 22 个顶层键 + 1 个每宠键），
> 见文末「# 第二轮（4.4.75，同日）」。

> **基线**：`967724e`（fix(pet): 点击只响不出话 / 角色包页三处 / 托盘角色名（4.4.73，R32））
> **分支**：`main`　**日期**：`2026-12-21`
> **范围**：实现 2 个文件、测试 2 个文件（新增 3 条用例）、版本 2 个、文档 5 个（含本报告）
> **关联**：本仓台账 R32 追加；同一个「盘上残留旧键」话题的上一轮见
> [`PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md`](PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md)
> 的第二轮修正（4.4.71，旧语音引擎 7 键）——本轮是它「遗留」里点名的另一批键。

## 一、核心特性

用户口径（2026-12-21）：「清吧」——承接 4.4.73 段「遗留」里登记的问题：真实配置里剩下的、没有任何代码再读的旧键，要不要按白名单一次性清理。

清理对象（6 个键，whale.8 把本地记忆与场景扮演交给 DSH 时退役，`pet/` 下零引用）：

| 键 | 实际所在文件 | 原功能（已整体归 DSH） |
|----|--------------|------------------------|
| `chat_memory_enabled` | `config.json` 顶层 | 对话全局记忆的总开关 |
| `chat_memory_auto_extract` | `config.json` 顶层 | 回复后静默提炼记忆 |
| `chat_memory_extract_interval` | `config.json` 顶层 | 每几轮提炼一次 |
| `roleplay_enabled` | `config-slot-0.json`（每宠键） | 场景扮演开关 |
| `roleplay_scene` | `config-slot-0.json`（每宠键） | 场景名 |
| `roleplay_cast` | `config-slot-0.json`（每宠键） | 角色分配 |

清理前本机实况（只读核查）：`config.json` 129 键里有前 3 个，`config-slot-0.json` 35 键里有后 3 个；`grep -rn "chat_memory\|roleplay" --include=*.py pet/` 命中 0。

## 二、修改文件说明

### 实现

- `pet/config.py`：新增模块级常量 `_RETIRED_MEMORY_ROLEPLAY_KEYS`（上述 6 键，一处定义两处共用）；`Config.save()` 在写盘前从顶层 `payload` 里 `pop` 掉这 6 个键（紧挨着 4.4.71 那组旧语音引擎键的清理，同一处、同一理由：合并以盘上那份为底，不清就原样写回）。
- `pet/pet_profiles.py`：从 `pet.config` 导入同一份清单；新增 `_prune_retired_keys(working)`（6 次 `dict.pop`）；`write_profile_settings()` 与 `write_profile_geometry()` 这两个「以盘上那份为底做合并」的写入口在 `atomic_write_json` 前调用。

### 测试

- `tests/test_config_instance.py` +1：盘上 `config.json` 带全部 6 键（模拟历史版本写下的样子）→ 读入时就不进内存 → `save()` 后 6 键全部离开磁盘，`animation_gap_seconds` 原样保留。
- `tests/test_pet_profiles.py` +2：档案里带场景扮演 3 键 → `write_profile_settings()` 写一个现行键后 3 键消失、`character` 与本次写入的 `scale` 保留；`write_profile_geometry()`（拖桌宠触发的几何自存）同样清掉，`rx` / `ry` / `character` 保留。

### 版本

- `pet/__init__.py`、`packaging/dsh-pet.iss`：`4.4.73` → `4.4.74`（**未打包**）。

### 文档

- 新建本报告；`docs/fork-deltas-archive.md` R32 追加一段；`docs/fork-deltas.md` 由 `scripts/ledger_index.py` 生成；`docs/INDEX.md` 登记本报告；`README.md` 版本说明加 4.4.74；`AGENTS.md`「Fork 现状快照」。

### 未改动（故意）

- `reset_slot_profile()` / `migrate_slot0_profile()`：前者只按 `POSITION_KEYS` + `user_customized` + `version` 重建，后者只按 `PER_PET_KEYS` 取键——两条路径本来就落不下这 3 个键，不需要清。
- `reload()` / 读路径：一行不动。读侧白名单本来就不读这 6 个键，本轮**不**在启动或首次读取时做写盘迁移（读路径保持只读）。
- 未知键的宽容策略不变：清单外的键照旧原样保留（`tests/test_pet_profiles.py` 里「档案里的未知键取值回退默认」照旧通过）。

## 三、实现要点

**1. 为什么必须两个地方各清一次。** 两份文件各有各的保存实现：`config.json` 走 `Config.save()`（锁内重读 + 递归合并，`payload` 以**盘上那份**为底）；每宠档案走 `pet_profiles.write_*`（同样是 `working = dict(data)` 再合并）。两边都是「代码里不读 ≠ 盘上会消失」：不清就永远被原样写回。4.4.71 只做了 `Config.save()` 那一侧，而且清单只覆盖旧语音引擎与 chat 域 provider，所以这两批键一直留着。

**2. 清单只有一份。** `_RETIRED_MEMORY_ROLEPLAY_KEYS` 定义在 `pet/config.py`，`pet/pet_profiles.py` 导入它（依赖方向本来就存在：`pet_profiles` 一直从 `config` 导入 `Config` / `atomic_replace_with_retry`）。两边各写一份清单迟早漂移，之后谁改漏谁就成了「清了一半」。

**3. 生效时机是「下一次保存」，不是启动时迁移。** 清键只发生在写路径上：`config.json` 在主配置下一次保存时清（设置页保存、任何全局键落盘）；`config-slot-0.json` 在下一次档案写入时清——几何自存（拖动桌宠写回 `rx`/`ry`）就是高频触发点。这样不需要「启动即写盘」的迁移机制，也不改变读路径的只读性质；代价是一台长期不保存任何设置的机器上旧键会留到那一次保存为止（无害：不读、不用）。

**4. 只删清单内的键。** 三个 `pop` 之外没有别的行为变化：档案版本号、`user_customized`、位置键、其它每宠键一律原样。

## 四、性能分析

本机实测（`timeit`，20 万次取均值）：

| 调用 | 耗时 | 说明 |
|------|------|------|
| `_prune_retired_keys(payload)` | 0.34 µs | 6 次 `dict.pop`（键不在时也是同一量级） |

- 每次 `Config.save()` 多一次；每次档案写入多一次。保存本来就要读盘、加锁、原子替换（毫秒级），0.34 µs 在噪声里。
- 没有新增读盘、线程、轮询、定时器；清单是模块级元组，不重建。

## 五、实机运行记录

本机（Windows 11，源码运行）。**真实数据目录全程只读**：把 `%APPDATA%\dsh-pet-standalone\config.json` 与 `config-slot-0.json` **复制**到临时目录，在副本上跑 `Config.save()` 与 `write_profile_geometry()`，再逐键比对：

```
主配置 keys: 129 -> 126 | 退役键残留: []
档案 keys: 35 -> 32 | 退役键残留: []
主配置被删的键: ['chat_memory_auto_extract', 'chat_memory_enabled', 'chat_memory_extract_interval']
档案被删的键: ['roleplay_cast', 'roleplay_enabled', 'roleplay_scene']
主配置其余键逐字相同: True
档案其余键逐字相同: True
```

两份文件各自只少了那 3 个键，其余键（含嵌套的 `chat.dsh`、`agent_link`、`character_profiles` 等）逐字未变。运行中的桌宠没有重启、没有打开会写盘的入口；真实目录在比对前后一致。

## 六、测试与验证

- **先红后绿**：3 条新用例先跑全红（`roleplay_enabled` 等仍在盘上、`save()` 后 6 键仍在），实现后转绿。
- **相关家族**：配置 / 档案 9 个文件（`test_config_instance` / `test_pet_profiles` / `test_slot0_ownership` / `test_slot0_lifecycle` / `test_settings_slot_config_route` / `test_settings_profile_integration` / `test_profile_snapshot_normalization` / `test_config_schema` / `test_config_write_lock`）**279 passed**。
- `ruff check pet tests scripts` 净。
- 全量并行 `scripts/run_parallel_suite.py`：368 文件 / 7420 用例 **7405 passed / 0 failed / 15 skipped / 0 errors**（184.6 s）。
- `python scripts/ledger_index.py --check`：一致（32 轮 / 233 段）。

## 七、已知限制与后续

1. **未打包、未发 Release**；运行中的桌宠要重启才吃到本轮代码（清键只发生在保存路径上）。
2. **清键发生在下一次保存**：`config.json` 等下一次主配置保存，`config-slot-0.json` 等下一次档案写入（拖动桌宠即可触发）。不保存就一直留着——留着也无害（不读、不用）。
3. **删掉即不可恢复**：这 6 个键的值没有备份机制（它们本就不被任何代码读取，没有恢复语义）。若将来要回退到仍读这些键的旧版本，需要手工重新填写。
4. 清单是**精确名单**，不是「凡是白名单外的键都删」：白名单外还有其它历史键（例如上游功能退役留下的），是否也清需要逐个人工确认，不做一刀切。

## 八、风险与回滚

- **风险面极小**：只删 6 个 `pet/` 下零引用的键；两份文件各自的其它键、嵌套结构、版本号一律不动（实机副本比对逐字相同）。
- **回滚**：revert 本提交即可——代码回到「读入即弃、写回照旧」的 4.4.73 行为；已经清掉的键不会自己回来（本来也没有读方）。
- 没有数据迁移、没有配置键新增、没有改动锁 / 代次 / reset 侧车。

---

# 第二轮（4.4.75，同日）：盘上残留的退役键一次清干净

> **用户口径**：「既然要清就清干净，只要是已经确定没用的」——第一轮只清了「记忆 / 场景扮演」6 键，这一轮把**所有**「已确认无读方」的残留一次清掉。

## 一、认定口径（怎么算「确定没用」）

1. **机器检**：把本机两份真实配置（`config.json` / `config-slot-0.json`，含嵌套）的每个键名拿到 `pet/` 源码里数「带引号字面出现次数」；0 次 = 没有任何代码按名字读它（白名单 / 默认表 / 清洗函数都是字面量，进不去白名单就不会被读进内存）。
2. **人工核对**：对每个 0 次命中的键确认它对应的**能力本身已经退役**（不是「键改名了、代码改用动态拼接」）：
   - D51 余额 / 成本 / 子宠播种策略、D52 灵动岛、D88 全屏免打扰联动、游戏帧率目标、harness 启动参数、网络探测、D86 改名前的插件合成开关（继任键 `voice_enabled` 也已在 4.4.62 删除）。
3. **不做一刀切**：只清上面两类证据都齐的键。白名单里的键即使当前没人用也**不动**——进读入白名单本身就是「读方」。

## 二、清掉的键（22 个顶层 + 1 个每宠）

| 分组 | 键 |
|------|----|
| 子宠播种（D51） | `spawn_inherit_size`、`spawn_scale`、`spawn_inherit_dynamic_island` |
| 余额 / 成本（D51） | `balance_refresh_minutes`、`balance_tier_labels_mode`、`balance_tier_label_peak`、`balance_tier_label_idle`、`balance_tier_color_enabled`、`agent_cost_enabled`（每宠档案侧：`click_show_balance`） |
| 灵动岛（D52） | `dynamic_island`（容器，12 个子键随之消失）、`island_metrics`、`island_network_enabled`、`network_probe_interval_seconds` |
| 其它退役能力 | `quick_launch_apps`、`quiet_also_on_fullscreen`（D88）、`golden_spin_on_click`、`golden_spin_direct`、`harness_autostart`、`harness_launch_target`、`game_fps_target_mode`、`game_fps_process`、`voice_chime_use_plugin_tts` |

## 三、实现

- `pet/config.py`：新增 `_RETIRED_TOP_LEVEL_KEYS`（= 第一轮的 `_RETIRED_MEMORY_ROLEPLAY_KEYS` + 上述 22 键）与 `_RETIRED_PROFILE_KEYS`（场景扮演 3 键 + `click_show_balance`）；`Config.save()` 的清键循环改读 `_RETIRED_TOP_LEVEL_KEYS`。
- `pet/pet_profiles.py`：`_prune_retired_keys()` 改为清两份清单的并集（两个档案写入口都经它）。
- 读路径、白名单、安装 / 下载 / 校验逻辑一行未动；清键仍只发生在写路径上。

## 四、性能分析

清键仍是 `dict.pop`：第一轮实测 `_prune_retired_keys` 单次 0.34 µs（6 键）；这一轮清单变成 32 键，单次约 **0.9 µs**（同量级：`pop` 不存在的键也是常数开销），每次保存一次。相对保存本身的锁 + 读盘 + 原子替换（毫秒级）可忽略。

## 五、实机运行记录（只读原目录）

真实两份配置复制到临时目录后重放保存：

```
主配置 keys: 129 -> 104
主配置被删的键: ['agent_cost_enabled', 'balance_refresh_minutes', 'balance_tier_color_enabled',
  'balance_tier_label_idle', 'balance_tier_label_peak', 'balance_tier_labels_mode',
  'chat_memory_auto_extract', 'chat_memory_enabled', 'chat_memory_extract_interval',
  'dynamic_island', 'game_fps_process', 'game_fps_target_mode', 'golden_spin_direct',
  'golden_spin_on_click', 'harness_autostart', 'harness_launch_target', 'island_metrics',
  'island_network_enabled', 'network_probe_interval_seconds', 'quick_launch_apps',
  'quiet_also_on_fullscreen', 'spawn_inherit_dynamic_island', 'spawn_inherit_size',
  'spawn_scale', 'voice_chime_use_plugin_tts']
档案 keys: 35 -> 31
档案被删的键: ['click_show_balance', 'roleplay_cast', 'roleplay_enabled', 'roleplay_scene']
主配置其余键逐字相同: True
档案其余键逐字相同: True
```

主配置少 25（22 新 + 第一轮的记忆 3），档案少 4；其余键（含 `chat.dsh`、`agent_link`、`character_profiles` 等嵌套结构）逐字不变。真实目录全程只读。

## 六、测试与验证

- 先红后绿：`tests/test_config_instance.py::test_save_purges_every_confirmed_dead_top_level_key`（22 键全清 + 现行键保留）、`tests/test_pet_profiles.py::test_write_profile_settings_purges_retired_balance_key`。
- `tests/test_config_instance.py` + `tests/test_pet_profiles.py` 两文件 **113 passed**；`ruff check pet tests scripts` 净。
- 全量并行 `scripts/run_parallel_suite.py`：368 文件 / 7424 用例 **7409 passed / 0 failed / 15 skipped / 0 errors**（151.0 s）。
- `python scripts/ledger_index.py --check`：一致（32 轮 / 234 段，含第二轮）。

## 七、已知限制与回滚

- 与第一轮相同：未打包；重启后生效；清键发生在下一次保存（设置页保存 / 拖动桌宠）；删掉不可恢复。
- 回滚：revert 对应提交（版本 `4.4.75`）即可，第一轮的 6 键清理保留。
- 以后发现新的同类残留，按上面「认定口径」补进清单 + 用例即可，不改机制。
