# PR 报告 · PR 门禁不再随 push 开跑（CI 触发条件，产品版本不变）

- 日期：2026-12-14
- 版本：`4.4.0-whale.49`（不变——本笔只动一份工作流的触发条件、它的结构守卫与文档，产品代码零改动）
- 基线：vendor `74a0c708`（whale.48–.49）
- 台账：工作区 `docs/fork-deltas-archive.md` R3 / 2026-12-14 追加（测试基建）
- 起因：用户决定把桌宠与 suite 分别发布为 GitHub 私有仓库。发布前体检发现上游的 PR 门禁 `pr-test.yml` 带 `push: branches: [main]`——`main` 一有推送就在 Windows / Linux / macOS 三台托管机上各跑一遍。私有仓库的 Actions 按分钟扣额度（Windows ×2、macOS ×10），而本仓库在 `main` 上只有直接提交、没有 PR 可触发，这等于每推一次白烧一轮三端。用户三选一裁定：**改成推送不触发**（另两个选项是整个关掉仓库的 Actions、或保持上游行为）。

## 一、改动要点

| 触发方式 | 此前 | 现在 |
|---|---|---|
| PR | 跑 | 跑（不变，仍检出合并提交） |
| 推送 `main` | 跑三端全量 | **不跑** |
| Actions 页面手动（Run workflow） | 跑 | 跑（不变，仍可指定 `source_ref`） |

三条 `build-*.yml` 不动：仍然是打 `v*` 标签或手动才构建。本次发布只推 `main`、不推标签，所以它们也不会开跑。

## 二、修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `.github/workflows/pr-test.yml` | +4 / −3 | 删掉 `on:` 下的 `push` / `branches: [main]` 两行；头注释由「PR/push 门禁」改为「PR 门禁」并写明 fork 的理由与手动入口 |
| `tests/test_ci_workflows.py` | +25 / −4 | 新增 `_on_block`（取顶层 `on:` 事件表本体，去注释）；新增 `test_main_push_does_not_trigger`；原用例去掉对 `branches: [main]` 的断言（它钉的正是被停用的行为）；YAML 事件表用例按文件分流（PR 门禁不得有 `push`，三条 build 必须有） |
| `docs/ONEDIR_PACKAGING.md` | +3 / −1 | 第 375 行「PR/push/手动三种触发」改成「PR/手动两种触发」并指向守卫 |
| `docs/INDEX.md` | +1 | 本报告登记 |
| `docs/PR-REPORT-CI-NO-PUSH-TRIGGER-2026-12-14.md` | 新增 | 本报告 |

**未改动**：任何 `pet/` 产品代码；`scripts/ci_shards.py`；`build-windows.yml` / `build-macos.yml` / `build-linux.yml` / `republish-assets.yml`；用例的其余断言。

## 三、性能分析

- **产品运行期**：无影响。`pet/` 一行没动，没有新增任何代码路径、系统调用、网络、磁盘或线程。
- **CI 用量**（本笔真正改变的量）：此前每推一次 `main` = 一轮三端（Windows 腿含四个分片的全量，macOS 腿按 10 倍计分钟）；现在推送事件的 CI 用量为 0。单轮实际要扣多少分钟取决于托管机当次耗时，本地测不出来，这里不给数。
- **本地测试耗时**：`tests/test_ci_workflows.py` 64 条 0.86 秒（改前 63 条；多的一条是新增守卫）。

## 四、实机运行记录

环境：Windows 10（10.0.26300）x64 / Python 3.11.9 / 工作区 `.venv`（含 PyYAML 6.0.4，所以 YAML 事件表用例在本机是真跑的，不是跳过）。

```
cd vendor/dsh-pet-indesktop

# 1. 先改测试、流水线未动 → 新口径变红
<venv>/Scripts/python -m pytest tests/test_ci_workflows.py -q -p no:cacheprovider
  FAILED tests/test_ci_workflows.py::TestPrTestWorkflow::test_main_push_does_not_trigger
  FAILED tests/test_ci_workflows.py::TestWorkflowYamlShape::test_parses_and_declares_expected_events[pr-test.yml]
  2 failed, 62 passed in 1.01s

# 2. 改流水线 → 变绿
<venv>/Scripts/python -m pytest tests/test_ci_workflows.py -q -p no:cacheprovider
  64 passed in 0.86s

# 3. ruff
<venv>/Scripts/python -m ruff check tests/test_ci_workflows.py
  All checks passed!
```

**断言有效性（变异复核，改坏 → 变红 → 按字节还原）**：把 `push` 触发临时加回 `pr-test.yml`，只跑两条新断言。

| 变异 | 结果 |
|---|---|
| M1 上游原样（`push` + `branches: [main]`） | 2 failed, 3 passed |
| M2 `push` 不带分支过滤 | 2 failed, 3 passed |
| M3 `push: {}` 行内写法 | 2 failed, 3 passed |

还原后 SHA-256 与改前一致，`git diff --numstat` 仍是 `4 / 3`。

**全量回归（经启动器，最终树）**：

```
<venv>/Scripts/python scripts/run_full_suite.py
  7132 passed, 15 skipped, 19 warnings in 825.64s (0:13:45)
  [看门狗] 结束：退出码 0（pytest 自己的退出码），用时 13:48，看门狗自身 CPU 0.27s
```

基线 7129 → 7132，多出的 3 条 = 本笔新增的守卫 1 条 + 报告纪律用例对本报告的 2 条参数化。19 条警告是既有的弃用警告，与本笔无关。跑完之后只改了本报告这一处（补记结果），随后重跑工作流守卫 + 报告纪律两份测试仍为 311 passed。

**为什么聚焦测试之外还要跑全量**：vendor 纪律写的是「推送前必过三道本地门」，这次是本仓库第一次往远端推，所以按最严的口径跑；本笔本身只动 YAML 触发条件、结构测试与文档，按「隔离改动跑聚焦即可」也说得通。

## 五、已知限制与后续

- **GitHub 那一侧没法由本机验证**：没有 GitHub 登录，查不了「这次推送真的没有开跑」。依据是 YAML 语义（`on:` 里没有 `push` 就不会被推送事件触发）加本地解析校验。首次推送后请在仓库的 Actions 页面看一眼，应当是空的。
- 想在 GitHub 上跑三端：Actions → PR Test Gate → Run workflow。
- 以后如果这个仓库要收外部 PR，`pull_request` 触发仍然有效，不需要再改。

## 六、风险与回滚

- 风险：`main` 上的回归不再被 GitHub 自动跑到。本机纪律不变（ruff + 全量经 `scripts/run_full_suite.py`），这次推送的树就是全量跑过的。
- 回滚：把 `push` / `branches: [main]` 两行加回 `pr-test.yml`，`tests/test_ci_workflows.py` 三处断言改回上游口径。
