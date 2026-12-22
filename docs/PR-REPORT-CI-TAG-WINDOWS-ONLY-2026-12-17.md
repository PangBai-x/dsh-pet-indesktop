# PR 报告 · 三端发布分工：Windows 本地 + Linux/macOS 交给 GitHub（4.4.61，当日两次更正）

- 日期：2026-12-17
- 版本：`4.4.61`（不变——CI 触发条件、跨平台测试门槛与文档调整，外加撤销 4.4.61 对截图翻译 key 的误解；四个 Windows 资产始终未动，收尾后 Release 已补齐 Linux/macOS 共 8 资产）
- **最终口径（覆盖下文旧结论）**：v4.4.61 发布时先把两端 tag 触发停掉止血；机主确认分工后，已恢复 `build-linux.yml` / `build-macos.yml` 的 `push: tags: v*`，并停掉 `build-windows.yml` 的 tag 触发。以后 **Windows 本地打包 + API 建 Release，GitHub 只在 tag 推送时构建 Linux/macOS 两个平台并把 zip 挂到同一个 Release**。两端的原始失败已修，详见「最终分工」节。
- 起因：用户「提交并打包发布 Releases」后追问「下面 linux 和 macos 要怎么办」。Release API 建 `v4.4.61` tag 仍触发三端 `push` tag Actions：Windows `50053046417` 与 macOS `50053046287` 已取消，Linux `50053046358` 失败。核查 Linux 日志：`Pytest (main suite)` 收集期 **123 errors**，全部是 `AttributeError: module 'ctypes' has no attribute 'WINFUNCTYPE'`（`pet/` 有 66 个文件直接依赖 Win32 API），后续构建步骤全部 skipped，`Publish Release` 未执行；Release 仍只有 4 个 Windows 资产，正文未被覆盖。
- 结论：这次的失败/取消是历史记录，无需补包；根治办法是把 Linux/macOS 的 `push: tags: v*` 去掉，保留手动入口。**不是平台能力缺失**：失败根因是 fork 自身的一处回归（见下），上游同一 tag 机制三端全绿。

## 附：上游怎么发 Linux/macOS，为什么咱们这次没跟上

- 上游 `MerZlin/dsh-pet-indesktop` 与 fork 起点（`34d810b`）用的是同一套三工作流：推 `v*` tag → `build-windows.yml`（windows-latest）/ `build-linux.yml`（ubuntu-latest）/ `build-macos.yml`（macos-latest）各在原生 runner 上用 PyInstaller 构建两个变体 → 上传 artifact → `softprops/action-gh-release` 把 zip 挂到该 tag 的（草稿）Release，维护者核对后发布。上游 v4.4.0 的三条 run 全部 success，Release 有 8 个资产：每端 `webm-chat` / `webm` 两个 zip，Windows 另多两个安装包。PyInstaller 不能交叉编译，所以必须三台原生 runner，这不是我们缺了什么工具。
- 上游代码之所以能在 Linux/macOS 跑，是因为 Win32 调用都留在函数里、进入前先判 `sys.platform`：`pet/context_menus/menu_styles/common.py` 上游只有字体栈的三分支平台分派，`pet/screen_capture/hdr_capture.py` / `pet/sound_winmm.py` / `pet/gpu_monitor.py` / `pet/music/foobar.py` 的 `WINFUNCTYPE` 都在函数内部且只在 Windows 分支调用；全树没有模块级 `ctypes.WinDLL` / `winreg` 导入。
- 本 fork 在 `fd57afc`（whale.11–18 / D51–D58）给右键菜单加「点外面关闭」时，在 `pet/context_menus/menu_styles/common.py:218` 写了模块级 `_HOOKPROC = ctypes.WINFUNCTYPE(...)`。Linux 的 `ctypes` 没有该属性，任何测试只要 import 到右键菜单就在收集期炸；这次 123 errors 的调用链全部收敛到这一行（另有一条 `cannot import name 'context_menus'` 是它的连锁反应）。`pet/` 里 66 个文件在文本上提到 Win32，但 31 个文件有 `sys.platform` 守卫、Win32 调用多为懒加载，并不需要重写 66 个文件。
- 因此恢复路线很短：把 `_HOOKPROC` 收进 Windows 分支或 `_user32()` 里 → 在 Linux/macOS 手动 dispatch（`source_ref` 指向同一提交）跑通主套件与两变体构建 → 再恢复两端 `push: tags: v*`。

## 最终分工（当日追加，机主拍板）

用户口径：「交给 GitHub 里的功能来打包发布对吧，那 Windows 的咱们自己做，只让 GitHub 做 linux 和 macos 可以吗」。据此落地：

1. **修真实回归**：`pet/context_menus/menu_styles/common.py` 的 `_HOOKPROC` 收进 `sys.platform == "win32"` 分支（新增 AST 守卫测试）；修复后 Linux 首次验证收集期不再 123 errors，但主套件暴露 17 条 Windows 专属断言（macOS 18 条）在原生 runner 上失败。
2. **平台门槛收口**：`test_elevation.py` 整模块仅 Windows；`test_feature_modules_gating.py` 的 `proactive_screen` 菜单能力按 `sys.platform` 分支；`test_harness_launcher.py` 用平台无关的映像名；`test_settings_page_guide.py` 组数门槛按平台 + 高级直播捕获组仅 Windows；`test_settings_scope_notes.py` 的 `stream_capture` 行仅 Windows；`test_settings_search_aliases.py` 的三条语音快捷键行/主动识屏行按平台分流；`test_window_privacy.py` 的捕获排除仅 Windows；`test_runtime_dependencies.py` 接受 macOS 把 PySide6 拆成 Essentials/Addons/Pdf/WebEngine 多发行包。
3. **发布分工**：`build-windows.yml` 删 `push: tags: v*`（本地打包 + API 发版）；`build-linux.yml` / `build-macos.yml` 恢复 `push: tags: v*`，`Publish Release` 从 `draft: true` 改为 `draft: false`——action-gh-release v2 复用已有 Release 时沿用其 draft 状态（`draft` 输入不生效），该输入只在新建分支起作用：输入 false 才会 finalize 成已发布、true 会停在草稿；正文不传 + `generate_release_notes: false` 保留原文，`overwrite_files` 默认 true 只覆盖同名平台资产。
4. **截图翻译 key 更正**（同批）：撤销 4.4.61 对机主原话的误解，恢复「密钥框预填已存值（打码）+ 眼镜按钮切明文」，保存语义恢复所见即所得（改过非空=替换、清空=删除、没动过不写）。TTS 的「失败自动回退」只删了开关，`synth_attempts` 恒 `[backend, *fallback_ids]`，功能未删。

## 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `.github/workflows/build-windows.yml` | +5 / −4 | 删掉 `push: tags: v*`，Windows 不走 CI 发版；保留手动入口与发布步骤作纵深防御 |
| `.github/workflows/build-linux.yml` / `build-macos.yml` | 各 +8 / −10 | 恢复 `push: tags: v*`；`Publish Release` 改 `draft: false`（新建分支也会 finalize 发布）+ 不传 body + notes 关；注释写明与本地 API 发版的配合 |
| `pet/context_menus/menu_styles/common.py` | +7 / −3 | `_HOOKPROC` 只在 `sys.platform == "win32"` 构造，修掉 Linux 收集期 123 errors |
| `pet/screen_capture/translation_settings.py` | +40 / −18 | 撤销 key 误解：恢复密文回填 + 眼镜按钮切明文、所见即所得保存语义 |
| `.github/workflows/build-linux.yml` / `build-macos.yml` 主套件步骤 | 各 +3 / −1 | 偶发 PySide6/Qt SIGSEGV（exit 139，实测崩在 `test_memory_trim` 非 Windows 线程路径）原样重试一次，两次都崩仍红 |
| `tests/test_ci_workflows.py` | +46 / −3 | 守卫改为「仅 Linux/macOS 有 tag 推送」+ `draft: false`/无 body + 主套件仅一次重试断言；YAML 事件表按平台分流 |
| `tests/test_menu_outside_dismiss.py` | +30 | AST 守卫 `_HOOKPROC` 不得模块级无条件构造 |
| `tests/test_translation_settings.py` | +35 / −18 | 改为密文回填/眼镜切明文/清空=删除/没动过不写（21 passed） |
| `tests/test_elevation.py` 等 7 份平台门槛测试 + `test_runtime_dependencies.py` | 各 +1~8 | Windows 专属断言按平台跳过/分流；PySide6 多发行包族按 umbrella 声明认定 |
| `scripts/verify_bundle_tts.py` | +18 / −2 | 兜底模块清单按 edge-tts 版本换名：7.3.x 要 `edge_tts.util`，7.4.x 要 `edge_tts.text`（wheel 实测 7.4.2 已无 util.py）；产物门禁不再拿旧名判新包缺模块 |
| `tests/test_verify_bundle_tts.py` | +9 | 钉住 7.3/7.4 两个版本清单的换名关系 |
| `docs/ONEDIR_PACKAGING.md` / `docs/INDEX.md` / `docs/fork-deltas-archive.md` / `README.md` | 多处 | 同步最终发布分工、key 口径更正、验证结果与 Release 8 资产补挂 |
| GitHub Release `v4.4.61`（远端，非仓库文件） | 正文 +4 资产 | 正文 key 口径修正、下载表补 Linux/macOS 四行、SHA-256 表补四项；Linux/macOS zip 由手动 dispatch 的 artifact 下载后经 API 挂到同一 Release |
| `docs/PR-REPORT-CI-TAG-WINDOWS-ONLY-2026-12-17.md` | 大改 | 本报告（标题与正文改为最终分工） |

**未改动**：三条构建脚本本体、Release 正文与已上传的四个 Windows 资产、TTS 回退功能（只删开关，链恒开）。手动 dispatch 仍不会创建/改写 Release。

## 性能分析

- **产品运行期**：截图翻译 key 的显示链路恢复了已存值读取与一个 QAction 图标切换；没有新增线程/网络/常驻定时器。`_HOOKPROC` 从模块级挪进 Windows 分支，Windows 行为不变，非 Windows 少一次 ctypes 类型构造。
- **CI 用量**：每推一次 `v*` tag 只跑 Linux + macOS 两条原生构建（Windows 本地打包），比三端齐跑省掉 Windows leg；macOS 仍按 10× 分钟计费，这是远端产物的必要成本。手动 dispatch 只在验证时开 `upload_artifacts`，默认不堆产物。
- **本地测试耗时**：CI 结构守卫 70 passed in 1.85s（改前 65 passed）；受影响 11 份测试切片 472 passed in 36.02s；最终全量并行 362 文件 / 7295 用例 **7280 passed / 15 skipped / 0 failed / 0 errors**（177.4s）。

## 实机运行记录

环境：本机 Windows 10（10.0.26300）x64 / Python 3.11.9 / `.venv`；远端 GitHub Actions `ubuntu-latest` 与 `macos-latest`（手动 dispatch，`source_ref=93dc6b3cbea48b5a2b13c4575177a2fba127a2d1`，`upload_artifacts=false`，验证用不上传产物）。

```
cd vendor/dsh-pet-indesktop

# 1. 本地守卫与全量
<venv>/Scripts/python -m pytest tests/test_ci_workflows.py -q       70 passed in 1.85s
<venv>/Scripts/python -m pytest tests/test_translation_settings.py -q 21 passed
<venv>/Scripts/python -m ruff check pet/ tests/ scripts/           All checks passed!
<venv>/Scripts/python scripts/run_parallel_suite.py
  362 文件 / 7295 用例；7280 passed, 0 failed, 15 skipped, 0 errors（177.4s）

# 2. 工作流事件表（YAML 实读，最终分工）
  build-windows.yml ['workflow_dispatch']
  build-linux.yml   ['workflow_dispatch', 'push']
  build-macos.yml   ['workflow_dispatch', 'push']

# 3. GitHub Actions 原生验证（最终树）
  Linux  run 50082536969  success  7129 passed / 95 skipped（13m58s）
    产物 whale-pet-standalone-{webm-chat,webm}-linux-x86_64.zip，可执行位保留
  macOS  run 50082543844  success  7136 passed / 88 skipped（14m17s）
    产物 whale-pet-standalone-{webm-chat,webm}-macos-arm64.zip，可执行位保留
  两主套件 step 均含一次 SIGSEGV 原样重试；本轮首跑即过。

# 4. Release 现状（GitHub API 核对）
  v4.4.61 assets = 8 个，全部 uploaded；draft=false / prerelease=false
  Windows 4（本地打包 + API 上传，自始未动）+ Linux 2 + macOS 2（本次补挂）
  Linux  run 50093561651 success → chat 593,680,032 B / 3d76cda1…、webm 593,398,562 B / 6e175bf8…
  macOS  run 50100729008 success → chat 356,348,562 B / 8e217a29…、webm 356,065,078 B / 7a3ebeb4…
  正文同步修正：key 改为「已保存的 Key 以密文回填 + 眼镜按钮切明文」；下载表与 SHA-256 表列全 8 项
```

中途的失败 run 保留在 Actions 页作为收敛证据（123 errors → 17/18 条平台断言 → 1 条热键搜索 → TTS 模块名 → SIGSEGV）。补挂时 macOS arm64 托管 runner 两次因容量不足未在 15 分钟内被获取而取消（`The job was not acquired by Runner of type hosted`），第三次拿到 runner 成功；不是代码/测试失败。以后推 `v*` tag 时两端会自动构建并把 4 个平台 zip 挂到同一个 Release；Windows 产物仍由本地打包 + API 上传。

## 复审追加（2026-12-18：交叉审查修正 + 落实两条建议）

复审先核对了另一会话的三端发布改动（`_HOOKPROC` 平台守卫、`verify_bundle_tts.minimum_modules`、截图翻译 key 回填 + 眼镜明文、非 Windows 测试门槛、工作流触发分工、Release 8 资产与 4 条 run 引用均无误），只修非功能瑕疵；随后按机主「把建议落实吧，除了真机验收之外」落实了留下的两条建议。

**一、复审修正（`bbe8a33`）**：归档卷 blob 行尾 CRLF→LF 归一（GitHub API 提交时把工作树 CRLF 原样写成 blob，整文件重写、blame 全断）；`tests/test_harness_launcher.py` 改用正斜杠全路径恢复 `Path(image).name` 覆盖；`softprops/action-gh-release@v2` 复用已有 Release 时 `draft: existingRelease.draft`（`draft` 输入只在新建分支生效），工作流注释、守卫 docstring 与文档口径同步；`AGENTS.md` 快照基线校正。

**二、主套件重试只限 exit 139**：`build-linux.yml` / `build-macos.yml` 的 `Pytest (main suite)` 去掉 `|| python -m pytest`（原写法任意失败都会重跑一轮，真实失败多跑、flaky 被掩盖），改为 `set +e` 跑主套件取 `rc`，仅 `[ "$rc" -eq 139 ]` 时原样重试一次，最后 `exit $rc`。`tests/test_ci_workflows.py::test_native_main_suite_retries_once_on_sigsegv` 改断言两次 `python -m pytest -q`、无 `|| python -m pytest`、含 `[ "$rc" -eq 139 ]` 与 `exit $rc`。

**三、Linux / macOS 产物瘦身（`scripts/slim_bundle_posix.py`）**：与 Windows `slim_bundle.py` 同口径——`build_linux.sh` / `build_macos.sh`（本地与 CI 共用入口）在 `verify_bundle_tts.py` 之后、中文编码自检之前自动调用；macOS 在 `codesign --force --deep --sign -` 之前（删完再签）。规则与实测收敛：

- **白名单移除**：`Qt{VirtualKeyboard,Pdf}*` 模块 / framework、对应插件（`platforminputcontexts/*virtualkeyboard*`、`imageformats/libqpdf*`）、PySide6 `qml/`、translations 只留 zh_CN / zh_TW / en、PIL avif、OpenCV videoio ffmpeg 后端。
- **Linux 闭包实测（run `50122937518` 拒绝 → 收窄）**：`libffmpegmediaplugin.so`（音频播放必需）NEEDED 链着 `libQt6OpenGL/Qml/Quick.so.6`，EglFS/wayland 插件也依赖 OpenGL → **Linux 不删 Quick/Qml/OpenGL**（Windows 的 `ffmpegmediaplugin.dll` 不链它们，Windows 照删）；`platforminputcontexts/` 除虚拟键盘外一律保留（Fcitx5 中文输入）。
- **macOS 符号链接修复（run `50127949735` 拒绝 → 修正）**：`.app` 内 PyInstaller 放了大量顶层符号链接（249 个），被当成真实文件扫描导致 `QtPdf still links: @rpath/QtPdf` 误报；且 `otool -L` 第一行是 dylib/framework 自身 install name。现 `verify_closure` 跳过符号链接、`scan_macho_deps` 用 `otool -D` 剔除自引用 ID、`expand_symlink_removals` 让指向被删文件的链接随删、瘦身后清理悬空链接与空目录。
- **安全校验**：`readelf -dW` / `otool -L` 依赖闭包（保留的二进制仍引用待移除项即中止；工具缺失也中止）+ 必需清单（Qt 核心库 + PySide6 绑定 + 平台/多媒体插件，前后各查一次）+ 违禁包（django / hypothesis）检查；退出码 2–8 区分缺目录、缺必需、闭包不可用、闭包冲突、违禁、瘦身后缺必需、建链接失败。
- **重复共享库去重**：同名共享库在 `_internal/` 根与 `<pkg>.libs/` / `PySide6/Qt/lib/` 各有一份时，sha256 相同才保留包内 libs 目录那份、其余替换为相对符号链接（本次 Linux 实测 `linked 0 duplicates`——PyInstaller 已建好链接，包体从 593 MB 降到 494 MB 主要来自 `zip -r -y` 按链接存）。
- **打包与守卫**：`build-linux.yml` 改 `zip -r -y` 并打印 zip 体积；两端解压校验追加「符号链接数 ≥1」断言（防打包退回跟随链接）；新增 `tests/test_bundle_slim_posix.py`（16 条：白名单/闭包冲突/符号链接/去重/拒删/干跑）与 `test_ci_workflows.py::test_build_scripts_slim_the_bundle`（断言两端脚本调用瘦身且 macOS 在 codesign 之前）。
- **纪律写入**：`AGENTS.md` 出包段改为「三端出包一律照脚本走，不要手写 PyInstaller 命令」+ POSIX 瘦身 + 重试只限 139；`docs/ONEDIR_PACKAGING.md` 新增瘦身节。

**四、最终实测（`source_ref=7fd27fd6`，手动 dispatch，`upload_artifacts=false`）**

```
Linux  run 50141952643  success
  Pytest (main suite)          7147 passed / 95 skipped（544.61s，首跑即过）
  Pytest (webm lifecycle)      40 passed / 1 skipped
  [slim] linux: removed 125 files (11.83 MB), linked 0 duplicates (0.0 MB saved)  ×2 变体
  zip  whale-pet-standalone-webm-chat-linux-x86_64.zip  494,531,723 B（瘦身前 593,680,032 B）
  zip  whale-pet-standalone-webm-linux-x86_64.zip       494,251,503 B（瘦身前 593,398,562 B）
  解压校验：可执行位保留；符号链接保留（71 个）
macOS  run 50142156056  success
  Pytest (main suite)          7154 passed / 88 skipped（805.28s，首跑即过）
  Pytest (webm lifecycle)      40 passed / 1 skipped
  [slim] macos: removed 146 files (17.41 MB), linked 0 duplicates (0.0 MB saved)  ×2 变体
  zip  whale-pet-standalone-webm-chat-macos-arm64.zip   348,670,193 B（瘦身前 356,348,562 B）
  zip  whale-pet-standalone-webm-macos-arm64.zip        348,388,089 B（瘦身前 356,065,078 B）
  解压校验：可执行位保留；符号链接保留（232 个）
本地  run_parallel_suite.py   363 文件 / 7315 用例：7300 passed / 15 skipped / 0 failed（181.0s）
      test_bundle_slim_posix 16 passed；test_ci_workflows 74 passed；ruff 净
```

本轮验证未推 tag、未改 Release `v4.4.61` 的 8 个资产（macOS 托管 runner 多次排队被取消后由 `50142156056` 拿到并跑通）。**仍留待真机验收**：Linux / macOS GUI 实际启动与功能冒烟（README 仍标「预览」）。
