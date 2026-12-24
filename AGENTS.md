# Engineering guide

## Project shape

This is a PySide6 desktop-pet application. `python -m pet` enters through
`pet/__main__.py`; `PetApp` owns application-level services, `PetWindow` owns
interactive pet behavior, and `MovieLibrary` owns animation media. Keep Qt
objects on their owning thread and communicate across threads with queued
signals.

```mermaid
classDiagram
    class PetApp {
      +start()
      +switch_character()
    }
    class Config
    class PetWindow {
      +request_link_anim(name)
      +show_bubble()
    }
    class MovieLibrary {
      +movie(name)
      +movies()
    }
    class OverlayShell {
      +start()
      +spawn_pet()
      +exit_pet(sprite)
    }
    class PetSprite {
      +advance(dt)
      +set_pos(pos)
    }
    class SpriteCollisionWorld {
      +tick(sprites, dt)
    }
    class ChatService

    PetApp *-- Config
    PetApp *-- PetWindow
    PetApp *-- OverlayShell
    OverlayShell *-- PetSprite
    OverlayShell *-- SpriteCollisionWorld
    PetWindow --> MovieLibrary
    PetSprite --> MovieLibrary
    PetApp ..> ChatService : optional UI
```

**Two render topologies, one process.** `PET_RENDER_TOPOLOGY=overlay` (dev env
flag, read only in `pet/overlay_shell.is_overlay_topology`) renders every pet as a
`PetSprite` inside an `OverlayWindow`; multi-pet is in-process
(`AppShell.spawn_in_process_window` / `OverlayShell.spawn_pet`, slot identity via
`pet/overlay_spawn_state.py`). Each **occupied display** has its own
`OverlayWindow`, owned by a `pet/screen_host.ScreenHost` that also owns that
screen's behaviour/collision/physics worlds (screen-local coordinates: equal local
coordinates on two displays are not the same point), while the shell, the
`TickDriver` timer and every shared service stay single. `OverlayShell.overlay`
and the three controllers are the *home* host's views; anything that means
"every pet/window" enumerates `shell.hosts()`. `host_for_sprite(sprite)` and
`move_sprite_to_screen(sprite, screen, global_pos=None)` are the per-pet screen
seams (normal drag crosses screens with them; `ScreenHost` bounds come from the
profile's `screen_name`/`rx`/`ry`). The whole cross-display capability is gated by
the global `allow_cross_screen` key (default off, snapshotted once per process like
`stream_capture_mode`): off = every pet stays on the screen the shell started on,
one window, drags cannot cross, no second host is created. `screen_name` is the
pet's *screen assignment*: it is stamped at first placement (every pet, so a child
never silently follows the main pet to another display) and rewritten only by a
deliberate cross-screen move (`_remember_sprite_screen`). `_save_child_geometry`
writes the assignment together with ratios/facing/scale **only while the pet is on
its assigned screen**; a temporary host (switch off, or the assigned screen
unplugged) writes no geometry key at all, so neither the assignment nor the ratios
it recorded on its own screen are eaten — turning the switch back on and restarting
returns each pet to its own screen at its own position. The topology verdict also reads the persistent
`stream_capture_mode` key (main `config.json`, snapshotted once per process by
`pet/overlay_settings_command.is_overlay_topology`): capture mode is a
restart-level switch to the legacy single-window path, where the pet is a real
title-bearing window OBS can enumerate (the window capability follows the main
config), only active slot0 has a capture window. Restoring slot0 is allowed;
extra pets are refused without modifying the stored child active identities.
`--slot N` selects an existing active identity, never creates a second instance
or activates an empty slot. `PetWindow` remains the capture/legacy surface; use
`SlotRoutedConfig` for its profile/global ownership rather than a second truth.

Pet identities are fixed 0..128. Profiles live only in `config-slot-N.json`,
global settings in `config.json`, and active membership in versioned
`overlay-active-pets.json`. Closing a pet preserves its profile and services,
never promotes another pet or quits the app. Application exit preserves active
membership. Profile writes/reset share the directory lock and profile generation;
raw slot `Config.save` is intentionally refused. A corrupt `config-slot-0.json`
degrades that slot only: it stays empty (kept out of the in-memory active set),
its file is never touched, and the diagnosis names its path — every other
non-ok `migrate_slot0_profile` status still aborts startup, because those mean
the global config or the migration itself is untrustworthy. Active membership is
written only by explicit user generate/close, and those writes back up a corrupt
`overlay-active-pets.json` before replacing it (`on_broken="backup-overwrite"`)
and report a failure visibly; startup and exit never rewrite it. Reset and
autostart are global-scope settings reachable from every pet's settings page:
the sidebar exposes per-pet and global reset as two separate actions, and
`autostart_wanted` is editable everywhere with its "affects all pets" scope
stated in the row.

The multi-process multi-pet layer (cross-process collision IPC, slot file locks,
instance launcher, child-pet taskkill cleanup, runtime-marker live consumers) was
deleted in Phase 4.4b; `tests/test_architecture.py` guards that the retired modules
stay gone and are never imported again. Collision math is pure (`pet/collision.py`
+ `pet/sprite_collision.py`); the island's stadium clamp lives in
`sprite_collision.capsule_circles` via `pet/island/bridge.py`.
  > **D52（fork）**：`pet/island/` 已整体删除——上面这句对 `pet/island/bridge.py`
  > 的引用在 fork 中不适用。
  > **D124（fork）**：`capsule_circles` 与碰撞世界的「静态成员」接口
  > （`add_static_member` / `FLAG_STATIC` / `STATIC_RESTITUTION`、岛速时效、
  > 落岛落定、探头×岛豁免）一并删除——灵动岛退役后产品侧再无注册者；
  > `solve_collision_impulse` 对无限质量体恒按 e=0 吸能，碰撞世界只剩宠-宠 pair。

`pet/multi_window_shared.py` is always on, but its members are now conditional:
the agent_link manager and proactive watcher exist only while their feature
module is active (see below); the process-wide fullscreen watcher is fan-out to
every window or sprite (under the overlay topology it is not started — the
overlay shell owns its own `FullscreenCursorWatcher`). The DSH bridge directory
has exactly one reader: `DshMonitor` (one `DirGlobTailer` + one polling thread;
parsed records feed both the signal dispatch and the pure 8-state converger in
`pet/agent_link/dsh_state.py`, with the DSH port probe folded into the same thread),
started by `AgentLinkManager.apply_config` only while `agent_link.dsh` is
enabled.

**Feature-module activation layer (2026-10-21, `pet/features.py` +
`pet/feature_activation.py`).** Non-core capabilities (weather, divination,
todo, festival, voice, chat, file_interpret, vision, proactive,
agent_link, dynamic_island, quick_launch, system_tools) are gated by a global
`feature_activation` set in `config.json` (`{"version": 1, "enabled": [...]}`;
`null` = undecided → one-time migration: upgrades inherit everything, fresh
installs get pure core). The main process freezes a snapshot before any
optional service is built (`decide_and_freeze` in `pet/app.py`'s main
startup); the settings process freezes from the on-disk pending set
(`freeze_for_settings_process`). All three gate layers share one predicate,
`feature_activation.is_active(fid)` (unfrozen → always true; unknown id →
true; frozen → hard-dependency-resolved membership): menu projection in
`context_menus/registry.available_ids` (layout resolution drops empty
submenus and never writes the filtered tree back), settings pages (inactive
modules' tabs/groups/pages are not constructed and never written back;
claimed-but-unmounted to stay out of the 待分类 leftovers), and execution
seams (services are not constructed — gate before construction, not stop
after — timers/threads/hotkeys/precaches stay off). Gating tests:
`tests/test_feature_modules_gating.py`.
  > **fork 模块清单（2026-12-05 校准）**：上面括号里的 `dynamic_island`（D52）与
  > `quick_launch`（D51）已删除，现行清单以 `pet/features.py` 的 `FeatureSpec` 为准
  > （天气 / 抽签 / 待办提醒 / 节日提醒 / 语音 / 语音输入 / AI 对话 / 文件解读 /
  > 看看屏幕 / 主动识屏 / Agent 联动 / 直播弹幕 / 系统工具，共 13 个）。

## Change discipline

- Preserve user changes in a dirty worktree and keep generated build output out
  of commits.
- Fix behavior test-first at a public seam. For Qt regressions, use real
  event loops and process boundaries; mock only operating-system or network
  boundaries that cannot run deterministically.
- A fix is complete when the focused regression is red before the product
  change, green afterward, and verification matches the risk gate below.
- Run the full suite for shared models/config migrations, application lifecycle,
  threading, packaging/dependencies, platform branches, changes spanning
  multiple test domains, or the final accumulated branch before merge.
- Focused plus related tests are sufficient for a local presentation token or
  isolated widget behavior when interfaces, persisted data, lifecycle, and
  platform dispatch are unchanged. Record why the full suite was skipped.
- Keep QLocal test server names short. POSIX converts names to Unix socket paths,
  whose limit includes the system temporary-directory prefix.

## Delivery evidence discipline (2026-09-22 起，硬要求)

每个 PR 必须交付**三份证据**，缺一即视为未完成，审查时按缺陷提出
（模板：`docs/PR-REPORT-TEMPLATE.md`；细则：`docs/DEV-HANDOVER.md` §8.2/§8.3）：

1. **修改文件说明**：逐文件写「改了什么 + 为什么」，含增删行数（`git diff
   --numstat`）与新增/删除文件。只写「修了 bug」不算说明。
2. **性能分析**：受影响路径的**实测**数字（命令 + 环境 + 样本量），并逐条回答
   稳态开销、新增路径成本与触发频率、有无新的系统调用/网络/磁盘/线程、内存有无
   增长。**形容词不算分析**——用「可忽略 / 更快 / 优化了」代替数字视为没写。
3. **实机运行记录或报告**：在本机真实环境（不是 CI、不是 mock）跑过什么的记录：
   命令、真实输出、以及用户可见行为的确认。无法自动验证的能力，必须给出
   「为什么不能自动」的排查证据（探针结果），不许用沉默代替结论。

落地形式：报告写入 `docs/PR-REPORT-<主题>-<YYYY-MM-DD>.md`，在 `docs/INDEX.md`
的「PR 报告存档」登记（新文档入场规则），PR 描述放摘要 + 链接。
`tests/test_pr_report_discipline.py` 对本日期之后的报告强制校验四个必备章节与索引
登记；历史报告豁免。**豁免**：纯文档/文案/依赖版本号这类不改变运行行为的改动，
可只保留第 1 条，但必须在 PR 描述里写明豁免理由。

## CI cost discipline (learned 2026-09-06, PR76 CI loop)

CI 反复红的代价极高（每轮 5-10 分钟 + 诊断烧调用额度）。硬性规矩：

- **推送前必过三道本地门**：ruff、全量 pytest（经 `scripts/run_full_suite.py`）、受影响时序测试族的高负载
  复跑（本地 CPU 打满跑 3 遍）。缝合/脚本化改动后必须重跑 ruff——
  重复定义/残留 import 这类一眼问题不许交给 CI 去发现。
- **写时序测试 = CI 优先纪律**：新测试涉及真实线程/Qt 事件循环时，一律
  事件同步（Event/Condition）+ 宽预算（CI 慢 runner 是本地数倍慢），
  禁止固定 sleep 猜测时序、禁止赌目录枚举顺序、禁止用 monotonic 绝对值
  做回拨算术（CI runner 是新开机的，uptime 可能只有几百秒）。
- **CI 红先读日志再动手**：连续两轮修同一族测试不绿，停止重试，把族
  隔离出主套件（对齐 webm 生命周期族先例），别在 PR 门禁里赌时序。
- 诊断类排查能本地复现就不派付费子代理；派子代理必须给齐已知排除项，
  避免重复劳动烧额度。

Run focused tests before the full suite. Run the full suite through
`python scripts/run_full_suite.py` — never bare `python -m pytest -q` when
something waits for the process to exit: on Windows the suite crashes
intermittently (see `scripts/ci_shards.py`) and a crashed or hung pytest
process may never exit — one such run sat silent for 37 minutes on
2026-12-13. The script's watchdog ends the process tree and reports a reason
instead, and takes the suite with it if the launcher itself is killed. It sets
`QT_QPA_PLATFORM=offscreen` (set it yourself in other headless runs). A restricted macOS
sandbox may deny Unix socket creation; rerun QLocalServer tests with local IPC
permission rather than treating errno 1 as a product failure.

## Fork ledger, upstream policy & status snapshot

- **`UPSTREAM.md`** (repo root) — fork origin, remote layout (`origin` = our
  repo, only `main`, never tags; `upstream` = MerZlin upstream, fetch only,
  never merge/push), version scheme `v4.4.N` (N = fork change counter, +1 per
  merged functional change) and alignment rules.
- **Fork ledger**: `docs/fork-deltas.md` (generated index: one row per round
  `R<n>`, one topic per round) + `docs/fork-deltas-archive.md` (archive —
  authoritative narrative, append-only). D numbers are frozen at D190 and are
  never issued again. **Every fork change gets one entry**: append to the round
  it belongs to at the end of that round's entries as
  `**R<n> / <date> 追加：title**` (no new entry, no new number); only a brand-new
  topic opens the next round `### ▌R<n> · title` under the matching
  `## ▌section` (n = max + 1). Then run `python scripts/ledger_index.py` from
  the repo root to regenerate the index and timeline (`--check` verifies).
  Never hand-edit either generated block. The archive also holds the full
  project history up to 2026-12-17, including plugin-side entries of that
  period; **plugin / workspace-doc changes after 2026-12-17 live in the sibling
  `dsh-pet-suite` repo (`docs/pet-suite-changes.md`) and are not appended here**.
- **Status snapshot** (update this line in place when the fork changes; do not
  grow a changelog here): version `v4.4.141` (`pet/__init__.py` `__version__`);
  full pytest baseline **7495 passed / 0 failed / 15 skipped** (collected 7510,
  full parallel rerun on 4.4.96, 2026-12-23, 158.1 s; 4.4.97 only bumps
  version markers, cpp-only packaging additions rerun cpp suites + self-test);
  **v4.4.104 is NOT published as a software Release** (old releases
  v4.4.61–v4.4.77 were withdrawn on 2026-12-22; only the `assets-v1` asset
  release remains; product name `dsh-pet-standalone`, data dir keeps the old
  name; M4-T9-1 builds a local C++ installer `whale-pet-cpp-0.12.0-setup.exe`
  78.5 MB via cpp/scripts/package_windows.py, not published);
  license = AGPL-3.0-or-later from 4.4.82 (same as `dsh-pet-suite`);
  C++ rewrite: `cpp/` (CMake + Qt 6.12.1 LTS + Network + WebSockets + FFmpeg 8.1 LGPL `libvpx-vp9` (trimmed self-build) + ONNXRuntime 1.32.0 MIT + Qt6::Sql, M4-T46) beside the untouched
  Python version, sharing assets read-only, separate data dir;
  upstream MerZlin MIT copyright + licence text kept verbatim in `NOTICE` and
  `THIRD_PARTY_NOTICES.md` §0; repository history was reset to a single AGPL
  initial commit and the old tags / Releases were deleted (user confirmed all
  earlier downloads were internal tests only; local backup branch
  `backup/pre-agpl-history` kept, not pushed); `update.json` static fallback
  removed until the next real Release; character assets (CC BY-NC-SA family)
  and the xiaoke pack (CC BY-NC-SA 4.0) are NOT under the AGPL;
  next = install the next packaged build and verify on real hardware:
  (a000000000) 4.4.141: C++ M4-T46 - online character pack catalog & part download/install (user: 继续; gap list item 1 second half, after M4-T45 frame-sequence foundation): new core/PackRegistry.{h,cpp} (packs-index.json parse, PET_PACK_REGISTRY + 4 default URLs, trusted https whitelist, packArchiveName, app_min version check); new core/PackZip.{h,cpp} (self-contained ZIP_STORED safe unpack: path traversal / case-fold / suffix .webp+.json / symlink / budget / CRC32 guards, zero new deps); new core/PackInstall.{h,cpp} (fetchRegistry multi-source, downloadPart HTTP Range resume + sha256/bytes double check + multi-URL retry, frameDigest, installPart part.json parseIndex + release identity + per-clip frameDigest & playable check + .__old__ transactional landing + receipt, recoverInstalls, installedPacks/isActive/usePack); new ui/PacksPanel.{h,cpp} wired into SettingsDialog "角色与素材" page + AppController startup recovery & packsChanged bubble (installed cards + 使用这套, online cards with background std::thread fetch/download/install + progress); test_core +4 (79 passed, eleven suites 79/9/12/11/13/16/12/15/21/9/11, 0.15.41 assert); deploy self-test 99 PASS; known limits: zip ZIP_STORED only (legacy发行口径; deflate rejected), no deflate/zip64, no per-sidecar journal (.__old__ rollback + startup recoverInstalls), real network range-resume / multi-source / on-device install look unverified; see ledger R32 T46;
  (a000000000) 4.4.140: C++ M4-T45 - lossless frame-sequence playback foundation (user: 继续; gap list item 1 "character pack online catalog & part download/install" scoped by user to "先补帧序列播放地基" — legacy online packs are lossless-frame-v1 frame sequences while C++ only read webm, so direct download/install would "装了播不了"): new core/CharacterPack.{h,cpp} (character.json index parse, path-traversal guard, admissible fail-closed gate checking frame count/encoder/fps/canvas/content_sha/consecutive f_%04d.webp, coreGaps over idle/move/turn/click/drag, atomic setActive + activeVersionDir); new core/FrameSeqClip.{h,cpp} (QImageReader/qwebp per-frame RGBA8888 alpha decode, no frame table materialization); core/ClipPlayer abstracts ClipDecoder and dispatches dir->FrameSeqDecoder / file->WebmDecoder; core/CharacterLibrary loadFromPack discovers active.json / character.json pack first, fail-closed, reads manifest.json/move_strides.json sidecars; PetWindow ctor/switch pass m_userDataDir; test_core +1 characterPackAndFrameSeqPlayback (75 passed, eleven suites 75/9/12/11/13/16/12/15/21/9/11, 0.15.40 assert); deploy self-test 99 PASS; known limits: packs-index.json online catalog, part download + SHA-256, safe zip unpack transactional install, settings "角色与素材" online pack cards / "使用这套" button not ported (next round), active.json pointer drives load but has no UI switch yet, first-run frameseq provisioning not ported (C++ still defaults to built-in webm), real hardware frameless pack look unverified; see ledger R32 T45;
  (a000000000) 4.4.139: C++ M4-T44 - chat window classic/modern dual style (user: 继续; gap list item 8: legacy chat_ui_style two chat windows): Config chatUiStyle (legacy key chat_ui_style, modern/classic, default modern, dirty->modern) + toJson/fromJson + LegacyConfigImport whitelist; ui/ChatWindow setUiStyle/uiStyle/syncSessionCombo (modern=700x700 + left sidebar, classic=430x780 phone shell + header session combo with slot prefix, sidebar hidden, both share the same session projection/bubble/background/composer pipeline, switch keeps active session); SettingsDialog "DSH 连接 → 对话窗外观" adds 对话窗口 combo (肥鱼版 DeepSeek / 肥鱼牌小手机, order matches legacy CHAT_UI_STYLE_LABELS); AppController applyChatAppearance calls setUiStyle so save takes effect immediately; test_core +1 chatUiStyleDualWindow (74 passed, eleven suites 74/9/12/11/13/16/12/15/21/9/11, 0.15.39 assert); deploy self-test 99 PASS; known limits: both styles share one background/card-opacity config (legacy had per-style background keys), classic title-bar pin/minimize/follow-pet/session CRUD buttons not ported, real hardware style-switch look unverified; see ledger R32 T44;
  (a000000000) 4.4.138: C++ M4-T43 - file interpret confirm prompt + progress heartbeat + interval setting (user: 继续; gap list item 7): Config file_interpret.progress_interval_seconds (5-120, default 15) + SettingsDialog spin; new ui/FileInterpretPrompt sticky two-button bubble (解读/不用了) aligned to PetWindow::bubbleAnchor(); AppController onFilesDropped plays eat animation then offers confirm only when module+switch enabled, offerFileInterpret filters text files with explicit feedback, startFileInterpret runs m_fileInterpretHeartbeat progress bubble (已读字数/耗时) and completion/stop/failed summary bubbles, applySettings resyncs interval; test_core +1 fileInterpretPromptAndProgressInterval (73 passed, eleven suites 73/9/12/11/13/16/12/15/21/9/11, 0.15.38 assert); deploy self-test 99 PASS; known limits: completion bubble truncates at 300 chars, full legacy show_alert queue/priority/quiet interaction not ported, no truncated-file-count subtitle, real hardware confirm/heartbeat look unverified; see ledger R32 T43;
  (a000000000) 4.4.137: C++ M4-T42 - tray menu completion + mouse-through switch (user: 继续; gap list item 3 / priority 5: tray missing 6 groups): Config.clickThrough->mouseThrough with legacy key mouse_through written and old C++ click_through read for compat (canonical wins), legacy import knownKeys updated; PetWindow setMouseThrough/mouseThrough/effectiveMouseThrough + applyClickThrough composes user and fullscreen passthrough onto Qt::WindowTransparentForInput, bubble hint on enable; AppController setupTray adds 快速对话（气泡）, 切换角色 submenu (assets + user dir, current checked, onCharacterSwitch), 鼠标穿透/全屏时自动隐藏(Win32)/开机自启 checkables, 打开 DSH 界面 (dsh_base_url, D78), aboutToShow syncs checks + dismisses bubble; onConfigToggled adds mouse_through/auto_hide_fullscreen (applySettingsFromToggle helper), apply applies mouseThrough, proactive petMouseThrough callback reads effectiveMouseThrough; test_core +1 mouseThroughAndTrayCompat (72 passed, eleven suites 72/9/12/11/13/16/12/15/21/9/11, 0.15.37 assert); deploy self-test 99 PASS; known limits: Win32 passthrough uses Qt::WindowTransparentForInput not native WS_EX_TRANSPARENT, real tray popup/multi-character switch unverified, character_aliases still unported; see ledger R32 T42;
  (a000000000) 4.4.136: C++ M4-T41 - one-click update download/install loop + settings online-update page (user: 继续; gap list item 2 / priority 4: Updater::downloadAndInstall had zero callers and settings update page had no actions): Updater adds isChecking/isDownloading reentry guards (m_checkReply/m_downloadReply), checkStarted/downloadProgress signals, openDownloadPage(release) with isTrustedPageUrl, and fixes downloadAndInstall memory bugs (stack reference capture of received -> shared_ptr; use-after-free on file->errorString() after delete; commit failure check); SettingsDialog "更新与关于" gains 在线更新 card (updateStatus, checkUpdateButton/installUpdateButton/manualUpdateButton, updateProgress, updateNotes, updateCheckRequested/updateInstallRequested/updateOpenDownloadPageRequested, setUpdateChecking/Result/Downloading/Progress/Failed/Installing); AppController wires settings actions to Updater, syncUpdatePageFromPendingRelease on open, updates page on updateChecked/checkStarted/downloadProgress/checkFailed/installReady and notifies when settings hidden; test_core updaterVersionAndTrust extended with page trust + update page state machine (71 passed, eleven suites 71/9/12/11/13/16/12/15/21/9/11, 0.15.36 assert); deploy self-test 99 PASS; known limits: real download->sha256->silent Inno install E2E unverified, no legacy can_auto_install check or author section, auto-check still notifies with open-page (one-click install lives in settings page); see ledger R32 T41;
  (a000000000) 4.4.135: C++ M4-T40 - agent-link G2.5 proactive-screen guard (user: 继续; gap list item 6 / priority 3: busy agent should suppress proactive screen talk): core/AgentLink busyAgentOwnsProcess(agentLink, lastStates, processName, title) mirrors legacy AgentLinkManager.busy_agent_owns_process (opencode.exe/cursor.exe process hints, dsh title contains "deepseek harness", claude unmapped; requires agent_link switch on and state in thinking/working); ProactiveWatcher::Callbacks adds agentOwnsProcess(process,title), onTick calls it after G2 whitelist match and before G3 dwell (skip without recording dwell/capture); AppController injects callback reading agentLink config + m_agentLastState live; test_agent_link +1 busyAgentOwnsProcessGuard (21 passed, eleven suites 71/9/12/11/13/16/12/15/21/9/11, 0.15.35 assert); deploy self-test 99 PASS; known limits: legacy approval/question persistent interaction bubbles (tool/question body, id-based dismissal) still not ported (state-edge bubbles only), G2.5 guard verified by pure logic only, real three-agent + proactive E2E unverified; see ledger R32 T40;
  (a000000000) 4.4.134: C++ M4-T39 - chat D103 session projection fix (user: 逐个开始做吧; gap list item 5 / priority 2: sidebar session switch still sent to dshEntry): DshClient pinSession(entry, sessionId, title, slotName) pins local session cache (no network/signal) so sendMessage/fetchHistory/fetchOlderHistory target the selected session; ChatWindow ProjectedSession + setProjectedSessions groups rows by slot (non-selectable slot header + one real session per (entry, slot), entry label + full title tooltip), view keys = sessionId or entry fallback, activeEntry/activeSessionId/activeSession, switchToSession, selectProjectedSession (silent align to bound slot after resolve), composer unlocked for all live sessions (legacy D103 correction: chat in any sidebar session), sessionSelected(entry, sessionId) + loadEarlierRequested(sessionKey, before); AppController overview->setProjectedSessions, selection pins then fetches that session history, onChatSend uses active entry/sessionId, streamStarted records real sessionId and aligns view, token/activity/vision records use switchToSession, history/paging reconcile by session key, quick chat stays on configured entry (fromQuickChat); test_core extends pinSession send + projected sidebar/composer assertions (71 passed, eleven suites 71/9/12/11/13/16/12/15/20/9/11, 0.15.34 assert); deploy self-test 99 PASS; known limits: no sidebar pin sort or per-row action menu, old-slot rows remain until next overview, real multi-slot DSH E2E unverified; see ledger R32 T39;
  (a000000000) 4.4.133: C++ M4-T38 - feature activation runtime gating (user: 逐个开始做吧; gap list item 4 / priority 1: inactive modules must have zero runtime activity): core/FeatureActivation adds RuntimeGates/runtimeGates/filterHotkeyBindings/liveRelayWanted (read frozen snapshot); AppController wiring — vision guards in lookAtScreen/screenCaptureAsk/startVisionAsk/startVisionPipeline + hotkey binding filter and callback guard; file_interpret onFilesDropped feeding-only + onInterpretFiles silent ignore when inactive; applyProactiveScreenConfig pauses ProactiveWatcher when inactive + preCue/onProactiveLook/onProactiveDshMissing guards; applyAgentLinkConfig stops/skips monitor + onAgentStateChanged guard; LiveRelay started/stopped by liveRelayWanted(dshEnabled) at startup and applySettings; startup logs five gate states; test_core featureActivationAndNetworkInfo +runtime-gate assertions (71 passed, eleven suites 71/9/12/11/13/16/12/15/20/9/11, 0.15.33 assert); deploy self-test 99 PASS; known limits: activation snapshot restart-effective, live DSH double-gate converges on startup/save only, real-hardware inactive look unverified; see ledger R32 T38;
  (a000000000) 4.4.132: C++ M4-T37 - network info dialog + feature module activation (user: continue; gap list network info popup + feature activation): new core/NetworkInfo.{h,cpp} (fetch-once geo via pconline GBK then ip-api fallback, Google generate_204 + GitHub HEAD reachability, isChinaGeo with HK/MO/TW non-mainland and explicit unknown, 5s timeout 64KB cap) and ui/NetworkInfoDialog.{h,cpp} (non-modal singleton, QThreadPool fetch with token guard, retry button, proxy/VPN egress hint, autoFetch=false for tests) and core/FeatureActivation.{h,cpp} (13-module spec, normalizeEnabled damage-preserving, dependency closure with pinned, decideAndFreeze new-install pure-core / upgrade baseline, isActive snapshot); PetWindow menu gating for vision/proactive/agent_link and network info entry keyed by network_info_menu_enabled; SettingsDialog adds network-info toggle and feature activation card (5 unpinned modules, restart-effective); AppController freezes snapshot before service creation and writes initial set; test_core +1 (71 passed, eleven suites 71/9/12/11/13/16/12/15/18/9/11, 0.15.32 assert); full package 99 PASS + qsqlite.dll, installer whale-pet-cpp-0.15.32-setup.exe 112.4 MB, deploy 165.3 MB; known limits: GBK decode via system ANSI codepage (no Core5Compat), gating covers menu nodes only, real-hardware network fetch unverified; see ledger R32 T37;
  (a000000000) 4.4.131: C++ M4-T36 - settings search / reset / import-export (user: continue; gap list settings search/reset/import-export): new core/SettingsSearch.{h,cpp} (keyword hits on label/hint/card+page titles/objectName, colloquial alias subset-of-query hits, dedup preserving order) and core/SettingsIO.{h,cpp} (export Config::toJson UTF-8, import known-key whitelist excluding version with typed ReadStatus, applyImported via Config::fromJson, writeDefaults, QSaveFile atomic); SettingsDialog sidebar settingsSearch + searchStatus with Ctrl+F focus, page switch + searchMatch highlight + Enter cycling, bottom resetDefaults/exportConfig/importConfig buttons with cancel-default confirmation; externalConfigWritten signal reloads config in AppController and closes dialog without writing stale widget values; test_core +1 (70 passed, eleven suites 70/9/12/11/13/16/12/15/18/9/11, 0.15.31 assert); full package 99 PASS + qsqlite.dll, installer whale-pet-cpp-0.15.31-setup.exe 112.3 MB, deploy 165.3 MB; known limits: single global config surface (no per-pet slot), widget-granularity search index, real-hardware look unverified; see ledger R32 T36;
  (a000000000) 4.4.130: C++ M4-T35 - Agent link three built-in monitors (user: continue; gap list Claude Code / Cursor / OpenCode): new core/AgentLinkMonitors.{h,cpp} (cursorLineState/Tool, opencodeEventState/Tool, ClaudeHooks atomic injection into ~/.claude/settings.json with x-dsh-pet marker + PowerShell/Python hook script and user-entry preservation, BuiltinAgentMonitors unified agent-events JSONL tail with no history replay, Cursor 24h/50-file/30s-discovery transcript tail, OpenCode read-only SQLite event rowid incremental with subagent filtering); AgentEventMonitor drives and forwards stateChanged; AppController + SettingsDialog + context menu wire four built-in switches, Claude hooks require explicit user confirmation before writing external config; CMake Qt6::Sql + package_windows.py bundles qsqlite.dll; test_agent_link +2 (20 passed, eleven suites 69/9/12/11/13/16/12/15/18/9/11, 0.15.30 assert); full package 99 PASS, installer whale-pet-cpp-0.15.30-setup.exe 112.3 MB, deploy 165.2 MB; known limits: no multi-instance hook sharing check, Cursor 30s discovery gap, real-hardware three-agent E2E unverified; see ledger R32 T35;
  (a000000000) 4.4.129: C++ M4-T34 — animation menu thumbnails (user: 继续; gap list 动画缩略图; legacy has no toggle, always on): new core/AnimationThumbnail.{h,cpp} (representative frame 0.62, 128px thumbnail with alpha, cache key = absolute path + mtime + size with sha1 disk name, WebM via media::WebmClip on worker thread / GIF via QImageReader jumpToImage, thread-safe LRU 128 memory + LRU 256 disk cache in temp/dsh-pet-thumbs, single-flight coalescing with retired QWaitConditions deleted on destruction); PetWindow animation leaf actions bind by CharacterClip.path, cached icons immediately, placeholder dot + <=2 QThreadPool decodes on aboutToShow, QMetaObject::invokeMethod back to GUI thread to set QAction icon (safe on menu destruction); test_core +1 (69 passed, eleven suites 69/9/12/11/13/16/12/15/18/9/11, 0.15.29 assert); full package 99 PASS, installer whale-pet-cpp-0.15.29-setup.exe 110.6 MB, deploy 160.5 MB; known limits: uncached categories fill icons asynchronously, disk cache in system temp, real-hardware HiDPI look unverified; see ledger R32 T34;
  (a000000000) 4.4.128: C++ M4-T33 — click animation talk bindings + self-talk voice precache (user: 继续; gap list click_talk_bindings / 台词 TTS 预缓存): new core/ClickTalk.{h,cpp} (character_profiles cleaning with canonical ids, 120-char/50-line caps, discoverClickNames from webm/gif stems with catalog.CLICKS fallback, pickText bound-first, collectAllLines, setBindings preserving other fields); new core/SelfTalkVoice.{h,cpp} (EdgeTts cache key/path, classic md5 cache compatibility, isCached, pendingLines); PetWindow::triggerClickReaction uses clicktalk::pickText; AppController::startSelfTalkPrecache/pumpSelfTalkPrecache (startup 9s + settings save, single-flight via m_edgeTts, skip when DSH connected, check toggle/cache per line); new ui/ClickTalkBindingsDialog.{h,cpp}; SettingsDialog 互动 page bindings editor button + precache toggle; Config two keys (character_profiles, self_talk_voice_precache_enabled) + legacy knownKeys; test_core +1 (68 passed, eleven suites 68/9/12/11/13/16/12/15/18/9/11, 0.15.28 assert); full package 99 PASS, installer whale-pet-cpp-0.15.28-setup.exe 110.6 MB, deploy 160.4 MB; known limits: precache only on EdgeTts fallback chain, classic cache compatibility only, real-hardware look unverified; see ledger R32 T33;
  (a000000000) 4.4.127: C++ M4-T32 — chat window background appearance (user: 继续; gap list chat_background_*): new core/ChatBackground.{h,cpp} (nine builtin themes from legacy pet/chat/themes.py, resolveImagePath for builtin:* and custom paths, chat_bg_crops focus priority, cover/contain/stretch scaling and focus-preserving drawOffset, clampCropBox/defaultCropBox, resolveBackground/paintBackground with opacity and scrim); ChatWindow::setBackground + paintEvent + uitheme::chatBackgroundOverlayStyleSheet (light/dark translucent panels, card opacity), QuickChatBubble::setBackground (rounded card background + readable white veil), AppController::applyChatAppearance; new ui/CropDialog.{h,cpp} (drag/wheel/reset); SettingsDialog "DSH 连接 → 对话窗外观" card; Config five fields (modern_chat_background* + modern_chat_card_opacity + chat_bg_crops) with classic chat_background* group fallback; package_windows.py copies assets/chat (2.4 MB); test_core +2 (67 passed, eleven suites 67/9/12/11/13/16/12/15/18/9/11, 0.15.27 assert); full package 99 PASS, installer whale-pet-cpp-0.15.27-setup.exe 110.6 MB, deploy 160.4 MB; known limits: no classic/modern dual chat style switch, crop aspect based on 700x700 default window, real-hardware look unverified; see ledger R32 T32;
  (a000000000) 4.4.126: C++ M4-T31 — chat window Markdown rendering (user: 继续; gap list item 1 对话窗 Markdown 渲染; ported legacy pet/chat/markdown_view.py): new core/MarkdownView.{h,cpp} — preserveLineBreaks (soft newline → two trailing spaces hard break outside fences; blank line inserted before table header following a text line) and markdownToHtml(text, linkColor) using QTextDocument::setMarkdown(GitHub dialect | MarkdownNoHTML): fenced/indented/inline code protected ranges, bare URL explicit <...> autolink (skips protected/labels/targets/already bracketed, trims trailing punctuation + balanced parens, www. gets https://), action segments (full-width （） and half-width () stacks; one nesting level takes outer, deeper only innermost leaves; skips ranges intersecting URL/fence/link targets or partially intersecting inline code; overlapping candidates sorted by (start, -end) longer wins; replaced by placeholder tokens before md4c then restored as italic weak-gray span with minimal inline `code`/`**strong**` support), post-processing drops body style, replaces code font-family decls with Consolas stack + light bg, shrinks heading sizes (xx-large→x-large→large), applies configurable link color; ChatWindow: assistant bubbles (appendAssistantMessage/appendAssistantDelta/prependHistory assistant rows) use markdownToHtml, user bubbles stay escaped plain text, assistant QLabels get openExternalLinks(true) + LinksAccessibleByMouse, transcriptRow/raw text unchanged; QuickChatBubble: renderReply renders markdown into output while displayText()/replyText() keep raw text (new m_shownText), showError escaped; no new config keys; test_core +1 (65 passed / 1 skipped; eleven suites 65/9/12/11/13/16/12/15/18/9/11, 0.15.26 assert); full package_windows run (deploy self-test 99 PASS version 0.15.26, installer whale-pet-cpp-0.15.26-setup.exe 108.2 MB, deploy 158.0 MB); known limits: streaming re-parses markdown on every delta (old 8ms cost throttle not ported), chat background (chat_background_*) deferred to next round, Qt 6.12 toHtml emits one <pre> per code line (tests concatenate all pre blocks like legacy), assistant-only markdown per legacy; see ledger R32 T31;
  (a000000000) 4.4.125: C++ M4-T30 — festival settings completion (user: 继续; gap list 节日自定义文案、节日试听、节日动画、生日): core/Festival.{h,cpp} added cleanFestivalBirthday (loose formats 10-24 / 1/5 / 2.29 / 10月24日 / 1月5号 / 1024 → MM-DD; month 1-12, day clamped by month max incl. Feb 29; invalid → empty), birthdayMatches, festivalsOn dynamic birthday festival (id birthday, name 你的生日, independent of the three category switches, prepended on hit day), festivalQuotePool default birthday wish 生日快乐！ + custom quotes, festivalClipKeywords (festival name, stem without trailing 节 when >2 chars, birthday keywords 生日/蛋糕/长寿面) and matchFestivalClip (substring match in keyword order); ProactiveScheduler previewFestival(Config) for settings preview (uses unsaved UI config, bypasses master switch, does not touch scheduler state; bubble + optional speak + animation), emitFestivalAnimation(day, cfg) (festival_reminder_animation on → first festival hit → festivalAnimationRequested(name, birthday)) wired into tickFestival/catchUpFestival/remindFestivalNow; AppController connects festivalAnimationRequested → PetWindow::playFestivalAnimation and settings festivalPreviewRequested → previewFestival; PetWindow::playFestivalAnimation matches random action pool via matchFestivalClip then playAnimationByName (silent false if none); Settings 节日提醒 page adds 节日动画 checkbox (festivalAnimationCheck), 你的生日 edit (festivalBirthdayEdit), 自定义中文文案/自定义西文文案 QPlainTextEdit (festivalCustomCnEdit/festivalCustomWestEdit, one per line appended to built-in library), 立即试听 button (festivalPreviewButton, always enabled), festivalPreviewConfig() builds from UI, disabled-state sync when festival reminder off, accept saves all four fields; Config festivalReminderAnimation (legacy festival_reminder_animation default true) and festivalBirthday (legacy festival_birthday, cleaned on load) toJson/fromJson/knownKeys +2 (festival_custom_quotes_cn/west already present); test_core +1 (64 passed / 1 skipped; eleven suites 64/9/12/11/13/16/12/15/18/9/11, 0.15.25 assert); full package_windows run (deploy self-test 99 PASS version 0.15.25, installer whale-pet-cpp-0.15.25-setup.exe 108.2 MB, deploy 157.9 MB); known limits: festival animation needs random action names containing festival keywords (中秋/端午/生日 currently match), custom quotes have no count/length cap (legacy free text), real-display look/feel of preview bubble/animation not manually verified; see ledger R32 T30;
  (a000000000) 4.4.124: C++ M4-T29 — easter-egg entry customization + animation category submenu (user: 继续; gap list 彩蛋自定义标题/头像、动画分类子菜单): new core/FunEntry.{h,cpp} (builtinAvatarPath assets/big_blue_fat_fish/ojingjing.jpg; resolveFunAsset legacy rules empty/absolute-missing→fallback, relative tried under assetsRoot then repo root for legacy assets/... values; resolveImageDir empty/invalid→builtin pool with basename under assetsRoot retry) and AppController::openFunImages uses it + menu_easter_egg_title as fun window title; new core/AnimationMenu.{h,cpp} groupRandomActions ported from shared.group_animation_entries (<24 no grouping; dash prefix key or first-char family longest common prefix capped 4; family min 3 members and at least 2 groups; stable count-desc order; residual 更多; no items lost); new ui/OjingjingMenuEntry.{h,cpp} custom menu row widget (27px circular avatar, 105px elided title, 54x20 pointer glyph + hint, hover rounded 9, hover synthesized on show, activated on left release); PetWindow ojingjing branch now QWidgetAction with alias/config title and appearance/theme colors, 0ms close menu then emit funImagesRequested; animations_hub branch now submenu 待机/转向/移动/点击回应/随机动作 (random actions grouped by prefix families) + playAnimationByName (idle restart/skip, turn, click with click gate, random action, move via beginMove; clears click gate and exits edge probe) + AnimMenu subclass for anim_menu_stay_open (stayOpen intercepts left release on leaves with animStayOpen property, trigger without closing; keyboard still closes)  + Config menu_easter_egg_title (≤40 default 厉害了我的鲸), menu_easter_egg_hint (≤20 default 请点击), menu_easter_egg_avatar (default assets/big_blue_fat_fish/ojingjing.jpg), anim_menu_stay_open (default false, not in settings UI) toJson/fromJson/knownKeys +4; legacy nested menu_easter_egg title/hint/avatar flattened (flat wins); Settings 菜单 page new 彩蛋入口 card (enabled + title/hint + avatar file picker + image dir folder picker, disabled states; old 互动·自言自语 趣图弹窗目录 moved there and deduplicated); test_core +1 (63 passed / 1 skipped; eleven suites 63/9/12/11/13/16/12/15/18/9/11, 0.15.24 assert); full package_windows run (deploy self-test 99 PASS version 0.15.24, installer whale-pet-cpp-0.15.24-setup.exe 108.2 MB, deploy 157.9 MB); known limits: no animation thumbnails (legacy async first-frame icons not ported, names only), anim_menu_stay_open only mouse-click stay-open (keyboard still closes), custom menu row visual polish not manually verified on real display; see ledger R32 T29;
  (a000000000) 4.4.123: C++ M4-T28 — edge probe (user: 继续; gap list 边缘探头 edge_probe): ported legacy pet/sprite_edge_probe.py state machine + geometry and window_effects rotated_region_bounds/eased_progress — new core/EdgeProbe.{h,cpp} (constants kProbeAngle 45 / kPeekExposure 0.55 / kEngageExposure 0.82 / kEnterMs 300 / kStraightenMs 250 / kReturnMs 300 / kIdleSeconds 5 / kReentrySeconds 5 / kRestSeconds 0.35 / kTolerancePx 1; rotatedBounds corner rotation bbox; edgeSideAtRest left/right/empty with tolerance; probeTargetX left/right exposure; EdgeProbeState modes Off/Entering/Peeking/Straightening/Straightened/Returning with injected seconds clock: pre-entry rest accumulation, OutCubic tweens, Straightened 5s auto-return, onClicked (PEEKING/RETURNING→straighten, STRAIGHTENED→reset timer, any active session returns true = consumed), onDragStarted clears session/rest/reentry, onThrow clears pose + arms 5s reentry, tick thrown fallback, setEnabled(false) reset) + PetWindow: m_edgeProbe + 33ms m_probeTimer (started when config enabled and visible; stopped+reset on hide/shutdown), onEdgeProbeTick uses bodyRectOnScreen (body local box + frame origin for enlarged window) with atRest = Idle && !dragging && !slingAiming && !throwEgg; entering enlarges window to ceil((w+h)/sqrt2)+2 keeping frame center (m_probeCenterY/m_probeBounds/m_probeExitSide, stops idle roll), per tick positions window by rotatedBounds(bodyWin, window rect, angle) + probeTargetX(side, exposure, projected, bounds) so part stays off-screen edge; paintEvent probe branch rotates frame about window center with facing mirror before rotation; alphaHit inverse transform (rotate -angle, mirror, frame alpha); bubbleAnchorGlobal frame-center based (equivalent when not probing); exit restores base size and snaps body flush inside screen edge + emits positionCommitted; left press records m_probeClickPending (release without drag → onClicked straighten/reset, suppresses click reaction/sound; drag threshold → onDragStarted restore + recompute dragOffset/spring); startThrow calls onThrow; beginMove/onIdleRollTimeout gated during probe; setPetScale/resetToDefaultCorner/hideEvent close probe first; showEvent starts timer + Config edgeProbeEnabled (legacy edge_probe_enabled, default false; toJson/fromJson/knownKeys +1); MenuLayout registers edge_probe (边缘探头, checkable) and default template inserts after hide_pet in pet_controls; showContextMenu addToggle wiring; AppController onConfigToggled branch; Settings 桌宠行为 new 边缘探头 card (edgeProbeEnabled); test_core +1 (62 passed / 1 skipped; eleven suites 62/9/12/11/13/16/12/15/18/9/11, 0.15.23 assert); full package_windows run (deploy self-test 99 PASS version 0.15.23, installer whale-pet-cpp-0.15.23-setup.exe 108.1 MB, deploy 157.8 MB); known limits: single-window arch enlarges window to rotated bounding square while probing (transparent area grows, part off-screen); hide/scale/character switch cancel instead of legacy pause-freeze; no actions/wander during probe; cross-screen uses union bounds when enabled; real-hardware look/feel not manually verified beyond offscreen state/pose/window/click/restore tests; see ledger R32 T28;
  (a000000000) 4.4.122: C++ M4-T27 — window behavior (fullscreen hide / fullscreen passthrough / hide from capture / cross-screen) + desktop notification toggle (user: 继续; gap list 窗口行为 + 零散设置系统通知开关): ported legacy platform_win._fg_fullscreen_probe, window_screen.on_fullscreen_changed / overlay_peripherals.FullscreenWatcher, apply_capture_exclusion and allow_cross_screen semantics — platform/ForegroundWindow +foregroundFullscreen() (Windows: skip own pid / dsh-pet-* / whale-pet-* / pixpin.exe / snipaste.exe / shell classes Progman WorkerW Shell_TrayWnd Shell_SecondaryTrayWnd Windows.UI.Core.CoreWindow / WS_EX_TOOLWINDOW; geometry covers MonitorFromWindow monitor rect and (no caption or topmost); fallback SHQueryUserNotificationState only D3D fullscreen / presentation mode, not BUSY; skip iconic/invisible/cloaked; linux/macos stub false); new platform/CaptureExclusion.{h,cpp} setWindowCaptureExclusion(hwnd,on) (Win SetWindowDisplayAffinity WDA_EXCLUDEFROMCAPTURE fallback WDA_MONITOR, off WDA_NONE; non-win false) + CMake platform sources, shell32 link; new core/FullscreenPolicy.{h,cpp} pure state machine (autoHide / passthrough cfg; hide wins over passthrough; onProbe(hit,visible) no-op on same state, does not latch hidden when window invisible; configure(autoHide,passthrough,visible) converges live incl. hidden↔passthrough↔clear; clearing on exit/both-off); AppController m_fsTimer 1Hz poll (stopped when both switches off; immediate probe on start/settings), applyFullscreenConfig/onFullscreenTick/applyFullscreenBehavior (hide dismisses bubble + hide with m_fsHiddenApplied latch so only self-hidden windows are restored; passthrough → PetWindow::setFullscreenPassthrough; m_quiet->setFullscreen(policy.fullscreen()) with QuietService alsoOnFullscreen reading auto_hide_fullscreen per D88), applySettings hook, systemNotify gated by system_notifications_enabled; PetWindow setFullscreenPassthrough (Qt::WindowTransparentForInput flag, re-show after setWindowFlag, reapply capture exclusion), applyCaptureExclusion (immediate + showEvent replay), playBounds (union of all screens' availableGeometry when allow_cross_screen else current screen) used by isAtGround/moveSpace/startThrow, clampDragTarget (drag clamped to current screen when cross-screen off); Config +5 keys (autoHideFullscreen true, fullscreenPassthrough false, hideFromCapture false, allowCrossScreen false, systemNotificationsEnabled true; toJson/fromJson/knownKeys +5); Settings 常规 page new 窗口与系统 card: windowAutoHideFullscreen / windowFullscreenPassthrough / windowHideFromCapture (Windows-only via ifdef) / windowAllowCrossScreen / systemNotificationsEnabled with legacy tooltips, accept writes back 5 keys; test_core +1 (61 passed / 1 skipped; eleven suites 61/9/12/11/13/16/12/15/18/9/11, 0.15.22 assert); full package_windows run (deploy self-test 99 PASS version 0.15.22, installer whale-pet-cpp-0.15.22-setup.exe 108.1 MB, deploy 157.8 MB); known limits: fullscreen probe Windows-only; passthrough uses Qt WindowTransparentForInput (window hides+reshows once on toggle); cross-screen bounds are bounding union of screens (gaps included on staggered layouts; ground check uses union bottom) and no home-screen memory like legacy; capture exclusion Windows-only (WDA_MONITOR fallback on old Win10); notification toggle only gates in-app NotificationPopup (update checks / runtime notices / autostart cleanup), chat-completion desktop toast not added; real desktop fullscreen/capture behavior not auto-asserted beyond offscreen policy/flag/settings/config tests; see ledger R32 T27;
  (a000000000) 4.4.121: C++ M4-T26 — click sound pack + preview (user: 继续; gap list scattered settings item 1 点击音效包 + 试听): ported legacy pet/click_sound.py resolve_click_sound_candidates/choose_sound + pet/settings_widgets.py ClickSoundPackPicker semantics — new core/ClickSound.{h,cpp} (ClickSoundPack{kind,id,path} for legacy click_sound_pack builtin/file/folder; cleanPack/packFromJson/packToJson; supportedAudioExtensions .wav/.mp3/.ogg/.flac/.m4a; resolveCandidates: default = dataDir/sounds/click.wav over assetsDir/sounds/click.wav, duck = assetsDir/sounds/duck supported sorted, file = existing supported ext, folder = sorted supported up to 128; pickCandidate empty/single/injected index mod/random; play random candidate, wav direct SoundPlayer::playWav, others decodeAudioFile whole-clip + in-process cache ≤32 + SoundPlayer::playPcm; no candidates returns false); platform SoundPlayer +playPcm(pcm16,sampleRate,channels,volumePercent) (win playPcm16Win shared by playWav, reopens waveOut when sample rate/channels change, scalePcm16 skips copy at 100; linux/macos stubs false); waveOut state tracks sampleRate/channels reset in close; PetWindow drops m_clickSoundPath and plays via clicksound::play(cfg.clickSoundPack, m_assetsDir, m_userDataDir, volume, &usedPath) keeping audioDuck 30% mute; Config +clickSoundPack (toJson click_sound_pack object, fromJson clean, legacy click_sound_path migrated to file/custom, unknown kind defaults, knownKeys +1); SettingsDialog 互动/点击与音效 new 音效音源 row: clickSoundPackMode combo (默认包/小黄鸭包/自定义单文件/自定义文件夹（随机）) + clickSoundPreview 试听 (plays current UI pack & volume without saving) + custom path row clickSoundPackPath/clickSoundBrowse (file dialog audio filter / folder picker) shown only for custom, clickSoundPackFromUi shared by preview & accept; test_core +1 (60 passed / 1 skipped; eleven suites 60/9/12/11/13/16/12/15/18/9/11, 0.15.21 assert); full package_windows run (deploy self-test 99 PASS version 0.15.21, installer whale-pet-cpp-0.15.21-setup.exe 108.1 MB, deploy 157.8 MB); known limits: collision_sound_* not wired (no collision event in C++), first click of mp3/ogg/m4a decodes synchronously then cached, folder capped at 128, preview not persisted, real audio output not auto-asserted (offscreen QTest covers resolve/pick/config/settings page only); see ledger R32 T26;
  (a000000000) 4.4.120: C++ M4-T25 — click-bubble quick chat (user: 继续; gap list item 8 点击普通气泡弹快捷对话): ported legacy pet/quick_chat.py QuickChatBubble + window._on_speech_bubble_clicked/open_quick_chat semantics — new ui/QuickChatBubble.{h,cpp} (360px frameless translucent card self-painted, title 快速对话 + hint + close ×, QLabel reply preview wordWrap selectable min60/max220, 去聊天窗 button, QLineEdit 输入消息，回车发送… + 发送 button; submit on return/click emits sendRequested(trimmed) when idle or stopRequested when busy 停止; beginReply clears reply/input disables input hint 思考中…; appendDelta accumulates full reply and shows first 150 chars + …（全文见聊天窗）; finishReply completed clears hint else 已停止 / 已停止（reason）; showError 请求失败：… and re-enables input; showNear(petRect) above pet centered, falls below when no room, clamped to available geometry, focuses input; Esc hide; applyTheme; accessors busy/replyText/displayText/hintText/input/sendButton/openChatButton/closeButton); SpeechBubble +clicked signal +mouseReleaseEvent (left button, !m_held, inside rect; PointingHandCursor) + PetWindow.ensureBubble wiring to new PetWindow::quickChatRequested; AppController openQuickChat (chatEnabled gate, lazy QPointer<QuickChatBubble> singleton, delete in dtor, applyTheme(currentTheme) each open, dismiss head bubble, showNear(frameGeometry)) + onQuickChatSend (empty ignore; !chatEnabled/!dshEnabled dshNotEnabledMessage()/isBusy → showError keeps input; else beginReply + onChatSend(text,{}) reusing DSH pipeline & pet-ai session) + tokenReceived appendDelta / streamFinished finishReply / streamFailed showError for visible quick chat + stopRequested → cancelStream + openFullChatRequested → hide + openChat + applySettings theme refresh; UiTheme::quickChatStyleSheet; CMake +2 sources; test_core +1 (59 passed / 1 skipped; eleven suites 59/9/12/11/13/16/12/15/18/9/11, 0.15.20 assert); full package_windows run (deploy self-test 99 PASS version 0.15.20, installer whale-pet-cpp-0.15.20-setup.exe 108.1 MB, deploy 157.8 MB); known limits: plain-text preview (no markdown rendering / 500-char paging), no session-refresh/character-switch/capture-submode APIs, chat window hidden messages still recorded into its pet-ai session (shared history), opening quick chat dismisses the head bubble immediately, no real-hardware click verification beyond offscreen QTest; see ledger R32 T25;
  (a000000000) 4.4.119: C++ M4-T24 — context-menu proactive-screen / agent-link submenus + bubble text scale / pet opacity (user: 继续; remaining two menu shortcut toggles from gap item 9 + display tweaks): ported legacy add_proactive_menu / add_agent_link_menu / toggle_agent_link semantics — MenuLayout registry +proactive_screen 主动识屏, +agent_link Agent 联动; defaultNodes insert both after tools_help + default.separator-tools; PetWindow menu builders: proactive submenu 5 checkable toggles (开启主动识屏 / 鼠标穿透时仍允许主动识屏 / 触发前先兆提示 / 仅当我闲置时触发 / dry-run 验证模式) via configToggled keys proactive_screen_enabled/allow_when_mouse_through/pre_cue/require_idle/dry_run + separator + 打开设置… (settingsRequested), non-Windows removes proactive_screen from available; agent-link submenu 4 builtin toggles (DeepSeek Harness (DSH)/Claude Code/Cursor/OpenCode) via new signal agentLinkToggleRequested(key,on) + custom_agents 3rd-level submenu 自定义联动 Agent (name or key); AppController onConfigToggled +5 proactive keys; agentLinkToggleRequested writes agentLink[key], cleanAgentLink, save, applySettings (applyAgentLinkConfig restarts monitor), bubble on enable (dsh/custom: 已开启 <KEY> 状态联动监听～ 4000ms; claude/cursor/opencode: 已开启 <KEY> 状态联动（C++ 版暂只接 DSH 与自定义通道）); Config +bubbleTextScale(clamp 50-300)/petOpacity(clamp 10-100) + knownKeys +2; SpeechBubble::setTextScalePercent (clamp 50-300, font round(16*p/100), maxTextWidth round(240*p/100), stores m_anchor, relayouts visible text bubble at same tail anchor) + PetWindow applyConfig setWindowOpacity(petOpacity/100) and bubble scale apply; SettingsDialog 显示 +气泡文字缩放(50-300%) +不透明度(10-100%); test_core +1 (58 passed / 1 skipped; eleven suites 58/9/12/11/13/16/12/15/18/9/11, 0.15.19 assert); full package_windows run (deploy updated in place, self-test 99 PASS version 0.15.19, installer whale-pet-cpp-0.15.19-setup.exe 108.1 MB, deploy 157.8 MB); known limits: proactive menu Windows-only (watcher itself Windows-only), claude/cursor/opencode toggles config-only (monitors not ported; bubble says so), 打开设置… opens default settings page, opacity not verified on mixed-DPI; see ledger R32 T24;
  (a000000000) 4.4.118: C++ M4-T23 — playback speed / scale / drag-input switches / DeepSeek web entry (user: 继续; gap list item 6 + drag-input details): ported legacy build_speed_menu/build_size_menu/open_deepseek_web + playback_speed/scale/lock_position/shift_drag/drop_gravity/slingshot_enabled — Config +6 fields (playback_speed clamp 0.1-8.0, scale clamp 0.1-4.0, non-finite fallback, knownKeys +6); ClipPlayer::setSpeed (intervalMs = 1000/(fps*speed), live setInterval while playing, <=0/NaN -> 1.0, cap 8.0); PetWindow dynamic size (displayWidth/Height from m_scale, setPetScale bottom-center anchored, same-value early return), moveSpace body box + moveStride + bubbleAnchor use m_scale; lock_position = click-only press (m_clickOnlyPress, release still triggers click reaction, cancels in-flight drag/aim when enabled), shift_drag = cancel drag attempt at threshold without Shift (no click on release), drop_gravity = zero-velocity startThrow(0,0) when not at ground on slow release (both dragPhysics on/off paths, isAtGround), slingshot_enabled gates enterSlingshot; menu 播放速率 submenu 1.0x-2.0x 0.1 steps, 大小 submenu 0.5/0.72/0.85/1.0 -> 320/461/544/640px, deepseek_web (QDesktopServices https://chat.deepseek.com/); MenuLayout registry +3 actions, defaultNodes playback_speed/size after character, tools_help first deepseek_web; AppController menu wiring + windowPos re-save after applyConfig move; SettingsDialog 显示 桌宠大小, 动画与移动 播放速率, 拖拽与弹射 drop_gravity/slingshot_enabled/lock_position/shift_drag toggles; test_core +1 (57 passed / 1 skipped; eleven suites 57/9/12/11/13/16/12/15/18/9/11, 0.15.18 assert); deploy updated in place (running old exe renamed whale-pet-cpp.exe.running, new exe copied, self-test 99 PASS version 0.15.18), deploy-next identical, installer whale-pet-cpp-0.15.18-setup.exe 108.1 MB (assembled from deploy-next via temp iss); known limits: no live preview of speed/size edits, visible bubble not reflowed on scale change, edge_probe not ported yet; see ledger R32 T23;
  (a000000000) 4.4.117: C++ M4-T22 — dialogue/persona phrases + agent-link local event loop (user: 继续; third block of the gap list): ported pet/persona_phrases.py + persona_presets/*.json + config dialogue/agent_link cleaning; core/PersonaPhrases.* + PersonaPresetData.cpp (embedded legacy/whale_maid presets 28 events x3 variants, phraseKeys, publicDialogueEvents, defaultPhrases, cleanMode; renderTemplate {field} substitution with verbatim unknowns, {{ }} escapes, autohide cleanup; PhrasePicker rotation get/custom/customForAgent; phraseForMode = _persona_text; phraseForAgent double-layer/flat; cleanPhraseEvents 8x240; normalizeDialoguePhrases; migrateDialoguePhrases rate_limit.*/{source}/{errorText}); core/AgentLink.* (cleanAgentLink four flags + custom_agents key regex/dedupe/builtin reject/max 8 + 39 retired keys dropped; agentLinkFlag/customAgents; normalizeEventState six-state map with unknown ignored; bridgeDirFor = dataDir parent/dsh-pet-bridge; AgentEventMonitor 1.5s QTimer byte-offset tail: DSH bridge dsh*.jsonl via DshStateConverger with file-name owners + custom agent JSONL, no history replay, partial-line buffering, 64KB read cap, BOM tolerant, stateChanged(agentKey, agentName, state, tool, eventName)); AppController monitor wiring + onAgentStateChanged state-edge→phrase-key mapping (thinking/start/attention/done.attention/agent.error/done.success) + phraseForMode + bubble + same-state dedupe; Config +dialogueMode/dialoguePhrases/agentLink (legacy top-level keys, knownKeys +3); SettingsDialog new Agent 联动 page (表达风格 mode combo + 自定义台词 JSON editor validated on save + DSH toggle + custom agent rows); tests +6 (test_agent_link 18, test_core 56; eleven suites 56/9/12/11/13/16/12/15/18/9/11, 0.15.17 assert), deploy self-test 99 PASS (isolated deploy-next because running instance locked deploy/), installer 0.15.17 108.1 MB; known limits: Claude/Cursor/OpenCode monitors + hooks/transcript/SQLite readers, DSH bridge install/pnpm + port probe, interaction write-back not ported; presentation only state edges (no tool-level activity reporting/throttling); see ledger R32 T22;
  (a000000000) 4.4.116: C++ M4-T21 — context-menu layout editor + menu appearance (user: 继续; second block of the gap list; kept T11 anime look as default theme): ported legacy menu_layout.py resolve contract + menu layout editor core + modern menu appearance; core/MenuLayout.* (Node action/separator/submenu, 26-action registry with legacy ACTION_LABELS, embedded default layout = T11R2 menu order with default.separator-* + pet_controls/tools_help submenus; resolve: default/user/normalized/fallback, schema/duplicate/depth fallbacks, sanitize drops mouse_through, materializeImplicitSeparators idempotent, mergeFutureDefaultActions, availability filter, separator normalization, required modern_settings/quit restore); core/MenuAppearance.* (legacy context_menu_appearance 13 fields clean clamps + color validation; theme enum adds default 'theme' = follow character accent); UiTheme menuStyleSheet(theme, appearance, systemDark) + menuFont (anime branch uses radius/density/font/opacity; light/dark/system generates legacy modern palette with rgba translucency); PetWindow::showContextMenu rewritten layout-driven (all actions wired incl. dynamic character/quiet/weather-city submenus); tray menu uses appearance too; SettingsDialog new 菜单 page (appearance controls + light/dark color rows with QColorDialog + MenuLayoutEditor); ui/MenuLayoutEditor.* (QTreeWidget internal-move with sanitize, live preview, two-row toolbar up/down/show-hide/rename/separator/new-submenu/delete/reset; layoutOverride empty when equal to default); Config +menuLayout (QJsonObject/null) +menuAppearance, knownKeys +context_menu_layout +context_menu_appearance; tests +4 (test_core 54 passed/1 skipped; eleven suites 54/9/12/11/13/16/12/15/14/9/11, 0.15.16 assert), deploy self-test 99 PASS, installer 0.15.16 108.1 MB; known limits: no move-to-submenu/icon pickers/custom icon display, tray menu fixed list; see ledger R32 T21;
  (a000000000) 4.4.115: C++ M4-T20 — screenshot translation (user: 开始逐个做吧; first block of the gap list): ported legacy pet/screen_capture translate.py + translate_api.py + translation_secrets.py + translation_settings.py + result_panel.py + overlay.py translate action — core/TranslateService.* (pure logic: unavailableReason verbatim, isCjkMajority, resolveTargetLabel auto/zh/en/ja+aliases, splitText line-chunking, baiduSign md5, aliyunSignature HMAC-SHA1 RFC3986, targetCode; async chain per provider order: baidu form 900 chars, baidu_llm JSON numeric uint64 salt + Bearer retry on 54001 1800 chars, aliyun RPC POST 4500 chars; 1.05s chunk gap for baidu family; 20s transfer timeout; error tables; keys via secret::readSecret("translate.<id>.secret")); platform/SecretStore.h + win SecretStore.cpp (Credential Manager CredWriteW/ReadW/DeleteW target "whale-pet-standalone:<ref>" UTF-16LE, same shape as legacy keyring) + linux/macos memory stubs (write returns false); Config TranslationProvider{id,type,cred} translationProviders with legacy shapes D93/D92/D15 migration, id dedupe, empty default pair dropped; LegacyConfigImport knownKeys +translation; SelectionOverlay Translate action + setCapabilities(ocr, ask, translate) gate; ui/TranslatePanel.* (frameless rounded card self-painted, title/status/copy primary+secondary/close, primary+divider+secondary views, 译为 language combo auto/中文/English/日本語, showBelow anchor, drag header, reset combo per round); UiTheme translatePanelStyleSheet + translationCard styles; AppController translate flow (OCR → unavailable panel or TranslateService → 已翻译 · N 字 / 翻译失败, language switch retranslate from cached source); SettingsDialog 功能→截图翻译 dynamic provider cards (add/up/down/remove, cred + secret with reveal, secret store compare-with-initial save discipline); tests +5 (49 passed/1 skipped; eleven suites 49/9/12/11/13/16/12/15/14/9/11, 0.15.15 assert), deploy self-test 99 PASS, installer whale-pet-cpp-0.15.15-setup.exe 108.0 MB; known limits: live API calls not automated-tested, non-Windows keychain stubs; see ledger R32 T20;
  (a000000000) 4.4.114: C++ M4-T19 — system tool "回收内存" memory trim (user: 逐个做吧): ported legacy pet/memory_trim.py + context_menus/shared.py trigger bridge (Windows-only menu action, issue #210) — core/MemoryTrim.* (kMemoryTrimDefaultMinSizeMb 50 / max 8192; memoryTrimSupported; normalizeMinSizeMb non-finite→50 clamp 0..8192; isCriticalProcessName 14-name set trim/casefold/strip .exe svchost excluded; TrimAction/TrimReason + trimReasonKey; decideTarget truth table self→pid≤4→own-child→foreground(flag)→critical→empty-name→too-small→trim; TrimReport::text verbatim legacy 3 forms; TrimApi interface; trimWorkingSets / WithForeground orchestration with RAII handle guard (close on all paths), no OpenProcess for self/pid≤4, open/query/trim failures counted not thrown; MemoryTrimService QObject QThread::create worker + queued reportReady/trimFinished + error→report + ApiFactory injectable + destructor waits); platform/MemoryTrim.h + win/MemoryTrim.cpp (OpenProcess limited+set_quota, EnumProcesses, QueryFullProcessImageNameW basename, GetProcessMemoryInfo, EmptyWorkingSet, GetForegroundWindow/GetWindowThreadProcessId, CreateToolhelp32Snapshot BFS descendants; invalid handle by pointer semantics) + linux/macos unsupported stubs; CMake sources + win link psapi; Config mem_skip_foreground/mem_min_size_mb (normalized) + LegacyConfigImport knownKeys +2; PetWindow menu 回收内存 (Q_OS_WIN only) + memoryTrimRequested; AppController MemoryTrimService trigger with cfg + reportReady→showBubbleFor 6000ms; test_core 44 passed (+memoryTrimDecisionsAndService), eleven suites 44/9/12/11/13/16/12/15/14/9/11 all green (0.15.14 assert), deploy self-test 99 PASS, ruff clean; known limits: real-process EmptyWorkingSet effect not automated-tested (fake API only), no settings UI for the two keys (legacy also config-only); see ledger R32 T19;
  (a000000000) 4.4.113: C++ M4-T18 — manual quiet mode (user: 逐个做吧): ported legacy pet/quiet_mode.py + window_alerts.py quiet gate & delivery-confirmed report — core/QuietMode.* (constants 30/20/60/9000; quietMinuteChoices 15/30/60/120; normalizeQuietMinutes nearest/tie-smaller/invalid→30; formatRemaining 12:34 / 1:02:03; quietDurationLabel; quietSummaryText 1/N + latest truncated 60+…; alertSurvivesSuppression 12-type whitelist + sticky/buttons priority≤1; QuietState injectable clock: start/restart timer, expiry self-end, entered edge latch, fullscreen equivalence, remember trim/limit-20 drop-oldest, takeReport snapshot idempotent + ackReport drain, endNow timer-only; QuietService QObject: deliverer bool, 1Hz timer only while active/pending, poll delivery-confirmed ack with retry, stateChanged, onStateEdge immediate settle); Config quiet_minutes_default (normalized, knownKeys +1) + Config.cpp include; ProactiveScheduler setQuietDeferHandler at tickChime/tickFestival/catchUpFestival/sayChimeNow/remindFestivalNow; PetWindow context-menu 免打扰 submenu (remaining title, four choices with （默认）/· 进行中, 提前结束 disabled when inactive, data-key routing, signals quietModeStartRequested/quietModeEndRequested, setQuietService live status); AppController QuietService wiring (deliverer = showBubbleNotice summary kQuietSummaryMs, proactive defer, onQuietStart/onQuietEnd, onTodoTick gate remember+continue, proactive vision reply gate remember/no-bubble/no-feed while chat sync+finishRequest stay; pre-cue & manual look/shot not blocked); test_core 43 passed (+quietModePureLogicAndService), eleven suites 43/9/12/11/13/16/12/15/14/9/11 all green (0.15.13 assert), deploy self-test 99 PASS, ruff clean; known limits: no C++ auto_hide_fullscreen yet (fullscreen quiet interface/test only), pending queued speech not cut on quiet start, no settings default-quiet row (legacy none either), proactive reply speech skipped when blocked; see ledger R32 T18;
  (a000000000) 4.4.112: C++ M4-T17 — screenshot-ask box selection + action bar (user: 都挨个做吧): ported legacy pet/screen_capture/overlay.py interaction layer (SelectionOverlay + _ActionBar) — previously C++ shot hotkey grabbed full screen straight into vision: ui/SelectionOverlay.* (freeze frame fill + DIM_ALPHA=80 dim outside + un-dimmed selection re-paste + white dashed border w/ dark underlay + size pill label; action bar 提取文字/问问肥鱼/复制图像/取消 — legacy 翻译 omitted, translation engine not in C++; MIN_SELECTION_SIDE=8 two-sided gate, <8px drag clears selection to empty (no 1px bait box), width=|x2−x1| normalization, blank re-press restarts & hides bar, Enter=default OCR, Esc=cancelled("esc"), toolbar cancel="toolbar", setCapabilities gates disabled buttons w/ reason tooltip, action emits actionTriggered(Action,rect)+close); AppController startVisionAsk("shot") → startScreenshotSelection (freeze frame + overlay; ask availability = dshEnabled && !busy) — look stays full-screen; onSelectionAction converts logical→device via floor/ceil per legacy device_rect, crops: Ask→startVisionPipeline("shot",crop), Copy→clipboard+bubble, Ocr→m_ocr->recognizeAsync with m_overlayOcrPending top-route in onOcrRecognized → showOcrResultDialog (readonly QPlainTextEdit + copy-all/close); test_core 42 passed (+selectionOverlayUsabilityAndActions: initial/tiny-drag/Enter default/capabilities/Esc), eleven suites 42/12/9/16/12/11/13/11/15/14/9 all green (0.15.12 assert), deploy self-test 99 PASS, ruff clean; known limits: translate action & ScreenResultPanel (retranslate etc.) not ported (translation engine/secrets not in C++), SelectionMemory cross-instance & per-monitor slots not ported (primary screen only), action bar icons omitted; see ledger R32 T17;
  (a000000000) 4.4.111: C++ M4-T16 — chat window history pagination + DSH offline fallback (user: 都挨个做吧): legacy pet/chat/widgets.py _PAGE_SIZE=50/_load_earlier_row/_hidden_count + design §6 "DSH 掉线时展示上次对话" (_dsh_offline_hint); plugin GET messages already supports ?before=<seq>&limit=N cursor paging (wire.paginateMessages: ascending page + hasMore + nextBefore) — C++ only took page 1 before: DshProtocol HistoryPage{rows,hasMore,nextBefore} + parseHistoryPage; DshClient fetchOlderHistory(entry,before,limit) (&before= cursor; resolve-on-missing) + m_historyOlder/m_historyBefore state + signals historyMetaLoaded (after historyLoaded, first-page meta) and olderHistoryLoaded (prepend page); ChatWindow setHistoryPage/setHistoryPaging/prependHistory (insert above emptyLabel/loadEarlier, viewport anchored by +Δ scroll compensation immediately + post-layout — light approximation of legacy rangeChanged loop) + top "加载更早的消息" row via applyPaging (click → loadEarlierRequested(entry,before) + loading-disable anti-reentry; cleared by clearTranscript) + showOfflineFallback (content rows kept + explicit "本机缓存的上次对话" notice + status 离线缓存, empty → plain error, red-line 7); addBubble split out makeBubbleRow; AppController wiring with busy/session-switch drop guards, history failure → showOfflineFallback; test_core 41 passed (+4 groups: parseHistoryPage, FakeHttp ?before=2 branch + older request path, load-earlier row click/anti-reentry/prepend order/exhausted-cursor hide, offline fallback both paths), eleven suites 41/12/9/16/12/11/13/11/15/14/9 all green (0.15.11 assert), deploy self-test 99 PASS, ruff clean; known limits: viewport anchoring is delta-compensation approximation (legacy re-syncs via rangeChanged), no separate in-flight counter for load-earlier (button-disable + controller busy guard); see ledger R32 T16;
  (a000000000) 4.4.110: C++ M4-T15 — HDR display DXGI capture (M4-T7 screen-capture platform layer closed; user: 都挨个做吧): ported legacy pet/screen_capture/hdr_capture.py + pixels.py::_grab_hdr_screen (HDR screens: GDI BitBLT yields SDR-folded washed-out 8-bit; this channel reads compositor FP16 scRGB via DXGI Desktop Duplication, normalizes by DisplayConfig SDR white level, clamps, sRGB-encodes — flameshot PR #4974 semantics): core/HdrConvert.* (all-platform: halfToFloat incl. subnormal/NaN/Inf, 65536-entry sRGB LUT, fp16ScrgbToSrgb8 rowPitch-aware → RGB888 QImage dpr=1.0 sRGB-tagged with explicit-arg errors, DSH_PET_DISABLE_HDR_CAPTURE escape hatch, QScreen physical-rect two-candidate convention A/B for mixed-DPI anti-wrong-screen); platform/win/HdrCapture.cpp (DisplayConfig advancedColor+SDRWhiteLevel verdict; QScreen→GDI device name via ±2px rect match then friendly/GDI name, ambiguous→"" never guess; IDXGIOutput6 PQ+unrotated gate; D3D11CreateDevice BGRA_SUPPORT→0 fallback; DuplicateOutput1 FP16-first format table → classic DuplicateOutput fallback; frame-judged by resource pointer not LastPresentTime; all-zero FP16 face retry once; format split backoff negotiated-BGRA8=900s verdict vs unnegotiated=60s jitter; duplication use-and-release (client cap 4), device/output cached, metadata drift rebuild; 30s idle GC lazily on next grab — legacy threading.Timer collapsed, no timer thread); ScreenCapture win capturePrimaryScreen tries HDR first, silently falls back to grabWindow (legacy pixels.grab_screen_image semantics); captureScreenRect unchanged (legacy rect path was PIL/GDI, never HDR); linux/macos stubs; win link +d3d11 +dxgi; new pet_cpp_hdr_tests 9 passed (LUT vs per-pixel reference all-65536-pattern equivalence — legacy-same guard, known luminance values, rowPitch padding, invalid-arg errors, env hatch, rect candidates), eleven suites 41/12/9/16/12/11/13/11/15/14/9 all green (0.15.10 assert), deploy self-test 99 PASS, ruff clean; known limits: HDR on-real-display visual acceptance pending, idle-GC-vs-timer semantic note in ledger R32 T15; see ledger R32 T15;
  (a000000000) 4.4.109: C++ M4-T12e — agent-link core ported from legacy pet/agent_link/dsh_state.py A-layer pure logic (user: 都挨个做吧; legacy module 7147 lines, split across rounds): AgentLinkDshState.* namespace pet::agentlink — DshState 8-state enum (toString/fromString), mapEventToState (20-row table + AgentStatus split + cordis/request-run dual-guard requiresApproval strictly-true latch + turn/end reasonKind split aborted→Idle/error→Error/else SUCCESS), isHumanUserMessage whitelist {user,""}, candidatePorts (base set + explicit + DSH_PORT env, numeric sorted dedup), foldWriterStates (waiting>busy>terminal>idle, same-priority latest seq), TurnCompletionTracker (global monotonic generation + (session,turnNo) binding two-level LRU 512 anti-mirror/late-redelivery), DshStateConverger (ClockFn injectable, per-owner scopes admit/reclaimQuietScope/fold/handleRecord, setOnline, tick 120s latch timeout, retireScope never yields success); new pet_cpp_agent_link_tests 14 passed, ten suites 41/12/9/16/12/11/13/11/15/14 all green (0.15.9 assert), deploy self-test 99 PASS, ruff clean; known limits: JSONL tail monitors (ByteOffsetTailer/DirGlobTailer), hooks/CLI/pnpm install integration NOT ported (legacy separate-process model; C++ single-process lands them in wiring round), presentation wiring (state→bubble/action, proactive G2.5 busyAgentOwnsProcess, desktop port probe) deferred to AppController wiring round; see ledger R32 T12e;
  (a000000000) 4.4.108: C++ M4-T12d — proactive screen-watching ported from legacy pet/proactive/__init__.py + proactive_limiter.py + proactive/memory.py (user: 都挨个做吧): pure logic ProactiveScreen.* (fnmatch whitelist with title: privacy prefix, 64-bit dHash + hamming, local keyword activity classification, memory context/sync marker, effective config presets+clamp, ProactiveLimiter daily cap/cooldown/3-failure circuit breaker/dry-run separate state/field-type contract/cross-day reset, ProactiveMemory 20-entry companion memory with strict read-failure vs no-entry distinction); platform ForegroundWindow.* (GetForegroundWindow + DWM cloaked filter + physical-px rect + GetLastInputInfo idle; linux/macos stubs — proactive is Windows-only per legacy) + ScreenCapture::captureScreenRect (screen-area capture, multi-monitor best intersection); ProactiveWatcher 8s tick G0–G4 guards + background G5 (double TOCTOU hwnd re-check, dHash before downsample) + G6 generation/tryAcquire + preCue hold bubble + lookTriggered → OCR→DSH pipeline reuse (kind=proactive, entry pet-screen, buildLookUserText memoryContext param); reply bubble 6–20s by length + sync marker into pet-screen chat session; Config +13 flat keys (knownKeys 78, legacy nested dict flattened) + settings 功能 page card; new pet_cpp_proactive_tests 15 passed, nine suites 41/9/12/11/13/11/16/12/15 all green (0.15.8 assert), deploy self-test 99 PASS, ruff clean;
  (a000000000) 4.4.107: C++ M4-T12c — todo reminder ported from legacy pet/todo/reminder.py (user: 都挨个做吧): TodoItem model (version 1, limit 100, title 80) + dailyDue yesterday/today/tomorrow 3-way pick (legacy _daily_due verbatim: yesterday within grace re-fires after midnight sleep; tomorrow lead-slot prevents cross-midnight premature stamping) + advanceTodoState lead/due phases, 10-min grace fire window, out-of-window silent stamping (no wake-from-sleep barrage), once auto-archive past due+grace; fireText ⏰ bubble + summarizeNext (每天 prefix only when next is today, else 今天/明天/M月D日); TodoStore QSaveFile atomic; TodoPanelDialog list + edit dialogs; AppController 30s tick + immediate advance on start, bubble 8000ms + voice via speak (todo_reminder_speak), tray/menu 待办提醒…; Config +3 keys (knownKeys 65); new pet_cpp_todo_tests 12 passed, eight suites 41/9/12/11/13/11/16/12 all green (0.15.7 assert), deploy self-test 99 PASS, ruff clean (fixed historical F821 in package_windows.py);
  (a000000000) 4.4.106: C++ M4-T12b — weather ported from legacy pet/weather/__init__.py: pure logic Weather.* (NFKC normalize no-suffix-strip per final review M1, variants, city list mgmt limit 12, region codes, WMO/wind/beaufort text, CN search+sk_2d parse, open-meteo fallback, bubbleText, dual-source failure naming) + WeatherService single-thread pool busy-gate + tray/menu 查看天气/天气城市 (multi-candidate pick dialog, codes map); Config +4 keys (knownKeys 62); HttpGetter injectable, budget 15s/req 6s; new pet_cpp_weather_tests 16 passed, deploy self-test 99 PASS; see ledger R32 T12b;
  (a000000000) 4.4.105: C++ M4-T12a — fun-images menu_easter_egg_image_dir config ported (relative resolves against assets root, fallback to built-in big_blue_fat_fish pool; settings field; legacy nested dict flattened in import); Config +1 key (knownKeys 58); six suites green, deploy self-test 99 PASS; see ledger R32 T12a;
  (a000000000) 4.4.104: C++ M4-T11R4 — chat window aligns with legacy D103 semantics (user: AI chat opens at first message instead of the last; 看看屏幕/截图提问 sessions listed in the sidebar though DSH has no such conversations yet): per-session scrollbar rangeChanged stick-to-bottom (tracks last max, follows only when user is at bottom/newly created; legacy 'rangeChanged repeatedly catch up' semantics; root cause = rich-text QLabel heights are computed lazily so a single singleShot guess misses) + showEvent double scroll + scroll on switchSession; sidebar = DSH session projection via DshClient::fetchPetOverview (GET /pet/v1/sessions filtered to pet-* rows, dedicated reply slot) + petOverviewLoaded/Failed, ChatWindow::setSessionEntries rebuilds the list (order AI对话→看看屏幕→截图提问→文件识别), sessions absent from DSH no longer listed, fetch failure/empty shows explicit empty state; showChatWindow pulls overview and returns to the configured entry session; switchSession upserts a sidebar row right after a vision round (next open re-projects from DSH); switching a session fetches that entry's DSH history (sessionSelected + m_pendingHistoryEntry stale guard); composer read-only outside pet-ai (legacy _DSH_CHAT_ENTRY); voice/screenshot-only rounds pinned to the AI 对话 session; six suites 41/9/12/11/13/11 (0.15.4 assert) + m3c2 11, deploy self-test 99 PASS; see `docs/PR-REPORT-CPP-REWRITE-M4-T11R4-4.4.104-2026-12-23.md`;
  (a000000000) 4.4.103: C++ M4-T11R3 — three field fixes (user: keep pet upright when slingshot-launched, no tumbling; self-talk/click bubbles still show no images and 厉害了我的鲸 says no readable easter images; click interaction produces no voice): fireSlingshot no longer arms the throw-egg spin (upright flight per user ruling; throw_egg code kept untriggered); ROOT CAUSE for no-images: packaging step_assets never bundled assets/big_blue_fat_fish — deploy had no easter pool, now copytree with fail-fast (assets 49.7->65.5 MB, installer 92.2->107.9 MB, 24 images verified in deploy); legacy click-line reading ported (Config self_talk_speak_enabled default off, PetWindow emits selfTalkShown on click lines, AppController routes to ReplySpeechReader::speakNow, settings checkbox under interaction/self-talk); Config +1 key (knownKeys 57); six suites 41/9/12/11/13/11 (0.15.3 assert), deploy self-test 99 PASS, installer 0.15.3 107.9 MB; see `docs/PR-REPORT-CPP-REWRITE-M4-T11R3-4.4.103-2026-12-23.md`;
  (a000000000) 4.4.102: C++ M4-T11R2 — six field-review fixes (user: slingshot fires backwards + menu pops on release; settings missing items vs pre-refactor; hover color blends into background; chat lacks session list + file-interpret records; self-talk/click bubbles lost images; renamed actions must keep pre-refactor names): slingshot pull direction flipped to legacy formula pull=anchor_cursor-cursor (fire + trajectory preview) and 600ms post-fire/cancel context-menu suppress window (WM_CONTEXTMENU from right-button release after launch); settings domains aligned to legacy first-level (general/pet-behavior/interaction/DSH/features/update-about; hotkeys under interaction, file-interpret under features, TTS under DSH) plus hover contrast fix (sidebar hover #e2e6ee, button hover gets background); chat window gains left session list per DSH entry (pet-ai/pet-files/pet-screen/pet-shot each own bubble area; interpret + vision turns recorded into their sessions via switchSession); bubble image feature ported (self_talk_image_dir/chance/scale legacy keys, default pool assets/big_blue_fat_fish, chance 30, pick_self_talk_choice either-image-or-text semantics, SpeechBubble::showImage rounded clip); context menu tree aligned to legacy modern-default-v1 (厉害了我的鲸/AI 对话/看看屏幕/截图提问/播放动画/切换角色/桌宠控制 with live toggles/工具与帮助/立即报时/语音报时✓/今日节日/节日提醒✓/抽支签/桌宠设置/退出) + Config on_top; Config +4 keys (knownKeys 56); six suites 41/9/12/11/13/11 (0.15.2 assert), deploy self-test 99 PASS, installer 0.15.2 92.2 MB; see `docs/PR-REPORT-CPP-REWRITE-M4-T11R2-4.4.102-2026-12-23.md`;
  (a000000000) 4.4.101: C++ M4-T11R — settings + chat UI rework per user review (user: settings must be categorized like pre-refactor; chat bubbles still ugly): SettingsDialog rebuilt as left sidebar (7 categories: general/pet-behavior/self-talk/DSH/voice/hotkeys/proactive) + QStackedWidget pages with white cards (makePage/makeCard/makeHint, pre-refactor visual skeleton; all widgets and accept() logic preserved; pitfall: never pre-install a QVBoxLayout on a QFormLayout host); ChatWindow QTextBrowser replaced by widget bubble list (QLabel border-radius real rounded corners, user bubbles right-aligned, assistant accent-soft bubbles + character-name meta, transcript rows keep fixed "鲸鱼娘：" prefix contract), header status dot + character badge + session line, rounded composer + accent send button + chip attach label, streaming "typing" bubble + empty-state hint; userBubbleHtml/assistantBubbleHtml removed; UiTheme +settingsStyleSheet, chatStyleSheet rewritten; six suites 41/9/12/11/13/11 (0.15.1 client-version assert), offscreen screenshot self-check (settings 2 pages + chat 2 themes); see `docs/PR-REPORT-CPP-REWRITE-M4-T11R-4.4.101-2026-12-23.md`;
  (a000000000) 4.4.100: C++ M4-T11 — anime-style UI with per-character theme colors (user: menus/chat/settings were ugly; dafeiyu blue-white, xiaoke orange-white): new `ui/UiTheme` (Theme struct, themeForCharacter: manifest theme_color wins -> id map dafeiyu #4a90d9 / xiaoke #F49B35 -> fallback; darker/lighter derived), menuStyleSheet (white rounded cards, hover accent-soft, tray + context menu share, WA_TranslucentBackground), dialogStyleSheet (light-grey window + white card groups + accent titles + focused inputs), chatStyleSheet + user/assistant bubble HTML (QTextDocument color blocks, no border-radius); CharacterLibrary reads manifest theme_color; PetWindow::theme() + AppController::currentTheme() (config id fallback before library load) + ChatWindow::applyTheme (refresh on settings save); tests adapted (41/9/12/11/13/11), self-test 99 PASS, installer 0.15.0 92.1 MB, full parallel 7503 passed; see `docs/PR-REPORT-CPP-REWRITE-M4-T11-4.4.100-2026-12-23.md`;
  (a000000000) 4.4.99: C++ M4-T10 — 7 peripheral features ported from Python: autostart (platform/AutoStart, HKCU Run per-variant value whale-pet-cpp, stale-entry cleanup at boot, registry is single source of truth, Settings general group), desktop notifications (ui/NotificationPopup, bottom-right stacked), fun-image popup (ui/FunImageWindow, right-menu, menu_easter_egg_enabled), slingshot aim/launch easter egg (Physics slingshot math + PetWindow aim session: right-click during drag, band + trajectory preview + anisotropic deformation, launch into existing Thrown channel, throw-egg rotation 150/780 thresholds), file feeding (core/Feeding: budget scan 20000 files/2s, file_eaten_stats.json, eat-animation picker, bubble copy; files untouched), live relay (core/LiveRelay + DshClient live trio: 3s poll as online heartbeat, seq cursors, P0>P1>P2 arbitration, D69 merge window, speak gate, bubble prefix + TTS feed, chat window untouched red-line 6), character-pack import (CharacterLibrary userDataDir priority + SettingsDialog import button), auto-updater (core/Updater: GitHub API + update.json CDN fallback, trusted-URL whitelist, SHA-256 download verify, silent Inno install, tray check + 15s auto check gated by auto_update_enabled default off); overlay topology deferred (single-window scope covers slingshot/feeding value; multi-pet as separate project); Config +2 keys (knownKeys 52), tests +4 (41/9/12/11/13/11), self-test 99 PASS, installer 0.14.0 92.1 MB; see `docs/PR-REPORT-CPP-REWRITE-M4-T10-4.4.99-2026-12-23.md`;
  (a000000000) 4.4.98: C++ M4-T9-2 — FFmpeg trimmed self-build: MSYS2 UCRT64 (winget install) + pacman gcc 16.2/nasm/make/libvpx, configure --disable-everything whitelist (demuxer matroska/wav/mp3, decoder libvpx_vp9/vp9/mp3float/PCM family, parser vp9/mpegaudio, protocol file; avdevice/avfilter/programs/network off, --enable-small), 3m19s build to F:/ffmpeg/8.1/trimmed-shared; five DLLs 126 -> ~7 MB (avcodec 89.9 -> 1.57), deploy 258.2 -> 140.9 MB, installer 127.6 -> 92.1 MB (+libvpx-1.dll 1.3 MB + libwinpthread-1.dll 0.1 MB bundled); dumpbin /DEPENDENTS audit: KERNEL32 + UCRT api-sets + ole32 + libvpx-1 + libwinpthread-1 only (no mingw residue); regression: webm alpha must use libvpx-vp9 (native vp9 loses alpha) -> CONFIG_LIBVPX=yes + self-test PASS (libvpx 1.17.0), new permanent fixture test audioClipDecodesMp3Fixture (tests/data/audio_sample.mp3, libmp3lame) locks mp3float+swresample chain -> voice 9 passed; six suites 37/9/12/11/13/11, self-test 99 PASS, ruff clean, full parallel green; CMake default root prefers trimmed-shared (lgpl-shared fallback), packaging DLL list + license auto-select (LGPL-2.1 for trimmed); trimmed install lifecycle re-verified (5.4s install, installed self-test 99 PASS, uninstall clean); see `docs/PR-REPORT-CPP-REWRITE-M4-T9-2-4.4.98-2026-12-23.md`;
  (a000000000) 4.4.97: C++ M4-T9-1 — Windows packaging chain: cpp/scripts/package_windows.py one command (windeployqt -> exe + FFmpeg 5 DLLs + ONNXRuntime 2 DLLs -> licenses bundled incl THIRD_PARTY_NOTICES.md -> resources/rapidocr_models 31 MB bundled exe-side with SHA256SUMS generated & verified -> deploy real-platform self-test 99 PASS gate -> ISCC with /DMyAppVersion read from CMake), cpp/packaging/whale-pet-cpp.iss (UTF-8 BOM, per-user install PrivilegesRequired=lowest {localappdata}\Programs\whale-pet-cpp, AGPL license page, lzma2/max, CloseApplications=no — RestartManager stalls non-interactive sessions); installer whale-pet-cpp-0.12.0-setup.exe 127.6 MB / deploy 258.2 MB (assets: pet.catalog.CHARACTERS dafeiyu videos core six categories + sounds, frameseq/events excluded) (size ledger for T9-2: FFmpeg 5 DLLs ~126 MB with avcodec-62 89.9 MB biggest — trimmed self-build est. 126->20-30 MB; libvpx-direct rejected (needs own EBML demux); ONNXRuntime 19.6 MB CPU-only is official minimum, keep); suites green 37/8/12/11/13/11, ruff clean; see `docs/PR-REPORT-CPP-REWRITE-M4-T9-1-4.4.97-2026-12-23.md`;
  (a000000000) 4.4.96: C++ M4-T8 — one-shot legacy config.json import: core/LegacyConfigImport (candidate discovery whale-pet-standalone-* (sorted) -> shared source-run dsh-pet-standalone -> upstream webm-chat fallback, existing files only, DSH_PET_LEGACY_CONFIG_DIR override; knownKeys 50 = Config::toJson full set; import reuses Config::fromJson same tolerant parser), ConfigStore::configFileExists + importLegacyFrom (first-valid-wins, all-fail explicit lastError per candidate), AppController first-run import -> QSaveFile atomic write -> explicit log (imported/ignored key counts); red-line boundaries: profiles/bindings/memory/model AI config NOT imported (owner is DSH, red lines 1/2/8), old file read-only never written back; real-config e2e: 35 keys imported / 69 ignored from dsh-pet-standalone/config.json (chat.dsh real URL, 5 hotkeys, chime/divination state), cpp-config.json 50 keys, chat_memory zero residue; pet_cpp_tests 37 passed, self-test 99 PASS (+8 import checks), ruff clean, full parallel 7495 passed / 0 failed / 15 skipped (158.1 s); see `docs/PR-REPORT-CPP-REWRITE-M4-T8-4.4.96-2026-12-23.md`;
  (a000000000) 4.4.95: C++ M4-T7 — platform layer split by OS & screen-capture sink: common headers stay in `cpp/src/platform/` (caller includes unchanged), Windows implementations moved verbatim into `platform/win/` (zero content change; 4.4.84 WndProc discipline untouched), explicit-failure stubs added under `platform/linux/` + `platform/macos/` (audio/record/sfx/hotkeys with per-platform "to implement" error text; RawInputHotkeys::isSupportedPlatform false, apply empty — red line 7 explicit errors), CMake PET_PLATFORM_SOURCES three-way WIN32/APPLE/else selection, new ScreenCapture (pet::ScreenCapture::capturePrimaryScreen, Qt grabWindow on all three platforms, DXGI/ScreenCaptureKit seams in file headers) with AppController one-line delegate; pure refactor zero behavior change: six Qt Test suites green (35/8/12/11/13/11), self-test 91 PASS (offscreen + deploy real platform), build/deploy updated directly to 0.10.0 (179 MB), ruff clean, full parallel 7493 passed / 0 failed / 15 skipped (153.5 s), deploy real-desktop 8s run clean; see `docs/PR-REPORT-CPP-REWRITE-M4-T7-4.4.95-2026-12-23.md`;
  (a000000000) 4.4.94: C++ M3c-2 — local OCR & look-screen / screen-capture: OcrService (in-process ONNXRuntime C++ 1.32.0 CPU-only from NuGet, det/cls/rec PP-OCRv6 models in resources/rapidocr_models, RapidOCR 0.x preprocessing/DB postprocess/CTC greedy decode ported in pure C++ with no OpenCV/NumPy/Python, embedded 18710-char table, readingLines/readingOrder/renderText aligned with old ocr.py, model dir DSH_PET_OCR_MODEL_DIR / bundled resources/rapidocr_models / upward search, recognize + single-thread-pool recognizeAsync + probe + shutdown, stack-local OcrEngine with DisableCpuMemArena / 1-2 threads / spinning off); look-screen (pet-screen) and screen-capture (pet-shot) via hotkey/context/tray: grabWindow(0) primary screen -> PNG -> OCR -> DSH message with screenshot.png attachment + OCR text -> bubble max(4000,min(12000,len*150)) + ReplySpeechReader (not in chat window), explicit bubbles for DSH disabled/busy/4s rate limit/capture/OCR/empty/not-completed/stream-failed; Win32 foreground app info; prompt builders aligned with old vision.py; CMake 0.9.1 + PET_ONNXRUNTIME_ROOT (default F:/onnxruntime/1.32.0) + copies onnxruntime.dll / onnxruntime_providers_shared.dll; THIRD_PARTY_NOTICES §10 ONNXRuntime MIT + deploy ONNXRuntime-LICENSE.txt / ONNXRuntime-ThirdPartyNotices.txt; pet_cpp_m3c2_tests 11 passed, self-test 91 PASS, build/deploy updated directly to 0.9.1 (178 MB, +20.6 MB onnxruntime); see `docs/PR-REPORT-CPP-REWRITE-M3C-2-4.4.94-2026-12-23.md`;
  (a000000000) 4.4.93: C++ M3c-1 — proactive announcements & wake-up claim: Chime (6 schedules, Chinese spoken/bubble text, 120 zh/96 en quotes with deterministic LCG+Fisher-Yates daily shuffle), Festival (46 items cn 14 + 24 solar terms + west 8; lunar-python generated 1900-2100 tables in FestivalTables.h; reminder times 09:00-21:00 or custom; quote pools + custom; startup catch-up slot), Divination (48 quotes, splitmix64 daily seed, 48-day no-repeat, 3-stage reveal with waiting text + gap, hint once per day), ProactiveScheduler (20s tick, slot dedupe, festival-voice chime yield, channel-busy latest-only pending retry), DshClient::claimProactive (POST /pet/v1/proactive/claim, 5s fast / 60s slow poll, x2 backoff cap x20), Config old flat keys + settings proactive group + context/tray menus; pet_cpp_m3c1_tests 13 passed, self-test 86 PASS, build/deploy updated directly to 0.9.0 (deploy-m3b1/m3b2 removed); see `docs/PR-REPORT-CPP-REWRITE-M3C-1-4.4.93-2026-12-23.md`;
  (a000000000) 4.4.92: C++ M3b-2 — local edge TTS fallback: EdgeTts (edge_tts 7.3.1 protocol port: Sec-MS-GEC v2 CS64+modified SHA-256 locked by Python vectors, QWebSocket custom headers, NoProxy direct connect, speech.config/SSML frames, 4096-byte chunking, binary audio header-length/turn.end, explicit failures), retry 2x1.5s + default-voice fallback + 12s attempt watchdog, tts-cache/edge-<sha256>.mp3, Config voice_chime_voice/rate/pitch + settings voice section, AppController injects VoiceChannel::setFallbackSynth (only DSH disabled/Failed; not Refused/NothingToSpeak); fake WS server tests 11 passed, real edge probe 12 passed (24kHz 2304 ms), self-test 80 PASS, deploy-m3b2 158 MB / 0.8.0 (+Qt6WebSockets.dll); see `docs/PR-REPORT-CPP-REWRITE-M3B-2-4.4.92-2026-12-23.md`;
  (a000000000) 4.4.91: C++ M3b-1 — global hotkeys (HotkeySpec + RawInputHotkeys: Raw Input main channel, stable hidden-window WndProc, RegisterHotKey + WH_KEYBOARD_LL fallback, 100x reinstall), voice input (AudioIn winmm waveIn 16k mono, VoiceInput WAV/speech/state machine, DshClient::transcribe POST /pet/v1/stt, double-press record confirm, pending retry, capture-and-send full-screen PNG, bubble hold), manual read/stop buttons + chat_reply_voice_volume; real DSH STT probe passed (13 passed), self-test 76 PASS, deploy-m3b1 158 MB / 0.7.0; see `docs/PR-REPORT-CPP-REWRITE-M3B-1-4.4.91-2026-12-23.md`;
  (a00000000) 4.4.90: C++ M3a — speech reading foundation: `SpeechText` (strip stage actions/markdown clean/split 80 chars),
  `DshTts` (POST /pet/v1/tts + audio download + dsh-<key>.mp3 cache + Audio/NothingToSpeak/Refused/Failed verdicts),
  `AudioClip` (FFmpeg whole-file decode to S16 PCM), `AudioOut` (winmm waveOut device + 25ms poll + volume),
  `VoiceChannel` (single channel state machine, watchdogs, fallback hook), `ReplySpeechReader` (250ms drip, same-source
  replace), `chat_reply_voice_enabled` + settings voice section + click-sound duck; real DSH TTS joint test (breeze ring,
  2208 ms, 24kHz mono); `--self-test` 72 PASS, Qt Test pet_cpp_tests 35 passed + 1 skipped, pet_cpp_voice_tests 8 passed
  + 1 skipped (real DSH gated 9 passed with 2208 ms real-device playback probe), deploy 158 MB / WS 58.4 MB; see `docs/PR-REPORT-CPP-REWRITE-M3A-4.4.90-2026-12-23.md`;
  (a0000000) 4.4.89: C++ M2b-2 — image attachments (attachment upload + messages.attachments),
  file interpretation (text files -> pet-files entry, 18k char budget), two-phase forget-session
  self-heal on missing session, per-entry session metadata + overview slot lookup; real DSH joint test
  done against 192.168.1.170:3001 (health/resolve/history + one real send replied 收到。);
  `--self-test` 64 PASS, Qt Test 35 passed + 1 skipped (real probe gated), deploy 158 MB / WS ~58 MB; see
  `docs/PR-REPORT-CPP-REWRITE-M2B-2-4.4.89-2026-12-23.md`; (a000000) 4.4.88: C++ M2b-1 — DSH connection config (`chat.dsh` nested like old config.json),
  `DshProtocol` (SSE incremental parser, token/tool/done/error mapping, history projection, URL/entry
  normalisation) + `DshClient` (Qt Network: resolve session, stream messages, fetch history, cancel,
  duplicate JSON, explicit errors) + `ChatWindow` (connection/slot/card/title header, streaming transcript,
  activity lines, stop) + settings DSH section; `--self-test` 60 PASS, Qt Test 31 passed, deploy 158 MB
  (with Qt6Network.dll), real-DSH joint test pending (no DSH on :3001); see
  `docs/PR-REPORT-CPP-REWRITE-M2B-4.4.88-2026-12-23.md`; (a00000) 4.4.87: C++ M2a — idle action chain (30/10/40/20 roll: idle / turn / random action / auto move with stride-quantized
  distance and per-frame curve), drag physics (spring follow, release velocity estimate, throw + gravity/bounce/friction),
  auto self-talk timer, settings dialog (character / click sound volume / self-talk / behaviour), click sound volume via
  winmm waveOut; `--self-test` 51 PASS, Qt Test 25 passed, deploy `build/deploy-m2a` 158 MB / WS ~56 MB; see
  `docs/PR-REPORT-CPP-REWRITE-M2A-4.4.87-2026-12-23.md`; (a0000) 4.4.86: C++ M1 — idle/click/drag webm animation renders with
  transparent background, click reaction plays with click sound and is
  ignored while still active (clip or bubble), drag follows cursor and
  returns to idle, `--self-test` 33 PASS, deploy 157 MB / WS ~55 MB; see
  `cpp/README.md`; (a000) 4.4.85: the C++ rewrite base lives under `cpp/` (own CMake + Qt
  6.12.1 LTS project; Python source untouched, data dir
  `%APPDATA%/dsh-pet-cpp` isolated) — M0 scaffold: transparent topmost
  window/tray/config/log/single-instance, `pet_cpp_tests` 8 passed and
  `--self-test` exits 0; see `cpp/README.md`; local edge TTS fallback is
  kept (decision A) for the C++ rewrite;
  (a0) 4.4.84: after several hotkey re-applies (settings saves / external
  config changes) the hidden Raw Input window keeps a stable WndProc —
  typing / clicking no longer crashes with unknown-module 0xc0000005 or
  0xc000001d; raw-input hotkeys still fire after repeated re-apply;
  (a00) 4.4.83: speech-bound reply bubble, click self-talk bubble and
  voice-input reply bubble stay on screen for the whole TTS synthesis /
  playback (no early auto-hide while interaction gate is still closed);
  (a) 4.4.82: the packaged `_internal/` ships `LICENSE` (AGPL-3.0), `NOTICE`
  and `THIRD_PARTY_NOTICES.md` (with the MerZlin MIT text); GitHub repo licence
  badge shows AGPL-3.0; APK assets carry `LICENSE-AGPL-3.0.txt` /
  `NOTICE-PROJECT.txt`; (b) 4.4.81: global hotkeys fire in LoL (admin-elevated
  fullscreen) — Raw Input (`RIDEV_INPUTSINK` on a hidden native window)
  replaced `RegisterHotKey` + `WH_KEYBOARD_LL`, which UIPI blocked for a
  medium-IL process; raw input only listens (the foreground app also gets the
  chord); if an anti-cheat still blocks it, enable 「以管理员权限运行」;
  (c) 4.4.80: Windows portable/setup size drops back to the 4.4.65 class
  (portable zip ~349.7 MB, only the built-in `dafeiyu` ships; `xiaoke` stays a
  downloadable pack) — fixed by `scripts/bundle_assets_manifest.py`;
  (d) 4.4.79: after first start the old `characters/shenshen/` +
  `sessions*/shenshen/` are renamed to `dafeiyu` (2.0.0 pack and session cache
  intact, `config-slot-0.json` character becomes `dafeiyu`); the built-in
  fallback asset shows as `dafeiyu-1.0.0`; the published
  `dafeiyu-2.0.0-640x360.zip` still installs and its card reads 海沫 · dafeiyu-2.0.0;
  (e) 4.4.78: with DSH unreachable the AI chat shows empty state (no cached
  conversations) and switching sessions no longer freezes the window — reports
  `docs/PR-REPORT-CPP-REWRITE-M2B-2-4.4.89-2026-12-23.md`,
  `docs/PR-REPORT-CPP-REWRITE-M2B-4.4.88-2026-12-23.md`,
  `docs/PR-REPORT-CPP-REWRITE-M2A-4.4.87-2026-12-23.md`,
  `docs/PR-REPORT-CPP-REWRITE-M1-4.4.86-2026-12-23.md`,
  `docs/PR-REPORT-CPP-REWRITE-M0-4.4.85-2026-12-23.md`,
  `docs/PR-REPORT-RAWINPUT-WNDPROC-UAF-4.4.84-2026-12-22.md`,
  `docs/PR-REPORT-SPEECH-BUBBLE-HOLD-4.4.83-2026-12-22.md`,
  `docs/PR-REPORT-LICENSE-AGPL-4.4.82-2026-12-22.md`,
  `docs/PR-REPORT-HOTKEY-RAWINPUT-4.4.81-2026-12-22.md`,
  `docs/PR-REPORT-BUNDLE-EXTRA-CHARACTER-4.4.80-2026-12-22.md`,
  `docs/PR-REPORT-CHARACTER-ID-DAFEIYU-4.4.79-2026-12-22.md`,
  `docs/PR-REPORT-CHAT-OFFLINE-EMPTY-4.4.78-2026-12-22.md`; R32 in the archive.
- **Full-suite runbook** (moved here from the sibling `dsh-pet-suite` repo's
  `DEVELOPMENT.md` on 2026-12-17; the launcher wraps this standard command):
  ```
  CODEBUDDY_SAFE_DELETE_ENABLED=0 QT_QPA_PLATFORM=offscreen \
    <venv>/Scripts/python -m pytest -q -o faulthandler_timeout=1800 --durations=20
  ```
  The `CODEBUDDY_SAFE_DELETE_ENABLED=0` prefix is only needed when bare-running
  pytest inside a WorkBuddy/CodeBuddy sandbox with the safe-delete hook (it
  rewrites deletions into the Windows Recycle Bin, can swallow the final summary
  with `BULK_GUARD_ERROR`, and the bash `rm` shim ignores the switch — clean
  big temp trees with Python `shutil.rmtree` under that variable). All three
  full-suite scripts (`run_full_suite.py`, `run_parallel_suite.py`,
  `ci_shards.py`) force that variable in their child environments since R28.
  `faulthandler_timeout=900` (pytest.ini default) is a **per-test** watchdog,
  not a total limit; `-o faulthandler_timeout=1800` leaves headroom; total time
  is capped by the launcher's `--limit` (default 2700 s). Do not redirect
  `--basetemp` into the project tree (it breaks tests relying on `tmp_path`
  layout). Measured: single process ~774 s (2026-12-06) / ~941.7 s in a
  safe-delete sandbox (2026-12-17). **Faster local pass**:
  `python scripts/run_parallel_suite.py` — dynamic per-file sharding across
  min(8, cpu count) pytest processes by default (floor 2), each with its own
  isolated APPDATA; a crashed task is split in half down to nodeids and rerun
  in fresh processes; assertion failures are never retried; measured 7235
  tests in ~164 s at R27, 7297 tests in ~180 s on 4.4.61 and 7327 tests (7312
  passed / 15 skipped) in ~196 s on 4.4.65 (2026-12-18) vs
  ~942 s single-process (`--jobs 12` was ~120 s but 16-way
  runs flaked one load-sensitive chat streaming test, so the default stays 8).
  Known slow cases: `test_pack_download` retry stubs (52 s/32 s → 5.5 s/1.5 s,
  D135); the old 30 s `test_low_priority_warm_interaction_yield` case fixed in
  R27; remaining slowest are two `test_settings_profile_integration` waits on a
  real directory lock (~10.2 s / 5.2 s, semantic waits, untouched).
  Environment facts for a full run: non-elevated shells see occasional
  load-sensitive flakes (`test_slot0_migration_under_real_concurrency`, one
  detach child test — green in isolation); an **elevated** shell fails
  `test_elevation::test_decision_on_when_key_set` by design (returns False when
  already admin); skipped counts float; **shell proxy variables (`http_proxy`
  etc.) route loopback requests through the proxy** (fake-server tests fail —
  clear them before a full run / loopback HTTP test); a restricted macOS
  sandbox may deny Unix socket creation — rerun QLocalServer tests with local
  IPC permission rather than treating errno 1 as a product failure.
  `Temp/pytest-of-<user>/garbage-*` build-up slows teardown (1.06 GB / 220k
  files on 2026-12-06) — never follow directory junctions when cleaning it.
  Concurrent-lock tests occasionally fail under load (not a regression).

## Agent skills

### Issue tracker

Issues and specs use Local Markdown under `.scratch/<feature-slug>/`. See
`docs/agents/issue-tracker.md`.

### Triage labels

Use the five canonical local triage states. See
`docs/agents/triage-labels.md`.

### Domain docs

Use the single-context layout: root `CONTEXT.md` and system ADRs under
`docs/adr/`. See `docs/agents/domain.md`.

### Qt UI review

Use `.agents/skills/qt-ui-review/SKILL.md` when reviewing settings, menus,
overlays, QSS, accessibility, or cross-platform desktop presentation.

### Qt UI development

Use `.agents/skills/desktop-pet-ui-style/SKILL.md` when adding or materially
restyling settings, menus, dialogs, overlays, or desktop widgets.

### Work handoff

For unfinished multi-ticket work, read and refresh the feature's
`.scratch/<feature-slug>/HANDOFF.md` before ending or resuming work. Keep the
exact breakpoint there; see `docs/agents/handoff.md`.

## Context pointers

> **fork 阅读纪律（2026-12-04，控 token）**：`docs/` 下约 299 份文件（17MB，绝大多数是上游编年史
> （PR 报告 / RELEASE 说明 / 截图），**不在自动注入链，但整读会很贵**——遵守三条：
> ① `docs/INDEX.md`（约 238KB）只当检索目录用：`grep -n` 定位条目后只读目标文件，**不整读**；
> ② 指向 `PR-REPORT-*` / `RELEASE-*` / `ISSUE-*` 的「when changing」条目：只读**结论段或
> 目标小节**（`grep -n` 找到再 `Read offset/limit`），不整读；历史报告描述的是上游当时的
> 决策与事实，**fork 现状以本仓 `docs/fork-deltas.md`（台账目录）为准，冲突时台账优先**；
> ③ 残留排查 / 口径对齐类全仓 grep 一律加 `--glob '!docs/'`（上游历史文档里的旧口径
> ——3080、音乐域、灵动岛、本地 LLM 等——会被大量命中，全部不是 fork 现状）。
> 活规范文档（`ONEDIR_PACKAGING` / `STABLE_BUILDS` / `AGENT_LINK_PROTOCOL` / `ASSET-PIPELINE`）是
> 「怎么做」的现行规范，改动前照常读。**例外：`SETTINGS-CHANGE-GATES` 只读规范段（准入 / 准入记录 /
> 准出，约 80 行）和「变更记录」里带 D 编号的 fork 条目**——其余约八成是上游 2026-10 的历史记录，所涉
> 模块（音乐 / 游戏帧率 / 灵动岛 / 子宠 / harness 自启等）多已在 fork 退役，仅在追溯某条历史决策时读。

找文档先查 `docs/INDEX.md`（全文档入口索引：每条一句话 + 何时必读）；
新文档入场必须按其中的规则登记并互链。高频专项指针：

- Read `docs/ISSUE-111-WINDOWS-SESSION-END-FFMPEG-2026-09-12.md` when changing
  ffmpeg spawning (`webm_clip` reader/first-frame/meta/exe probes), warm
  scheduling, or anything that runs during Windows shutdown/logoff
  (`session_watcher`, `match_shutdown`, `AppShell._on_session_end`).
- Read `docs/ONEDIR_PACKAGING.md` when changing PyInstaller specs, bundled
  resources, or platform build scripts. **三端出包一律照脚本走，不要手写 PyInstaller 命令**：
  - Windows（安装包 / 绿色包）：`scripts/build_onedir.ps1 -Variant webm-chat`（2026-12-18 起三端只发
    Chat 变体，无 Chat 的 `webm` / `gif` 变体与 `packaging/pet_entry_no_chat.py` 已删除；`gif-chat`
    仅本地调试）会自动调用
    `scripts/slim_bundle_assets.py` 从**产物**剔除 `frameseq/{events,random}` 与
    `videos/{events,random}`（源码素材树不动，不要手工移走再恢复素材；`-KeepExtraAssets`
    仅调试用）与 `scripts/slim_bundle.py`（移除零引用的 Qt Quick/QML/Pdf 等），再用 ISCC 按变体
    `/D` 编译 `packaging/dsh-pet.iss`（`MyAppVersion` 与 `__version__` 同步），最后记录产物大小 / SHA256。
  - Linux / macOS：`scripts/build_linux.sh` / `scripts/build_macos.sh`（本地与 CI 共用的唯一入口）
    构建后自动调 `scripts/slim_bundle_posix.py` 做与 Windows 同口径的产物瘦身（带依赖闭包
    `readelf`/`otool` 与必需清单硬校验；macOS 在 `codesign` 之前）。**不要绕过脚本直接
    `python -m PyInstaller`**，否则会打出未瘦身的超重包。
  - 三条 `build-*.yml` 的主套件重试只在退出码 139（原生崩溃）时触发一次，真实测试失败不重试。
- Read `docs/PR-REPORT-FRAMESEQ-ALPHA-FLOOR-2026-10-16.md` when changing the
  frame-sequence encode grade or unblend chain
  (`pet/frameseq_provision.py`: `ENCODER_DESC` / `UNBLEND_MARK` / `unblend_v3` /
  `floor_faint_alpha`), the build-time material gate
  (`scripts/check_frameseq_bundle.py`, whose grade constants must stay
  byte-identical to the runtime ones), or when deciding whether frame-sequence
  material must be re-generated. Current grade is `unblend-white-v6`
  (**lossless**, 2026-10-20 起；v5/v3 are history — see
  `docs/PR-REPORT-ASSET-ARCH-LOSSLESS-2026-10-19.md` for the lossless switch and
  its bit-exact verification); v4 (hole restore) is suspended and is **not** a
  grade. The runtime grade string, the build gate, and the material on disk must
  all agree — a mismatch means the material is re-generated, never the constant.
  > **D52（fork）**：灵动岛与游戏帧率采集已整体退役——`pet/island/`、PresentMon 后端
  > （`resources/presentmon/`）、`scripts/verify_presentmon.py`、`pet/fps_permission.py`
  > 与相关构建门均已删除。上面这条「改 game-FPS 链路前必读」在 fork 中不适用。
- Read `docs/STABLE_BUILDS.md` when changing release/build workflows.
- Read `docs/CONTEXT-MENU-RESEARCH-AND-REFACTOR-2026-08-25.md` when changing
  context-menu structure, styling, interaction, or platform behavior.
- Read `docs/SETTINGS-CHANGE-GATES.md` before adding, moving, removing, or
  changing a persistent setting or its settings-page interaction.
  Read only the normative sections plus the D-numbered fork entries (see the
  fork reading note under Context pointers); the upstream 2026-10 history is not current.
- Read `docs/PERSONA-PHRASES-PRESET-STORAGE-2026-09-08.md` before changing
  dialogue preset files (`pet/persona_presets/*.json`), phrase loading
  (`persona_phrases.py`), or expression-style semantics
  (`dialogue_mode`/`dialogue_phrases`).
- Read `docs/PR-MERGE-LESSONS-2026-09-12.md` before merging PRs: stacked-PR
  conflicts after squashing the parent, budget/red-line changes that only break
  when two PRs combine, and timing-test flake discipline (poll state with a wide
  budget instead of fixed sleeps).
- Read `docs/NETWORK-PROXY-AND-VPN-2026-09-22.md` when touching any networked
  feature (edge-tts voice, updater, balance, vision, chat) or when
  a report sounds like "X worked yesterday and now it doesn't": the Windows
  system proxy / VPN is a first-class suspect — it made lyric fetching 20-41s
  (all three sources timed out) on 2026-09-22, while jsdelivr update checks only
  work *through* the proxy. (fork note 2026-11-23, revised 2026-12-05: the
  music/lyric feature this paragraph originally described was removed wholesale
  in D27 — `pet/music/` no longer exists. The direct-first-fallback-once helper
  it left behind, `pet/http_util.py`, ended up with zero importers once local
  LLM chat (D45) and the local vision overrides (D83) were retired, and was
  deleted in D123; the leftover local vision request path itself went in D124.
  No fork code path implements that fallback today.)
  routes, and neither does any response carrying `Retry-After`). The fallback
  only counts when the URL's own scheme (http/https) has a proxy that the system
  `proxy_bypass` list does not exempt — a `NO_PROXY`-only or other-scheme config
  is not a second route. Never log proxy addresses, credentials, or raw
  exception/URL text: route names, exception type, HTTP status and `Retry-After`
  only. Other features keep following the proxy.
- Treat `assets/characters/<id>/videos/` plus its manifest as one character
  package; preserve relative paths and case because packaged platforms differ.
  The manifest may declare `body_box` (`[x1, y1, x2, y2]` in source pixels,
  mirror-symmetrized): the stable body rect used as the placement/edge-clamp
  anchor (`pet/catalog.py character_body_box`); measure it at alpha≥128 to
  match the mask/visual edge, and omit it to fall back to full-canvas behavior.
