# PR 报告 · 统一 `dsh web`：DSH 桌面端整体出局与双支持折衷清理（whale.6）

> **基线**：`5b8c3d20`（feat(pet): 语音输入交互改版 whale.5）
> **分支**：`main`　**日期**：2026-11-24
> **范围**：30 个文件（实现 10、测试 18、文档 2；不含工作区文档与本报告）
> **关联**：工作区台账 D41；设计稿 D14 / §17-17 / D26（2026-11-24 最终裁定）

## 一、核心特性

用户 2026-11-24 最终裁定：**不再考虑 DSH 桌面端，Windows/Linux 统一只走 `dsh web`**。
此前为「同时兼顾 web 与桌面端」保留的双目标启动、桌面端安装/进程探测、19387 端口、
desktop profile 桥接安装、设置页桌面端选项与菜单入口全部删除；已实现功能按单宿主
重新审查，未实现项（M4 TTS 等）不再为桌面端设计。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 启动目标收窄 | `harness_launch_target` 只认 `auto/service/web`；存量 `desktop` 归一化回 `auto`（= service） |
| 2 | 桌面端探测删除 | 注册表安装探测、进程枚举、`_spawn_desktop`、`_SELF_LAUNCHED_KIND`、`unsupported` 状态全删 |
| 3 | 在线探活收窄 | 端口候选 `{3080,38080,19387}` → `{3080,38080}`；删桌面端进程在线旁路 |
| 4 | 桥接安装面收窄 | `_real_profiles()` 排除 `desktop` profile，不再向桌面端装/卸 `@dsh-pet/bridge` |
| 5 | 菜单/设置收口 | 右键与托盘删「启动桌面端界面」；设置页删「桌面端界面」项与平台置灰逻辑 |

**红线 / 不变量**：桌宠只拉起/收口 `dsh web` 服务；DSH 桌面端即使安装并在运行，
也不探测、不拉起、不终止、不改 profile。手动「启动 dsh web 界面」仍不受联动门控。

## 二、修改文件说明

### 实现（10 文件，`pet/` +64 / −323）

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/harness_launcher.py` | +18 / −235 | 删 `desktop` 目标全部实现：`DESKTOP_SUPPORTED`/注册表探测（`_strip_icon_index`、`_desktop_exe_from_registry`、`_display_name_matches`）、`desktop_install_path`、`desktop_processes/running`、`_spawn_desktop`、`_SELF_LAUNCHED_KIND` 与「kind=desktop 只登记不杀」分支、`launch_harness` 的 desktop/unsupported 分支与 GUI 文案。`LAUNCH_TARGETS=("auto","service","web")`；docstring 同步为单目标。**为什么**：这些路径只为桌面端存在，删除后启动/收口语义单一（not-found/error 两类失败）。 |
| `pet/app.py` | +7 / −12 | 菜单删「启动桌面端界面」；`_maybe_autostart_harness` 文档与 cancel_check 注释去桌面端描述。**为什么**：自启只可能拉起服务；桌面端 GUI 不会因自启弹出。 |
| `pet/context_menus/shared.py` | +2 / −5 | 右键 Harness 子菜单删桌面端启动项，启动只剩 web。**为什么**：入口与已删除目标对齐，避免点了无效。 |
| `pet/config.py` | +4 / −3 | `harness_launch_target` 白名单去掉 `desktop`；注释说明存量值回落 auto。**为什么**：加载期归一化是旧配置的迁移点。 |
| `pet/settings_pet_controls.py` | +8 / −25 | 两句平台分流文案（`HARNESS_TARGET_HINT_DESKTOP/UNSUPPORTED`）合并为单一 `HARNESS_TARGET_HINT`；`harness_target_hint()` 去参数。**为什么**：能力删除后不再需要平台分支，文案也不再提桌面端。 |
| `pet/modern_settings_dialog.py` | +14 / −31 | 下拉删「桌面端界面」项、`_harness_desktop_available`、置灰/tooltip、保存前 desktop 能力门；显示与保存仅保留「存量 desktop → auto」回落；「随桌宠启动」行说明去掉桌面端句；删未用 `harness_mod` 导入。**为什么**：永久不支持的能力不创建控件（SETTINGS-CHANGE-GATES §4）。 |
| `pet/settings_widgets.py` | +2 / −2 | `ModernSelect` 置灰注释去掉「非 Windows 桌面端界面」举例。**为什么**：该举例已不存在，留着误导。 |
| `pet/agent_link/dsh_state.py` | +4 / −4 | 端口候选删 19387；docstring 只描述 web 候选。**为什么**：桌面端 host 已出局，继续探测纯属浪费。 |
| `pet/agent_link/__init__.py` | +4 / −5 | `_probe_online` 删「端口全 miss 时看桌面端进程」旁路；`_real_profiles()` 排除 `desktop` profile。**为什么**：① 在线判定只认 web 端口，不依赖 OS 进程枚举；② 桥接安装/卸载绝不触碰桌面端 profile。 |
| `pet/__init__.py` | +1 / −1 | `4.4.0-whale.6`。 |

### 测试（18 文件，+89 / −538）

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_harness_launcher.py` | +12 / −298 | 删 11 条桌面端探测/拉起/不杀用例；新增「已删除符号不存在 + desktop 回落 service」。 |
| `tests/test_harness_ownership.py` | +8 / −95 | 删双目标自启用例；保留「已有实例判定交给 launcher」「auto 只起服务不开浏览器」；清理 `_SELF_LAUNCHED_KIND`。 |
| `tests/test_harness_lifecycle.py` | +9 / −9 | 子菜单/托盘/close_on_trigger 断言由四项改三项。 |
| `tests/test_requested_regressions.py` | +28 / −87 | 桌面端置灰/可选两条合并为「项删除 + 存量/程序化 desktop 不落盘」；hint 单文案；行 hint 接线去参数化。 |
| `tests/test_agent_link.py` | +6 / −7 | `_real_profiles` 用例加入 desktop 目录并断言被排除；删在线旁路 monkeypatch。 |
| `tests/test_agent_link_subtraction.py` | +3 / −7 | 删旁路替身；端口候选静态断言改为 `{3080, 38080}`。 |
| `tests/test_dsh_state.py` | +3 / −3 | 19387 由「必须在」改为「必须不在」。 |
| `tests/test_config_schema.py` | +4 / −4 | `desktop` 加入非法值回落用例。 |
| `tests/test_agent_settings_hot_reload.py` | +1 / −2 | 允许端口集去掉 19387。 |
| `tests/test_sprite_menu_parity.py` | +3 / −2 | Harness 子菜单三入口（启动/重启/停止）与模态父断言同步。 |
| 其余 8 个测试文件 | 各 −1/−5 | 删 `desktop_process_running` 替身、19387 文档句、菜单四项期望；`test_menu_layout`/`test_tray_icon_ready`/`test_settings_ia_first_cut` 同步三项与单文案。 |

### 文档（2 文件）

| 文件 | 增删 | 改动 |
|---|---|---|
| `docs/SETTINGS-CHANGE-GATES.md` | +28 / −0 | 新增「删除桌面端自启目标」变更记录（准入/契约/准出五条）。 |
| `docs/INDEX.md` | +1 / −0 | PR 报告存档登记。 |

工作区侧另有：设计稿 D14/§17-17/D26、`docs/DEVELOPMENT.md`、`docs/服务器部署教程.md` v0.3、
`AGENTS.md`、`docs/fork-deltas.md` D41、`docs/INDEX.md` 登记（2026-12-17 起台账与桌宠文档均在本仓内）。

## 三、性能分析

方法：`python - <<'PY'`（`.venv` Python 3.11，Windows 10.0.26300）逐项 `time.perf_counter()`；
端口探活用本机确定关闭的高位端口模拟「DSH 全离线」周期（回环连接在本机必等满
`is_running(timeout=0.5)`），每组 n=7 取中位数。**样本量小，用于暴露量级，不作基准门槛。**

| 指标 | 实测 | 归属 |
|---|---|---|
| 旧探活周期（3 个关闭端口） | **1501.6 ms**（min 1500.6 / max 1504.3） | 既有热路径（每 3s 一次） |
| 新探活周期（2 个关闭端口） | **1001.4 ms**（min 1000.3 / max 1001.8） | 同上 |
| 每周期节省 | **500 ms（−33.3%）**；占 worker 线程每 3s 的 50% → 33% | 新增收益 |
| pnpm CLI 启动（`pnpm --version`） | **76.8 ms**（min 75.7 / max 133.8），n=3 | 桥接安装每次每 profile 的固定成本下限 |

逐条回答：

1. **稳态开销**：在线时（3080 有监听）探活首个端口即短路，实测单次 3.0 ms，新旧无差异；
   离线时每 3s 的探活占用从 1.5s 降到 1.0s，worker 线程空出 0.5s。
2. **新增路径成本与频率**：本轮只删路径，无新增定时器/线程/网络/磁盘；探活频率不变
   （`_ONLINE_PROBE_EVERY_N_POLLS=2` × `_POLL_INTERVAL_S=1.5`）。
3. **系统调用**：`pet/harness_launcher.py` 不再含 `winreg` 注册表枚举、`EnumProcesses`/
   `OpenProcess` 进程枚举；`_probe_online` 不再枚举 OS 进程。桥接安装少一个 profile 的
   pnpm 调用与 package.json/lock 写入（每次安装至少省 76.8ms 起的进程启动，实际 `add/remove` 更高）。
4. **内存/缓存**：删 `_SELF_LAUNCHED_KIND` 字典（每自拉起 pid 一条）；无新增缓存。

## 四、实机运行记录

本机 Windows（非 CI、非 mock）：

1. **desktop profile 回退核验**：`package.json` / `cordis.patch.yml` / `pnpm-lock.yaml`
   从 `.bak-2026-11-24` 恢复；`node_modules/dsh-pet-suite` 链接删除；构建产物中
   `pet-suite-core` 计数 **0**（桌面 bundle 不再含插件）。
2. **端口实测**（真实回环）：
   ```
   3080  -> True    3.0 ms（本机 dsh web 正在监听）
   38080 -> False 500.3 ms
   19387 -> False 500.9 ms（桌面端未监听；已从候选删除）
   ```
3. **符号与 profile 实测**：`dir(pet.harness_launcher)` 中 `desktop*` 符号为空；
   `agent_link.dsh_state.candidate_ports() == [3080, 38080]`；
   `agent_link._real_profiles()` 在本机（desktop profile 仍存在）返回
   `['pet-probe', 'web']` —— desktop 被排除。
4. **设置页**：离屏 Qt（`QT_QPA_PLATFORM=offscreen`）打开真实 `ModernSettingsDialog`：
   下拉无 `desktop` data 项；存量 `desktop` 配置显示为「自动（仅服务，不开界面）」，
   保存后落盘 `auto`（`test_requested_regressions` 实跑）。

**无法自动验证**：真实带窗热键/麦克风与本轮无关；本轮无新增用户交互能力，故未做带窗点按。

## 五、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet/` | All checks passed |
| 聚焦（启动/收口/菜单） | `pytest -q tests/test_harness_launcher.py tests/test_harness_ownership.py tests/test_harness_lifecycle.py` | 94 passed |
| 聚焦（状态/配置/联动） | `pytest -q tests/test_dsh_state.py tests/test_agent_link_subtraction.py tests/test_agent_settings_hot_reload.py tests/test_config_schema.py tests/test_dsh_mid_attach_done.py tests/test_g2_event_delivery.py` | 192 passed |
| 聚焦（Agent Link 全量） | `pytest -q tests/test_agent_link.py` | 250 passed |
| 聚焦（菜单/回归） | `pytest -q tests/test_sprite_menu_parity.py tests/test_chat_dsh_backend.py tests/test_chat_subsystem.py tests/test_chat_thinking_web_search.py tests/test_pack_download.py tests/test_pack_e2e.py`（清空代理） | 287 passed, 1 skipped |
| 聚焦（设置/菜单/回归） | `pytest -q tests/test_requested_regressions.py tests/test_settings_ia_first_cut.py tests/test_settings_scope_notes.py tests/test_menu_layout.py tests/test_tray_icon_ready.py tests/test_interaction_identity_ambiguity.py tests/test_final_interaction_regressions.py` | 224 passed, 1 skipped |
| 全量（拆分跑法） | 见下方 | 见下方 |

### 全量回归（拆分跑法，清空本机代理变量后）

```
pytest -q --ignore=tests/test_chat_themes.py   8661 passed, 16 skipped (20m14s)
pytest -q tests/test_chat_themes.py            20 passed
合计 8681 passed / 0 failed / 16 skipped
```

> 首轮直接全量 29 failed：28 条是本机 shell 的 `http_proxy` 把 `127.0.0.1`
> 请求送代理（chat/pack 的本地 fake server 全部 503，清代理后全绿），1 条是
> 本轮漏改的 `test_sprite_menu_parity`（桌面端入口已删，断言仍写四项；已同步
> 为三项后通过）。另 `test_chat_themes.py` 直接并入全量会在
> `test_all_builtin_themes_resolve` 触发 Qt `Fatal Python error: Aborted`
> （与 D37 基线相同的已知拆分跑法），故单跑。

## 六、已知限制与后续

- 存量 `harness_launch_target=desktop` 只在加载/显示/保存时回落 auto；不做一次性
  重写磁盘（无需迁移动作，任何一次保存即固化）。
- DSH 桌面端若仍在运行，桌宠不会结束它（本轮只保证不探测/不拉起/不装插件）。
- M4 TTS 等未实现项一律按单 `dsh web` 宿主设计，不再保留桌面端适配分支。