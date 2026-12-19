# PR 报告：版本自检 / 安装器先停进程 / LOL 全屏热键回退 / 静音与纯截图发送 / 回复朗读同档同缓存 / 托盘「全屏时自动隐藏」（fork 4.4.66）

> **基线**：`8400039`（docs(pet): 记录 v4.4.65 打包与 Release 发布（R31））
> **分支**：`main`　**日期**：2026-12-19
> **范围**：21 个文件（实现 10、测试 11）+ 本报告与台账/README/INDEX 文档
> **追加修正（2026-12-19）**：桥接插件 `integrations/dsh-pet-bridge/package.json` 版本回退保持 `0.2.0`——桥接插件自身本轮无改动，用户口径「只有插件需要适配 dsh 版本更新时有变动才迭代」；版本自检机制不变，仍以 `package.json` 的 `version` 比对，将来桥接插件自身改动升版本后启动自检即可触发刷新。
> **关联**：主仓 `dsh-pet-suite` 插件 0.2.2（`pet-suite/package/src/api.ts` `/voice` 纯截图、`test/voice-route.test.mjs`）

## 一、核心特性

用户 2026-12-18 晚间一次性提出 6 项需求，本轮全部落地（其中「全屏置顶」评估后按用户口径「风险高可以不修」不修）：

| # | 能力 | 说明 |
|---|---|---|
| 1 | DSH 联动插件版本自检 | `DshMonitor.bridge_link_stale()` 在「路径不一致」之外补「已安装版本 ≠ 内置版本」判陈旧，勾选联动时启动即刷新安装；桥接插件版本保持 `0.2.0`（本轮桥接插件自身无改动，仅在需要适配 DSH 版本变化等自身变动时才迭代版本号） |
| 2 | 「下载并安装」不再因桌宠运行中报拒绝访问 | `packaging/dsh-pet.iss` 新增 `StopRunningAppQuiet` / `PrepareToInstall`：安装前静默 `taskkill /F /T /IM` 当前变体 exe 并重试等待；更新页启动安装器成功后退出自身 |
| 3 | LOL 全屏时热键恢复 | `GlobalHotkeyService` 在 `RegisterHotKey` 成功的基础上再挂一条 `WH_KEYBOARD_LL` 低级键盘钩子兜底（LOL 高完整性/独占全屏下 UIPI 屏蔽 `WM_HOTKEY`），两路同按 0.25s 去重；**全屏置顶不修**（独占全屏 + 反作弊下 `WS_EX_TOPMOST` 无效，见 §七） |
| 4 | 没录到语音不再幻觉「你好」 | `wav_has_speech()` 判静音/过短丢弃；普通发送提示「无可发送内容」，截图并发送只发截图（插件 `/voice` 允许无 audio、content 为「请看这张截图。」） |
| 5 | 回复朗读与 Web 朗读共用同一条 TTS 缓存 | 桌宠语音回复朗读补上会话归属（此前落 `main_entry()`），`_Worker` 工具活动打断正文时补换行对齐 Web `blocksText`，使两端算出同一个缓存键（最终生效环 + 音色 + 文本） |
| 6 | 托盘右键「全屏时自动隐藏」 | legacy `_build_tray` 与 overlay `_refresh_tray_menu` 都在「鼠标穿透」后加可勾选开关（仅 win32），与设置页同一配置键 `auto_hide_fullscreen` |

**红线 / 不变量**：

- 不新增/不改配置键语义（只用既有 `auto_hide_fullscreen`）；托盘开关与设置页双向同步，`aboutToShow` 只同步勾选态不反写。
- 低级键盘钩子只读不吞键（回调恒 `CallNextHookEx`），不匹配绑定/自动重复直接返回；钩子安装失败只告警一次并退回纯 `RegisterHotKey`；`RegisterHotKey` 占用失败的组合不挂钩子。
- 无音频时插件不触碰 STT 链、不检查 `sttChain`、不过 `sttGate`、不 `sttCommit`；有音频时行为与此前一致（STT 未配 503、WAV 非法 400、闸门拒绝照旧）。
- 桌宠本地不写记忆（红线 2）；静音丢弃在本地完成，不上报任何网络请求。

## 二、修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `packaging/dsh-pet.iss` | +25 / −9 | 抽 `StopRunningAppQuiet()`（taskkill + 重试等待）；`StopRunningApp` 调它失败弹中文提示；新增 `PrepareToInstall()` 安装前静默结束运行中的桌宠；`MyAppVersion` 4.4.66 |
| `pet/__init__.py` | +1 / −1 | `__version__ = '4.4.66'` |
| `pet/agent_link/__init__.py` | +38 / −1 | 新增 `_package_version()` / `DshMonitor.bundled_plugin_version()`；`bridge_link_stale()` 增加版本比对（读 profile 的 `node_modules/@dsh-pet/bridge/package.json`，读不到回退 link 目标，读不到不判陈旧） |
| `pet/app.py` | +36 / −2 | ① `_voice_reply_speaker(text)` 经 `voice_input_controller.reply_session_id()` 取会话并 `speak(..., session_id=...)`；② legacy `_build_tray` 加「全屏时自动隐藏」可勾选项 + `apply_fullscreen_hide` + `sync_tray_checks` 同步 |
| `pet/chat/dsh_backend.py` | +6 / −2 | `send_voice`：`audio` 与 `screenshot` 都空才报错；payload 只放非空字段（纯截图不再带空 `audio`） |
| `pet/chat/service.py` | +7 / −0 | `_Worker` 正文被 `StreamEvent` 打断时下一块前补 `"\n"`，对齐 Web `blocksText` 的 `join('\n')`，保证两端切句同文同键 |
| `pet/hotkeys.py` | +111 / −6 | `apply` 记录已注册组合，有 active 时安装低级键盘钩子；`_on_low_level_key` 精确匹配修饰键、过滤自动重复、`_HOOK_DEDUPE_SECONDS = 0.25` 与 `WM_HOTKEY` 去重；`clear` 卸钩子；钩子失败告警一次；新增 `_PlatformHookApi` 注入接缝 |
| `pet/overlay_shell.py` | +23 / −6 | `_refresh_tray_menu` 加「全屏时自动隐藏」项；`_sync_tray_toggle_checks` 加第三项；新增 `_on_auto_hide_fullscreen_changed` 写配置并 `refresh_settings()` 立即收敛 |
| `pet/platform_win.py` | +143 / −0 | 新增 `WH_KEYBOARD_LL` / `_KBDLLHOOKSTRUCT` / `_windows_key_modifiers()`（`GetAsyncKeyState` 高位映射 `MOD_*`）/ `_install_windows_keyboard_hook()` / `_unhook_windows_keyboard_hook()`；非 Windows 或替身无 `SetWindowsHookExW` 返回 None |
| `pet/update_settings.py` | +15 / −0 | 启动安装器成功后 `_quit_application()`，避免自身占用安装目录 |
| `pet/voice_input.py` | +122 / −15 | 新增 `wav_has_speech()`（PCM ≥100ms 且峰值 ≥200）；录音停止静音丢弃不进待发送；`_handle_no_pending(with_screenshot)`：普通发送提示「无可发送内容」、截图并发送走 `_dispatch_screenshot_only()`；抽出 `_start_send_worker(provider, wav, screenshot)`；`reply_session_id()` 读 `provider.cached_session()` |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_agent_link_dep_specs.py` | +40 / −0 | 版本不同判陈旧、版本相同不判陈旧、读不到版本不误判 |
| `tests/test_chat_dsh_backend.py` | +11 / −0 | `send_voice(b"", shot)` 的 body 无 `audio` 键、有 `screenshot` |
| `tests/test_chat_service.py` | +34 / −1 | 工具活动打断正文时 `finished` 文本为 `"我先查一下\n查到了。"`；首个即工具事件不产生前导换行 |
| `tests/test_chat_voice_buttons.py` | +34 / −0 | `_voice_reply_speaker` 把 `reply_session_id()` 传给 `speak(..., session_id=...)` |
| `tests/test_final_cleanup_boundaries.py` | +14 / −0 | 桥接版本号/自检边界守卫 |
| `tests/test_hotkeys.py` | +185 / −0 | 钩子兜底、与 `WM_HOTKEY` 同按只触发一次、修饰键精确匹配、自动重复忽略、绑定/卸载钩子、占用失败不挂钩子、安装失败告警降级、非 Windows 不挂钩子（76 passed） |
| `tests/test_overlay_tray_routing.py` | +26 / −0 | overlay 托盘「全屏时自动隐藏」默认勾选、触发后配置与 `_auto_hide_fullscreen` 收敛、`aboutToShow` 同步不反写 |
| `tests/test_pet_interaction_locks.py` | +55 / −0 | legacy 托盘「全屏时自动隐藏」条目、勾选态同步、触发调用 `set_auto_hide_fullscreen` |
| `tests/test_update_feature.py` | +38 / −0 | 启动安装器成功后退应用；启动失败不退出 |
| `tests/test_voice_input.py` | +122 / −17 | `wav_has_speech` 边界；空发送提示、纯截图发送、截图失败/DSH 未启用显式报错、静音丢弃、纯截图失败回 IDLE、`reply_session_id` 读缓存 |

### 未改动（故意没动）

- **`integrations/dsh-pet-bridge/package.json` 版本保持 0.2.0**：桥接插件本身本轮无改动；按用户口径「只有插件需要适配 dsh 版本更新时有变动才迭代」，不升版本。版本自检以 `package.json` 的 `version` 为准，将来桥接插件自身改动升版本后启动自检即可触发刷新。

- **全屏置顶**：独占全屏（D3D 交换链直接扫描输出）+ 反作弊环境下 `SetWindowPos(HWND_TOPMOST)` 不生效，且注入式置顶有风险，按用户口径不修。
- `pet-suite/package/src/tts.ts`：缓存键 `ttsCacheKey(ring, req)` 本就只含最终生效环 + 音色 + 文本（不含 `slotId`），无需改，仅补测试证明跨入口共用。
- 设置页：`settings_pet_controls.py` 原本只在 win32 提供「全屏时自动隐藏」行，托盘与其同口径，未改。

## 三、实现要点

1. **版本自检**：`bridge_link_stale()` 先比 `link:` 目标路径，再比版本。已安装版本优先读 profile 的 `node_modules/@dsh-pet/bridge/package.json`（真正被加载的那份），读不到回退 link 目标目录；任一方读不到版本就不据此判陈旧（避免旧夹具/安装半途误刷）。`AgentLinkManager.apply_config` 中 `add_tray` 后调 `schedule_link_refresh_check()`。
2. **安装器停进程**：Inno `PrepareToInstall` 在复制文件前调用 `StopRunningAppQuiet()`：`tasklist` 查当前变体 exe → `taskkill /F /T /IM` → 轮询等待退出；失败返回中文错误串中止安装。卸载路径的 `StopRunningApp` 复用同一实现并在失败时弹中文提示。更新页在成功 `ShellExecute` 安装器后退出应用，双保险。
3. **热键双路**：`RegisterHotKey` 仍是主路（系统消息、无注入）；低级键盘钩子只是兜底。钩子回调只读取 `vkCode` 与 `GetAsyncKeyState` 修饰键状态，映射到 `hotkey_spec.MOD_*` 后查 `_hook_bindings`；`keydown` 在 `_hook_down_vks` 里已存在则忽略（等价 `MOD_NOREPEAT`）；命中后记 `_last_hook_fire[action] = monotonic()` 并 `QTimer.singleShot(0, callback)`。`WM_HOTKEY` 到达时若距上次钩子触发 `< 0.25s` 直接丢弃，保证同一次按键只触发一次。钩子回调异常吞掉、恒 `CallNextHookEx`，绝不吞键。钩子安装失败记 `logging.warning` 一次并继续用 `RegisterHotKey`。
4. **静音与纯截图**：`wav_has_speech` 跳过 44 字节头，只看 s16le PCM：不足 100ms（`MIN_SPEECH_PCM_BYTES = SAMPLE_RATE * 2 // 10`）或峰值 `< 200` 即判无内容。录音停止静音丢弃不进待发送；`_handle_no_pending(with_screenshot=True)` 先截图，成功才 `force_sending()` 并发 `_start_send_worker(provider, b"", screenshot)`，截图失败/DSH 未启用显式提示并回 IDLE。`DshBackendProvider.send_voice` 与插件 `/voice` 都以「audio 或 screenshot 至少一个非空」为合法。
5. **TTS 缓存共用**：根因是桌宠语音输入回复的朗读没带会话归属（落到 `main_entry()`，与 Web 按 session 解析出的档/环不一致），加上桌宠 `_Worker` 拼接正文时不补换行而 Web `blocksText` 用 `join('\n')`，两端文本不同 → 缓存键不同。修法：`reply_session_id()` 取 provider 缓存的会话透传到 `speak(session_id=...)` → `DshTtsProvider.synth` → 插件 `/tts`；`_Worker` 在 `StreamEvent` 后补 `"\n"`。插件缓存键本身不含 `slotId`，同一最终环 + 音色 + 文本跨入口命中同一缓存。
6. **托盘开关**：legacy 用 `win.set_auto_hide_fullscreen(enabled)`（替身无该方法则直接写配置），overlay 写配置后 `refresh_settings()` 经 `_apply_window_capabilities` 刷新 `_auto_hide_fullscreen`、`watcher.set_fullscreen_enabled` 并立即收敛；`aboutToShow` 只回读配置同步勾选态。

## 四、性能分析

**方法（可复现）**：

```
cd vendor/dsh-pet-indesktop
.venv/Scripts/python.exe -c "import time,struct; from pet.voice_input import wav_has_speech, SAMPLE_RATE, SAMPLE_BITS; ..."
QT_QPA_PLATFORM=offscreen .venv/Scripts/python.exe -m pytest tests/test_hotkeys.py tests/test_voice_input.py --durations=5 -q
```

环境：Windows（本机）、Python 3.11（`.venv`）、`QT_QPA_PLATFORM=offscreen`。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| `wav_has_speech`（1 s，16 kHz s16le，32 KB PCM，2000 次平均） | 371.70 µs/call | 新增（每次录音停止调用一次，不在热路径） |
| `wav_has_speech`（5 s，160 KB PCM，500 次平均） | 1885.49 µs/call | 新增（线性于 PCM 长度） |
| 低级键盘钩子事件回调 | 仅键盘按下/抬起时进入；未命中绑定直接返回（`dict.get` 一次）；`RegisterHotKey` 路径零新增开销 | 新增（系统级键盘事件） |
| 钩子 / 语音切片 `test_hotkeys.py + test_voice_input.py` | 116 passed in 4.69 s（最慢单条 0.43 s 为既有配置用例） | 既有 + 新增 |
| 全量并行套件 | 363 文件 / 7355 收集，7340 passed / 15 skipped / 0 failed，179.2 s | 既有基线（上轮 195.5 s） |

**结论**：① 稳态无热路径开销：静音判定只在录音停止执行一次（1 s 音频 < 0.4 ms），钩子仅在按键事件里做一次字典查找；② 新增绝对成本：1 s 音频 0.37 ms、5 s 1.89 ms；③ 新增系统资源：仅桌宠进程内一条 `WH_KEYBOARD_LL` 钩子（有热键绑定时安装，无绑定时不装），无新增线程/网络/磁盘；④ 内存：`_hook_bindings` 至多等于热键数（≤5），`_hook_down_vks` 只存当前按下的 vk，`_last_hook_fire` 至多热键数；无缓存增长。

## 五、实机运行记录

**本机真实环境**（Windows 11，本工作区）：

- **全量并行套件**：`QT_QPA_PLATFORM=offscreen .venv/Scripts/python.exe scripts/run_parallel_suite.py` → `[并行全量] 363 个文件 / 7355 条用例；并发 8 … 用时 179.2s（3.0 分钟）；7340 passed, 0 failed, 15 skipped, 0 errors`（15 skipped 为 Linux/macOS 专属或非 win32 跳过用例，其中托盘两条为 win32 skipif 在本机实际执行通过）。
- **静态检查**：`.venv/Scripts/python.exe -m ruff check pet tests scripts` → `All checks passed!`。
- **聚焦切片**：`tests/test_hotkeys.py tests/test_voice_input.py` → `116 passed in 4.69s`；此前 10 文件切片（含 `test_chat_*` / `test_agent_link_dep_specs` / `test_update_feature` / `test_pet_interaction_locks` / `test_overlay_tray_routing`）→ `304 passed`。
- **插件侧（主仓）**：`npm run build`（`tsc -p .`）无报错；`npm test` → `tests 656 / pass 656 / fail 0`。
- **边界/失败路径**：静音/过短录音丢弃用例、纯截图无 audio 400/503/闸门放行用例、钩子安装失败告警降级、`RegisterHotKey` 占用失败不挂钩子、安装器启动失败不退出应用，均以单测在本机执行通过。

**无法自动验证的能力（如实登记）**：

- **LOL / 腾讯视频真实全屏下的热键**：LOL 带反作弊与独占全屏，无法在自动化/本机无账号环境复现；本机只能验证「`RegisterHotKey` 被屏蔽（不发 `WM_HOTKEY`）时钩子触发一次、两路同按只触发一次」。需用户真机在 LOL 全屏按热键确认。
- **Inno 安装器 `PrepareToInstall` 真机编译与安装**：本轮未运行 ISCC 打包与安装器实机安装（只改脚本 + 未在本地跑 Inno 编译器）；建议下次打包时验证，或用户实机点「下载并安装」确认不再报「拒绝访问」。
- **托盘「全屏时自动隐藏」真实全屏切换**：本机以单测验证配置/勾选同步与 `set_auto_hide_fullscreen` 调用；真实全屏隐藏依赖 `window_screen` watcher，未在真全屏窗口下肉眼确认。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed! |
| 聚焦 | `pytest -q tests/test_hotkeys.py tests/test_voice_input.py` | 116 passed in 4.69 s |
| 聚焦（10 文件） | `pytest -q tests/test_voice_input.py tests/test_chat_dsh_backend.py tests/test_chat_service.py tests/test_chat_voice_buttons.py tests/test_pet_interaction_locks.py tests/test_overlay_tray_routing.py tests/test_hotkeys.py tests/test_update_feature.py tests/test_agent_link_dep_specs.py tests/test_final_cleanup_boundaries.py` | 304 passed, 1 warning |
| 全量 | `QT_QPA_PLATFORM=offscreen python scripts/run_parallel_suite.py` | 363 文件 / 7355 用例 → 7340 passed / 15 skipped / 0 failed / 0 errors（179.2 s） |
| 台账索引 | `python scripts/ledger_index.py --check` | 见台账段（本报告登记后一致） |
| 插件（主仓） | `npm --prefix pet-suite/package test` | 656 / 656 passed |

## 七、已知限制与后续

- **全屏置顶不修**（用户口径「风险高可以不修」）：独占全屏应用（LOL 等）由 D3D 交换链直接独占输出，普通窗口 `WS_EX_TOPMOST` 无法覆盖；且反作弊环境下尝试注入/强行置顶存在封号与稳定性风险。
- **LOL 热键回退为推断根因**：推断 LOL 以管理员/高完整性运行，UIPI 屏蔽普通权限进程 `WM_HOTKEY`（腾讯视频普通完整性正常）；低完整性进程（以管理员运行的桌宠）不会触发该屏蔽。真机若仍失效，需确认桌宠是否以管理员运行、钩子是否被反作弊拦截（看日志「低级键盘钩子未装上」告警）。
- **安装器未本地编译验证**：需下一次打包或用户实机确认。
- 插件 `/voice` 纯截图发送的提示语固定为「请看这张截图。」，若后续希望自定义文案需在插件侧加配置。

## 八、风险与回滚

- **影响面**：桌宠启动自检（仅勾选联动时）、Windows 热键（新增一条低级键盘钩子）、语音输入发送路径、托盘菜单（仅 win32）、安装器脚本、更新页退出时机；插件 `/voice` 纯截图分支（无 audio 时不再报错）。
- **配置迁移**：无新增配置键；`auto_hide_fullscreen` 既有键沿用，默认 `True` 与设置页一致。
- **钩子风险**：只读钩子、恒 `CallNextHookEx`、异常吞掉、卸载时 `UnhookWindowsHookEx`；安装失败自动降级 `RegisterHotKey` 并告警。若需紧急回滚热键回退，可将 `GlobalHotkeyService._hook_installer` 返回 None 或 `git revert` 对应提交，不影响既有 `RegisterHotKey` 路径。
- **回滚**：`git revert` 本轮提交后无落盘残留（无新配置键/无新缓存文件）；插件侧回滚到 0.2.1 后纯截图请求会恢复为 400 `invalid-audio`（桌宠 4.4.66 若仍发纯截图会显式报错，需两端同退）。
