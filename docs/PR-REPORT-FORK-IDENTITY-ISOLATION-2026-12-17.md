# PR 报告 · fork 独立身份：与上游同机并存互不干扰 + 安装目录不追加子目录（4.4.59）

- 日期：2026-12-17
- 版本：`4.4.58` → `4.4.59`
- 台账：本仓 `docs/fork-deltas-archive.md` R23 / 2026-12-17 追加

## 一、核心行为

用户口径：
1. 「如果安装过上游的版本，他就会覆盖安装，我想让咱们这个项目单独作为一个，不要和其他的有冲突，互不干扰」；
2. 「安装在用户所选的目录即可，不要自己创建，现在是用户选完目录后，会在所选目录加一个 dsh-pet-standalone-webm-chat」。

- 安装身份：Inno Setup 两个 WebM 变体使用 fork 专属新 AppId（webm-chat
  `{{e35c4f78-1581-45c6-be60-f875cab84a40}}`、webm `{{b68dac08-41b9-49af-9755-787d0de4e6a0}}`），
  不再与上游共用 AppId；默认安装目录、exe 名、显示名改为 `whale-pet-standalone-*` /
  `Whale Pet (WebM Chat|WebM)`，发布者 `PangBai-x`；开始菜单/桌面快捷方式按显示名
  创建，卸载登记独立。装 fork 不检测/不覆盖上游；上游安装/卸载也不动 fork。
- 安装目录：`AppendDefaultDirName=no`——向导里用户选定哪个目录就直接装进该目录，
  不再在所选目录下自动追加一层 `whale-pet-standalone-webm-chat`；不改路径时默认
  仍为 `%LOCALAPPDATA%\Programs\whale-pet-standalone-<variant>`。
- 运行时数据：打包产物配置目录改 `%APPDATA%\whale-pet-standalone-<variant>`（配置、
  会话、单实例锁、日志、缓存），源码运行仍用 `dsh-pet-standalone` 共享目录；独立版
  首次启动为全新配置，不继承旧共享目录/上游目录配置（旧目录原样保留不删）。
- 全局状态：自启注册表值名 `whale-pet-standalone-<variant>`；macOS LaunchAgent
  Label 基础标识 `com.pangbaix.whale-pet`（上游 `com.merzlin.*` 不动）；系统钥匙串
  凭据服务名统一 `whale-pet-standalone`（chat DSH 口令 / TTS / 翻译 API Key）；
  onefile 运行目录归属标记 `whale-pet-standalone`；卸载清理/关闭联动的“其他实例”
  扫描同时覆盖 `dsh-pet-standalone*` 与 `whale-pet-standalone*`。
- 发布形态：三端构建与 CI 产物名改 `whale-pet-standalone-*`（portable zip / setup /
  Linux / macOS zip），更新器按 `whale-pet-standalone-*-setup.exe` 选择安装包。

## 二、修改文件说明

- `packaging/dsh-pet.iss`：默认 `MyAppShortName` / `MyAppExeName` / `MyAppDir` /
  `MyAppDisplay` 改 whale 身份；默认 AppId 换新 GUID；`AppPublisher=PangBai-x`；
  `AppendDefaultDirName=no`；快捷方式与 Run 名称改用 `{#MyAppDisplay}`；`MyAppVersion`
  默认值同步 `4.4.59`。
- `scripts/build_onedir.ps1`：`$variants` 四个变体 Name 改 `whale-pet-standalone-*`
  （pyinstaller 产物目录/exe/portable zip 随之改名；smoke 的 APPDATA 目录名与新的
  配置目录一致）。
- `scripts/build_linux.sh`、`scripts/build_macos.sh`：产物 `name` 改
  `whale-pet-standalone-$variant`。
- `.github/workflows/build-windows.yml`：webm 变体 ISCC 参数（短名/exe/目录/新
  AppId/显示名）更新；上传 artifact 名改 `whale-pet-standalone-windows-x86_64`。
- `.github/workflows/build-linux.yml`、`build-macos.yml`：APP/zip 名/校验 glob/
  artifact 名改 whale 前缀。
- `pet/config.py`：新增 `FORK_APP_DIR_PREFIX = "whale-pet-standalone"`；
  `_app_dir_name()` 打包变体返回 `whale-pet-standalone-<variant>`；`_migrate_legacy_config`
  对 whale 独立目录直接返回（不复制旧共享/上游配置）。
- `pet/autostart.py`：`_APP_BASE_ID` 改 `com.pangbaix.whale-pet`；
  `KNOWN_VALUE_NAMES` 追加 whale 变体值名（清理失效自启项时覆盖，不影响仍有效的项）。
- `pet/chat/models.py`：`SecretStore` 默认 `service_name='whale-pet-standalone'`。
- `pet/tts_secrets.py`、`pet/screen_capture/translation_secrets.py`：`SERVICE_NAME`
  改 `whale-pet-standalone`。
- `pet/runtime_cleanup.py`：`PRODUCT_OWNER_ID` 改 `whale-pet-standalone`。
- `pet/agent_link/__init__.py`：`other_instances_use_agent` 同时 glob
  `dsh-pet-standalone*/config*.json` 与 `whale-pet-standalone*/config*.json`。
- `pet/updater.py`：`select_windows_installer` 选择 `whale-pet-standalone-*-setup.exe`。
- `pet/__init__.py`：`4.4.58` → `4.4.59`。
- `docs/ONEDIR_PACKAGING.md`：产物/配置目录路径、Inno 命令、AppId 一览表（fork 专属
  4 个 GUID）、AppendDefaultDirName 说明。
- `README.md`：fork 说明新增 v4.4.59 条目。
- 测试：
  - 新增 `tests/test_fork_identity_isolation.py`（17 条）：Inno 默认身份/不追加子目录、
    windows workflow 新参数、三端构建脚本产物名、`_app_dir_name` whale 前缀与源码
    共享目录、whale 目录不继承旧共享/上游配置、自启 Label/值名、凭据服务名、运行时
    归属标记、其他实例扫描双向覆盖、更新器资产名。
  - 更新 `tests/test_tts_secrets.py`（服务名断言）、`tests/test_updater.py`（资产名）、
    `tests/test_ci_workflows.py`（新 AppId 与文档一致、不含上游 AppId）。
- 工作区文档：`AGENTS.md`、`docs/DEVELOPMENT.md` 版本同步 `v4.4.59`；台账追加段与
  PR 报告登记（见下）。

## 三、实现要点

- **AppId 是 Inno 判断“同一产品升级”的唯一依据**：换新值后安装 fork 不再检测到
  上游旧安装，不会覆盖其文件/卸载登记；反之亦然。已装过的 fork 4.4.58（旧 AppId）
  也不被新包覆盖——需要用户先卸载旧 4.4.58 再装 4.4.59（避免同时存在两份 fork）。
- **安装目录页行为**：`DefaultDirName` 已含完整默认路径，`AppendDefaultDirName=no`
  只关掉“浏览选择后追加短名”的逻辑，不改变默认安装路径。
- **配置目录切换**：`_app_dir_name()` 仍从打包生成的 `VARIANT` 派生，仅前缀改为
  `whale-pet-standalone-`；`_migrate_legacy_config` 对 whale 前缀提前返回，保证独立版
  不从旧共享目录（可能属于上游）复制配置；旧共享目录与上游变体目录均保持不动。
- **跨版本共享的全局 Agent 联动**：`other_instances_use_agent` 扩展为双向扫描，
  任一侧卸载/关联动发现另一侧仍开启时保留全局 Claude hooks / DSH 桥接插件；但
  hooks 条目与 DSH 桥接插件本身仍是跨安装共享的全局接入，同一台机器建议只给在用
  的那个版本开启联动（详见“已知限制”）。

## 四、性能分析

- 运行时无热路径改动：配置目录/自启/凭据只是常量换前缀；卸载清理与关闭联动才执行
  的多一个 glob；更新器选择多比较一个资产名。无新增启动期 I/O 或导入。
- 构建期多出一次 Inno Setup 编译（两个安装包），与上一轮同量级；安装包体积与
  4.4.58 基本一致（GUID/路径字符串变化可忽略）。
- 全量并行套件（`scripts/run_parallel_suite.py`，361 个文件 / 7255 条用例，8 并发）：
  **7240 passed / 15 skipped / 0 failed**（178.5s，exit 0）。

## 五、实机运行记录

- 环境：Windows 10 x64、Python 3.11.9（项目 `.venv`）、PySide6、`QT_QPA_PLATFORM=offscreen`。
- 构建（2026-12-17，本机 Windows）：
  - `scripts/build_onedir.ps1 -Variant webm-chat` exit 0、`-Variant webm` exit 0
    （均含瘦身、编码/OCR/TTS/DLL 门禁、隔离 APPDATA 主窗与 `--settings` 冒烟；
    `--settings` 冒烟在 `%TEMP%\...\whale-pet-standalone-webm-chat\settings.lock`
    找到锁 → 证明新数据目录前缀在冻结产物里生效）。
  - ISCC 编译两个安装包 exit 0（`Successful compile`，约 88s / 85s）。
  - 产物（`dist-onedir/`，未发 Release）：
    - `whale-pet-standalone-webm-chat-portable.zip` 349,920,513 B /
      `36f440ccfddeb40c29a154b06aac7df6fe1398887c52fc1304d7d844cabc6a55`
    - `whale-pet-standalone-webm-chat-setup.exe` 299,832,494 B /
      `120e8e4f88cf30f1f8c9ee5fcabaaebbfb13b025ecd3e1da5acb9a509271df8f`
    - `whale-pet-standalone-webm-portable.zip` 349,674,687 B /
      `c99a6763a82ec6ccbfb535a2a848058b9341fa71ed8b2169383fed01b482b6ee`
    - `whale-pet-standalone-webm-setup.exe` 299,579,351 B /
      `8eed42051665c87b59690f97c0d635da0f5f8b062b58e078c95762dae6f82f31`
  - zip 顶层：`whale-pet-standalone-webm-chat.exe` + `_internal`（webm 同理）；
    两包均不含 events/random 素材；旧名 `dsh-pet-standalone-*` 4.4.58 产物已从
    `dist-onedir/` 移除，避免与独立版新包混淆；构建后 events/random 素材已恢复。
- 测试：
  - `tests/test_fork_identity_isolation.py` **17 passed**；
  - 身份/打包/凭据/更新器/CI/自启/卸载/配置切片（identity + tts_secrets + updater +
    ci_workflows + autostart + uninstall_cleanup + config_schema）**176 passed**；
  - 打包/清理/聊天子系统切片（first_run_generate + packaging_keyring_notices +
    application_icon + runtime_cleanup + final_cleanup_boundaries +
    cleanup_mei_cache_cli + chat_subsystem）**206 passed / 1 skipped**；
  - 全量并行：**7240 passed / 15 skipped / 0 failed**（178.5s，exit 0）。首次跑时
    README 插入误截断导致 3 条 README 回归失败；恢复 README 并复验 3 passed 后重跑
    全量确认全绿。
- 实机手测（待用户）：先卸载当前机上的 4.4.58 旧安装（旧 AppId），再安装新
  `whale-pet-standalone-webm-chat-setup.exe`——向导中选自定义目录应直接装进该目录
  （不再追加子目录）；上游版本保持原样不被覆盖，两个版本可同时存在、各自托盘与
  配置目录独立（`%APPDATA%\whale-pet-standalone-webm-chat` 与上游旧目录分开）。

## 六、已知限制

- Claude hooks（`~/.claude/settings.json`）与 DSH 桥接插件（DSH profile 的
  `@dsh-pet/bridge`）是跨安装共享的全局接入点：只装其中一个版本并开启联动即可。
  若两个版本同时开启，最后操作的一方会接管 hooks 条目/桥接 link（另一侧的联动会
  失效，需要重新开启）；卸载清理已双向保护不会误删对方仍在用的接入。
- 旧 fork 版本（4.4.58 及以前）与上游共用 AppId 与配置目录：从旧 fork 升级到
  4.4.59 需先卸载旧版本；旧配置不会自动迁移（作为全新独立应用）。
- 本地已有旧共享目录里的自定义角色素材不自动搬入新目录；新目录内重新选择/放置即可。
