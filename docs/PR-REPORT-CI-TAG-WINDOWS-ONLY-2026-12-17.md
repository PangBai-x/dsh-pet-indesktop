# PR 报告 · 只有 Windows 随 tag 开跑（Linux/macOS 停用 tag 触发，产品版本 4.4.61 不变）

- 日期：2026-12-17
- 版本：`4.4.61`（不变——本笔只动 CI 触发条件、结构守卫与文档，产品代码零改动，已发布的 Release 与四个资产不受影响）
- 起因：用户「提交并打包发布 Releases」后追问「下面 linux 和 macos 要怎么办」。Release API 建 `v4.4.61` tag 仍触发三端 `push` tag Actions：Windows `50053046417` 与 macOS `50053046287` 已取消，Linux `50053046358` 失败。核查 Linux 日志：`Pytest (main suite)` 收集期 **123 errors**，全部是 `AttributeError: module 'ctypes' has no attribute 'WINFUNCTYPE'`（`pet/` 有 66 个文件直接依赖 Win32 API），后续构建步骤全部 skipped，`Publish Release` 未执行；Release 仍只有 4 个 Windows 资产，正文未被覆盖。
- 结论：这次的失败/取消是历史记录，无需补包；根治办法是把 Linux/macOS 的 `push: tags: v*` 去掉，保留手动入口。本 fork 当前是 Windows-only，真正支持 Linux/macOS 需要改造 66 个 Win32 依赖文件，不在本笔范围。

## 修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `.github/workflows/build-linux.yml` | +11 / −8 | 删掉 `on: push: tags: [v*]`，只留 `workflow_dispatch`；`upload_artifacts` 输入说明改为手动 opt-in；注释写明 Windows-only 原因、纵深防御条件不可删；`Checkout`/上传/发布注释同步 |
| `.github/workflows/build-macos.yml` | +11 / −8 | 同上，并点明 macOS runner 按 10× 计分钟，tag 开跑纯属白烧 |
| `tests/test_ci_workflows.py` | +26 / −1 | 新增 `test_tag_push_trigger_only_on_windows`（源码文本级，不依赖 PyYAML：Windows 必须有 `push` 且限定 `v*`，Linux/macOS 不得有 `push` 但必须留 `workflow_dispatch`）；YAML 事件表用例按平台分流 |
| `docs/ONEDIR_PACKAGING.md` | +11 / −3 | 「六、CI 验证」段首写明只有 Windows 随 tag 开跑及原因；输入表与发布边界段同步 |
| `docs/INDEX.md` | +2 / −1 | 登记本报告；旧「CI 触发条件」条目末句改为指向新口径 |
| `docs/fork-deltas-archive.md` | +1 | R30 追加本笔与验证结果 |
| `docs/PR-REPORT-CI-TAG-WINDOWS-ONLY-2026-12-17.md` | 新增 | 本报告 |

**未改动**：`pet/` 产品代码、`packaging/`、三条构建脚本本体、Release 正文与资产、Windows 工作流的触发与发布条件（上传/发布 `if:` 在 Linux/macOS 也原样保留为纵深防御）。Linux/macOS 仍可手动 *Run workflow*，显式打开 `upload_artifacts` 仍可拿 artifact，手动在 tag ref 上运行仍不能发布 Release。

## 性能分析

- **产品运行期**：零影响。`pet/` 一行没动；没有新增进程、网络、磁盘或线程。
- **CI 用量**：此后每推一次 `v*` tag，只触发一条 Windows 构建（发布时照例取消），不再有 Linux 失败腿与 macOS 取消腿。按 GitHub 私有仓库计费，macOS 是 10× 分钟，省下的是这两条腿全程（安装依赖 → 主套件 → 构建）的额度；本笔是 CI 配置调整，本地无法给出实际分钟数，故不编数。
- **本地测试耗时**：`tests/test_ci_workflows.py` 68 passed in 2.19s（改前 65 passed；新增 3 条参数化守卫）。

## 实机运行记录

环境：Windows 10（10.0.26300）x64 / Python 3.11.9 / 工作区 `.venv`（含 PyYAML，所以 YAML 事件表用例是真跑的）。

```
cd vendor/dsh-pet-indesktop

# 1. 工作流事件表（YAML 实读）：Windows 有 push，Linux/macOS 只有 workflow_dispatch
<venv>/Scripts/python -c "import yaml; ..."
  build-windows.yml ['workflow_dispatch', 'push']
  build-macos.yml   ['workflow_dispatch']
  build-linux.yml   ['workflow_dispatch']

# 2. CI 结构守卫 + ruff
<venv>/Scripts/python -m pytest tests/test_ci_workflows.py -q
  68 passed in 2.19s
<venv>/Scripts/python -m ruff check tests/test_ci_workflows.py
  All checks passed!

# 3. 变异复核：临时把 push/tags/v* 加回 build-linux.yml，跑两条守卫
  F.....F   2 failed（其余 4 passed）
  按字节还原后 SHA-256 与改前一致

# 4. 全量并行回归（最终树）
<venv>/Scripts/python scripts/run_parallel_suite.py
  362 文件 / 7290 用例；7275 passed, 0 failed, 15 skipped, 0 errors（195.5s）

# 5. 远端现状（GitHub API 核对，Release 未受影响）
  v4.4.61 assets = 4 个 Windows 产物，全部 uploaded；draft=false
```

发布后历史 run 保留在 Actions 页（Linux 红、macOS/Windows 取消），不删除——它们是这次核查的证据；下一次 tag 只会看到 Windows 一条。
