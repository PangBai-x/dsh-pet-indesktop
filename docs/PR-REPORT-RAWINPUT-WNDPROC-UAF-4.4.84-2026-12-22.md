# PR 报告：Raw Input 隐藏窗口 WndProc 释放后仍被窗口类引用（use-after-free）致原生闪退（fork 4.4.84，2026-12-22）

## 一、问题与根因

用户口径：「刚刚桌宠闪退了，什么原因」。

**现象**：2026-12-22 晚运行源码版桌宠，同一小时内连续两次原生闪退（无 Python traceback）：

| 进程 | 启动（取源码） | 崩溃（事件日志） | 异常 | 偏移 | 模块 | 主线程 |
|---|---|---|---|---|---|---|
| pid 25372（4.4.82） | 23:27:06 | 23:28:08 | `0xc0000005` access violation | `0x2610d4e0fc1` | `unknown` | `app.exec()`（事件循环） |
| pid 16012（4.4.83） | 23:47:28 | 23:48:33 | `0xc000001d` illegal instruction（23:48:37 又有 `0xc000041d` 二次异常） | `0x28d10040fc1` | `unknown` | `app.exec()`（事件循环） |

两份 `pet-crash-*.log`（faulthandler）栈顶都停在 `pet/app.py` 的 `app.exec()` 调用行，其余线程（全屏监视、共享监视、主动收件箱、直播轮询）都正常。WER 的 `出错了模块名称：unknown` + 匿名地址表示 RIP 落在了**没有模块信息的执行页**，不是任何 Qt/Python DLL。

**根因（4.4.81 Raw Input 主通道引入）**：`pet/platform_win.py` 的 `_create_raw_input_window` 在首次创建时注册窗口类 `DshPetRawInputSink`，`lpfnWndProc` 只写一次，指向**第一次创建的 ctypes 回调对象 `proc1`**；之后 `_RAW_WINDOW_CLASS_REGISTERED` 恒为 True，所有新窗口沿用类里那把函数指针。但每个窗口的回调引用只存在 `_RAW_WINDOW_HANDLERS[hwnd] = (handler, proc)` 里，`_destroy_raw_input_window` 先 `DestroyWindow` 再 `pop`——`proc1` 的最后一个引用随之释放，ctypes thunk 内存归还给回调分配器，**窗口类的 `lpfnWndProc` 变成悬空指针**。

`GlobalHotkeyService.apply()` 每次都是「全量重设」：先 `clear()`（销毁旧隐藏窗、释放回调）再重建窗口。凡是保存设置 / 配置 watcher 触发 `_apply_external_config_change` 都会走一次 `_apply_global_hotkeys()`，日志里当晚多次「全局快捷键已生效」即此（23:27:31、23:27:47、23:47:28、23:47:37、23:48:23）——**第二、三次起所有 Raw Input 窗口的消息都经已释放的 `proc1` thunk 进入**（`CreateWindowExW` 的 WM_NCCREATE/WM_DESTROY、键盘输入的 `WM_INPUT` 都是触发点；23:48:28 前台正是记事本）。

**证据**：

- 本机探针：`ctypes.WINFUNCTYPE` 回调对象的地址为 `0x1d8c6bd0fc0`（页内偏移 `0xfc0`），两个不同进程崩溃 RIP 的页内偏移都恰为 `0xfc1`（thunk 入口首指令），而释放后新建窗口拿到的地址复用同一槽 `0xfc0`；
- 两次崩溃分别跑 4.4.82 与 4.4.83 源码：23:27 启动的 pid 25372 加载的是 23:32 才修改的 4.4.83 文件之前的内容，排除刚提交的 4.4.83 气泡改动；4.4.81（21:17）的 Raw Input 是覆盖两次的唯一新原生代码；
- 4.4.80 及更早的 `pet-crash-*.log` 均为 44 字节空记录（无原生异常），与本次不同。

**修法**：WndProc 改为**进程级唯一、模块全局强引用保活**的稳定回调 `_raw_window_wndproc()`（`_RAW_WINDOW_WNDPROC` 永不释放）；窗口类注册只写这一个回调，`_RAW_WINDOW_HANDLERS[hwnd]` 只存 handler，`_wndproc` 按 `hwnd` 查当前 handler 派发 `WM_INPUT`。窗口销毁只摘 handler，不释放类回调。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `pet/platform_win.py` | 新增 `_RAW_WINDOW_WNDPROC` 模块全局与 `_raw_window_wndproc()`：一次创建、永久保活的 WndProc（`WM_INPUT` 按 `hwnd` 查 `_RAW_WINDOW_HANDLERS` 的 handler 调用，异常吞掉走 `DefWindowProcW`）；`_create_raw_input_window` 改用稳定回调注册类、`_RAW_WINDOW_HANDLERS[hwnd]` 改存 handler（不再存 `(handler, proc)`）；`_destroy_raw_input_window` docstring 同步 |
| `tests/test_raw_input_window.py`（新增） | 3 条 Windows 真窗口回归：① 窗口类 `lpfnWndProc` 等于 `_raw_window_wndproc()` 的地址，销毁 + GC + 重建窗口后仍是同一个对象/地址；② 销毁旧窗再建新窗，`WM_INPUT` 只派发给新窗口 handler、旧 handler 不再收；③ handler 抛异常时 WndProc 吞掉并正常返回 |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.83` → `4.4.84`（未打包、未发 Release） |
| `README.md`、`AGENTS.md`、`docs/fork-deltas-archive.md`、`docs/fork-deltas.md`、`docs/INDEX.md`、本报告 | 变更说明、现状快照、R32 追加段与报告登记 |

### 未改动

- 热键通道选择（Raw Input 主通道、旧通道回退）、按键匹配/去重/修饰键维护逻辑、`GlobalHotkeyService.apply/clear` 全量重设语义均不变；
- 4.4.83 气泡暂停/尾句匹配改动、4.4.82 许可证与 `LICENSE`/`NOTICE`、打包脚本不变；
- 未恢复 `update.json`（当前无软件 Release）。

## 三、性能分析

- 运行期：WndProc 从「每窗口一个回调」改为「进程一个回调 + 字典查 handler」，每次 `WM_INPUT` 仍是 1 次 `dict.get`；少建/少释放 ctypes 回调对象，重装热键时不再分配新 thunk。
- 内存：多一个模块级回调对象（常量大小，随进程存活），不再随重装积累已释放 thunk 的碎片。
- 兼容：非 Windows（`os.name != "nt"`）行为不变；测试注入 `raw_api` 的替身路径不变；`_RAW_WINDOW_HANDLERS` 类型由 `(handler, proc)` 改为 handler（仅 `platform_win` 内部与新增测试使用，无外部引用）。

## 四、实机运行记录

- 2026-12-22 本机（Windows，venv Python 3.11，`QT_QPA_PLATFORM=offscreen`、`CODEBUDDY_SAFE_DELETE_ENABLED=0`）：
  - 崩溃取证：`~/AppData/Roaming/dsh-pet-standalone/pet-crash-16012.log`、`pet-crash-25372.log` 对照 Windows 事件日志 Application Error（23:28:08 / 23:48:33 / 23:48:37）与日志中热键重装记录；
  - 探针：ctypes 回调 thunk 地址低 12 位 `0xfc0`，与崩溃偏移 `0xfc1` 对应；
  - 定向：`tests/test_raw_input_window.py tests/test_hotkeys.py` → **85 passed / 0 failed**（1.69 s）；
  - 全量并行：`scripts/run_parallel_suite.py` → 372 文件 / 7486 用例，**7471 passed / 0 failed / 15 skipped / 0 errors**（172.0 s）。
- 静态：`ruff check pet tests scripts` 通过；`git diff --check` 通过；`ledger_index.py --check` 通过。
- 未做：未打包、未发 Release（当前仓库无软件 Release）；修复后“多次重装热键 + 敲键盘”长时间实机运行待下次打包后验证（本次以类回调存活 + 重建派发回归测试守门）。
