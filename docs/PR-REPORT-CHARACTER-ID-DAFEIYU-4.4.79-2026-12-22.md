# PR 报告：默认角色 id `shenshen` → `dafeiyu`，内置素材口径 `dafeiyu-1.0.0`（fork 4.4.79）

> **基线**：`a38ed05`（fix(pet): DSH 连不上时 AI 对话清空 + 切换对话后台拉历史不卡 GUI（4.4.78））
> **分支**：`main`　**日期**：2026-12-22
> **范围**：实现 19 个文件 + 素材目录重命名（`assets/characters/shenshen` → `assets/characters/dafeiyu`）+ CI/脚本 8 个 + 测试 76 个文件 + 本报告与台账/README/AGENTS/INDEX 文档
> **关联**：4.4.67（`deepseek-2.0.0` 改名 `dafeiyu-2.0.0-640x360`、xiaoke 上架）、4.4.73（角色包页标题显示包名）

## 一、核心特性

用户口径（2026-12-22）：「现在正在用的已经是 dafeiyu-2.0.0 了吗，还是说用的初始素材。把 id：shenshen 改成 dafeiyu，初始的素材改成 dafeiyu-1.0.0 就对了」。

先回答第一问（本机实测，只读）：`%APPDATA%\dsh-pet-standalone-webm-chat\characters\shenshen\active.json` 指向 `2.0.0-base-640x360`，该目录有 `character.json` / `manifest.json` / `anim` / 分卷锁等已装包结构；`config-slot-0.json` 的 `character` 是 `shenshen`。**本机当前用的是下载的 2.0.0 素材包（即 dafeiyu-2.0.0），不是初始素材**。初始素材是仓库内置的 `assets/characters/<id>`（106 段 WebM），此前没有版本口径，本次定为 **dafeiyu-1.0.0**。

| # | 问题 | 修法 |
|---|---|---|
| 1 | 默认角色 id 仍是上游的 `shenshen`，与已改名发布的素材包 `dafeiyu-2.0.0` 不同名 | `pet/catalog.py`：`DEFAULT_CHARACTER = 'dafeiyu'`、`CHARACTERS = ('dafeiyu',)`；内置素材目录 `assets/characters/shenshen` → `assets/characters/dafeiyu`（Git 识别为整目录重命名） |
| 2 | 内置素材没有版本口径 | `pet/catalog.py` 新增 `BUILTIN_CHARACTER_VERSION = '1.0.0'`（`assets/characters/dafeiyu` 即 dafeiyu-1.0.0）；内置 `manifest.json` 改 `id/name=dafeiyu`、`version=1.0.0`；可下载包版本仍从 `2.0.0` 起（`dafeiyu-2.0.0-640x360.zip`，不重打包、sha256 不变） |
| 3 | 老配置 / 老素材包 / 老目录仍写 `shenshen`，直接改 id 会让老用户丢角色、丢已装包、丢会话缓存 | 读入按别名归一（`LEGACY_CHARACTER_IDS = {'shenshen': 'dafeiyu'}`）+ 启动一次性幂等数据迁移 `pet/character_migration.py`：`characters/shenshen/`→`characters/dafeiyu/`、已装包 `character.json`/`manifest.json` 的 id/name、`sessions*/shenshen/*.json`→`sessions*/dafeiyu/` 并改文件内 `character_id` |
| 4 | 已发布 zip 内 `part.json` 仍写旧 id `shenshen`（sha256 固定，不能重打） | `pet/pack_download.py`：注册表解析、`_normalize_part_doc_identity()`（安装 `part.json` / 合并索引 / 续装校验三处）把旧 id 归一成 `dafeiyu`；已装包升级后的 `character.json` 与目录 `characters/dafeiyu/<ver>` 一致 |
| 5 | 托盘 / 右键 / 角色包页等仍显示旧 id 或旧路径 | 所有读 `config.character`、`character_aliases`、`character_profiles`、`characters_dir()` 的入口统一经 `catalog.canonical_character_id()`；`catalog.py` 查素材目录 / 活动包 / 挂起包按 `character_dir_names()` 兼容未迁移时的旧目录 |

**红线 / 不变量**：

- 会话缓存只**移动与改写 `character_id`**，不删用户数据；`memory.json` 不动（红线 1/6）。
- 迁移冲突时**保留新目录已有内容**，旧目录冲突条目不动并记警告（不静默丢数据）。
- `shenshen` 只作为兼容别名 / 迁移输入存在；新写入磁盘的数据一律是 `dafeiyu`。
- 素材包 `dafeiyu-2.0.0-640x360.zip` 不重打包（已发布 sha256 固定），兼容靠读入归一与安装归一。
- 插件侧未改动（本仓外）；`packs-index.json` 仅 id/name 改为 `dafeiyu`，资产地址 / 大小 / sha256 不变。

## 二、修改文件说明

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `pet/character_migration.py` | +197 / −0（新） | 旧角色 id 数据迁移：`migrate_character_roots()`（目录重命名 / 合并、已装包索引归一）、`migrate_sessions()`（会话目录 + 文件内 `character_id`）、`migrate_legacy_character_data()` 串联；幂等、冲突保留新内容并记警告 |
| `pet/catalog.py` | +100 / −57 | `DEFAULT_CHARACTER`/`CHARACTERS` → `dafeiyu`；新增 `BUILTIN_CHARACTER_VERSION`、`LEGACY_CHARACTER_IDS`、`canonical_character_id()`、`character_dir_names()`；`character_video_dir`/`character_gif_video_dir` 归一；`character_pack_dirs`/`character_pack_pending_dirs`/`character_pack_active`（拆 `_active_in_base`）按新+旧目录发现 |
| `pet/config.py` | +45 / −4 | `character` 读入归一（`get()`/加载期）；`character_aliases` 经 `_canonical_character_aliases()`；`character_profiles` 经 `_clean_character_profiles()`（规范键优先，旧键不覆盖新键）；`character_alias()` 等访问器归一 |
| `pet/pack_download.py` | +29 / −1 | `parse_registry()` 归一 id/name；新增 `_normalize_part_doc_identity()`，在安装（`_install_locked`）、续装校验（`_check_release_identity`）、合并索引（`_merge_index`）三处调用 |
| `pet/character_packs_page.py` | +10 / −13 | 包标题/归属/活动判定/registry 行/错误示例文本统一走归一后的 id |
| `pet/app.py` | +4 / −1 | 主进程启动在 `Config` 后调用 `character_migration.migrate_legacy_character_data(config.dir)`；注释口径同步 |
| `pet/__main__.py` | +4 / −0 | 独立设置进程打开配置前调用同一迁移（可能先于主进程启动，幂等） |
| `pet/pet_profiles.py` | +2 / −1 | 每宠档案角色的读取归一 |
| `pet/settings_slot_config.py` | +2 / −1 | 设置页保存时 `character` 归一 |
| `pet/quick_chat.py` | +2 / −1 | 默认角色取 `catalog.DEFAULT_CHARACTER`；`character_id` 归一 |
| `pet/context_menus/shared.py`、`pet/edge_probe.py`、`pet/frameseq_provision.py` | 各 ~1 | 注释里的旧 id / 旧路径同步 |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | +1 / −1 | 版本 `4.4.78` → `4.4.79`（iss 保留 UTF-8 BOM + CRLF） |

### 素材、清单与构建

| 文件 | 改动意图 |
|---|---|
| `assets/characters/shenshen/**` → `assets/characters/dafeiyu/**` | 106 段 WebM + `manifest.json` 整目录重命名（Git R100）；`videos/manifest.json` `id`/`name` 改 `dafeiyu`、`version` 改 `1.0.0` |
| `packs-index.json` | 角色包 `id`/`name`：`shenshen` → `dafeiyu`（下载地址/大小/sha256 不变） |
| `.github/workflows/build-windows.yml`、`build-linux.yml`、`build-macos.yml` | 裁剪内置素材路径与 `prepare_frameseq_bundle.py --character dafeiyu` 同步 |
| `scripts/prepare_frameseq_bundle.py`、`build_character_pack.py`、`export_android_assets.py`、`verify_frameseq_bitexact.py`、`bench_idle_decode_throttle.py` | 脚本内示例/默认路径与角色 id 同步 |
| `docs/ASSET-PIPELINE.md`、`docs/ONEDIR_PACKAGING.md`、`docs/PACK-PUBLISHING.md` | 文档中的素材目录与示例路径同步 |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `tests/test_character_id_migration.py` | +新 | 默认角色常量 / 内置素材目录与 manifest（id=dafeiyu、version=1.0.0）；别名解析；配置读入归一（`character`/`character_aliases`/`character_profiles`/每宠快照）；角色目录迁移（索引改写、冲突保留新内容、幂等）；会话缓存迁移（目录 + 文件内 `character_id`、幂等）；旧素材包 `part.json id=shenshen` 安装/认身份/注册表/已装列表归一；未迁移旧目录的兼容发现 |
| 既有测试 76 个文件 | +448 / −448（多数为重命名替换） | 测试夹具与断言里的角色 id / 素材路径统一改为 `dafeiyu` |

### 未改动（故意没动）

- `dafeiyu-2.0.0-640x360.zip` 本体与 `packs-index.json` 的 `urls` / `bytes` / `sha256`：已发布资产不重打包，旧 id 在安装时归一。
- `pet/chat/*` 会话缓存格式与 `SessionStore`：只改 `character_id` 值，结构不变。
- 上游 `LICENSE` 与 `UPSTREAM.md`：未动。

## 三、实现要点

1. **单一兼容入口**：`catalog.canonical_character_id()` + `LEGACY_CHARACTER_IDS`；`character_dir_names()` 返回「当前 id 在前、旧 id 在后」，目录发现、活动包指针读取、挂起包读取都遍历该序列，因此在迁移执行前（或迁移失败只读）也能读到旧目录里的素材与包。
2. **配置读入即归一**：`Config` 读盘 / `get()` 返回 / 别名表 / 每宠档案清理全部归一；规范键优先，旧键不覆盖新键；下次保存自然写成 `dafeiyu`。
3. **迁移时机**：主进程 (`pet/app.py::main`) 在 `Config(instance_id="")` 之后、窗口创建之前；独立设置进程 (`pet/__main__.py::_run_settings`) 在冻结功能快照之前。两处都幂等，旧目录不存在时是纯遍历空跑。
4. **冲突策略**：`_merge_dir()` 逐子条目 `os.replace`，目标已存在则跳过并记警告（旧条目原位保留），不删除任何用户文件；`_normalize_pack_doc()` 原子写回。
5. **旧素材包兼容**：`_normalize_part_doc_identity()` 同时改 `id` 与 `name`（仅当 `name == 旧 id` 时改 name），在 `_check_release_identity`（与已装索引比对前先归一当前索引）与 `_install_locked`（校验前）调用，避免旧包续装 / 重装时因 id 不同被拒。

## 四、性能分析

**方法（可复现）**：`QT_QPA_PLATFORM=offscreen` + 本机 Python 3.11，临时目录模拟旧结构（`characters/shenshen/2.0.0-base-640x360/{character.json,manifest.json,5MB blob}` + `sessions/shenshen/*.json` 30 个），实测首次迁移与第二次幂等空跑；`canonical_character_id` 10 万次循环取均值（脚本临时运行，不入库）。

环境：Windows（本机）、Python 3.11（`.venv`）、`QT_QPA_PLATFORM=offscreen`。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| `canonical_character_id()` 单次调用 | **0.091 µs** | 新增（读入归一，每次配置/目录访问一次） |
| 首次迁移（目录重命名 + 2 个索引文件 + 30 个会话文件 + 5MB 假素材目录 rename） | **80.953 ms**（冷，仅启动一次） | 新增（一次性） |
| 第二次幂等空跑（同结构、已迁移） | **4.145 ms**（启动一次） | 新增（一次性，幂等判定） |
| 全量并行套件 | **370 文件 / 7446 收集 → 7431 passed / 15 skipped / 0 failed / 0 errors，173.8 s**（上轮 4.4.78：369 文件 / 7435 收集 → 7420 passed / 174.7 s） | 既有基线 + 新测试文件 |
| 聚焦切片（迁移/素材包/角色包/构建/更新/边界 7 文件） | **145 passed in 19.04 s** | 既有 + 新增 |

**结论**：① 稳态热路径：`canonical_character_id` 是 dict 查表 + strip，调用开销可忽略；② 启动路径：老用户首次启动多一次约 80 ms 迁移（同盘 `os.replace`，不复制数据），之后每次启动约 4 ms 空跑；本机新装（只有 `dafeiyu` 目录）同理走空跑；③ 无新增后台线程、无新增网络请求；④ 内存：不缓存旧目录列表，无新增长期驻留。

## 五、实机运行记录

**本机真实环境**（Windows 11，本工作区）：

- **读取本机现状（只读）**：`%APPDATA%\dsh-pet-standalone-webm-chat\characters\shenshen\active.json` → `2.0.0-base-640x360`；`config-slot-0.json` `character=shenshen`。确认本机当前在用 **dafeiyu-2.0.0 素材包**，不是初始素材；本轮全程未修改该目录（迁移会在升级后首次启动时执行）。
- **全量并行套件**：`QT_QPA_PLATFORM=offscreen .venv/Scripts/python.exe scripts/run_parallel_suite.py` → `[并行全量] 370 个文件 / 7446 条用例；并发 8 … 用时 173.8s（2.9 分钟）；7431 passed, 0 failed, 15 skipped, 0 errors`。上一轮（改动中）曾出现 `tests/test_chat_subsystem.py::test_message_bubble_exposes_avatar_body_and_state` 1 条失败（`tests/conftest` 的线程告警/并行竞争）；单独重跑该文件 `133 passed, 1 skipped in 15.04s`，本轮全量 0 failed，未复现。
- **聚焦切片**：`pytest -q tests/test_character_id_migration.py tests/test_catalog_pack_order.py tests/test_pack_download.py tests/test_character_packs_page.py tests/test_build_character_pack.py tests/test_updater.py tests/test_final_cleanup_boundaries.py` → `145 passed, 1 warning in 19.04s`。
- **静态检查**：`.venv/Scripts/python.exe -m ruff check pet tests scripts` → `All checks passed!`；`git diff --check` 干净。
- **模拟旧数据迁移**（临时目录，非真实 AppData）：迁移后 `chars/dafeiyu/2.0.0-base-640x360/character.json` → `{'id':'dafeiyu','name':'dafeiyu','version':'2.0.0'}`；会话文件 `character_id` → `dafeiyu`；旧 `shenshen` 目录不存在；第二次运行无变化、warnings 为空。
- **边界/失败路径**：冲突保留新内容（用例覆盖）、`memory.json` 不写（用例覆盖）、幂等（用例覆盖）、迁移前旧目录仍可被 `catalog.character_pack_active` / `character_pack_dirs` 发现（用例覆盖）。
- **素材目录核对**：`assets/characters/dafeiyu/videos/manifest.json` 为 `id=dafeiyu / name=dafeiyu / version=1.0.0`；`assets/characters/xiaoke` 未动；Grep `pet/ scripts/ .github/` 下已无旧 id 的非兼容引用（仅迁移/别名/注释）。

**无法自动验证的能力（如实登记）**：

- 真实外机（旧 `characters/shenshen` + 已装 2.0.0 包 + 会话缓存）升级后首次启动迁移，需在安装包升级后实机确认（本机未改真实 AppData，避免在未打包前改动运行中数据）。
- 旧已装包页在迁移前以兼容路径打开时的 UI 显示（由用例覆盖目录发现与包标题，未做真机点击）。
- `dafeiyu-2.0.0-640x360.zip` 真实重装 / 续装走旧 `part.json` 的完整下载流程（由 `test_character_id_migration.py` + `test_pack_download.py` 离线用例覆盖，未联网下载真实包）。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed! |
| 聚焦 | `pytest -q tests/test_character_id_migration.py tests/test_catalog_pack_order.py tests/test_pack_download.py tests/test_character_packs_page.py tests/test_build_character_pack.py tests/test_updater.py tests/test_final_cleanup_boundaries.py` | 145 passed, 1 warning in 19.04 s |
| 全量 | `QT_QPA_PLATFORM=offscreen python scripts/run_parallel_suite.py` | 370 文件 / 7446 用例 → 7431 passed / 15 skipped / 0 failed / 0 errors（173.8 s） |
| 报告纪律 | `pytest -q tests/test_pr_report_discipline.py` | 见台账段（本报告登记后复跑） |
| 台账索引 | `python scripts/ledger_index.py --check` | 一致（32 轮 / 新增段） |

## 七、已知限制与后续

- 未打包、未发 Release；外机升级到 4.4.79 后首次启动才会改名与迁移。
- 本机 AppData 仍是 `characters/shenshen`（旧 id），升级后首启会自动迁成 `characters/dafeiyu`；如需在未升级前手动验证，可在安装新版后查看 `characters/` 目录。
- 迁移冲突（新旧目录同名子项）时保留新内容、旧条目留在原处并写日志；未做自动合并覆盖（有意保守）。
- 设置页 / 托盘里的角色显示名来自 `character_aliases`（用户重命名优先），不受 id 改动影响；未重命名时显示 `dafeiyu`（与 4.4.73 的包名口径一致）。

## 八、风险与回滚

- **影响面**：角色默认 id、内置素材目录、配置/素材包/会话缓存的读入归一与迁移、CI 构建脚本的内置素材路径；聊天逻辑、TTS、DSH 链路未改。
- **配置迁移**：首次启动自动把 `shenshen` 目录/会话/已装包索引迁到 `dafeiyu`，并原子写回；旧目录冲突条目保留。`character` / `character_aliases` / `character_profiles` 读入归一、下次保存写新 id。
- **回滚**：`git revert` 本轮提交即可（需同时还原素材目录重命名）；数据迁移为单向改名（`dafeiyu` → `shenshen` 不自动回退），如需回退可手工把 `characters/dafeiyu` 与 `sessions*/dafeiyu` 改回旧名并删掉文件内归一后的 `character_id` 改动。
