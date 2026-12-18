# PR 报告 · R31 合并交付证据：TTS 总开关删除 / SAPI 删除 / 点击互动门禁 / 崩溃取证（4.4.62–4.4.65）

- 日期：2026-12-18（**回顾补录**：四笔改动当日已提交并逐笔记入 R31 台账；本报告按 `AGENTS.md` 交付证据纪律合并补写，事实来源为归档卷 R31 四段、`git diff --numstat` 与本机当日复测）
- 版本：`4.4.61` → `4.4.65`
- 提交：`9670905`（4.4.62）/ `f2d9fb7`（4.4.63）/ `031df8d`（4.4.64）/ `5d095c7`（4.4.65），基线 `c126c49`
- 台账：本仓 `docs/fork-deltas-archive.md` R31 / 2026-12-18 追加（四段）
- 范围：实现 47 文件次、测试 31 文件次、文档 20 文件次（四笔合计；+1336 / −967 行，含删除的 `pet/tts/sapi.py` 与 `tests/test_tts_sapi_thread.py`）

## 一、核心行为

R31 四笔围绕同一用户现场：**「快速连点时桌宠一会 edge 一会 Windows 本地语音 / 405 不回退 / 另一台机器闪退无 dump / 语音总开关冗余 / 全屏自动穿透不生效 / AI 对话热键多余 / 彩蛋关了菜单还在」**。

| # | 能力 | 说明 |
|---|---|---|
| 1 | TTS 语音总开关删除（4.4.62） | `voice_enabled` 退役：六个发声功能各有自己的播报开关，总开关无独立职责；旧配置残留值保存时清掉、运行期不再生效 |
| 2 | 全屏自动鼠标穿透修复（4.4.62） | 三处根因：`_apply_window_capabilities` 只刷新穿透不刷新 `_auto_hide_fullscreen`；`fs_watch_loop` / `SharedFullscreenWatcher` / `_on_shared_fullscreen` 只看 `auto_hide_fullscreen`；隐藏分支前未清残留穿透。隐藏关 + 穿透开时现能正常探测与收敛 |
| 3 | DSH 非结论 HTTP 错误回退本地 TTS（4.4.63） | `VERDICT_CODES = {tts-disabled, tts-failed, tts-unavailable, tts-cache-miss}` 才 `TtsRefused` 停链；405/404/401/非插件 5xx 改抛 `RuntimeError` 继续回退本地 edge；POST 与 GET 音频同口径 |
| 4 | SAPI 本地语音彻底删除（4.4.64） | `pet/tts/sapi.py` + 测试 + `comtypes` 依赖删除；本地引擎只剩 edge；edge 失败按用户裁定只出文字；旧配置 `voice_chime_tts_backend="sapi"` 与 `voice_chime_sapi_*` 键读入回落 / 保存退役 |
| 5 | 点击互动门禁（4.4.64，4.4.65 补点击音效） | 点击触发语音 / 气泡后，到「语音读完且气泡消失」之间再点整次忽略（含动画、点击音、彩蛋、每日一签、气泡、朗读）；80ms 轮询 + 600s 安全上限；覆盖 legacy `PetWindow` / overlay `ShellOverlayWindow` / 子宠宿主 |
| 6 | 删 AI 对话热键（4.4.64） | `hotkey_open_chat` 退役（热键动作 6→5）；右键菜单 / 托盘「AI 对话」入口保留 |
| 7 | 关闭「显示彩蛋」→ 菜单项真隐藏（4.4.64） | `ojingjing` 规格 `available` 同时看 `menu_easter_egg.enabled`，设置页菜单预览可用集同步剔除 |
| 8 | 启动崩溃取证（4.4.65） | `faulthandler` → `<配置目录>/pet-crash-<pid>.log`（all_threads）+ `sys.excepthook` / `threading.excepthook` 记主日志 + 事件循环退出记退出码；任一步失败静默降级 |

**红线 / 不变量**：插件给出明确结论（`VERDICT_CODES`）仍只出文字、不偷偷回退；SAPI 删除后不再有任何 Windows 本地兜底；点击门禁不得永远锁死点击（600s 上限 + 气泡隐藏且语音不忙才放行）；崩溃取证不得影响启动；旧配置退役键不得复活；不自动打包 / 不发 Release。

## 二、修改文件说明

### 4.4.62（`9670905`）— TTS 总开关删除 + 全屏穿透修复

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/app.py` | +7 / −44 | 删 `_voice_master_enabled` 与 8 处总开关门控（`_festival_speak_wanted` / `_self_talk_speak_wanted` / `_divination_speak_wanted` / `_todo_speak_wanted` / `_chime_wanted` / `_chat_reply_voice_wanted` / `ensure_audio_channel` / `precache_self_talk_voice`） |
| `pet/config.py` | +7 / −9 | DEFAULTS / reload 白名单删 `voice_enabled`，`save()` 退役键列表加入之 |
| `pet/voice_chime.py` | +8 / −16 | 删 `DEFAULT_VOICE_ENABLED`，默认值 / 归一化不再输出该键 |
| `pet/voice/chime_service.py` | +0 / −22 | 删 5 处总开关闸（`say_now` / `speak` / `precache` / `_maybe_precache` / `_fire`） |
| `pet/voice/chime_settings.py` | +7 / −29 | 删总开关 `SettingRow`、`voice_enabled_check` 与保存写入 |
| `pet/overlay_shell.py` | +23 / −5 | `_apply_window_capabilities` 同步两键；开关切换时按当前全屏立即收敛 |
| `pet/window_screen.py` | +21 / −8 | `fs_watch_loop` 探测门改为 `auto_hide_fullscreen or fullscreen_passthrough` |
| `pet/multi_window_shared.py` | +4 / −1 | `_any_fullscreen_wants` 认穿透 |
| `pet/tts/sapi.py` | +4 / −1 | `is_fallback = True`（4.4.62 时用于 edge 失败兜底；4.4.64 整文件删除） |
| `pet/tts/dsh.py` | +2 / −2 | 注释与判定同步 |
| `pet/features.py` · `pet/settings_search.py` · `pet/settings_page_guide.py` · `pet/modern_settings_dialog.py` · `pet/settings_pet_controls.py` · `pet/chat/widgets.py` | 见 numstat（合计 +21 / −23） | 配置键清单、搜索别名、引导文案、TTS 域只剩「本地语音引擎」一组 |
| `tests/test_window_privacy.py` | +93 / −0 | 全屏穿透回归 4 条 |
| `tests/test_overlay_window_capabilities.py` | +30 / −0 | 刷新同步 `_auto_hide_fullscreen` 并按穿透收敛 |
| `tests/test_single_process_shared.py` | +57 / −0 | 共享广播到仅穿透窗 / `_any_fullscreen_wants` 认穿透 |
| `tests/test_voice_chime.py` · `test_voice_chime_service.py` · `test_voice_chime_settings_layout.py` · `test_feature_modules_gating.py` · `test_config_schema.py` · `test_menu_layout.py` · `test_self_talk_voice_precache.py` · `test_settings_page_guide.py` · `test_settings_sidebar_and_chrome.py` · `test_desktop_pet_features.py` · `test_tts_dsh.py` | 见 numstat（合计 +97 / −69） | 总开关已删断言、各功能自门控、配置白名单、设置页分组快照 |
| `AGENTS.md` · `README.md` · `docs/fork-deltas-archive.md` · `docs/fork-deltas.md` · `packaging/dsh-pet.iss` · `pet/__init__.py` | 3/3 · 2/0 · 17/1 · 2/1 · 1/1 · 1/1 | 快照 / 变更日志 / 台账 / 版本号 4.4.61 → 4.4.62 |

### 4.4.63（`f2d9fb7`）— 405 回退本地 + 预缓存线程 SAPI COM 收口

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/tts/dsh.py` | +49 / −23 | 区分 `VERDICT_CODES`（`TtsRefused` 停链）与非结论 `HTTPError`（`RuntimeError` 继续回退本地）；POST / GET 音频同口径，报错带状态码与插件 message |
| `pet/voice/self_talk.py` | +19 / −10 | 预缓存线程 `_run_quietly` `finally` 配对 `tts.sapi.release_thread_com()` |
| `pet/tts/sapi.py` | +11 / −1 | `synth()` `finally` 显式置空 `stream / target / voice` 当场释放 COM 引用 |
| `tests/test_tts_dsh.py` | +90 / −0 | 405 插件包 / 405 空体 / 404 / 非插件 502 四条参数化 + 端到端 405 回退本地替身成功 |
| `tests/test_tts_sapi_thread.py` | +23 / −0 | 预缓存线程退出前配对释放 COM（该文件 4.4.64 随 SAPI 删除） |
| 文档 / 版本 | — | 台账、README、AGENTS 快照、版本 4.4.62 → 4.4.63 |

### 4.4.64（`031df8d`）— 删 SAPI + 点击互动门禁 + 删 AI 对话热键 + 彩蛋菜单真隐藏

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/tts/sapi.py` | +0 / −257 | **删除**：Windows 本地 SAPI provider |
| `tests/test_tts_sapi_thread.py` | +0 / −149 | **删除**：SAPI COM 线程测试 |
| `requirements.txt` | +0 / −6 | 删 `comtypes`（仅 SAPI 使用）与相关注释 |
| `pet/tts/__init__.py` · `pet/tts/base.py` · `pet/tts/dsh.py` | +4 / −5（合计） | 不再 import / 导出 sapi；注释改「本地引擎只留 edge」 |
| `pet/config.py` | +8 / −14 | 删 `voice_chime_sapi_voice` / `voice_chime_sapi_rate` 默认值与白名单，加入保存期退役键 |
| `pet/voice_chime.py` · `pet/voice/chime_service.py` · `pet/voice/chime_settings.py` | +12 / −19（合计） | `clean_backend("sapi")` 回落 edge；链只剩 edge；设置页引擎行只剩 edge；删 worker 收尾 SAPI COM 释放 |
| `pet/voice/self_talk.py` | +11 / −20 | 删预缓存线程 `finally` 的 SAPI COM 释放 |
| `pet/window_alerts.py` | +127 / −4 | 点击互动门禁：`click_interaction_active` / `begin_click_interaction` / 80ms 轮询 / 600s 上限 / `_click_interaction_done`；`show_click_self_talk` 门禁期间返回 False、`speak_click_self_talk` 改为返回是否被通道接受 |
| `pet/app.py` | +19 / −13 | 新增 `AppShell.self_talk_speaking()`；legacy 与 overlay 接 `on_self_talk_speaking`；`_on_click` 查门禁 |
| `pet/overlay_shell.py` | +19 / −0 | overlay 点击分支先查门禁；`_click_gate_host` 注入各合成窗 |
| `pet/window.py` | +7 / −1 | `mouseReleaseEvent` 点击分支查门禁 |
| `pet/hotkeys.py` · `pet/settings_hotkeys.py` · `pet/app.py`（`_hotkey_open_chat`）· `pet/config.py`（`hotkey_open_chat`） | 见 numstat | 删 AI 对话热键动作 / 说明 / 回调 / 配置键 + 退役键 |
| `pet/context_menus/registry.py` · `pet/settings_menu_layout_editor.py` · `pet/modern_settings_dialog.py` | +18 / −1（合计） | `ojingjing` 的 `available` 看 `menu_easter_egg.enabled`；设置页预览可用集同步剔除 |
| `pet/features.py` · `pet/settings_search.py` · `pet/settings_page_guide.py` | 见 numstat | 配置键清单 / 搜索别名去引用 |
| `tests/test_click_self_talk_speech.py` | +86 / −0 | 门禁 3 条（显示期拦点击、语音忙不放行、超时放行等） |
| `tests/test_menu_layout.py` | +50 / −0 | 彩蛋关闭后菜单项隐藏 + 预览可用集 |
| `tests/test_hotkeys.py` | +30 / −20 | AI 对话热键已删，其余热键改用 look_screen / screen_capture |
| `tests/test_config_schema.py` · `test_feature_modules_gating.py` · `test_self_talk_voice_precache.py` · `test_settings_*`（4 文件）· `test_voice_chime*`（3 文件） | 见 numstat | 新快照 / 删 SAPI 用例 / 旧值回落 / 文案 lint |
| 文档 / 版本 | — | 台账、README、AGENTS 快照、版本 4.4.63 → 4.4.64 |

### 4.4.65（`5d095c7`）— 门禁挡点击音效 + 启动崩溃取证

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/app.py` | +71 / −1 | 新增 `_setup_crash_diagnostics(config)`（`_setup_logging` 后调用）：`faulthandler.enable(file=<配置目录>/pet-crash-<pid>.log, all_threads=True)` + 启动头行；`sys.excepthook` / `threading.excepthook` 记主日志并链式调用原钩子；`main()` 在 `app.exec()` 后记「事件循环结束（退出码 %s）」；失败静默降级 |
| `pet/window.py` | +6 / −2 | 点击分支开头先取门禁，命中时点击音 / 气泡快捷对话 / `_on_click` / 每日一签全部跳过 |
| `tests/test_click_self_talk_speech.py` | +84 / −0 | `test_gate_suppresses_click_sound_and_click_feedback`（门禁期不播音效、不触 `_on_click`，解除后恢复） |
| `tests/test_crash_diagnostics.py` | +38 / −0 | 崩溃日志头行、faulthandler 启用、异常钩子替换并在 `finally` 还原 |
| 文档 / 版本 | — | 台账、README、AGENTS 快照、版本 4.4.64 → 4.4.65 |

### 未改动（有意保留）

- 历史 PR 报告、`RELEASE-*`、`SETTINGS-CHANGE-GATES.md` 历史门禁行与归档卷旧段：历史证据不改写。
- 右键菜单 / 托盘「AI 对话」入口：4.4.64 只删热键，入口保留（用户口径只提热键）。
- `pet/tts/edge.py` 与插件侧 TTS 链：用户口径由插件自己的链配置决定，桌宠不另做选择。

## 三、实现要点

- **门禁状态挂在 host 上**（legacy `PetWindow` / overlay 壳 / 子宠 `_SpriteSelfTalkHost` 各一只）：`_click_interaction_active` / `_click_interaction_speech_pending` / `_click_interaction_bubble` / `_click_interaction_since`。点击入口只读一个布尔；轮询期间才起 80ms QTimer，结束即清状态并停表。结束条件 = 气泡不可见且（有语音待播时）宿主 `on_self_talk_speaking()` 不忙；600s 上限防锁死。
- **DSH 结论码与非结论错误分离**：`TtsRefused` 只在 `VERDICT_CODES` 抛（服务层停链只出文字）；其余 `HTTPError` `RuntimeError` 让服务层照常尝试本地链。这样 4.4.62 删 SAPI 后的链是 `[dsh, edge]`（未配 DSH 时 `[edge]`）。
- **崩溃取证**：只做旁路记录，不拦截异常；文件在 `pet-*.log` 命名空间内随 7 天清理回收；`faulthandler` 在原生段错 / abort 时 dump 全部 Python 线程栈，补上「日志戛然而止无现场」的空白。

## 四、性能分析

**方法（可复现）**：以下两条今日在本机复测（2026-12-18，仓库根目录）：

```bash
CODEBUDDY_SAFE_DELETE_ENABLED=0 QT_QPA_PLATFORM=offscreen .venv/Scripts/python - <<'EOF'
import os, sys, time, tempfile
sys.path.insert(0, os.getcwd())
import pet.window_alerts as wa, pet.app as appmod
from pet.config import Config
h = type("H", (), {})()
N = 2_000_000
t = time.perf_counter()
for _ in range(N): wa.click_interaction_active(h)
print("gate(ns/call)", (time.perf_counter() - t) / N * 1e9)
with tempfile.TemporaryDirectory() as td:
    cfg = Config(base=td)
    ts = []
    for _ in range(5):
        appmod._crash_log_handle = None
        t = time.perf_counter(); appmod._setup_crash_diagnostics(cfg)
        ts.append((time.perf_counter() - t) * 1000)
        appmod._crash_log_handle.close()
    print("crash ms", [round(x, 2) for x in ts])
    print("log bytes", os.path.getsize(os.path.join(str(cfg.dir), f"pet-crash-{os.getpid()}.log")))
EOF
```

环境：`Windows-10-10.0.26300-SP0`，Python 3.11.9 (MSC v.1938 64-bit)，仓库 HEAD `5d095c7`。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| `click_interaction_active(closed)` 单次调用 | **80 ns/call**（N = 2,000,000 次循环均值） | 热路径（每次点击入口多一次 `getattr`） |
| 崩溃取证启动开销（`_setup_crash_diagnostics`） | 5 次：**1.00 / 1.03 / 1.13 / 1.15 / 2.45 ms**（中位 1.13 ms，首次含目录 / 文件创建 2.45 ms） | 新增，仅启动 1 次 |
| 崩溃日志常态写入 | **44 字节 / 次启动**（头行一条） | 新增，仅启动 1 次 |
| 受影响切片复测（21 文件） | **849 passed in 104.71 s** | 既有（回归确认） |
| 全量并行（`scripts/run_parallel_suite.py`，R31 各笔台账实测） | 4.4.62：363 文件 / 7321 收集 → 7306 passed / 15 skipped；4.4.63：363 / 7327 → 7312 / 15，**191.9 s**；4.4.64：362 / 7325 → 7310 / 15，**183.1 s**；4.4.65：363 / 7327 → 7312 / 15，**195.5 s** | 既有（与 R27 7235 / ~164 s、4.4.61 7297 / ~180 s 同量级） |

**结论**：
① **稳态开销**：门禁关闭时点击路径只多一次 `getattr`（实测 80 ns）；80ms 轮询定时器只在门禁激活期间存在，结束即停并清属性，空闲时零定时器。TTS 总开关删除只是减少分支，链形由 `synth_attempts` 配置决定；SAPI 删除后少一个 provider 探测。
② **新增路径绝对成本与触发频率**：崩溃取证只在启动时 1 次，1.0–2.45 ms、常态 44 字节 / 次，仅原生崩溃 / 未捕获异常时写栈；点击门禁只在点击触发回应后激活，最长 600 s，每 80 ms 一次 `isVisible` + 探针调用。
③ **新增系统调用 / 网络 / 磁盘 / 线程**：启动多打开 1 个崩溃日志文件（`open(..., "a")`）+ `faulthandler.enable`；门禁复用现有 Qt 定时器机制、不开新线程；DSH 回退路径只改异常类型判定，不新增网络请求（405 后本来就要尝试本地 edge）；SAPI 删除移除 COM / 原生调用路径。
④ **内存与缓存**：崩溃日志句柄 1 个、常态 44 字节 / 次启动（崩溃时追加线程栈 dump），随 7 天清理回收；门禁属性仅在互动期挂在 host 上、结束即置 `None / False`；语音缓存键与裁剪逻辑未变。
**说明（如实）**：四笔提交当时未单独采集逐路径基准，本节的微基准为 2026-12-18 补测；未见需要新增独立基准脚本的改动。

## 五、实机运行记录

- **环境**：本机 Windows（`Windows-10-10.0.26300-SP0`），venv Python 3.11.9，`QT_QPA_PLATFORM=offscreen`，`CODEBUDDY_SAFE_DELETE_ENABLED=0`。
- **受影响切片复测（2026-12-18，补报告时复跑）**：

  ```
  $ pytest -q tests/test_config_schema.py tests/test_desktop_pet_features.py \
      tests/test_feature_modules_gating.py tests/test_menu_layout.py \
      tests/test_overlay_window_capabilities.py tests/test_self_talk_voice_precache.py \
      tests/test_settings_page_guide.py tests/test_settings_sidebar_and_chrome.py \
      tests/test_single_process_shared.py tests/test_tts_dsh.py tests/test_voice_chime.py \
      tests/test_voice_chime_service.py tests/test_voice_chime_settings_layout.py \
      tests/test_window_privacy.py tests/test_click_self_talk_speech.py \
      tests/test_crash_diagnostics.py tests/test_hotkeys.py tests/test_settings_copy_lint.py \
      tests/test_settings_interaction_tabs.py tests/test_settings_search_aliases.py \
      tests/test_tts_slot_chain_e2e.py -p no:cacheprovider
  ............................................................... [100%]
  849 passed in 104.71s (0:01:44)
  ```
- **各笔提交时台账记录的实际验证**（详见归档卷 R31）：
  - 4.4.62：受影响切片 97 passed / 59 passed；ruff 净；并行全量 363 文件 / 7321 用例 → 7306 passed / 15 skipped / 0 failed / 0 errors。
  - 4.4.63：`test_tts_dsh.py` / `test_tts_sapi_thread.py` / `test_voice_chime_service.py` / `test_self_talk_voice_precache.py` 212 passed；ruff 净；并行全量 363 / 7327 → 7312 / 15，191.9 s。
  - 4.4.64：切片 612 + 136 + 20 passed；ruff 净；并行全量 362 / 7325 → 7310 / 15，183.1 s。
  - 4.4.65：受影响 20 passed；ruff 净；并行全量 363 / 7327 → 7312 / 15，195.5 s；`tests/test_pr_report_discipline.py` 等守门测试通过（补报告后复跑通过，见第六节）。
- **用户现场与外部机器报告**：用户真实反馈「开启 DSH 后端后报 405 合成失败只出文字」「外部保存设置 → 台词语音预缓存流程崩溃（另一台机器 2026-12-18 07:20:06 闪退，无 WER / 无 dump / 日志在预缓存完成行中断）」「连续点击过快时偶尔 edge 偶尔 Windows 本地语音」「全屏自动穿透没生效」「点击门禁没挡点击音效」；4.4.65 归档段记录了对外机日志的分析（`http-405` 停链 + `.wav`/`.mp3` 交替 + 无门禁 → 判断版本为 4.4.62 或更早；`--settings` 子进程不终止主进程，排除「保存设置重建主进程」推断）。
- **边界与失败路径**：4.4.64 测试断言旧配置 `voice_chime_tts_backend="sapi"` 回落 edge 且 TTS provider 表无 `sapi`、设置页无 sapi 字段行；4.4.62 断言旧配置残留 `voice_enabled=false` 不再静音；4.4.63 断言 405 / 404 / 非插件 502 不进 `TtsRefused`；4.4.65 断言门禁期 `mouseReleaseEvent` 不播音效、`first-run` 等其它行为不在门禁期被误伤（解除后恢复）。
- **无法自动验证的能力**：① 真实 DSH 链上的 TTS 出声（用户环境 + 真实供应商配置）——未做，桌宠 `AGENTS.md` 快照「next」仍是重启 DSH Web + 桌宠到 4.4.65 真机验证；② 另一台机器的闪退根因——只拿到日志片段，无 WER / dump / crash log，4.4.65 的取证钩子要等下一台机器再次复现才能拿到现场；③ 未打包、未发 Release（四笔台账均记「未打包、未发 Release」）。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check .` | All checks passed（2026-12-18 复跑） |
| 受影响切片 | `pytest -q <R31 涉及的 21 个测试文件>` | **849 passed**，104.71 s（2026-12-18 复跑） |
| 报告纪律 | `pytest -q tests/test_pr_report_discipline.py tests/test_packaging_keyring_notices.py tests/test_tts_slot_chain_e2e.py` | **286 passed**（2026-12-18，补录后复跑） |
| 聚焦（4.4.62） | 台账记录 | 97 passed / 59 passed |
| 聚焦（4.4.63） | 台账记录 | 212 passed |
| 聚焦（4.4.64） | 台账记录 | 612 + 136 + 20 passed |
| 聚焦（4.4.65） | 台账记录 | 20 passed |
| 全量（并行） | `python scripts/run_parallel_suite.py` | 4.4.62 7306/15；4.4.63 7312/15（191.9 s）；4.4.64 7310/15（183.1 s）；4.4.65 **7312 passed / 15 skipped**（收集 7327，195.5 s） |
| 台账 | `python scripts/ledger_index.py --check` | 一致（31 轮 / 219 段） |

## 七、已知限制与后续

1. 4.4.64 起 edge 失败只出文字，不再有 SAPI 兜底——这是用户明确裁定，不打算恢复。
2. 点击门禁 600 s 安全上限：极端情况下（气泡一直可见且语音探针卡住）到点自动解除，按下一次点击正常处理。
3. 崩溃取证只能覆盖下一次复现（`faulthandler` / excepthook / 事件循环退出）；无法回溯已经丢失的那次外机闪退。
4. 仍未做：Windows 打包验证（Inno / onedir）与真机 TTS 链验收；见桌宠 `AGENTS.md` 快照「next」。

## 八、风险与回滚

- **影响面**：TTS 消费路径、设置页 TTS / 热键 / 菜单布局快照、点击事件入口（legacy / overlay）、启动阶段钩子。
- **配置迁移**：退役键 `voice_enabled`、`voice_chime_sapi_voice`、`voice_chime_sapi_rate`、`hotkey_open_chat` 在 `save()` 时清理，旧 `voice_chime_tts_backend="sapi"` 读入回落 edge；不新增必需配置键。
- **回滚**：四笔可按 `git revert 5d095c7 031df8d f2d9fb7 9670905` 逆序回滚；回滚 4.4.64 会恢复 SAPI 文件与 `comtypes` 依赖；被清理的退役键不会自动写回（回滚后走各自默认值）。
