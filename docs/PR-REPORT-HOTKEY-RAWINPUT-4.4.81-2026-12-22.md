# PR 报告：全局热键改用 Raw Input 主通道（LOL 等管理员权限游戏可触发，fork 4.4.81）

## 一、问题与根因

用户口径：「像lol这种游戏，无法触发热键」。

根因：LOL 以管理员权限运行，前台窗口属于**高完整性进程**；桌宠默认以普通权限（中完整性）运行，Windows 的 UIPI 会拦掉低完整性进程对高完整性前台输入的三条路：

| 通道 | 4.4.66 起的做法 | 在 LOL 里的结果 |
|---|---|---|
| `RegisterHotKey` → `WM_HOTKEY` | 主路 | 注册成功，但前台为管理员窗口时 `WM_HOTKEY` 被 UIPI 拦掉，不触发 |
| `WH_KEYBOARD_LL` 低级键盘钩子 | 4.4.66 加的回退 | 同样受 UIPI 限制，收不到管理员窗口的按键（4.4.66 的测试替身假设它能穿透，与真实系统不符） |
| `GetAsyncKeyState` 轮询 | 未采用 | 文档明确「UIPI 会防止调用线程访问前台线程」，同样失效 |

本机普通权限 Win32 探针取证（2026-12-22）：

- 同一进程注册 `Ctrl+Alt+F12` 为系统热键：`WM_HOTKEY` 到达，但系统热键表**吞掉主键按下**，Raw Input 只收到 F12 抬起；未注册的 `Ctrl+Alt+F11` Raw Input 收到完整按下/抬起。→ 若继续保留 `RegisterHotKey` 注册，Raw Input 也拿不到主键按下，所以 Raw Input 生效时必须**不注册** `RegisterHotKey`。
- Qt 的 `QAbstractNativeEventFilter` 实测收不到隐藏 Qt 窗口的 `WM_INPUT`（`WM_USER` 正常），所以改用独立原生隐藏窗口接收（`style=0`、`WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE`），Qt 主事件循环会把消息 `DispatchMessage` 到它的 WndProc。
- `GetRawInputData(lParam, RID_INPUT, NULL, &size, ...)` 按文档此时返回 0 也算成功；最初把 0 当失败，已修正。

方案：**Raw Input（`RIDEV_INPUTSINK`）作为全局热键主通道**——走设备栈直达注册窗口的消息队列，不经过钩子链与窗口消息权限判定，普通权限进程也能收到管理员窗口的按键；Raw Input 不可用/注册失败时才退回旧通道（`RegisterHotKey` + 低级键盘钩子）。Raw Input 只监听、不吞键。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `pet/platform_win.py` | 新增 Raw Input 原语：`WM_INPUT` / `RIDEV_INPUTSINK` / `RIDEV_REMOVE` / `RID_INPUT` 常量与 `_RAWINPUTDEVICE` / `_RAWINPUTHEADER` / `_RAWKEYBOARD`；`_create_raw_input_window(handler)` / `_destroy_raw_input_window`（原生隐藏窗 + WndProc，按 `WM_INPUT` 回调）；`_register_keyboard_raw_input` / `_unregister_keyboard_raw_input`；`_read_raw_keyboard`（解析 VKey + `RI_KEY_BREAK`）；`_raw_keyboard_input_available` |
| `pet/hotkeys.py` | 新增 `_PlatformRawInputApi` 与 `raw_api` 注入接缝；`apply` 先建隐藏窗→注册 Raw Input，成功则不调 `RegisterHotKey`、不装低级钩子；`_on_raw_key` 用 `_raw_down_keys` 自行维护按下集合（自动重复过滤 + 左右 Ctrl/Alt/Shift/Win 修饰键状态）；`_fire` 做跨通道 0.25 s 去重并 `QTimer.singleShot(0)` 派发；抬起清该键去重时间戳；`clear()` 注销并销毁窗口；旧通道 `hotkey_id` 改为按动作固定 `_ACTION_INDEX`；更新模块 docstring |
| `pet/settings_hotkeys.py` | 快捷键行提示改为「全局监听（含管理员权限游戏）；同键双方同时响应；仍不生效可开启『以管理员权限运行』」；更新第 3 条纪律说明 |
| `tests/test_hotkeys.py` | 新增 6 条：Raw Input 主通道不占热键表/不装钩子且左右修饰键匹配；修饰键精确匹配/自动重复/松开重按；WndProc→`read_keyboard` 派发；注册失败销毁窗并回退旧通道告警；`clear` 注销销毁与重建；无 raw_api 走旧通道 |
| `README.md`、`docs/fork-deltas-archive.md`、`docs/fork-deltas.md` | v4.4.81 条目；R32 追加段（32 轮 / 243 段） |
| `docs/INDEX.md`、`AGENTS.md`、本报告 | 报告登记、快照基线更新 |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.80` → `4.4.81` |

行为边界：

- **只监听、不吞键**：绑定的组合键前台应用也会收到（UIPI 下无法从普通权限进程吞高权限窗口的键；这是让热键能触发的前提）。
- 同一组合被其他软件也注册为热键时，两边都会响应；不再做「被占用 → 注册失败」判断（旧回退通道仍保留该行为与提示）。
- Raw Input 生效时 `active_bindings()` 直接为解析成功的全部绑定；无绑定时不建窗口、不注册设备。

## 三、性能分析

- **启动**：新增一个隐藏原生窗口（`CreateWindowExW`）+ 一次 `RegisterRawInputDevices`（微秒级）；无新线程、无轮询定时器、无系统热键表占用、无低级钩子链。
- **稳态**：每个键盘事件（打字/游戏按键量级）进入 WndProc → 两次 `GetRawInputData`（先取大小再取数据）→ 集合算修饰位 + 字典查绑定（绑定 ≤ 5，O(1)）；不命中立即返回，不分配 Python 对象大块内存，不碰磁盘/网络/GUI。相比旧低级钩子不再在全局钩子回调里执行 Python（规避 `LowLevelHooksTimeout` 摘钩与链头开销）。
- **内存**：`_RAW_WINDOW_HANDLERS` ≤ 1（单实例；每窗口含闭包与 proc 引用），`_raw_down_keys` ≤ 同时按住的键数，绑定表 ≤ 5 项。
- **包体/依赖**：无新增第三方依赖（纯 ctypes 调 user32/kernel32）。
- **已知代价**：不吞键；同键冲突双方响应；Raw Input 需隐藏原生窗口（比原 Qt 事件过滤器多一个 HWND，几乎无开销）。

## 四、实机运行记录

- 2026-12-22 本机（Windows，普通权限，`is_admin=False`，Qt `windows` 平台）真实事件循环探针：绑定 `look_screen=Ctrl+Alt+K`，`keybd_event` 注入 Ctrl→Alt→K→K↑→Alt↑→Ctrl↑。原生隐藏窗收到 6 条 `WM_INPUT`，`_read_raw_keyboard` 依次返回 `(17, True) (18, True) (75, True) (75, False) (18, False) (17, False)`，`_on_raw_key` 累积修饰键命中 `look_screen` 并派发：`fired=['look']`；只按 Ctrl+K 不触发；第二次 Ctrl+Alt+K 再次触发 `fired=['look','look']`（探针脚本在临时目录，未入库）。
- 单元测试：`tests/test_hotkeys.py` **82 passed in 1.75 s**；`tests/test_hotkeys.py tests/test_voice_input.py tests/test_final_cleanup_boundaries.py` **141 passed**（含 1 条既有线程警告）；新增 6 条 Raw Input 用例。
- 全量并行：`scripts/run_parallel_suite.py` → 371 文件 / 7461 条用例，**7446 passed / 0 failed / 15 skipped / 0 errors**（178.8 s）。
- 静态检查：`ruff check pet tests scripts` 通过；`git diff --check` 通过；`ledger_index.py --check` 通过（32 轮 / 243 段）。
- 未打包、未发 Release；LOL 实机未在本机复测（本机未安装、且当前进程非管理员）；UIPI 结论依据 Windows 文档/社区实证 + 本机普通桌面 Raw Input 实测。若个别反作弊驱动仍拦截，可开启设置「以管理员权限运行」兜底。
