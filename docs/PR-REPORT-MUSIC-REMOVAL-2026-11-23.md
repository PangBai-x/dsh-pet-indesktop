# PR 报告 · 音乐模块整体摘除（D27，fork whale.1）

> **基线**：`34d810b1`（上游 v4.4.0 main，fork 起点）
> **分支**：`main`（fork 工作树，随 `docs/fork-deltas.md` D27 条目）　**日期**：`2026-11-23`
> **范围**：80 个文件（pet 源码 25 改 + 9 删、测试 39 = 15 删 + 24 改、依赖 1、清理 1（bench 脚本）、docs 4（README/AGENTS/DEV-HANDOVER/INDEX + 本报告））
> **关联**：[fork-deltas.md（workspace 文档）D27 条目](../../../docs/fork-deltas.md)；
> 设计稿 §14.4 D27（workspace：docs/DSH原生人格与多通道-设计稿-v1.0.md）

## 一、核心特性

把上游「音乐」功能域（歌词显示 / 音乐自动唱歌 / 播放器启动联动 / SMTC·WinRT 采样）
从 fork 中整体移除：DSH 原生形态下桌宠是瘦壳，这块功能域在 DSH 侧没有对应角色。
用户可见变化：右键菜单无「音乐」子菜单、设置页「显示与音乐」标签收敛为「显示」、
`config.json` 里 music 9 键不再被读写（旧配置文件里的键原样留在磁盘上，`normalize_enabled`
对未知模块 id 的"不执行但保留"语义覆盖 feature 开关面；数据键为惰性残留，无迁移脚本）。

**红线 / 不变量**：本改动不允许破坏的既有语义——
1. 其余 15 个功能模块的 feature 门控行为不变（gating 快照冻结 / 菜单投影 / 设置页
   未激活不挂出三条链路原样）；
2. 动画链不回归：唱歌续播分支摘除后，动作播完必须照旧走 gap/掷骰链；
3. 退出收口的一步一隔离（缺陷 13/14 防回归）语义不变，只是少了两步；
4. `requirements.txt` 守卫（test_runtime_dependencies）继续成立——摘除 pycaw/winrt
   的同时 `comtypes`（SAPI 语音报时仍消费）改为直接声明，白名单撤条目后测试照绿。

## 二、修改文件说明

`git diff --cached --numstat` 全量 80 文件 **+371 / −15914**（全量回归终跑后又追加一轮清理：bench 脚本删除、README/AGENTS/DEV-HANDOVER fork 注记、两处 docstring 对已删歌词链的表述修正——行为零改动，针对性复跑 chat_reply_voice/architecture 25 passed）执行口径说明：设计稿
原计划「feature 门控先关 → 删除」两步，实际合并为一笔原子改动——门控关闭期的过渡态
（功能域存在但永不激活）正是 gating 测试 `_freeze_all_but("music")` 系列 9 条用例锁住的
行为，终态既然是删除，过渡态测试即为死代码；一笔删净 + 测试同步撤 + 一次全量回归，
语义等价且一次验收（决策已记 fork-deltas.md）。

### 实现（29 文件）

| 文件 | 增/删 | 改动 |
|---|---|---|
| pet/music/（整包 9 文件） | −4509 | detect/foobar/lyric/lyric_controller/now_playing/players/settings/title/`__init__` 整体删除 |
| pet/features.py | 0/42 | 摘 music FeatureSpec（menu_action_ids 9 + config_keys 9）与 MIGRATION_BASELINE 条目 |
| pet/config.py | 3/118 | 摘 `from .music import players`、`_clean_music_player_paths`、music 9 键默认值 / reload 白名单 / `_normalize_pet_settings` 归一化（布尔 3 + foobar 2 + 数值 3 + 路径 1） |
| pet/app.py | 0/39 | 摘 `_MUSIC_PLAYER_WARM_DELAY_MS` / `_warm_music_player_paths` / `_schedule_music_player_warm` 与 UI 就绪调用点 |
| pet/window.py | 1/54 | 摘 `SING_ANIM` 常量、构造期唱歌定时器、show/hide/pause/resume/`_stop_all_timers` 各接线、`_on_anim_ended` 唱歌续播分支、`_check_music_sing` 兼容委托、closeEvent `shutdown_music_lyric` |
| pet/window_alerts.py | 0/115 | 摘 `MUSIC_SING_GRACE_SECONDS` + `start_music_sing_polling` / `_push_browser_media_setting` / `check_music_sing` / `music_sing_grace_seconds` 四函数 |
| pet/window_optional_services.py | 1/82 | 摘 `_music_lyric` 字段 + `install/sync/pause/shutdown_music_lyric` + `set_instrumental_playing` 五方法与 `_effects_on_*` / `match_shutdown` / `sync_optional_services` 调用点 |
| pet/overlay_shell.py | 6/203 | 摘 `_MusicSingChain` + `_sing_anim`、`_init_music_sing` 块（`_switch` / `_is_one_shot_playing` / `set_instrumental_playing` / `_stop_music_sing_polling` / `sync_music_sing`）、歌词宿主四件套、`_wire_host` 的 `sing_continue_provider`、start/_apply/set_pet_visible/退出链各调用步 |
| pet/sprite_behavior.py | 4/55 | 摘 `_sing_anim_name`、`sing_continue_provider` 字段、`_continue_sing` 方法与 ACTS 尾段调用点（唱完照旧走 gap/掷骰） |
| pet/sprite_menu_facade.py | 3/62 | 摘 `_music_host` / `music_service_available` / `_music_lyric` / `install_music_lyric` 宿主面、`_is_music_group` / `_drop_music_group`、`build_sprite_full_menu` 的服务门 |
| pet/context_menus/registry.py | 1/58 | 摘 9 个 add_music_* import、标签/图标映射、`_music_lyric_configured` / `_music_align_ready` 判据、SPECS 9 条 |
| pet/context_menus/shared.py | 3/369 | 摘 `_music_gated` → `_music_player_builder` → 四播放器 add_music_open_* 整块（1112-1468 连续区）与孤儿 import（threading/os/sys/time/QProcess） |
| pet/context_menus/icons.py | 1/1 | icon token 集 `{"sound","speaker","music"}` → `{"sound","speaker"}` |
| pet/modern_settings_dialog.py | 11/44 | 摘 settings_music import、`create_music_player_controls` 调用、「音乐关联」SettingsSection、music 行 claim + 标签装配（`display_music`「显示与音乐」→ `display`「显示」）、保存链 music/播放器路径两段 |
| pet/settings_pet_controls.py | 0/42 | 摘 music 3 控件 + win32 条件 3 控件（foobar）+ 歌词提前量 spin 与 `music.lyric_controller`/`music.title` import |
| pet/settings_default_marks.py | 1/5 | 摘 music 4 键的默认值标记 |
| pet/settings_page_guide.py | 1/5 | 摘「音乐关联」「播放器路径（与标题格式）（高级）」组描述 + docstring 提及 |
| pet/settings_quiet.py / settings_search.py / settings_reset_defaults.py | 4/4 | docstring 中对已删 `settings_music` 的类比提法改为通用表述 |
| pet/menu_templates/modern-default-v1.json | 0/12 | 摘 `music` 子菜单节点（11 叶子 + 分隔线） |
| pet/weather/__init__.py | 1/2 | docstring 摘对 `pet/music_lyric.py`（已不存在的旧路径）的手法引用 |
| pet/settings_widgets.py | 6/2 | `sidebar_content_width` 对 `Ignored` 水平策略同 Expanding 口径（跳过）——配合版本 footer 的 `Ignored` 策略，见「性能分析」§2 |
| pet/modern_settings_dialog.py（版本 footer） | 含上 | footer `setSizePolicy(Ignored, Fixed)`：fork 版本号（`v4.4.0-whale.1`）比 upstream 长，footer sizeHint 187px 会把侧栏从 200px 设计令牌顶到 212px |
| pet/features.py（MIGRATION_BASELINE） | 含上 | music 条目摘除：fork 升级用户不继承不存在的模块；`normalize_enabled` 对旧配置里残留的 `"music"` 走「未知 id 保留不执行」既有语义 |
| pet/__init__.py | 1/1 | `__version__ = '4.4.0-whale.1'`（fork 版本方案，fork-deltas.md） |

### 依赖（1 文件）

| 文件 | 增/删 | 改动 |
|---|---|---|
| requirements.txt | 8/27 | 摘 `pycaw` + `winrt-Windows.{Media.Control,Foundation,Foundation.Collections,Storage.Streams,Media}` 5 条（歌词/SMTC 专属）及其注释块；`comtypes>=1.4`（win32 marker）改为**直接**声明——`pet/tts/sapi.py`（SAPI 语音报时）函数内延迟 import 一直消费它，此前靠 pycaw 的传递关系被 `test_runtime_dependencies.TRANSITIVE_ALLOWED` 白名单覆盖，pycaw 退场后必须显式声明；`psutil` 保留（net_monitor/sys_monitor 消费） |

### 测试（39 文件：删 15 + 改 24）

- **整删 15**：test_music_detect / test_music_lyric / test_music_player_cache /
  test_music_player_detect_refresh / test_music_player_settings / test_music_sing_grace /
  test_music_sing_timer / test_music_title / test_overlay_music_sing /
  test_lyric_agent_priority / test_lyric_sources / test_now_playing_media_type /
  test_now_playing_session / test_now_playing_session_probe / test_firefox_media_session（−8950）。
- **gating（−450）**：摘 `期 3b：music 模块` 整节（`_MUSIC_ACTIONS`/`_MusicPet`/
  `_default_template` 与 9 条用例：投影/布局/唱歌轮询/COM 跳过/overlay 定时器/
  控制器装停/预热/回调早退/自动检测/设置页挂载与写回）；`_cfg_obj`/`_row_mounted`/
  `_domain_page_labels` 保留（voice/file_interpret/AI 域用例仍复用）。
- **menu_layout（−489/+1）**：摘四播放器启动入口节（helper 7 个 + 用例 7 条，含
  `test_saved_user_layout_gains_the_new_player_entries` 的布局回填断言——该断言锁的
  `_merge_future_default_actions` 机制本身有其它用例覆盖，机制未动）；根菜单期望
  清单摘「音乐」；删 `test_music_align_ready_and_callback_routing`。
- **config_schema（−224/+25）**：期望键集摘 9 键；`_dirty_music_cost_config` →
  `_dirty_cost_config`（布尔语义断言保留在 agent_cost_enabled 上）；huge-integer
  用例换 `first_frame_cache_max_mb` / `predict_prewarm_lead_ms`（同为 `_float_or_default`
  钳制键，语义不变）；music_player_paths 5 用例整删（键已不存在）。
- **pet_tabs（+28/−50）**：标签契约 `display_music`「显示与音乐」→ `display`「显示」；
  标签 1 行集收敛为 3 行、无高级组；搜索用例换「桌宠大小 / 整体透明度」两条
  标签 1 查询；保存 round trip 换 `collision_sound_volume`（每宠键，save 端 /100 换算
  已如实断言）。
- **ia_first_cut（+15/−64）/ page_guide（+10/−16）**：音乐关联组、播放器高级组、
  foobar 两行的文案/组序/搜索跳转断言摘除；锚点条门槛用例「3 个区」→「1 个区」。
- **parity（+5/−138）**：MUSIC_LABELS 与音乐子菜单完整性断言、歌词对齐可用性、
  播放器入口、服务门、宿主降级 6 条用例摘除；`CHAT_GATED_LABELS` 保留。
- **其余小改**：conftest（摘 `_no_filesystem_player_scan` autouse 桩——被桩的
  `music_players._search` 已不存在）、lifecycle_gaps（退出链 raiser 目标
  `shutdown_music_lyric` → `_teardown_settings_command_watch`，缺陷 13 语义不变）、
  runtime_dependencies（TRANSITIVE_ALLOWED 摘 comtypes 条目；psutil 专项用例改锚
  net_monitor/sys_monitor）、features（EXPECTED_IDS/batch2 摘 music）、
  window_pause（歌词轮询三件 −53）、chat_reply_voice（lyric 链防回归用例 −5）、
  switch_start（timers 元组摘 `_music_sing_timer`）、architecture（零 Qt 白名单摘
  `music/title.py`；行数预算两文件实测均在预算内，未校准）、config_instance/dead_target/
  memory_trim/overlay_dead_switches/settings_copy_lint/settings_search_aliases（键替换
  与注释清理）、desktop_pet_features（根菜单期望清单摘「音乐」——第一轮全量回归揪出的
  漏改）、update_feature（版本解析改用产品 `updater.version_parts`，whale 后缀安全）。

### 清理与文档（5 文件）

| 文件 | 改动 |
|---|---|
| scripts/bench_music_lyric_align.py | 整删（−174）——被测对象（歌词对齐链）已不存在，运行必 ModuleNotFoundError |
| README.md | 顶部加 fork 说明横幅：音乐域已摘除、涉及段落不适用、设置页标签为「显示」；正文逐段未改（上游文档 rebase 友好） |
| AGENTS.md（vendor） | feature 门控清单摘 music；代理指引段摘 music lyrics + `pet/music/lyric.py` 路径引用，加 fork 注记（直连兜底规则现居 `pet/http_util.py`） |
| docs/DEV-HANDOVER.md | 依赖表 pycaw 行 → comtypes（SAPI 语音报时直接依赖） |
| pet/chat_reply_voice.py + pet/http_util.py | docstring 对已删歌词链的表述修正（守卫语义不变） |

## 三、性能分析

### 1. 启动导入（同机同口径，QT_QPA_PLATFORM=offscreen）

| 指标 | 术前（34d810b1） | 术后 | 变化 |
|---|---|---|---|
| `import pet.app` | 761 ms | 453 ms | **−308 ms（−40%）** |
| sys.modules | 399 | 397 | −2 |
| pet.music 模块 | 2 | **0** | 摘净 |
| winrt 模块 | 0 | 0 | —（此前即未顶层加载） |

注意事项（如实登记）：−40% 为单次测量，含磁盘缓存冷热噪声；方向性结论（启动路径
少 import 一整包 + 两条预热链不再注册）由模块计数变化独立佐证。全量回归后未再复测
第二组数——如需更严格的对比应取 3 次中位，此处不宣称精确值。

### 2. 侧栏宽度回归（fork 版本号引发的意外发现）

whale fork 的版本号使 `版本 v4.4.0-whale.1` 的 QLabel sizeHint 达 187px，把设置侧栏从
设计令牌 200px 顶宽到 212px（`SettingsSidebarPane` 宽度 = max(200, 内容所需)，footer
参与"内容所需"计算）。修复：footer 声明 `QSizePolicy.Ignored` +
`sidebar_content_width` 对 Ignored 策略同 Expanding 口径跳过。修复后实测 200px
（test_settings_visual_hierarchy_uses_shared_product_tokens 直接钉住该回归）。

### 3. 依赖面瘦身

运行时依赖 −6 条（pycaw、winrt×5）；comtypes 从传递依赖转为直接声明（+1）。
打包产物不再携带 winrt-Windows.* 5 个包与 pycaw；SMTC 采样线程、取词线程、
播放器浅扫 daemon 线程在代码层面已不存在（非门控关闭，是零模块）。

### 4. comtypes 仍在启动期加载（上游既有，非本笔引入）

import 追踪显示 `pet/tts/sapi.py:181` 在**类定义期**调 `installed_voices()` 探测系统
语音 → `_ensure_com()` → `import comtypes`（46 个 comtypes 子模块随 pet.app 导入）。
这是上游既有的 provider options 求值时序问题（与 D27 无关，pycaw 时代它同样发生），
已记录但**不在本笔修复**——动它属于 TTS 域的独立改动，避免混入删除刀。

## 四、实机运行记录

1. **本机环境**：Windows 10.0.26300 x64；Python 3.11.9（`F:\code\鲸鱼娘\.venv`，
   PySide6 6.12.0）；`QT_QPA_PLATFORM=offscreen`。
2. **静态检查**：`ruff check pet/ tests/` → *All checks passed!*（0 错误；中途曾报
   30——删除块带来的孤儿 import 与两处误删 helper/常量，全部修复后归零，过程见下）。
3. **受影响面回归**（17 个最重测试文件，2:17）：首跑 9 failed（均与删除相关的断言
   漂移或键替换）→ 修复后 **99 passed / 0 failed**。
4. **全量回归**：`pytest -q`（offscreen）→ 结果见下方登记位（验收口径：相对基线
   **零新增失败**；基线为术前全量 9059 passed / 4 failed / 16 skipped，4 个失败均为
   环境/数据性失败——balance 节日数据 2027 元旦已被 lunar-python 收录（用例钉死
   `date(2027,1,1) is None`）×2 + memory 归档 round-trip 上游既有语义 ×2，与音乐无关）。
5. **导入实测**：术后 `import pet.app` 453ms / sys.modules 397 / pet.music 0 /
   winrt 0（见性能分析）。
6. **GUI 抽验**（offscreen 进程内实测）：`ModernSettingsDialog(include_ai=True)` 侧栏
   200px；「桌宠」域标签 `(display, motion_collision, character_packs)`；默认菜单模板
   JSON 解析通过且无 music 节点（menu_layout 用例全程真实 QMenu 构建）。
7. **未做**（如实登记）：打包产物（PyInstaller 三变体）未重建——依赖面变化
   （−winrt/pycaw，+comtypes 显式）在冻结产物上的实际表现留给下次发版前验证；
   GUI 实机带窗跑（非 offscreen）未做，本笔所有窗口级交互均有 offscreen 单测覆盖。

### 全量回归最终记录（2026-11-23 实测两轮）

| 轮次 | 结果 | 对比基线（9059 passed / 4 failed / 16 skipped，25:39） |
|---|---|---|
| 第一轮（删除后首跑） | 6 failed / 8588 passed / 16 skipped（25:50） | **+2 新增失败**：`test_desktop_pet_features` 根菜单期望清单仍含「音乐」（删块时漏查的本文件）；`test_update_feature` 用例以朴素 `int(seg)` 解析 `__version__`，被 `v4.4.0-whale.1` 炸（产品侧 `updater.version_parts` 逐段取前导数字本就安全，仅该测试自建解析） |
| 第二轮（修复后） | **4 failed / 8592 passed / 16 skipped（26:05）** | **零新增失败**：残余 4 failed 与基线逐一相同（balance 节日数据 ×2 + memory 归档 round-trip ×2，均为环境/数据性失败，与音乐无关） |

两处修复（已入本报告统计）：`test_desktop_pet_features` 期望清单摘「音乐」；
`test_update_feature` 版本解析改用产品 `updater.version_parts`（whale 后缀安全，
测试原意「版本号随发布上涨」保持不变）。
