# PR 报告：桌宠许可证与主仓统一为 AGPL-3.0-or-later（保留上游 MIT 声明，fork 4.4.82）

## 一、问题与决定

用户口径：「桌宠咱们可以改成和主仓一样吗」。

主仓 `dsh-pet-suite` 已于 2026-12-22 切换为 **AGPL-3.0-or-later**；桌宠仓 `vendor/dsh-pet-indesktop`（公开仓库 `PangBai-x/dsh-pet-indesktop`，fork 自 `MerZlin/dsh-pet-indesktop` v4.4.0，MIT）此前仍为 **MIT**。本次把桌宠仓的许可证与主仓统一为 AGPL-3.0-or-later。

**可行的法律依据与约束**：

- 上游 `MerZlin/dsh-pet-indesktop`（v4.4.0）为 MIT（`Copyright (c) 2026 Merzlin`）。MIT 授予「to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense」，**允许再许可**；条件只是「The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software」。
- 因此本仓库可以从 v4.4.82 起按 AGPL-3.0-or-later 发布，但**必须原样保留上游 MIT 的版权行与许可全文**（放 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节，并随桌面包 / APK 分发）。
- **旧 Release 与历史处理（同日更新，初版方案已被取代）**：初次落地时曾按「不重置历史、不删旧 Release」处理；同日用户补充「咱们之前的桌宠没人下载过，都是咱们自己测试下载的，把之前的也改成新协议，或者删掉」→ 已删除 v4.4.61 / v4.4.65 / v4.4.72 / v4.4.77 的 Release 与对应 tag，`main` 重写为单条 AGPL 初始提交（与主仓同口径；本机保留 `backup/pre-agpl-history` 备份分支、不推送）；旧版本不再提供 MIT 副本（已获得 MIT 授权的副本权利不受影响，但用户确认从未有外部下载）。详见 [PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md](PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md)。
- **不在 AGPL 范围内的内容**：角色动画素材（`assets/characters/**`，CC BY-NC-SA 类，仅限个人非商业使用，`THIRD_PARTY_NOTICES.md` 第 2 节）、可下载的 xiaoke 素材包（CC BY-NC-SA 4.0）、其他第三方组件（各自许可）。即：代码按 AGPL 可商用，但内置素材仍不可商用——与主仓 xiaoke 素材的情况一致。已在 `NOTICE` / README 许可段写明。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `LICENSE` | 由上游 MIT 换成 AGPL-3.0 全文（与主仓同一份文本，661 行）；上游 MIT 原文移到 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节保留 |
| `NOTICE`（新） | 仿主仓格式：版权（`Copyright (C) 2026 PangBai-x`）、AGPL-3.0-or-later 声明、§7(b) 保留署名 `PangBai-x/dsh-pet-indesktop`、上游 MerZlin MIT 声明全文、旧 Release（≤ v4.4.77）已撤回且历史已重置的说明、第三方素材不在 AGPL 范围 |
| `THIRD_PARTY_NOTICES.md` | 新增 `## 0. Upstream Project — MerZlin/dsh-pet-indesktop（MIT）`（含 `Copyright (c) 2026 Merzlin` 与 MIT 全文）；第 3 节 lunar-python 的「MIT 许可不兼容」措辞随许可更新；其余节不动 |
| `UPSTREAM.md` | 「许可证」段改写：上游 MIT 保留 + 本仓衍生部分自 v4.4.82 起 AGPL-3.0-or-later + 旧版本 MIT + 第三方素材/组件各自许可 + 发布物随包声明 |
| `README.md` | 「许可证与致谢」段改写；新增 v4.4.82 变更条目 |
| `scripts/build_onedir.ps1`、`scripts/build_linux.sh`、`scripts/build_macos.sh` | `--add-data` 增加 `NOTICE`（与 `LICENSE` / `THIRD_PARTY_NOTICES.md` 一起随包）；ps1 保持 UTF-8 BOM |
| `scripts/export_android_assets.py` | `NOTICE_FILES` 增加 `LICENSE → LICENSE-AGPL-3.0.txt`、`NOTICE → NOTICE-PROJECT.txt` |
| `android/app/build.gradle.kts`、`android/NOTICE.txt` | Gradle 输入登记 `LICENSE` / `NOTICE`；`android/NOTICE.txt` 末尾追加 AGPL 说明 |
| `tests/test_packaging_keyring_notices.py` | `BUNDLED_NOTICES` 加 `NOTICE`；Android 资产清单断言改为 5 项；gradle inputs 断言加 `LICENSE`/`NOTICE`；新增 3 条（AGPL+上游 MIT、THIRD_PARTY 第 0 节、README/UPSTREAM 声明） |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.81` → `4.4.82` |
| `docs/fork-deltas-archive.md`、`docs/fork-deltas.md`、`docs/INDEX.md`、本报告、`AGENTS.md` | R32 追加段（`ledger_index.py` 重建 32 轮 / 245 段）；报告登记；快照更新 |

## 三、性能分析

- **运行期**：零影响——只改许可/声明文本与打包参数，无任何 Python 运行路径改动；不增依赖、不增线程、不增启动步骤。
- **包体**：桌面三端产物 `_internal/` 多一份 `NOTICE`（约 3.8 KB，纯文本）+ `LICENSE` 由约 1.1 KB 的 MIT 变为 34.5 KB 的 AGPL 全文（净增约 37 KB，占 portable zip ~350 MB 的 0.011%，可忽略）；Android APK 资产多 `LICENSE-AGPL-3.0.txt`（34.5 KB）与 `NOTICE-PROJECT.txt`（3.8 KB），并把 `LICENSE` 由 MIT 换成 AGPL。
- **合规可核**：`THIRD_PARTY_NOTICES.md` 第 0 节与 `NOTICE` 均含完整 MIT 文本；桌面三端与 APK 都随包分发（沿用既有「声明必须随包」的机制与测试）。

## 四、实机运行记录

- 2026-12-22 本机（Windows，venv Python 3.11）：`QT_QPA_PLATFORM=offscreen pytest -q tests/test_packaging_keyring_notices.py tests/test_festival.py tests/test_packaging_builtin_characters.py tests/test_final_cleanup_boundaries.py` → **117 passed / 0 failed**（6.60 s）。
- 语法：`bash -n scripts/build_linux.sh`、`bash -n scripts/build_macos.sh` 通过；`scripts/build_onedir.ps1` 语法解析 0 错（BOM 保留）。
- 全量并行：`scripts/run_parallel_suite.py` → 371 文件 / 7466 条用例，**7453 passed / 0 failed / 15 skipped / 0 errors**（176.8 s）。
- 静态：`ruff check pet tests scripts` 通过；`git diff --check` 通过；`ledger_index.py --check` 通过（32 轮 / 244 段）。
- 后续（同日）：删除旧 Release 与 tag、历史重置为单条 AGPL 初始提交；4.4.82 仍未打包、未发 Release（用户明确「不需要打包发布」）；指向旧 Release 的 `update.json` 静态兜底一并移除。完整记录见 [PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md](PR-REPORT-WITHDRAW-OLD-RELEASES-4.4.82-2026-12-22.md)。
