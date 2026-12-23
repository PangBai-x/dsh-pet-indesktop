# PR 报告：桌宠 C++（Qt 6.12）重构 M4-T8——旧版 config.json 一次性导入（4.4.96）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/`、版本号与文档；旧 Python 版与插件未动）
- 版本：`4.4.95` → `4.4.96`（C++ 工程 `0.10.0` → `0.11.0`；未打包、未发 Release）
- 用户口径：「继续吧。还有为什么会推送主仓，是插件代码有变动吗。」（M4-T7 后按交接文档推进 M4-T8 配置全量迁移；主仓推送已核实为纯文档同步，插件零改动）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

T8 落地：**首次启动（`cpp-config.json` 尚不存在）一次性导入旧 Python 版 `config.json`**。键名与形状 M0 起就与旧文件同形，故导入复用 `Config::fromJson` 同一套容错解析（缺键保默认、脏值夹取、未知键忽略）；候选目录按优先级发现，导入结果原子落盘，**旧文件只读不写回**。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 候选发现 `legacy::candidatePaths(baseDir)` | 基目录 = Windows `%APPDATA%`（旧 Python `_default_base` 同口径；非 Windows `~/.config`）；顺序：① fork 打包变体 `whale-pet-standalone-*`（按目录名排序）→ ② fork 源码运行共享目录 `dsh-pet-standalone`（DSH 时期活跃配置）→ ③ 上游变体 `dsh-pet-standalone-webm-chat`（兜底）。只返回存在的文件；环境变量 `DSH_PET_LEGACY_CONFIG_DIR` 可覆盖基目录（排障/测试） |
| 2 | 导入解析 `legacy::importConfig(root, *importedKeys, *ignoredKeys)` | 直接复用 `Config::fromJson`（M0 起键名同形约定）：同名键导入、缺键保默认、类型不对忽略、数值越界夹取（自言自语间隔 5–3600、`festival_reminder_count` 1–6、音量 0–100 等）、热键经 `hotkey::normalize`（非法归空）、`chat.dsh.base_url`/`entry` 归一化；`knownKeys()`（50 键 = `Config::toJson` 全集）统计可导入/忽略键数。旧文件里的 `chat_memory_*` / provider / 音乐 / 天气等退役键一律忽略 |
| 3 | `ConfigStore` 接缝 | 新 `configFileExists()`（首次启动判定）与 `importLegacyFrom(candidates, *sourcePath, *importedKeys, *ignoredKeys)`：第一个「存在且是合法 JSON 对象」的候选胜出；全部失败显式 `lastError()`（含逐个失败原因），绝不静默 |
| 4 | `AppController::start()` 接线 | 首次启动 → 导入 → 原子落盘 → 日志「已从旧版配置导入：<源路径> \| 可导入键 N 项 / 忽略 M 项 → <cpp-config.json>」；无候选「未找到旧版 config.json，使用全新默认配置」；失败逐因 warning。导入发生在启动日志之前，随后的「配置：」行直接反映导入后的值 |
| 5 | 红线边界 | **档 / 绑定 / 记忆 / 模型等 AI 配置不导入**（记忆 owner 是 DSH，红线 1/2/8；旧文件的 `chat_memory_*`、`chat.providers` 等一律忽略）；会话历史 / 缓存等数据不导入（本地历史只读缓存，红线 6）；只读旧目录、绝不写回；`cpp-config.json` 由 QSaveFile 原子写盘 |

**红线 / 不变量**：

- 导入是一次性、单向、显式日志的；`cpp-config.json` 已存在（老用户）永不触发导入，配置不被覆盖。
- 导入后配置形状 = `Config::toJson` 全集（50 键），无额外私有键；不携带 token 以外的敏感值变化（token 原样进 `chat.dsh.token`，日志不打印）。
- 不改旧 Python 版、不改插件；无新增第三方依赖。

## 二、修改文件说明

基线 `30d12e8`（M4-T7 / 4.4.95）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/LegacyConfigImport.h` | +55（新） | `namespace pet::legacy`：`roamingBaseDir()`（`DSH_PET_LEGACY_CONFIG_DIR` 覆盖 → `%APPDATA%` → QStandardPaths 回退）、`candidatePaths()`、`knownKeys()`、`importConfig()`；头注释写明红线边界（档/绑定/记忆不导入） |
| `cpp/src/core/LegacyConfigImport.cpp` | +113（新） | 候选发现（glob `whale-pet-standalone-*` 按名排序 + 共享目录 + 上游变体，只收存在的文件）、50 键清单、导入（键数统计 + `Config::fromJson` 复用） |
| `cpp/src/core/Config.h` | +11 −0 | `ConfigStore::configFileExists()` / `importLegacyFrom()` 声明与契约注释 |
| `cpp/src/core/Config.cpp` | +38 −0 | `configFileExists()`；`importLegacyFrom()`（逐候选尝试、first-valid-wins、全败显式 lastError 含逐因拼接） |
| `cpp/src/app/AppController.cpp` | +20 −0 | `start()` 首次启动导入块：`configFileExists()` 判定 → `importLegacyFrom(legacy::candidatePaths(legacy::roamingBaseDir()))` → `save()` → 显式日志；include `core/LegacyConfigImport.h` |
| `cpp/CMakeLists.txt` | +4 −1 | 版本 `0.10.0 → 0.11.0`；`LegacyConfigImport.cpp/.h` 加入 `pet_cpp_core` |

### 测试 / 版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/tests/test_core.cpp` | +139 −2 | 新用例 `legacyConfigImportCandidatesAndParse`（候选优先级排序、键清单 = `toJson` 全集、容错导入字段断言、脏值夹取 9→6、记忆键忽略计数 7/2、first-valid-wins、全坏候选显式失败）与 `legacyConfigImportFirstRunEndToEnd`（首启判定 → 导入 9 键 → 字段断言 → 原子落盘 → 旧文件逐字节未动 → 重启读 `cpp-config.json` 不再重导）；`x-pet-client-version` 断言 0.11.0 |
| `cpp/src/main.cpp` | +49 −0 | `--self-test` 新增 8 项导入检查（键清单含 chat、样例旧配置写入、候选发现、首次启动判定、导入键数 4/1、字段值断言含记忆键忽略与缺键保默认、原子落盘、重启回读） |
| `pet/__init__.py` | +1 −1 | `__version__ = '4.4.96'` |
| `packaging/dsh-pet.iss` | +1 −1 | `MyAppVersion "4.4.96"`（BOM 保持） |

## 三、实现要点

1. **导入 = 复用同一套解析器**：C++ `Config::fromJson` 从 M0 起就按旧 `config.json` 键名容错解析（这是当时「便于最后切换时一键导入」的约定兑现），因此导入不写第二套映射，杜绝两处口径漂移。
2. **候选优先级贴合本机现实**：fork 打包变体（`whale-*`）最可信（用户真实产物配置）；本机不存在 → 落到源码共享目录 `dsh-pet-standalone`（DSH 时期活跃配置，含真实 `chat.dsh` 地址与四个热键）；上游变体目录只作兜底（其 `chat` 是退役的 provider 形状，`chat.dsh` 缺席时保持默认未启用）。
3. **一次性语义由文件存在性决定**：判定键是 `cpp-config.json` 是否存在而非任何标记位——老用户升级后永不重导；新装用户重装系统后只要数据目录为空就能再次拿到旧配置。
4. **显式失败**：全候选不可用（损坏 JSON 等）不静默吞掉，`lastError()` 逐个带文件与原因，日志可见；导入本身失败不影响启动（保默认值继续跑）。

## 四、性能分析

- 导入只在首次启动发生一次：候选发现 = 少数目录 `stat`；解析 = 一次 `QJsonDocument::fromJson`（百 KB 级 JSON < 10 ms 量级）；对常规启动路径零开销（`cpp-config.json` 存在时只多一次 `QFileInfo::exists`）。
- 无新增线程 / 定时器 / 依赖；部署体积不变（179 MB，本轮无新 DLL）。

## 五、实机运行记录

| # | 项 | 结果 |
|---|---|---|
| 1 | 真实旧配置端到端导入 | 部署版 `whale-pet-cpp.exe 0.11.0` + `--data-dir <临时目录>`（真实 `%APPDATA%` 基目录）启动：日志「**已从旧版配置导入：C:/Users/13307/AppData/Roaming/dsh-pet-standalone/config.json \| 可导入键 35 项 / 忽略 69 项**」→ 落盘 `cpp-config.json` 50 键；验证 `chat.dsh = {base_url: http://192.168.1.170:3001, enabled: true, entry: pet-ai}`（DSH= 启用）、五个热键原样（`Ctrl+Alt+A` / `Ctrl+1/2/3`、look_screen 空）、`voice_chime_enabled=true`、`festival_reminder_count=2`、`divination_state.hint_date` 带入；`chat_memory` 等键零残留；旧文件只读未动 |
| 2 | 真实用户数据目录不触发 | 本机 `%APPDATA%/dsh-pet-cpp/cpp-config.json` 已存在（真实运行过的老数据目录）→ 永不导入、配置不被覆盖（用例 1 与 `configFileExists` 判定覆盖该路径） |
| 3 | 部署目录自检 | `--self-test` **99 PASS / exit 0**（真实平台，0.11.0，新增 8 项导入检查） |
| 4 | 源码离屏自检 | `--self-test` **99 PASS / exit 0** |

## 六、测试与验证

| # | 项 | 结果 |
|---|---|---|
| 1 | 重新配置 + 全量编译 | CMake configure OK；Release 全量编译通过（首轮两处测试编译错误当场修复：`toJson` 需实例调用、`QCOMPARE` 宏内花括号初始化列表逗号冲突） |
| 2 | `pet_cpp_tests` | **37 passed / 0 failed / 1 skipped**（新增 2 导入用例） |
| 3 | `pet_cpp_voice_tests` | 8 passed / 1 skipped |
| 4 | `pet_cpp_m3b_tests` | 12 passed / 1 skipped |
| 5 | `pet_cpp_m3b2_tests` | 11 passed / 1 skipped |
| 6 | `pet_cpp_m3c1_tests` | 13 passed |
| 7 | `pet_cpp_m3c2_tests` | 11 passed |
| 8 | `--self-test` | **99 PASS**（源码离屏 + `build/deploy` 真实平台各一次；91 → 99，+8 导入检查） |
| 9 | Python ruff | `All checks passed!` |
| 10 | Python 全量并行 pytest | 372 文件 / 7510 用例 → **7495 passed / 0 failed / 15 skipped / 0 errors**（158.1 s，并发 8） |
| 11 | PR 报告纪律测试 | `tests/test_pr_report_discipline.py` 317 passed |

## 七、已知限制与后续

- 只导入**功能键**：档 / 绑定 / 记忆 / 模型等 AI 配置按红线不导入（在 DSH 插件设置侧）；旧版 `festival_birthday`（生日提醒）、`festival_reminder_animation`、`voice_chime_tts_backend` 等 C++ 版未实现的键被忽略（`knownKeys` 之外）。
- 旧版多开槽位配置 `config-slot-N.json` 不在候选内（fork 单开主配置为 `config.json`；多开是上游遗留玩法）。
- M4 余下 **T9 三端打包与瘦身**：Windows Inno、Linux（桩换真实实现：ALSA/PulseAudio、X11/Wayland 热键）、macOS（CoreAudio、CGEventTap）；FFmpeg 5 DLL 126 MB + ONNXRuntime 20.6 MB 精简评估；`resources/rapidocr_models` 随包 + sha256 校验；许可文件随包。
- 真机待确认项不变（M3b/M3c 遗留）：物理热键、语音听感、报时/节日/抽签、看看屏幕/截图提问全链人感。

## 八、风险与回滚

- 风险低：导入只发生在「`cpp-config.json` 不存在」的分支，老用户路径完全不变；导入值全部经既有容错夹取。
- 回滚：`git revert` 本轮单笔提交即整体移除导入链（`LegacyConfigImport` 两个新文件 + `ConfigStore` 两方法 + `AppController` 接线块 + 自检/测试新增段）。
