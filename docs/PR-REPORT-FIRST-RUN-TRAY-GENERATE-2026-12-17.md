# PR 报告 · 全新安装默认无桌宠：托盘右键生成并起名后出现（4.4.56–4.4.57）

- 日期：2026-12-17
- 版本：`4.4.56` → `4.4.57`
- 台账：工作区 `docs/fork-deltas-archive.md` R23 / 2026-12-17 追加

## 一、核心行为

全新安装（`overlay-active-pets.json` 缺失）打开只出系统托盘，桌面上没有任何桌宠；
用户在托盘右键「生成 / 恢复 slot0」→ 弹「给桌宠起个名字」输入框 → 确认后写入
`character_aliases` 并把 slot0 加入活跃集合、上屏；取消起名则不生成、不写盘。
老用户已有活跃集合文件者不受影响。
（4.4.57 修正：起名只问一次，已有别名时直接沿用不再弹框；桌宠右键「退出」= 退出应用，
保留活跃集合，重开自动恢复桌宠不再要求重新起名。）

## 二、修改文件说明

- `pet/pet_profiles.py`（+3/−3）：`load_active_set` 文件缺失默认从 `(0,)` 改为 `()`；
  同步表格/文档字符串（新装默认无桌宠）。
- `pet/overlay_shell.py`（+31/−3）：新增 `_ask_pet_name()`（`QInputDialog.getText`，最长
  24 字、留空沿用当前显示名）；`_restore_slot0` 生成前先起名，取消即返回；写
  `character_aliases` 后再 `_spawn_slot(0)`；零宠原因文案改为「尚未生成桌宠（托盘右键…）」。
- `pet/app.py`（+29）：legacy 路径新增 `_ask_pet_name()`；`spawn_pet` 在恢复 slot0 前
  先起名（slot0 档案不可用的拒绝分支保持在起名之前），确认后写别名再建窗/入活跃集合。
- `pet/__init__.py`（+1/−1）：`4.4.55` → `4.4.56`。
- 测试：新增 `tests/test_first_run_generate.py`（4 条：overlay 零桌宠、起名生成、取消
  生成、legacy 全链）；更新因默认值变更受影响的既有夹具/断言（10 个测试文件：显式给
  夹具落 slot0 活跃或改缺失默认断言），含 `tests/test_pet_profiles.py` 与
  `tests/test_overlay_spawn_state.py` 的缺失默认断言 `(0,)`/`[0]` → `()`/`[]`。

## 三、实现要点

- 底层「零活跃宠」本来就是合法状态，空宠托盘、`spawn_pet`/`_restore_slot0` 与恢复窗
  均已有；本次只改**首次默认**与**起名步骤**。
- 起名复用现有 `character_aliases`（`Config.set_character_alias`，SlotRoutedConfig 已
  转发到主配置）；不新增配置键，不改红线 8 的设置面。
- 弹窗拆成 `_ask_pet_name()` 以便 headless 测试打桩；模态框不进入无头测试路径。
- 取消（`ok=False`）时不写活跃集合、不改别名、不建 sprite。

## 四、性能分析

- 新增运行时开销：零（不在启动/周期路径）。仅用户点击托盘生成时多一次模态输入框，
  一次 `save_active_set` 原子写（数百字节）；不新增线程、网络、常驻内存。
- 反而省掉全新安装首启的主宠 MovieLibrary 创建/首帧预热（`_build` 不再 `if 0 in
  remembered` 进 `_spawn_slot(0)`）；`test_v2_empty_builds_no_pet` 已钉住零宠时
  tick 定时器不启动。
- 测试证据：新增用例 4 passed；受影响切片 150 + 55 + 221 + 825 + 8 + 14 等全绿；
  ruff 净。全量 `scripts/run_full_suite.py` 两次在既有 Windows 原生崩溃点中断
  （`frameseq_clip._on_worker_retired` / `test_requested_regressions` 设置窗，均为已知
  Windows 单进程堆腐蚀问题，见 `scripts/ci_shards.py` 说明），未得到干净全量汇总；
  `scripts/ci_shards.py` 分片定位到 3 个真实失败并全部修复（`test_overlay_spawn_state`
  1 条、`test_library_shared_media` 2 条，均为旧默认断言/夹具），修复后单文件复跑全绿。

## 五、实机运行记录

- 环境：Windows 10 x64、Python 3.11.9（项目 `.venv`）、PySide6、`QT_QPA_PLATFORM=offscreen`。
- overlay：`tests/test_first_run_generate.py::test_overlay_fresh_install_starts_with_tray_only`
  构造真 Config + 缺失活跃集合 → `shell.sprite is None`、`shell.tray is not None`、托盘
  菜单含「生成 / 恢复 slot0」。
- 真实 `QInputDialog.getText` 打桩返回 `("小鲸", True)` 调 `_restore_slot0()`：sprite 上屏、
  `cfg.character_alias("shenshen") == "小鲸"`、活跃集合 `(0,)`；返回 `("", False)` 时
  sprite 仍为 None、活跃集合仍空。
- legacy：`test_legacy_fresh_install_tray_only_then_generate_with_name` 经 `AppShell.start()`
  零桌宠只建托盘，`spawn_pet()` + 起名打桩后 `_create_ui_with_character_fallback` 被以
  `shenshen` 调一次、别名与活跃集合落盘。
- 真实桌面托盘模态弹窗在无头环境无法自动点击，上述以 QInputDialog 打桩 + 真实托盘
  菜单动作/路径覆盖；真机手测待用户重启桌宠后点一次托盘「生成 / 恢复 slot0」确认。

## 六、已知限制

- 名字使用现有角色显示名别名（全局按角色 id 存），不是独立的「桌宠名字」字段。
- 零桌宠时 overlay 透明全屏窗仍存在（逐像素穿透，无 sprite 时全部点穿透），桌面交互
  不受影响；不新增可见窗口。

## 七、后续修正（4.4.57）

用户真机反馈：「退出后，每次打开都需要设置名字，而且设置名字时显示的是给 shenshen
起个名字，应该是给桌宠起个名字」。

- **根因 1（退出后重开零桌宠）**：legacy 单窗右键「退出」走 `PetWindow._request_quit →
  on_exit_window → PetInstance._request_exit_window → AppShell._on_window_exit_requested`，
  slot0 分支把 0 从活跃集合移除并落盘 `[]`（等于「退出这只」），且进程留在托盘；下次
  启动读空集合 → 零桌宠 → 再点托盘生成又要起名。现 `_request_exit_window` 在单窗
  （`len(shell.instances) <= 1`）时改为 `request_app_quit()`（退出应用），**保留活跃集合**，
  下次启动自动复活主宠；多窗时仍只收口本窗。托盘逐只「退出这只」路径不变（明确关宠）。
- **根因 2（每次都弹起名框）**：即使活跃集合被清（如点过「退出这只」），再生成也会重复
  弹框。现 overlay `_restore_slot0` 与 legacy `spawn_pet` 在生成前先查 `character_alias(cid)`：
  已有别名直接沿用、不再询问；从未起名才弹框并写 `character_aliases`。
- **文案**：起名对话框提示由 `给 {cid} 起个名字：` 改为 `给桌宠起个名字：`（overlay 与
  legacy 两处）；右键「重命名角色」同步改为 `给桌宠起个名字（留空恢复默认）：`
  （window.py 与 sprite_menu_facade.py）。
- **测试**：`tests/test_first_run_generate.py` 由 4 条增至 8 条——新增对话框文案不含
  `shenshen`、overlay/legacy 已有别名不再询问、legacy 单窗「退出」走退出应用且保留活跃
  集合。切片 `test_first_run_generate + test_slot0_lifecycle + test_single_pet_close_entry +
  test_no_pet_startup_notice + test_overlay_spawn + test_single_process_spawn` **97 passed**；
  overlay/菜单/会话回归 10 文件 **447 passed / 1 skipped**；ruff 净。版本 4.4.56 → 4.4.57。
