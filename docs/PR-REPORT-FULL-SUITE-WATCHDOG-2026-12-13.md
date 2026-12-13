# PR 报告 · 全量套件启动器带看门狗（测试基建，产品版本不变）

- 日期：2026-12-13
- 版本：`4.4.0-whale.49`（不变——本笔只动测试基建与协作文档，产品代码零改动）
- 基线：工作区同一棵未提交的 whale.49 树（TTS 链那一轮已交 `PR-REPORT-TTS-SLOT-CHAIN-2026-12-13.md`）
- 台账：工作区 `docs/fork-deltas-archive.md` R3 追加（接 D125「挂起看门狗」）
- 起因：2026-12-13 的一次全量在第 77 条用例原生崩溃之后 pytest 进程冻住不退，一条「跑完再回报」的后台命令干等了 37 分钟；用户追问「为什么没反应、以后会不会再出现、其他 agent 会不会碰到」，并裁定做完当轮任务后执行根治。

## 一、核心特性

新增 `scripts/run_full_suite.py`：全量一律经它跑，**崩溃或卡死不再无人收尾**。

| 情形 | 此前 | 现在 |
|---|---|---|
| 输出里出现致命错误标记（`Windows fatal exception` / `Fatal Python error`）之后不再有进展 | 进程可能永远不退；`pytest.ini` 的 900 秒看门狗在一次真实崩溃里没能让它退出 | 等 `--crash-grace` 秒（默认 60）仍无进展 → 结束整棵进程树，退出码 96，回显日志末尾 |
| 没有崩溃标记、只是不动了 | 靠进程内的 faulthandler 看门狗（只管单条用例挂起） | 连续 `--stall` 秒（默认 2400）无进展 → 退出码 97 |
| 一直在动但跑不完 | 没有总量限制 | 总时长超 `--limit` 秒（默认 2700）→ 退出码 98 |
| 启动器自己先被结束（agent 取消后台任务） | pytest 成了孤儿继续跑 | pytest 进程树随之结束（Windows：Job Object） |

另外两件事：看门狗动手之前**先给冻住的进程留一份小型转储**（含全部线程的调用栈，可用 Visual Studio / WinDbg 打开），下次再冻住有现场可查；跑完直接把 pytest 的汇总行和日志路径打出来，退出码 0–5 原样透传（看门狗不占用这些值）。

**没做的（刻意）**：不修原生崩溃本身——它是已知遗留问题（`scripts/ci_shards.py` 记着 Windows 上整套件单进程偶发 access violation、崩点漂移，CI 靠切 4 个进程绕开）。不查实「崩溃后为什么冻住」——隔离实验没能复现，原因见第五节；正因为查不实，兜底才放在进程之外。

## 二、修改文件说明

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `scripts/run_full_suite.py` | 新增 409 行 | 带看门狗的全量启动器：标准命令 + 清空代理 + offscreen；三类收尾（96 / 97 / 98）；整树结束（`taskkill /T`，非 Windows 走进程组）；Job Object；收尾前留转储（Toolhelp 枚举后代 + dbghelp `MiniDumpWriteDump`） |
| `tests/test_run_full_suite.py` | 新增 278 行 | 12 条用例，全部真实子进程：退出码透传、环境、默认命令、汇总行、崩了不动、标记但仍在动、卡死、超时、整树结束、启动器先死、留转储、关转储 |
| `tests/conftest.py` | +3 | 仅文档头：D125 的挂起看门狗管不到「崩溃后进程冻住」，指向启动器 |
| `AGENTS.md` | +9 / −3 | 规定全量一律经 `scripts/run_full_suite.py` 跑，不裸跑后台等（Change discipline、CI 三道本地门两处） |
| `docs/INDEX.md` | +1 | 本报告登记 |

工作区侧（同一笔）：`AGENTS.md` 改动纪律、`docs/DEVELOPMENT.md` §10「全量 pytest 的标准跑法」改为经启动器跑（3 / 3、6 / 6），归档卷 R3 追加。

**未改动**：`pytest.ini`（`faulthandler_timeout` 原样，它对「单条用例挂起」仍然有效）；`scripts/ci_shards.py`；任何 `pet/` 产品代码；用例本身一条没动。

## 三、实现要点

- **进展怎么判**：看 pytest 日志文件有没有变长。判据是进展而不是「标记出现就算崩」——某条用例的输出里带这几个字、套件仍在往前走的，不会被判死（有用例锁住）。
- **顺序**：崩溃后不动优先，其次卡死，最后总时长。`--stall` 默认比单条用例的 1800 秒看门狗宽，不会抢在它前面误杀慢用例。
- **两层防孤儿**：收尾用 `taskkill /T` 连孙进程一起结束；启动器自己被结束时靠 Job（句柄一关整树退出）。两层各有用例单独守（验整树结束那条刻意关掉 Job）。
- **启动器对 pytest 的影响**：零。看门狗是另一个进程，只在 pytest 之外 stat 日志、读末尾 64KB。
- **默认命令 = DEVELOPMENT §10 的全量标准命令**（`-q -o faulthandler_timeout=1800 --durations=20`），文档与脚本一个口径；`--` 之后原样交给 pytest。

## 四、性能分析与验证（三份证据）

**方法（可复现）**：

```
cd vendor/dsh-pet-indesktop
<venv>/Scripts/python scripts/run_full_suite.py -- tests/test_chat_service.py   # 正常路径
<venv>/Scripts/python -m pytest tests/test_run_full_suite.py -q                 # 看门狗各情形
```

环境：Windows 10（10.0.26300）x64 / Python 3.11.9 / Node v26.13.0。启动器只用标准库。

| 指标 | 实测 | 归属 |
|---|---|---|
| 经启动器 vs 直接起子进程（子进程立即退出） | 均值 30ms vs 30ms，额外约 1ms（n=5；含建 Job、开日志） | 新增 |
| pytest 结束后的回报延迟 | 0（等进程句柄，不是睡满一个轮询周期）；改成等句柄之前最多 2s | 新增 |
| 每次轮询读日志末尾（100KB 日志） | 77µs（n=20,000）；默认 2 秒一次，14 分钟全量约 420 次，合计约 32ms | 新增 |
| 看门狗进程 CPU（整个全量） | 0.23s | 新增 |
| 看门狗进程内存（全量中途采样） | 18.8 MB，启动器的解释器进程、第 5 分钟采样；venv 启动器进程另 4.9 MB | 新增 |
| pytest 进程内新增线程 / 网络请求 | 0 / 0 | — |
| 磁盘 | pytest 日志 16 KB，本轮全量实测 16,280 字节（这些输出原本就打在终端）；转储只在收尾时写，演示实测 34,929 字节 / 进程 | 新增 |
| 看门狗出手的耗时 | 标记出现后 `--crash-grace` + 结束进程树；演示（grace 设 5 秒）从发现到退出 8 秒 | 取代「37 分钟」 |

**结论**：

1. **稳态开销**：启动器自身约 1 毫秒的启动成本，全量期间约 420 次、每次 77µs 的文件读取；pytest 进程内没有任何变化。
2. **新增路径的绝对成本与触发频率**：收尾路径只在崩溃 / 卡死 / 超时时触发；一次 `taskkill /T` 加最多 16 份转储。
3. **系统调用 / 网络 / 磁盘 / 线程**：启动器每 2 秒一次 stat、一次最多 64KB 的读；无网络；无新线程。
4. **内存与缓存**：启动器是常驻 14 分钟的小进程（18.8 MB，启动器的解释器进程、第 5 分钟采样；venv 启动器进程另 4.9 MB）；不写任何缓存。

### 1. 单测 + 受影响面

```
tests/test_run_full_suite.py                  12 passed in 9.27s
（连跑三遍）                                  9.37s / 9.33s / 9.31s
ruff check（pet tests scripts）               All checks passed
```

先红后绿：用例先写，脚本不存在时 11 failed；脚本写好后 12 passed（中途有一版汇总行取错的括号笔误，用例当场全红）。

### 2. 全量回归（经启动器，最终树）

```
<venv>/Scripts/python scripts/run_full_suite.py
[pytest] 7129 passed, 15 skipped, 20 warnings in 783.67s (0:13:03)
```

收集 7144。相对上一基线 7115 passed / 15 skipped 是 +14：启动器用例 12 条 + 本报告带来的两条报告纪律用例；跳过数不变。警告数 19 → 20：多的一条是既有的 `QImage.mirrored` 弃用警告（`pet/window.py:1983`）多触发一次，归在 `test_switch_start_failure_window.py` 的一条移动用例上——同一组里别的用例本来就有重复计数，触发次数随时序浮动；本笔没有动任何产品代码。这轮全量跑在最终树上；跑的过程中没有改动任何文件，跑完只回填本节的数字。

### 3. 断言有效性

- **变异复核**：把产品逻辑故意改坏两处，只跑对应用例——

| # | 临时改坏 | 结果 |
|---|---|---|
| A | 去掉 Job 绑定（`bind_job` 直接返回 None） | 「启动器先被结束」那条变红 |
| B | 整树结束改成只结束直接子进程（`kill_tree` 里换 `proc.kill()`） | 「整树结束」那条变红（这条用例刻意关掉 Job，才分得清两层） |

- **第一版用例的两处不足（已改）**：B 起初不变红——Job 兜住了孙进程，用例分辨不出整树结束本身有没有坏；两条用例在断言失败时会留下睡眠进程（A 变红那次留了 2 个）。现在前者关掉 Job 单独验，后者加了失败时的清理；复核后无残留进程。
- **用例管不到的**：看门狗对「真实的那次冻住」是否有效——那晚的进程已经被结束、没留现场；用例只能用「打出同样标记后不再输出」的子进程模拟。

## 五、实机运行记录

**本机真实环境**（不是 CI、不是 mock；子进程都是真进程）：

```
$ python scripts/run_full_suite.py -- tests/test_chat_service.py
[pytest] 9 passed in 2.72s
[看门狗] 结束：退出码 0（pytest 自己的退出码），用时 0:04，看门狗自身 CPU 0.06s，日志 …\runner_smoke.log
exit=0

$ python scripts/run_full_suite.py -- tests/test_chat_service.py -k no_such_test_anywhere
[pytest] 9 deselected in 0.22s
[看门狗] 结束：退出码 5（pytest 自己的退出码），用时 0:02，…
exit=5
```

**模拟那晚的情形**（子进程打出两种崩溃标记后不再输出；`--crash-grace 5`）：

```
23:36:01  [看门狗] 输出里出现致命错误标记——等它自己退出，没有新进展超过 5 秒就收尾
          [看门狗] 崩溃后不再有进展（启动 / 收集中），日志末尾：
              Windows fatal exception: access violation
              Fatal Python error: Aborted
              进程冻住了（模拟那晚的 pytest）pid 19500
          [看门狗] 已留转储 …\frozen-19500.dmp
          [看门狗] 结束：退出码 96（崩溃后不再有进展），用时 0:08，看门狗自身 CPU 0.11s，…
23:36:09  exit=96；无残留进程
```

转储核对：`MDMP` 文件头，34,929 字节，含 16 个模块（`python311.dll`、`ntdll.dll`、`KERNELBASE.dll`…）。

**那晚的事实**（为什么要有这个脚本）：22:25:14 起跑；第 77 条用例 `test_agent_link.py::test_decline_rolls_back_checkbox`，栈顶 `frameseq_clip.py:343 retire`（工作线程）/ `:621 _on_worker_retired`（主线程）；日志依次是访问违例、`Fatal Python error: Aborted`、两份相同的线程转储，此后再无输出；900 秒的 faulthandler 超时转储没有出现；两个 python 进程一直活到 23:02 被手动结束。

**冻结原因没查实（如实记）**。隔离实验，独立的小进程，同一个解释器：

| 故障 | 不设防 | `SetErrorMode` |
|---|---|---|
| 非 Python 线程访问违例 | 0.2 秒退出，码 3221225477（n=2） | 同（n=2） |
| 工作线程 `abort()` | 0.2 秒退出，码 3（n=2） | 同（n=2） |
| 访问违例，0 / 2 / 10 毫秒后另一线程 `abort()` | 0.0 秒退出，码 3221225477（n=9；日志同样出现两种标记） | 没跑——不设防已经不冻 |

起初的推断「这台机器注册了即时调试器，崩溃进程被它挂住」**不成立**，已收回；「让进程崩溃时直接退出」也就无处可落。第一版探针用 `ctypes.string_at(1)` 触发，被 ctypes 的异常保护转成了 `OSError`、根本没崩，作废。冻住依赖 pytest 进程里的某种具体状态，而那个进程没留现场——启动器留转储，就是为了让下一次不必再猜。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | All checks passed |
| 聚焦 | `python -m pytest tests/test_run_full_suite.py -q` | 12 passed |
| 全量 | `python scripts/run_full_suite.py`（本笔自己） | 见第四节 2 |
| 报告纪律 | `pytest -q tests/test_pr_report_discipline.py` | 含于全量 |

## 七、已知限制与后续

- **崩溃本身没修**（用户 2026-12-14 裁定暂不追查：上游已追过多轮、无稳定复现办法，而现状的最坏结果只是重跑一轮），也没查实崩溃后为什么冻住。下次再冻住：`%TEMP%/dsh-pet-full-suite/frozen-<pid>.dmp` 用 Visual Studio（「打开转储文件」）或 WinDbg 打开，看各线程停在哪。
- **保护只在经启动器跑时生效**。AGENTS 与 DEVELOPMENT 已规定全量一律经它跑；裸跑 `python -m pytest -q` 的 agent 不受保护。
- **进展判据依赖 pytest 的终端输出**（`-q` 每条用例一个字符）。启动器自己固定带 `-q`；不要再追加关掉输出的参数，否则会被当成「无进展」。
- **只在 Windows 实测过**。非 Windows：整树结束走进程组，没有转储；4 条 Windows 专用用例在其它平台跳过。
- **转储可能含线程栈附近的内存片段**，落在 `%TEMP%` 下；不想落盘用 `--no-dump`。

## 八、风险与回滚

- **影响面**：只影响「怎么跑全量」。pytest 自身、用例、产品代码零改动（`tests/conftest.py` 只加了三行文档）。
- **误杀的代价**：看门狗若误判，表现是退出码 96 / 97 / 98 加一行原因和日志路径，重跑即可；三个阈值都能从命令行调大。
- **配置迁移**：无新增配置键、无落盘状态（日志与转储都在 `%TEMP%`）。
- **回滚**：删掉两个新文件，还原 `AGENTS.md`、`docs/INDEX.md`、`tests/conftest.py` 的文档头即可；不牵涉产品代码。
