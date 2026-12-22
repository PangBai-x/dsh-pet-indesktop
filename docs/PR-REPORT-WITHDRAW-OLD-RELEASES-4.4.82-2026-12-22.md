# PR 报告：撤回旧 MIT Release + 历史重置为单条 AGPL 初始提交（fork 4.4.82，2026-12-22）

## 一、问题与根因

用户口径：「咱们之前的桌宠没人下载过，都是咱们自己测试下载的，把之前的也改成新协议，或者删掉」；随后明确「不需要打包发布」。

上一轮许可证切换（[PR-REPORT-LICENSE-AGPL-4.4.82-2026-12-22.md](PR-REPORT-LICENSE-AGPL-4.4.82-2026-12-22.md)）保留了旧 Releases（v4.4.61 / v4.4.65 / v4.4.72 / v4.4.77）与旧 tag，仓库历史仍是 MIT 时期的历史——这些旧产物内嵌 MIT `LICENSE`，历史快照也仍含 MIT 文本。用户确认旧版下载全部来自自建测试（无外部下载），因此按主仓 2026-12-22 的同一处理方式撤回旧版并重置历史：

| 动作 | 结果 |
|---|---|
| 删除旧 Release | GitHub API 删除 `v4.4.61`（id 486337584）、`v4.4.65`（id 487290165）、`v4.4.72`（id 490459901）、`v4.4.77`（id 490954971）及对应 4 个资产 |
| 删除旧 tag | 删除远端与本地 `v4.4.61` / `v4.4.65` / `v4.4.72` / `v4.4.77` |
| 保留素材 Release | `assets-v1`（`dafeiyu-2.0.0-640x360.zip` / `xiaoke-1.0.0-640x360.zip` / `packs-index.json` / `xiaoke-ASSET-LICENSE.md`，角色素材各自许可，非 AGPL 范围）；其 tag 重指向新的单条根提交 |
| 重置历史 | 桌宠仓 `main` 重写为单条 AGPL 初始提交（原 1231 条历史仅本机 `backup/pre-agpl-history` 分支保留、不推送） |
| 上游 MIT 声明 | 原样保留在 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节（MIT 再许可的硬要求，不随历史重置删除） |
| 静态兜底清单 | `update.json` 指向已删除的 v4.4.77（4 条 404 下载链接）→ 移除；当前无软件 Release，GitHub API 与三个 CDN 镜像均 404 → 更新页据实提示「仓库是私有的，或还没有发布过版本」 |
| 4.4.82 | 按用户要求**未打包、未发 Release**；当前仓库无软件 Release |

**不变量**：上游 Merzlin MIT 版权与许可全文仍在 `NOTICE` / `THIRD_PARTY_NOTICES.md` 第 0 节；角色素材（CC BY-NC-SA 类）与 xiaoke 素材包（CC BY-NC-SA 4.0）不在 AGPL 范围；`assets-v1` 素材下载地址保持可用；已获得 MIT 授权的任何副本其授权不受影响（用户确认无外部副本）。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `NOTICE` | 旧版说明由「v4.4.77 及更早仍为 MIT」改为「旧 Release（≤ v4.4.77）于 2026-12-22 撤回、历史重置为单条 AGPL 初始提交；当前仓库与 v4.4.82 起发布物均为 AGPL-3.0-or-later；上游 MIT 授权保留」 |
| `UPSTREAM.md` | 许可证段同步；标签口径改为本地 18 个上游 `v*` 标签 + `assets-v1` / `desktop-pet`，注明 4 个旧自建发布标签已随旧 Release 删除；「保留上游 LICENSE 与版权声明」改为指向 `NOTICE` / `THIRD_PARTY_NOTICES.md` 第 0 节 |
| `README.md` | v4.4.82 变更条目补用户同日决定、删除旧 Release、历史重置、`update.json` 移除；许可段改「旧 Release 已撤回、当前仓库与 v4.4.82 起均为 AGPL」；「fork 发布」状态改为当前无软件 Release（未打包、未发，仅保留 `assets-v1`） |
| `AGENTS.md` | Fork 现状快照：版本 4.4.82 未打包且无软件 Release；许可/历史/`update.json` 状态更新；全量基线更新为 **7455 passed / 0 failed / 15 skipped（收集 7470，177.6 s）** |
| `docs/ONEDIR_PACKAGING.md` | 随包许可表补 `NOTICE`（三端构建脚本同传），`LICENSE` 描述改 AGPL-3.0 全文，守卫措辞由两份声明改三份 |
| `docs/PR-REPORT-LICENSE-AGPL-4.4.82-2026-12-22.md` | 初版「不重置历史、不删旧 Release」改为「同日被新决定取代」；表内 `NOTICE` 描述与结尾未打包说明同步，并链接本报告 |
| `docs/PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md`（新） | 本报告；登记进 `docs/INDEX.md` |
| `docs/INDEX.md` | 更新许可证报告行；登记本报告 |
| `docs/fork-deltas-archive.md`、`docs/fork-deltas.md` | R32 追加本段；`scripts/ledger_index.py` 重建索引与时间线 |
| `update.json`（删除） | 移除指向已删旧 Release 的静态兜底清单（4 条 404 资产链接） |
| `tests/test_packaging_keyring_notices.py` | NOTICE 断言改为 `withdrawn` / `repository history was reset`（不再断言「仍按 MIT」） |
| `tests/test_updater.py` | 静态兜底清单守卫改为「文件存在则按原规则校验；当前已按决定移除则跳过」，并注明下次发版恢复后再守门 |

### 未改动

- `pet/` 下运行时代码零改动（版本号仍 4.4.82，`pet/__init__.py` 与 `packaging/dsh-pet.iss` 一致）；更新器对「无 Release」的 404 分支原已存在。
- `android/NOTICE.txt` 仍写「from v4.4.82 onward」，与新口径一致，未改。
- 平台发布工作流（`build-linux.yml` / `build-macos.yml`）未改；本次不推发版 tag。

## 三、性能分析

- **运行期**：无代码路径变化，零性能影响；仅纯文本/文档与打包声明、测试守门调整。
- **更新检查**：无软件 Release 且 `update.json` 移除后，GitHub API 与 CDN 三镜像均返回 404，`updater.latest_release()` 抛 `UpdateSourceUnavailable`，设置页/托盘据实显示「仓库是私有的，或还没有发布过版本」，不伪造版本也不展示死链。
- **仓库体积**：旧历史对象仅本机备份分支保留（不推送），GitHub 端 `main` 只含单条根提交；旧 tag / Release 已删，原 MIT 快照不再由本仓引用提供。
- **素材下载**：`assets-v1` Release 与资产未删，`packs-index.json` 与角色包下载 URL 不受影响。

## 四、实机运行记录

- 2026-12-22 本机（Windows，venv Python 3.11，`QT_QPA_PLATFORM=offscreen`、`CODEBUDDY_SAFE_DELETE_ENABLED=0`）：
  - 定向切片：`tests/test_packaging_keyring_notices.py tests/test_updater.py tests/test_pr_report_discipline.py tests/test_final_cleanup_boundaries.py` → **346 passed / 0 failed**（5.18 s，含新增本报告后的复跑）。
  - 全量并行：`scripts/run_parallel_suite.py` → 371 文件 / 7470 用例，**7455 passed / 0 failed / 15 skipped / 0 errors**（177.6 s；`test_agent_link` 一条崩溃拆分后两半均通过，未产生失败；新增本报告后最终复跑）。
- 静态：`ruff check pet tests scripts` 通过；`git diff --check` 通过；`ledger_index.py --check` 通过（32 轮 / 新增段数见索引）；`bash -n scripts/build_linux.sh scripts/build_macos.sh` 通过。
- GitHub 远端核对（API 实测）：`releases` 仅 `assets-v1`（4 资产：dafeiyu / xiaoke / packs-index / xiaoke 许可）；`matching-refs/tags/` 仅 `refs/tags/assets-v1` → `049a5eb`（新根提交）；`main` 仅 1 条提交（`049a5eb`，0 父提交，原 1231 条历史不再可达）；`license.spdx_id == "AGPL-3.0"`；`/releases/latest` 返回素材 Release `assets-v1`（`tag_name="assets-v1"`，`version_parts` 得 `[0]`，`is_newer` 为 False → 客户端启动/设置页均按「已是最新版本」处理，不提示更新、不展示下载死链）；`update.json` 返回 404，三个 CDN 镜像同样 404。
- 未做：4.4.82 未打包、未发 Release（用户「不需要打包发布」）；未推任何发版 tag。
