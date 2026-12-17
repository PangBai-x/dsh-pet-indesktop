# PR 报告 · 本地并行全量执行器（测试基建，产品版本不变）

- 日期：2026-12-17
- 版本：`4.4.58`（不变——本笔只动测试基建、测试与协作文档，产品代码零改动）
- 基线：工作区同一棵未提交的 v4.4.58 树
- 台账：本仓 `docs/fork-deltas-archive.md` R27 追加
- 起因：用户口径「桌宠全量测试大概 13 分钟左右，能否进一步缩短时间，尽量缩短一半以上甚至更短」。

## 一、结论

全量 7232 条用例的单进程墙钟瓶颈不是少数慢用例（最慢 10 秒级、Top20 合计不到 2 分钟），
而是「海量用例 × 逐条固定开销」。新增 `scripts/run_parallel_suite.py`：按测试文件权重
动态切任务、默认 8 个并发 pytest 子进程，每个任务独立进程 + 独立 `APPDATA`；进程崩溃
自动对半拆分（文件 → nodeid）在新进程重跑，断言失败不重试。同机实测从单进程
**941.7s（15:41）→ 158.6s（2.6 分钟）**，约 **5.9x**，`7217 passed / 15 skipped / 0 failed`；
`--jobs 12` 实测 120.4s（2.0 分钟），但 16 并发下出现过 1 条负载敏感聊天流式用例偶发超时，
默认保守取 8。

## 二、修改文件说明

| 文件 | 增删 | 改了什么 + 为什么 |
|---|---|---|
| `scripts/run_parallel_suite.py` | 新增 552 行 | 本地并行全量执行器：收集（`pytest --collect-only`）→ 按用例数把文件切成约 350 条/任务 → 动态队列派给 N 个 worker → 每任务新起 `pytest -v` 子进程（独立临时 APPDATA，避免并发读写真实 `%APPDATA%/dsh-pet-standalone/config.json`）→ 失败（rc=1）只记账不重试；崩溃（非 0/1 退出码或致命错误标记）先按 `-v` 结果剔除已完成用例，再把剩余选择器对半拆分重跑（单文件展开到 nodeid，单用例最多重试 1 次，仍崩则记「崩溃」并保留日志）。环境清空代理、默认 `QT_QPA_PLATFORM=offscreen`，单任务 `--timeout`（默认 1800s）与总时长 `--limit`（默认 2700s）双上限，超时用 `taskkill /T` 结束进程树。 |
| `tests/test_run_parallel_suite.py` | 新增 269 行 | 15 条用例：任务切分（保序/不丢/小尾块合并）、崩溃对半拆分（权重/文件展开 nodeid/不可拆返回 None）、已完成用例剔除、`-v` 日志摘要与崩溃日志回退计数、`is_crash` 判别（0/1 vs 3/0xC0000005/致命标记）、环境清理；假 `run_task` 调度器用例覆盖「崩溃拆分 + 重试后记崩溃」「断言失败不重试」「崩前已完成不重复计数」；末尾 1 条真子进程端到端（临时目录 2 文件 3 用例）。 |
| `tests/test_low_priority_warm_interaction_yield.py` | +4 | 原最慢用例 `test_high_priority_warm_aborts_mid_batch_when_paused` 实测 30.05s：恢复后的第二批里排队 clip 再次进入 `BlockableClip.warm_meta` 并等 30s 防挂死超时（无人放行）。在 `resume_warm()` 前把全部 clip 的 `meta_release` 置位，整文件 34s → 3.47s；断言一条未改。 |
| `AGENTS.md` | +5 / −1 | 全量执行说明补本地并行入口及口径（8 并发、崩溃拆分、失败不重试）。 |
| `docs/INDEX.md` | +1 | 本报告登记。 |

主仓库侧（同一笔）：`AGENTS.md` 快照基线 7202→7217（收集 7232）并登记并行入口；
`docs/DEVELOPMENT.md` §0 快照与「全量 pytest 标准跑法」段补并行跑法、实测耗时、慢头更新；
`docs/fork-deltas-archive.md` R27 追加，`docs/fork-deltas.md` 由 `scripts/ledger_index.py` 重新生成。

**未改动**：任何 `pet/` 产品代码；`pytest.ini`；`scripts/run_full_suite.py`；`scripts/ci_shards.py`；
CI 工作流（CI 仍用四分片顺序跑，本脚本只作本地提速入口）；既有用例的断言。

## 三、性能分析

环境：Windows 11（10.0.26300）x64 / Python 3.11.9 / 16 逻辑核；`CODEBUDDY_SAFE_DELETE_ENABLED=0`、无代理。

| 运行方式 | 墙钟 | 结果 | 相对同机单进程 |
|---|---|---|---|
| 单进程（`run_full_suite.py`，2026-12-17 01:33 日志 7184 条） | 941.68s（15:41） | 7184 passed / 15 skipped | 1.0x（基准） |
| 并行默认（8 并发，任务 ≈350 条，7232 条） | **158.6s（2:39）** | 7217 passed / 15 skipped / 0 failed | **5.94x（−83%）** |
| 并行 `--jobs 12 --chunk-weight 250` | 120.4s（2:00） | 7217 passed / 15 skipped / 0 failed | 7.82x（−87%） |
| 并行 `--jobs 16 --chunk-weight 200` | 109–111s | 7216 passed / 1 failed（负载敏感聊天流式用例偶发超时） | 不推荐 |

- 成因量化：同机 4 并发画像（各任务独立进程）证明时间分散在全部用例，单文件启动开销约 1–1.5s
  （`test_quick_chat.py` 9 条冷启 13.5s、热启 4.9s）；并行把 ~7200 条固定开销摊到 8 个进程，
  额外成本是每任务一次 pytest 启动（~20 个任务 × ≈2s ÷ 8 ≈5s）与 8 份 Qt/解释器内存。
- 新增系统资源：仅本地测试时多起 N 个 pytest 进程、每任务一个空 `APPDATA` 临时子目录
  （整轮结束后统一删除）与一份 `-v` 任务日志（成功即删，失败保留路径）；不新增网络出口。
- 单测热点：`test_low_priority_warm_interaction_yield.py` 34s → 3.47s（见修改文件说明）。
- 未追求 16 并发：并发越高，`tests/test_chat_subsystem.py::test_close_while_streaming_still_cancels_the_request`
  这类按墙钟预算等事件循环的用例越容易被 CPU 抢占拖超时；默认 8 并发已验证全绿。

## 四、实机运行记录

命令与真实输出（均在 `vendor/dsh-pet-indesktop` 下）：

```
$ CODEBUDDY_SAFE_DELETE_ENABLED=0 <venv>/Scripts/python scripts/run_parallel_suite.py
[并行全量] 收集：tests/
[并行全量] 360 个文件 / 7232 条用例；并发 8，任务粒度 ≈350 条

[并行全量] 用时 158.6s（2.6 分钟）；7217 passed, 0 failed, 15 skipped, 0 errors
```

```
$ CODEBUDDY_SAFE_DELETE_ENABLED=0 <venv>/Scripts/python scripts/run_parallel_suite.py --jobs 12 --chunk-weight 250
[并行全量] 360 个文件 / 7232 条用例；并发 12，任务粒度 ≈250 条

[并行全量] 用时 120.4s（2.0 分钟）；7217 passed, 0 failed, 15 skipped, 0 errors
```

```
$ CODEBUDDY_SAFE_DELETE_ENABLED=0 <venv>/Scripts/python -m pytest tests/test_run_parallel_suite.py -q -p no:cacheprovider
15 passed in 5.51s
```

```
$ <venv>/Scripts/python -m pytest tests/test_low_priority_warm_interaction_yield.py -q -p no:cacheprovider --durations=3
27 passed in 3.47s   # 此前该文件约 34s，最慢单条 30.05s
```

崩溃拆分路径另用临时用例验证：测试文件里 `os._exit(3)` 模拟原生死进程 →
`崩溃拆分 → 崩溃重试 → 崩溃（重试后仍崩）`，同文件其余用例正常通过且不重复计数，
退出码 1，日志目录保留（`.tmp-prof/crashcase`，验证后已清理）。

`ruff check scripts/run_parallel_suite.py tests/test_run_parallel_suite.py tests/test_low_priority_warm_interaction_yield.py`：All checks passed。

风险与边界：并发数默认按 `min(8, CPU 数)` 封顶（≥2）；CI 不用本脚本，仍以 `ci_shards.py`
四分片为准；`run_full_suite.py` 单进程带堆转储仍是排查原生崩溃时的兜底入口。
