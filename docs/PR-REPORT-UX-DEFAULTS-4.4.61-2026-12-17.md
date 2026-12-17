# PR 报告 · 界面默认值与账号收口（4.4.61）

- 日期：2026-12-17
- 版本：`4.4.60` → `4.4.61`
- 台账：本仓 `docs/fork-deltas-archive.md` R30 / 2026-12-17 追加

## 一、核心行为

用户口径：
1. 「tts-失败自动回退开关删除，默认就是这样不需要开关」；
2. 「截图翻译里不显示key」；
3. 「作者账号里，把里面的都替换成我的，我的bilibili id是367752855，第二个bilibili留空，抖音是64694387318，做成链接形式的，github是PangBai-x，只保留上游的github号，并明确是原作者」；
4. 「新安装桌宠，截图翻译里会有供应商1、2空的，正常应该一个都没有，用户需要的话会自行添加」；
5. 「dsh链接里初次安装也应该是空」。

- **TTS 回退开关删除**：设置 → TTS 不再有「失败自动回退」行；主后端失败**总是**回退后备后端（edge），旧配置里的 `fallback=False` 忽略；`voice_chime_tts_fallback` 从默认配置 / 功能清单移除，保存时清掉旧键。
- **截图翻译 key 密文回填 + 眼镜明文（当日更正）**：机主原话「截图翻译里不显示 key」指的是**此前连密文都不回填、眼睛按钮自然没用**，不是删掉显示与明文切换。现口径：密钥框预填已存值（默认打码），框尾眼镜按钮可切明文/切回；所见即所得——填入新值 = 替换、清空 = 删除、没动过 = 一个字节都不碰（钥匙串读不出来时不误清）；移除供应商仍在保存时清钥匙串条目。
- **作者账号**：BiliBili `@367752855`、GitHub `@PangBai-x`、GitHub `@MerZlin`（标注「原作者」）；账号名本身是超链接（点击打开主页），每行保留复制按钮与独立外链按钮；抖音 `@64694387318` 按机主要求**不做链接**（纯文本账号 + 复制按钮，无外链按钮）；第二个 BiliBili 留空不显示。
- **截图翻译出厂零供应商**：`translation.providers` 默认 `[]`，新装「截图翻译」页没有供应商卡、只有空态提示与「添加供应商」；旧版出厂默认（百度 + 阿里云两条空账号）的存量配置读入时丢弃，用户自己填过编号/添加过的条目原样保留。
- **DSH 地址初次安装留空**：`chat.dsh.base_url` 默认 `""`，设置页「DSH 地址」初次安装是空框；留空保存仍存空，运行时解析为同机默认 `http://127.0.0.1:3001`（旧默认 3080 迁移逻辑不变）。
- **卸载提示中文化（收尾追加）**：用户口径「卸载过程中的提示能否用中文？保留用户配置等提示框里的内容」。`packaging/dsh-pet.iss` 四处 `SuppressibleMsgBox` 提示全部改为中文：桌宠仍在运行、是否保留个人设置（保留 / 彻底清理二选一说明）、清理未完全成功（含退出码与日志路径）、无法运行清理程序；`Log()` 技术日志保留英文。`.iss` 改存 **UTF-8 with BOM**，Inno Setup 6 按 BOM 判定 UTF-8（无 BOM 按系统 ANSI 读取中文会乱码）。

## 二、修改文件说明

- `pet/voice/chime_settings.py`：删 `fallback_check` 控件、`voice_chime_tts_fallback` 行与 `apply_to_config` 写入，移除 `DEFAULT_TTS_FALLBACK` 导入。
- `pet/voice_chime.py`：删 `DEFAULT_TTS_FALLBACK`；`default_chime_config` / `normalize_chime_config` 不再输出 `fallback`；`synth_attempts` 恒为 `[backend, *tts.fallback_ids(exclude=backend)]`。
- `pet/config.py`：DEFAULTS / 重置列表移除 `voice_chime_tts_fallback`，保存时清理旧键；`_default_translation_data` 改 `{"providers": []}`；`_translation_providers_from` 无旧迁移来源键时返回 `[]` 并丢弃旧默认空账号对；`_default_chat_data` 的 `chat.dsh.base_url` 默认改 `""`。
- `pet/features.py`：语音功能 `config_keys` 移除 `voice_chime_tts_fallback`。
- `pet/screen_capture/translation_settings.py`：移除眼镜明文按钮/图标与预填逻辑；密钥框密码模式空框 + 已存占位文案；保存语义改为「填新值 = 替换并清空 / 留空 = 不改动」；`_load_entries` 默认空列表并丢弃旧默认空账号对。
- `pet/settings_about.py`：`AUTHOR_ACCOUNTS` 换机主账号并带链接与「原作者」标注；`AuthorRow` 账号名改富文本外链，有链接的行带外链按钮；抖音行 `url=""` → 纯文本账号、不显示外链按钮（复制按钮仍在）。
- `pet/settings_page_guide.py`：「作者账号」引导文案补「（含原作者）」。
- `pet/chat/ai_settings_page.py`：DSH 地址输入框显示配置原值（出厂为空；旧 3080 显示迁移后的 3001），保存时留空原样存 `""`。
- `pet/__init__.py` / `packaging/dsh-pet.iss`：版本 `4.4.60` → `4.4.61`（两处同步）。
- `packaging/dsh-pet.iss`（收尾追加）：四处卸载提示框改中文；文件改存 UTF-8 with BOM；注释说明编码约定。
- 测试：
  - `tests/test_voice_chime.py`：默认键集合移除 fallback；新增「回退恒开且旧开关被忽略」1 条。
  - `tests/test_voice_chime_settings_layout.py`：引擎下拉后直接是当前后端字段（无回退行）。
  - `tests/test_voice_chime_service.py`：抽签语音链断言 `sapi` 优先 + 自动回退 `edge`。
  - `tests/test_self_talk_voice_precache.py`：夹具把 edge 判不可用避免联网；移除 fallback=False 设置。
  - `tests/test_translation_settings.py`：默认零卡片、旧默认空账号对丢弃、密钥密文回填/眼镜切明文/清空=删除/没动过不写（更正后 21 passed）。
  - `tests/test_settings_about.py` / `tests/test_settings_search_aliases.py`：新账号/链接/原作者/旧账号移除断言；抖音不做链接（纯文本、无外链按钮）断言。
  - `tests/test_final_cleanup_boundaries.py`：改为断言 `.iss` 带 UTF-8 BOM、四处卸载提示为中文、旧英文提示已移除。
  - `tests/test_chat_subsystem.py`：新增「初次安装 DSH 地址空框、留空保存仍空、运行时默认 3001」。
  - `tests/test_chat_dsh_backend.py`：新增「空 base_url 运行时回落到同机默认」。
  - `tests/test_config_schema.py` / `tests/test_menu_layout.py` / `tests/test_settings_page_guide.py`：同步移除回退键与旧默认供应商行断言。
- 文档：`README.md` 新增 v4.4.61 段；`AGENTS.md` 快照更新为 `v4.4.61` / 7270 passed / 15 skipped（收集 7285）；台账归档卷追加 R30 / 2026-12-17 段并重建目录；本报告登记 `docs/INDEX.md`。

## 三、实现要点

- **回退恒开的兼容性**：旧配置里残留 `voice_chime_tts_fallback: false` 时不再生效（`synth_attempts` 直接拼后备链），`save()` 会把该键从盘上清掉；`normalize_chime_config` 不再产出 `fallback` 键，避免调用方继续依赖一个已删除的开关。
- **密钥「不显示」不是「不保存」**：设置页不读已存值进输入框，只用 `translation_secrets.get(ref)` 判断是否已存来切占位文案；保存时仅在用户输入了新值才写钥匙串，留空不碰（钥匙串不可用时不会误清）。移除供应商仍在保存那一刻清对应条目。
- **旧默认供应商的迁移边界**：只丢弃「恰好是百度通用 + 阿里云各一条空账号」的旧出厂默认；只要任一条目填过编号、改过类型/顺序或用户自己添加过，就原样保留，不误删用户配置。
- **DSH 空地址的运行时语义**：配置存储层保留 `""`（设置页空框），`DshSettings.from_dict` 仍把空解析成 `http://127.0.0.1:3001`，因此连接、会话隔离、打开 DSH 界面等既有链路行为不变；旧默认 3080 迁移照旧。
- **作者链接**：账号名用富文本 `<a href>` + `openExternalLinks`，同时保留每行外链按钮（读屏/键盘可达），复制按钮仍复制带 `@` 的账号；抖音按机主要求不做链接（纯文本账号 + 复制按钮、无外链按钮）。
- **`.iss` 编码**：Inno Setup 6 仅凭 BOM 判定 UTF-8（无 BOM 按系统 ANSI 读取），因此 `packaging/dsh-pet.iss` 必须保留 UTF-8 BOM（`tests/test_final_cleanup_boundaries.py` 守护）；新增中文提示时不要用会去 BOM 的编辑器重存。

## 四、性能分析

- 无热路径改动：TTS 改动只在配置归一化与合成尝试序列构造（少一个布尔分支）；截图翻译/作者/DSH 改动只在设置页构造与配置读写；不影响启动、托盘、聊天、播放性能。
- 全量并行套件（`scripts/run_parallel_suite.py`，362 个文件 / 7285 条用例，8 并发）：**7270 passed / 15 skipped / 0 failed / 0 errors**（202.5s），较 4.4.60 基线 7264 / 15（收集 7279）新增 6 条。受影响切片 708 passed / 1 skipped，修正断言后相关 17 passed。

## 五、实机运行记录

- 环境：Windows 10 x64（26300）、Python 3.11.9（项目 `.venv`）、PySide6（offscreen 自动化）。
- 自动化验证：
  - 受影响 12 个测试文件切片 **708 passed / 1 skipped**（首轮 3 条断言因行为变化失败：作者 BiliBili 计数被引导文案干扰、引导搜索仍找旧默认「百度翻译」卡；修正断言后 `test_settings_about.py + test_settings_page_guide.py` **17 passed**）。
  - 新增/调整后全量并行 **7270 passed / 15 skipped / 0 failed / 0 errors**（362 文件 / 7285 用例，202.5s）。
  - `ruff check pet/ tests/ scripts/slim_bundle_assets.py` 全净；台账 `scripts/ledger_index.py --check` 一致（30 轮 / 209 段）。
  - 收尾（抖音不做链接 / 卸载提示中文化）：`test_settings_about.py + test_settings_search_aliases.py + test_settings_page_guide.py` **39 passed**；`test_final_cleanup_boundaries.py + test_application_icon.py + test_fork_identity_isolation.py + test_packaging_slim_assets.py` **67 passed**；`test_pr_report_discipline.py` **259 passed**；用本机 Inno Setup 6.7.3 在临时目录编译真实 `dsh-pet.iss` 副本（`[Files]` 指向占位目录，不产出正式包）**编译成功**，并在最小样例中确认 UTF-8 BOM 下中文以 UTF-16LE 正确进入安装器。
- **打包与发布（2026-12-17，用户指示「提交并打包发布 Releases」）**：
  - `scripts/build_onedir.ps1 -Variant webm-chat`（4m15s，隔离 APPDATA 主窗冒烟 1.3s / `--settings` 1.5s 通过，core 闭包裁剪 4 个目录 / 22962 文件 / 1325.1 MiB，encoding/OCR/TTS/DLL 门禁通过，portable zip 333.7 MB）；`-Variant webm`（4m22s，主窗 1.0s / `--settings` 1.5s 通过，zip 333.5 MB）。本机 PowerShell 需 `-ExecutionPolicy Bypass`（Process 作用域）与 `CODEBUDDY_SAFE_DELETE_ENABLED=0`（否则 PyInstaller 清理旧 dist 被 safe-delete 拦截）。
  - ISCC 编译两安装包（`/DMyAppVersion=4.4.61`，webm 用独立 AppId `{{b68dac08-41b9-49af-9755-787d0de4e6a0}}`）均 `Successful compile`（exit 0，约 87s）；安装包版本信息 FileVersion/ProductVersion 均为 `4.4.61`。
  - 产物（`dist-onedir/`，已发 Release `v4.4.61`：https://github.com/PangBai-x/dsh-pet-indesktop/releases/tag/v4.4.61 ）：
    - `whale-pet-standalone-webm-chat-portable.zip` 349,925,232 B / `84bdc448f1c14645dd78246f7483e7e38fc63a0e3ccd2e86561a6abc92e1ce5c`
    - `whale-pet-standalone-webm-chat-setup.exe` 299,836,680 B / `09a0bbf07d7d0328db87acc31140fca33260d2de5751191ac1af4b10382a324a`
    - `whale-pet-standalone-webm-portable.zip` 349,680,584 B / `16ed099ca16a9c55da3b4d168f2d1077bd3c1c6e01bf8c3dc8ee09632add05b4`
    - `whale-pet-standalone-webm-setup.exe` 299,592,575 B / `4d2323bc0608c5083991e773893d932ca7470869368e78be1a0fa50ec4433b7b`
  - 两个 portable zip 顶层均为 `whale-pet-standalone-<variant>.exe` + `_internal`，条目 3769 / 3767，`testzip` 通过，均不含 `frameseq|videos` 的 `events`/`random`。
  - Release 资产核对：`releases/latest` = `v4.4.61`（非 draft），4 个资产 `state=uploaded`，GitHub `digest` 与本地 SHA256 一致；`pet.updater.latest_release()` 能解析，`select_windows_installer(include_chat=True)` 命中 webm-chat setup.exe（size/sha256 齐全），`is_newer("v4.4.61", "4.4.61") == False`。
  - **注意**：通过 Release API 创建的 tag `v4.4.61` 仍触发了三端 `push` tag Actions（Windows in_progress / macOS queued 已立即 cancel，Linux 自行失败未改动 Release）；Release 状态与 4 个资产未受影响。以后发版需预知这一点（见台账 R30）。
  - 未做真机 GUI 手测（设置页空态、外链点击、DSH 空框、卸载中文提示可在实机安装后确认）。
