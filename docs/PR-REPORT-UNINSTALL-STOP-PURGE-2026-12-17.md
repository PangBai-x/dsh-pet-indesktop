# PR 报告 · 卸载先停运行中的桌宠 + 可选保留 / 彻底清理配置（4.4.60）

- 日期：2026-12-17
- 版本：`4.4.59` → `4.4.60`
- 台账：本仓 `docs/fork-deltas-archive.md` R23 / 2026-12-17 追加

## 一、核心行为

用户口径：
1. 「上游卸载时，如果桌宠当时是打开状态，会导致安装目录卸载不干净。咱们这个项目应该避免这个事情」；
2. 「卸载时检测是否在运行，如果在运行先停止再卸载，卸载时可选是否保留用户配置。不保留的话要清理干净，包括 app 缓存、开机自启、凭据、agent 联动的插件或文件等」。

- **卸载前先停进程**（`packaging/dsh-pet.iss`）：新增 `InitializeUninstall() → StopRunningApp()`。
  `IsProcessRunning` 用 `tasklist /FI "IMAGENAME eq <exe>" /FO CSV /NH | findstr /I /C:"<exe>"`
  判断当前变体的 exe 是否在运行（只按当前变体 exe 名，不碰同机其他变体与上游）；
  在运行就 `taskkill /F /T /IM "<exe>"` 结束多开实例 / 设置页独立进程 / 子进程树，
  每 250ms 轮询最多 20 次等它退出；仍杀不掉（例如桌宠提权运行而卸载器未提权）
  再 `taskkill /F /IM` + 等 500ms，还在就弹「请先从托盘退出再卸载」并**中止卸载**
  （`InitializeUninstall` 返回 False），不在占用状态删出半残安装目录。
- **保留 / 彻底清理二选一**（`CurUninstallStepChanged(usUninstall)`，删 exe 之前执行）：
  - 命令行 `/PURGE=1` → 直接彻底清理；`/PURGE=0` → 直接保留配置；
  - 交互式卸载弹一次询问（`SuppressibleMsgBox` 是/否，默认「是」= 保留，避免误删）；
  - 静默卸载未传 `/PURGE` → 按默认走「保留」，安全优先不误删数据。
- **保留配置**（`--uninstall-cleanup`，行为同旧版）：删开机自启项、移除本产品注入的
  Claude hooks、在无其他实例使用联动时卸载 DSH 桥接插件；数据目录（配置/会话/角色/
  日志）与系统钥匙串凭据保留，重装沿用；结果追加到数据目录 `uninstall-cleanup.log`。
- **彻底清理**（`--uninstall-cleanup --purge`）：在保留模式步骤之后追加：
  1. 系统钥匙串里本产品服务名 `whale-pet-standalone` 下的凭据（固定 `dsh/token`、
     `translate.baidu.secret`、`translate.aliyun.secret` + 配置里动态翻译实例
     `translate.<id>.secret` + TTS 注册表 `tts.secret_fields(provider)[*].secret_ref`，
     去重）；「条目不存在」视为成功，其余错误上报失败；
  2. 产品临时缓存：`%TEMP%` 下 `dsh-pet-thumbs` / `dsh-pet` / `dsh-pet-updates`；
  3. 无其他实例开启任一联动时，删除全局 `%APPDATA%\dsh-pet-bridge` 事件目录
     （有实例仍开联动则 `bridge_events = skipped`，保留）；
  4. 最后删除当前变体数据目录 `%APPDATA%\whale-pet-standalone-<variant>`。
  只删名字属于本产品（`whale-pet-standalone*` / 旧共享名 `dsh-pet-standalone*`）且
  非符号链接 / junction / 重解析点的目录；上游 `dsh-pet-standalone-*` 变体与同机其他
  fork 变体目录、无关临时目录一律不动。结果写 `%TEMP%\whale-pet-uninstall-cleanup.log`
  （数据目录已删，不再写回、不复活）。
- **留痕与退出码**：任一明确步骤失败或清理异常 → 退出码 1；ISS 把退出码写进卸载日志，
  交互式卸载再弹提示；结果文件逐步骤列出 `ok / skipped / failed` 与结论。

## 二、修改文件说明

- `packaging/dsh-pet.iss`：`MyAppVersion` 默认 `4.4.60`；`[Code]` 新增
  `IsProcessRunning`、`StopRunningApp`、`InitializeUninstall`；`CurUninstallStepChanged`
  读取 `{param:purge|}`（`/PURGE=1|0`）或 `SuppressibleMsgBox` 询问，按结果拼
  `--uninstall-cleanup --purge` / `--uninstall-cleanup`；日志与提示文案改 Whale Pet
  并说明两种结果日志位置。字符串字面量保持 ASCII（.iss 为 UTF-8 无 BOM）。
- `pet/uninstall_cleanup.py`：新增 `PURGE_FLAG` / `PURGE_RESULT_LOG_NAME` /
  `CREDENTIAL_SERVICE` / `STATIC_CREDENTIAL_REFS` / `TEMP_CACHE_DIR_NAMES` /
  `BRIDGE_DIR_NAME` 与归属白名单；新增 `_is_link_like`、`_on_rmtree_error`、
  `_rmtree_once`、`_remove_tree`（只读位 + 3 次重试，链接拒绝删除）、`_usable_keyring`、
  `credential_refs`、`purge_credentials`、`_purge_temp_cache`、`_purge_bridge_dir`、
  `_purge_config_dir`；`run_uninstall_cleanup(config=None, *, purge=False)` 追加
  purge 步骤；`_format_results` 标题带模式；`_write_result_record` 落盘；`main` 解析
  `--purge` 并选日志路径，退出码 = 有失败/异常 1、否则 0。
- `pet/__init__.py`：`__version__` `4.4.59` → `4.4.60`。
- `scripts/slim_bundle_assets.py`（新增）：从**打包产物**剔除按需素材
  `frameseq/{events,random}` 与 `videos/{events,random}`（只动 `--app-dir` 下的
  `_internal/assets`，不碰源码素材树；符号链接/junction 跳过不跟随；删完自检残留，
  仍在退出码 1；幂等；`--dry-run` 只报告）。
- `scripts/build_onedir.ps1`：新增 `-KeepExtraAssets` 开关（仅非发布调试用）；
  PyInstaller 之后、瘦身/冒烟/压 zip 之前默认调用
  `python scripts\slim_bundle_assets.py --app-dir $appDir`，非零即 `throw` 中止构建。
- `docs/ONEDIR_PACKAGING.md`：新增「精简内置素材：core 闭包（4.4.60 起构建脚本自动
  执行）」小节（发布形态、实测体积、`-KeepExtraAssets`）；ISCC 路径改为本机实际
  安装位置并补「版本号同步」说明；另新增「卸载行为（4.4.60 起）」块、更新安装包
  特性与「冻结入口的参数分流」条目、顺手修正重复的 `AppendDefaultDirName=no` 句子。
- `README.md`：v4.4.59 段后新增 v4.4.60 段（保持 CRLF）。
- 测试：
  - `tests/test_uninstall_cleanup.py`：新增 11 条 purge 用例——彻底清数据目录 /
    凭据 / 缓存 / 桥接目录且不碰上游、兄弟变体与无关缓存；保留模式不动数据 / 凭据 /
    缓存 / 桥接；其他实例用联动时 `bridge_events = skipped`；拒绝非本产品名目录；
    拒绝链接目录；`credential_refs` 覆盖固定项 + 配置动态项 + TTS 注册表且去重；
    凭据常量与 `tts_secrets` / `SecretStore` / `translation_secrets` 服务名及 ref 一致；
    凭据不存在视为成功、其他错误上报失败；无可用 keyring 视为成功；`main --purge`
    写临时日志且数据目录不复活；`sys.argv` 读 `--purge`、默认保留。
  - `tests/test_final_cleanup_boundaries.py`：三处 `run_uninstall_cleanup` 替身签名
    加 `**kwargs`；新增 `test_iss_uninstall_stops_running_app_and_offers_purge`
    （断言 `InitializeUninstall` / `StopRunningApp` / `IsProcessRunning` / `tasklist /FI` /
    `/FO CSV /NH` / `taskkill /F /T /IM`、`{param:purge|}`、询问文案、两种清理参数、
    `MyAppVersion` 与 `__version__` 同步）。
  - `tests/test_packaging_slim_assets.py`（新增 10 条）：裁剪行为（只删产物里的
    `frameseq|videos` 下 `events`/`random`、保留 core 闭包与无关目录、幂等、dry-run
    不删、链接目录跳过且目标不动、无 assets 根为空操作、CLI 退出码与报告）；构建
    脚本接线（`-KeepExtraAssets` 唯一跳过开关、调用位于 PyInstaller 之后与
    `Compress-Archive` 之前、失败 throw、不搬源码素材）；文档与 CI 口径一致。
- 工作区文档：`AGENTS.md`、`docs/DEVELOPMENT.md` 版本与基线同步 `v4.4.60`；
  `AGENTS.md`「改动纪律」与 vendor `AGENTS.md` 文档指针补打包规范（按
  `ONEDIR_PACKAGING.md` 走、不要手工搬素材）；台账归档卷追加 R23 / 2026-12-17 段
  并重建目录；本报告在 `docs/INDEX.md` 登记。

## 三、实现要点

- **`tasklist /NH` 表格会截断过长的 exe 名**：默认表格输出 image name 列宽 25 字符，
  `whale-pet-standalone-webm-chat.exe`（33 字符）在表格里被截成
  `whale-pet-standalone-webm…`，`findstr` 找不到 → 卸载器误判「没在运行」，进程继续
  占着文件，安装目录删不干净（实机 e2e 第一轮就是这么红的）。改 `/FO CSV /NH`
  输出带完整引号名再 `findstr /I /C:"<exe>"` 匹配，命中返回 0 才是在运行；不依赖
  系统语言、不落临时文件。
- **Inno `Exec` 在 `usUninstall` 里删 exe 之前跑清理**：清理实现就在被删的 exe 里
  （`--uninstall-cleanup` 分流在 `import pet.app` 之前），必须在 `usUninstall` 执行，
  晚了 exe 已不在。`WorkDir` 取 `{%TEMP}`（空则退回 `{app}`），避免 onefile 形态在
  安装目录解包再造垃圾。
- **purge 的删除安全**：只认名字在本产品白名单里的数据目录；`os.lstat` 判符号链接 /
  重解析点（junction）一律不跟随、不删；删除失败带只读位修正与短暂重试（刚被结束
  的进程/杀软可能还捏着句柄）；不删上游 `dsh-pet-standalone-*`、不删其他 fork 变体、
  不删 `%TEMP%` 下别的应用缓存。
- **钥匙串删除的「不存在」语义**：Windows `WinVaultKeyring.delete_password` 对不存在
  的条目抛 `PasswordDeleteError`（消息含 not found / 1168）；按异常类名或消息判为
  成功，其余异常记 warning 并让该步骤 failed。无 keyring 或只有 fail/null 占位后端
  时视为「没有持久化凭据」直接成功。
- **日志路径**：保留模式写数据目录 `uninstall-cleanup.log`（沿用旧行为）；彻底清理
  数据目录会被整棵删掉，改写 `%TEMP%\whale-pet-uninstall-cleanup.log`（固定名、追加
  写，带时间戳/pid/exit 与每步骤结果）。
- **发布包只带 core 闭包素材，且固化在构建脚本里**：CI 在算缓存 key 前对源码树删
  `frameseq/{events,random}` 与 `videos/{events,random}`，本地 `build_onedir.ps1`
  此前没有这一步（整树拷贝 `assets/characters`，首轮实测 onedir 2.0 GB / zip 1.7 GB，
  当时只能人工移走素材、打完再恢复）。4.4.60 起脚本在 PyInstaller 之后调用
  `slim_bundle_assets.py` 只删产物（源码树不动），删完自检残留、仍在即中止构建，
  后续本机或其他 agent 直接照文档命令出包即可得到精简包。
- **e2e 隔离注意（非产品问题）**：Python `tempfile.gettempdir()` 优先读 `TMPDIR`，
  只覆盖 `TEMP`/`TMP` 时清理程序仍落在真实 `%TEMP%`；卸载清理还会读
  `DSH_HOME`（默认 `~/.dsh`）找 DSH profile——自动化测试要同时隔离 `TMPDIR` 与
  `DSH_HOME`，否则会去动真实 profile 的 pnpm 桥接。

## 四、性能分析

- 运行时无热路径改动：新增逻辑只在卸载清理入口（`--uninstall-cleanup`）与卸载器
  代码里，不进入正常启动 / 托盘 / 聊天 / 播放路径；`run_uninstall_cleanup` 默认参数
  保持向后兼容（`purge=False`）。
- 卸载耗时：保留模式几乎不变；彻底清理多出钥匙串 5~6 次查询/删除、3 个临时目录与
  数据目录删除（角色素材可能几十~几百 MB），实机 e2e 全程卸载 4.6s（含停进程、
  清理、删 574 MB 安装目录）。
- 全量并行套件（`scripts/run_parallel_suite.py`，362 个文件 / 7279 条用例，8 并发）：
  **7264 passed / 15 skipped / 0 failed / 0 errors**（178.8s）。较 4.4.59 基线
  7240 / 15（收集 7255）新增 24 条（含卸载清理 12 条与打包素材裁剪 10 条），全部通过。

## 五、实机运行记录

- 环境：Windows 10 x64（26300）、Python 3.11.9（项目 `.venv`）、PySide6、Inno Setup 6.7.3。
- 构建（2026-12-17，本机 Windows，未发 Release）：
  - `scripts/build_onedir.ps1 -Variant webm-chat`（隔离 APPDATA 主窗冒烟 1.0s /
    `--settings` 1.5s 通过，编码/OCR/TTS/DLL 门禁通过，去 events/random 素材）；
    `-Variant webm` 重建 exit 0（主窗 1.0s / `--settings` 1.5s 通过），打包后
    events/random 素材已原样恢复。**（随后已固化：4.4.60 起脚本自动调
    `slim_bundle_assets.py` 只删产物里的 events/random，源码素材树不用再手工
    移走/恢复——见「二、修改文件说明」与 `docs/ONEDIR_PACKAGING.md`。）**
  - ISCC 编译两安装包（`/DMyAppVersion=4.4.60`；webm 用独立 AppId
    `{{b68dac08-41b9-49af-9755-787d0de4e6a0}}`）均 `Successful compile`（exit 0，
    约 85s / 86s）。
  - 产物（`dist-onedir/`，未发 Release）：
    - `whale-pet-standalone-webm-chat-portable.zip` 349,926,345 B /
      `ef23f46b6c25d489fc307955acba1c87580273eb1f3157db4ec23f531b0dcba5`
    - `whale-pet-standalone-webm-chat-setup.exe` 299,836,600 B /
      `836ab7ed9acf78f14c72d8c27e5c6c70172d42926b2704d2a1218719613c1f8e`
    - `whale-pet-standalone-webm-portable.zip` 349,680,564 B /
      `36b3c478428c0a8e6143da4f9b1647f6ab9a3a099e4cbe2f2bd015468f8b2783`
    - `whale-pet-standalone-webm-setup.exe` 299,587,706 B /
      `68ba65fb461e93ceeb3f09e2b8703217b531deaae3d688e5a167285bcbee285a`
  - 两个 portable zip 顶层均为 `whale-pet-standalone-<variant>.exe` + `_internal`，
    条目 3769 / 3767，均不含 `frameseq|videos` 的 `events`/`random`。
- 实机端到端（真安装包 + 真实 Windows 凭据管理器 + 隔离 APPDATA/LOCALAPPDATA/
  TEMP/TMPDIR/DSH_HOME）：
  - **CASE 1（运行中卸载 + `/PURGE=1`）**：安装后桌宠由安装器 postinstall 自动启动，
    数据目录 `overlay-instance.lock` 已建立、真实钥匙串预置 `whale-pet-standalone/dsh/token`；
    `unins000.exe /VERYSILENT /SUPPRESSMSGBOXES /NORESTART /PURGE=1` 返回 0，耗时 4.6s；
    卸载日志依次记录 `running instance detected, stopping` → `running instance stopped` →
    `personal data will NOT be kept (purge mode)` → `cleanup finished (exit 0)`；
    结束后进程已停、安装目录残留条目 **0**；数据目录与 `dsh-pet-bridge` 已删；
    `%TEMP%` 下 3 个产品缓存目录已删、无关 `other-app-cache` 保留、留下
    `whale-pet-uninstall-cleanup.log`（`autostart/claude_hooks/dsh_bridge/credentials/
    temp_cache/bridge_events/config_dir` 全 `ok`，结论「全部完成」）；钥匙串
    `dsh/token` 读回为 `None`。
  - **CASE 2（静默卸载默认保留，不带 `/PURGE`）**：运行中卸载返回 0、进程停止、
    安装目录删净；数据目录里的 `keep-marker.txt` 仍在、`dsh-pet-bridge` 仍在、
    `%TEMP%\dsh-pet-updates` 仍在、钥匙串凭据原样可读；数据目录
    `uninstall-cleanup.log` 含「保留配置」。
  - 首轮 e2e 抓到并修掉的真 bug：`tasklist /NH` 表格截断 exe 名导致卸载器没发现
    运行中进程（卸载后进程仍在）；改 `/FO CSV /NH` 重编安装包后复跑全过。
- 测试：
  - 卸载清理 / 最终清理边界 / fork 身份切片 **71 passed**；
  - 受影响切片（+ci_workflows / tts_secrets / updater / update_feature /
    application_icon / first_run_generate）**193 passed**；
  - 打包素材裁剪 + 打包凭据 + 清理边界 + CI + 报告纪律切片（`test_packaging_slim_assets.py` /
    `test_packaging_keyring_notices.py` / `test_final_cleanup_boundaries.py` /
    `test_ci_workflows.py` / `test_pr_report_discipline.py`）**367 passed**；`build_onedir.ps1` 脚本语法解析通过；
    两个真实产物干跑 `slim_bundle_assets.py --dry-run` 均 0 删除（已精简、幂等）；
  - 全量并行：**7264 passed / 15 skipped / 0 failed / 0 errors**（362 文件 / 7279 用例，
    178.8s）。
- 未自动化验证（留待用户真机手测）：交互式卸载向导里的「是否保留个人设置」弹框
  （代码路径已由测试断言文案与分支，`/PURGE=0` 与默认分支共用同一保留路径）；
  桌宠以管理员权限运行、卸载器未提权的「杀不掉 → 中止卸载」提示；真实 DSH
  profile 里桥接插件在 pnpm 可用时的 `pnpm remove` 卸载（e2e 用隔离 `DSH_HOME`，
  不触碰本机真实 profile）。

## 六、已知限制

- 静默卸载（`/VERYSILENT` 且未传 `/PURGE`）按默认**保留**个人配置，安全优先；
  要彻底清理需显式传 `/PURGE=1`（或交互式回答「否」）。
- 彻底清理删除的钥匙串条目只覆盖本产品服务名 `whale-pet-standalone` 下已知 ref
  （固定项 + 配置里出现的翻译实例 + TTS 注册表 secret_ref）；用户自行改过服务名或
  手写到别处的凭据不会被清。
- 全局 Agent 联动（Claude hooks / DSH 桥接插件 / `dsh-pet-bridge` 事件目录）是跨
  安装共享的：同机还有别的实例开着任一联动时保留（`skipped`），只删本变体自己的
  数据目录与产品缓存。
- `%TEMP%` 下 `dsh-pet*` 缓存按产品自有目录名清理，不递归扫描其他缓存；若某文件被
  其他进程独占无法删除，该步骤记 `failed`（退出码 1），日志里可查。
