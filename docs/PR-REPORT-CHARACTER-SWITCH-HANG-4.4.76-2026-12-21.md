# PR 报告 · 切换角色卡死（AppHang）修复：GUI 线程 GC + 配置 watcher 重入保护 + 旧库收口（fork 4.4.76）

> **基线**：`9e296db`（docs(pet): R32 追加——两仓整体排查）
> **分支**：`main`　**日期**：`2026-12-21`
> **范围**：实现 2 个文件、测试 2 个文件（新增 2 条 + 扩展 1 条）、版本 2 个、文档 4 个（含本报告）
> **关联**：外机 2026-12-18 08:21 切换角色 AppHang 取证（`pet-30320.log` 124 行，08:20:59 全屏心跳后中断，事件 1002/1001，无 WER / 无 dump）；4.4.65 引入 `pet-crash-<pid>.log` 启动标记与 faulthandler。

## 一、问题与取证结论

另一台电脑（`E://Program Files\pet-indesktop\`，数据目录 `%APPDATA%\whale-pet-standalone-webm-chat\`，4.4.68 起产物名 `dsh-pet-standalone.exe`）用户报告「切换角色时卡死」：

- 08:21:17 Windows 事件日志：Application Hang（1002）+ WER AppHangB1（1001），P1=`dsh-pet-standalone.exe`；**不是**崩溃（无 Application Error 1000、无 `.dmp`、`pet-crash-<pid>.log` 只有启动头行）。
- 旧实例 PID 30320 的 `pet-30320.log` 124 行，最后一行是 08:20:59 的周期全屏心跳；08:21:19 新实例 PID 22344 冷启动。
- 关键推断：**08:20:59 之后连后台线程的周期心跳也停止** → 主线程不是阻塞在释放 GIL 的等待（文件锁 / `Condition.wait` / `sleep` 等，那些情况下全屏线程仍会继续写日志），而是卡在不释放 GIL 的 Qt/C++ 调用里，符合本仓已知的 **D125 类跨线程 Qt 死锁**（后台线程回收带 Python 覆写的 PySide QObject 时持 Qt 信号槽锁等 GIL；主线程持 GIL 构造/连接 QObject 等同一把锁）。切换角色正是重 Qt 构造点（新 `MovieLibrary` + `PetWindow` + 多个 `FrameSeqClip`/信号连接），且紧接着右键菜单整树销毁（大量 QObject 成为循环垃圾）。

同一路径上还发现两处确定性问题（本机可复现/可测）：

1. **legacy 配置 watcher 重入**：`PetInstance.switch_character()` 先写 `config-slot-0.json`，目录 watcher 若在窗口重建中途（`warm_click_sound_effects` 的 `processEvents` / `win.show()`）派发 `_refresh_legacy_profile_if_changed()`，此时 `inst.win` 还是旧窗（`profile_character` 仍是旧角色），`_apply_legacy_profile(0)` 会判成「外部换角色」→ 递归 `_build_window` 并 `old.close()`。本机用 `processEvents` 模拟实测复现：`calls = [('build','xiaoke',旧窗id), ('apply',0,'shenshen'), ('build','xiaoke',旧窗id)]`。
2. **legacy 热切换未收口旧素材库**：`_build_window` 只 `old_win.hide()` + `deleteLater()`，旧 `MovieLibrary` 被 `_LIVE_MOVIE_LIBRARIES` 强引用永不释放；其预热线程 / 首跑帧序列供给 `QThread` / 已建 clip 全部残留（反复切换累积，旧角色首跑转换还会在后台继续跑）。

## 二、修改文件说明

`git diff --numstat`（实现 + 测试，提交前）：`pet/app.py` +164/−45、`pet/overlay_shell.py` +58/−42、`tests/test_crash_diagnostics.py` +8、新增 `tests/test_character_switch_reentrancy.py` 110 行。

### 实现

- `pet/app.py`
  - 新增 `_install_qt_safe_gc(app, interval_ms=60000)`：在真实 `QCoreApplication` 上 `gc.collect()` 一次后 `gc.disable()`，用 GUI 线程 `QTimer` 每 60s 显式 `gc.collect()`——循环垃圾（含 QObject 循环引用）只可能在 GUI 线程回收，从根上消除 D125 类跨线程 Qt/GIL 互等；引用计数照常即时回收。测试替身（非 `QCoreApplication`）或异常静默跳过。`main()` 在 `_setup_crash_diagnostics` 后调用。
  - 新增 `_arm_hang_watchdog(seconds=8.0)` / `_cancel_hang_watchdog()`：`faulthandler.dump_traceback_later` 由 C 看门狗线程计时（不依赖 GIL），到点把**全部 Python 线程栈**写进同一份 `pet-crash-<pid>.log`。
  - `PetInstance.__init__` 新增 `_switching_character` 标记；`switch_character` 全程置位 + 挂看门狗 + `finally` 清位/取消看门狗/同步 `shell._sync_legacy_profile_signature()`。
  - 抽出 `AppShell._legacy_profile_signature_now()` / `_sync_legacy_profile_signature()`；`_refresh_legacy_profile_if_changed` 在任一实例切换中直接返回；`_apply_legacy_profile` 对切换中的实例返回 True（不读盘、不重建）。
  - `_build_window` 在 `old_win.hide(notify=False)` 后调用旧窗 `lib.shutdown()`（幂等，自带 pause_warm / 取消供给 / clip 收口 / 预热责任交接），再 `deleteLater`。
- `pet/overlay_shell.py`
  - `switch_character` 全函数挂看门狗（懒 import `app` 模块的 `_arm_hang_watchdog`，异常降级），`finally` 取消；主宠切换补一行 `logging.info("overlay: 切换角色 %s -> %s", ...)`（此前 overlay 切换无任何日志，卡死时无法判断进行到哪一步）。

### 测试

- 新增 `tests/test_character_switch_reentrancy.py`
  - `test_watcher_does_not_reenter_rebuild_mid_switch`：假 `_build_window` 在重建中途调用 `shell._refresh_legacy_profile_if_changed()`，断言只建一次窗口、`_apply_legacy_profile` 零次、`_switching_character` 复位。
  - `test_install_qt_safe_gc_disables_auto_gc_and_uses_gui_timer`：真 QApplication 下 `gc.isenabled()` 变 False、定时器运行且间隔生效；非 QCoreApplication 替身返回 False 且不改 GC；`finally` 还原 GC/定时器。
- `tests/test_crash_diagnostics.py`：扩展断言 `_arm_hang_watchdog` 成功并在崩溃日志留下 `watchdog armed`，随后取消。

### 版本与文档

- `pet/__init__.py`、`packaging/dsh-pet.iss`：`4.4.75` → `4.4.76`（未打包）。
- 新建本报告并登记 `docs/INDEX.md`；`docs/fork-deltas-archive.md` R32 追加；`docs/fork-deltas.md` 由 `scripts/ledger_index.py` 生成；`README.md` 加 v4.4.76 说明；`AGENTS.md` 快照更新。

### 未改动（故意）

- `faulthandler.enable` 的既有崩溃取证（4.4.65）不动；`_arm_hang_watchdog` 只在切换角色期间临时启用 8s 看门狗，正常完成立即取消。
- overlay `_switch_child_character` 不单独挂看门狗（由 `switch_character` 外层覆盖）。
- 不改 `MovieLibrary.shutdown` 的既有等待预算（旧库收口在正常路径 0.001s 级；最坏受既有 2s 供给取消上界约束）。

## 三、性能分析

本机 Windows 11、Python 3.11（`F://code//鲸鱼娘//.venv`）、offscreen：

| 项 | 实测 | 说明 |
|---|---|---|
| `_arm_hang_watchdog` + `_cancel_hang_watchdog` | **0.120 ms/次**（200 次均值） | 仅切换角色期间发生一次；C 看门狗线程到点才写盘 |
| `_install_qt_safe_gc` 安装 | **6.265 ms**（启动一次性） | 含一次 `gc.collect()` 与创建/启动 60s 定时器 |
| 60s 定时 `gc.collect()` | 每 60s 一次，GUI 线程 | 未新增逐帧/逐次点击开销；引用计数回收路径不变 |
| 真实素材切换角色（离屏、legacy、真 AppShell） | 修前 **0.10s** / 修后 **0.10s** | shenshen(106 段) ↔ xiaoke(14 段) 各一次 |
| `MovieLibrary.shutdown()`（高优 7 clip / 已建 50 clip） | **0.000s / 0.001s** | 无活动 reader 时；旧库收口不构成可感延迟 |

- 新增系统调用/线程：常态无新增线程（GC 用已有 GUI 事件循环定时器；`faulthandler` 看门狗仅切换期短暂存在）；旧库收口反而减少残留的预热/供给线程与 clip。
- 内存：关闭自动 GC 后循环垃圾最多滞留 60s，由主线程定时 collect；切换时旧库显式 shutdown 后释放 clip 与帧引用（相对修前净减少）。

## 四、实机运行记录

- **重入复现（修前）**：离屏真 AppShell + 真实 `shenshen`/`xiaoke` 素材，模拟 `warm_click_sound_effects` 泵事件：`calls: [('build','xiaoke',1163717067072), ('apply',0,'shenshen'), ('build','xiaoke',1163717067072)]`——同一次切换触发两次窗口构建与一次旧窗 `close()`。
- **修后回归**：同一脚本下只建一次窗口、`apply` 不触发；新增用例与相关切片 **190 passed in 24.82s**（`test_character_switch_reentrancy` / `test_crash_diagnostics` / `test_single_process_spawn` / `test_overlay_app_hosts` / `test_slot0_lifecycle` / `test_settings_process_isolation` / `test_background_service_gates` / `test_library_shared_media` / `test_overlay_shell` / `test_click_self_talk_speech`）。
- **全量并行**：`scripts/run_parallel_suite.py` → 369 文件 / 7426 用例 **7411 passed / 0 failed / 15 skipped / 0 errors**（159.9s）；`ruff check pet tests scripts` 净。
- **无法自动验证项（如实登记）**：外机 08:21 卡死现场没有线程栈/dump（只有事件 1002 与日志心跳中断），无法在本机重放该机真实配置/时序；本轮按证据修掉可复现的重入与确定的旧库泄漏，并从机制上消除 D125 类跨线程 Qt 死锁。若升级 4.4.76 后再卡住，切换期 8s C 看门狗会把全部线程栈写入 `%APPDATA%\whale-pet-standalone-webm-chat\pet-crash-<pid>.log`，可直接定位。
