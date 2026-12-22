# PR 报告：删除运行时上游仓库链接（fork 4.4.77）

> 基线：2026-12-21，桌宠仓 `main`，版本 `4.4.77`（未打包、未发 Release）。承接前一轮 4.4.76 切换角色卡死修复，见 [PR-REPORT-CHARACTER-SWITCH-HANG-4.4.76-2026-12-21.md](PR-REPORT-CHARACTER-SWITCH-HANG-4.4.76-2026-12-21.md)；产品口径见 [README.md](../README.md) 的 v4.4.77 条目。

## 一、问题与取证结论

用户报告「某次打开下载页是上游的仓库」，并追问「直接删除上游连接不是更彻底」。核对结果：

1. **历史确有其事**：`git show e41af94^:pet/updater.py` 显示 4.4.52（2026-12-14）之前 `REPO = 'MerZlin/dsh-pet-indesktop'` 同时管检查更新、CDN 兜底、右键「GitHub 项目页」和角色包素材；那时 `update_settings.open_download_page()` 用的就是 `updater.REPO_URL`（上游仓库）。
2. **主路径已修，兜底没修**：4.4.52 把 `UPDATE_REPO` 拆成本仓库，GitHub API 正常时 `latest_release()` 返回本仓库 Release、下载页指本仓库；但 `update.json` 仍是 fork 时从上游抄来的 v4.4.0 静态清单，`html_url` 与 8 个资产 URL 全指上游。API 限流 / 不通时走 CDN 兜底，仍会把上游发布页带回来。
3. **还有一处直接入口**：右键菜单「GitHub 项目页」经 `context_menus/shared.py` 转发 `updater.REPO_URL`，点击直接打开上游仓库。
4. **处置口径**（用户选定）：删除仓库入口，保留作者署名——右键「GitHub 项目页」改开本仓库；设置页「原作者 @MerZlin」署名链接保留（R30 用户明确要求，MIT 署名）。

结论：不是「检查更新又坏了」，而是历史遗留的兜底清单 + 一个直接入口。按用户意见做彻底收口，不只加跳转守卫。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `pet/updater.py` | 删除 `REPO` / `REPO_URL`；`_TRUSTED_GITHUB_REPOS` 从 `(UPDATE_REPO, REPO)` 收为 `(UPDATE_REPO,)`；新增 `release_page_url(release)`——最后一跳归属校验，只放行 `https://github.com/PangBai-x/dsh-pet-indesktop[/...]`，其余（含旧清单的上游 tag、伪装域名、http）回落 `UPDATE_REPO_URL`。保留 `UPDATE_REPO` / `UPDATE_REPO_URL` / `RELEASE_API` / 三条自有 CDN 地址。 |
| `pet/update_settings.py` | `open_download_page()` 改调 `updater.release_page_url(self.release)`，不再把 CDN 清单的 `html_url` 原样交给浏览器。 |
| `pet/context_menus/registry.py`、`pet/context_menus/shared.py` | 「GitHub 项目页」动作由 `REPO_URL` 改为经 `shared` 转发的 `UPDATE_REPO_URL`；动作 id / 文案 / 菜单布局不变。 |
| `update.json` | 从上游 v4.4.0（8 资产，含已删除的无 Chat 变体）换成本仓库已发布的 v4.4.72（4 资产：setup / portable / linux-x86_64 / macos-arm64），`html_url` 指本仓库 tag；size / sha256 逐字取自 GitHub Release API 的 `assets[]`（API 实测 tag `v4.4.72`，id `490459901`）。 |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 `4.4.76` → `4.4.77`（`.iss` 保留 UTF-8 BOM）。 |
| `tests/test_updater.py` | 新增 `test_release_page_url_never_returns_upstream` 与 `test_static_update_manifest_points_to_the_fork_repo`（清单不得出现上游字符串、所有 URL 过可信校验且指本仓库、setup.exe 带 size/sha256）；原「两个仓库都可信」改为「只认本仓库」；断言 `updater` 不再有 `REPO`/`REPO_URL`；旧上游 URL 夹具改本仓库。 |
| `tests/test_update_feature.py` | 新增：CDN 带回上游 `html_url` 时「打开下载页」仍落本仓库、本仓库 tag 页原样放行；新增右键「GitHub 项目页」动作触发后打开本仓库。 |
| `tests/test_character_packs_page.py`、`tests/test_pack_download.py` | 去掉对已删 `updater.REPO` 的断言 / 把上游 URL 夹具改本仓库（素材清单本就指本仓库）。 |
| `README.md`、`docs/INDEX.md`、`docs/fork-deltas-archive.md` | v4.4.77 变更说明、报告登记、R32 台账追加；`docs/fork-deltas.md` 由 `scripts/ledger_index.py` 重新生成。 |

**未改**：`pet/settings_about.py` 的 `@MerZlin` 署名链接（用户 R30 要求保留）；文档与历史台账里的上游链接（历史叙述，不是运行时入口）；`character_packs_page` 的清单地址（4.4.54 起已是本仓库）。

## 三、性能分析

- `release_page_url()` 只做一次 `urlparse` + 字符串前缀判断，O(len(url))；`open_download_page()` 是用户点击时才走一次的冷路径，不进任何轮询 / 播放热路径。
- `_TRUSTED_GITHUB_REPOS` 从 2 项收为 1 项，`_trusted_https_url()` 的判断次数反而更少；素材清单下载与更新包下载的 URL 校验行为不变（本仓库地址照旧放行）。
- `update.json` 从 8 资产 / 95 行缩到 4 资产 / 55 行，CDN 兜底解析少一半条目；清单只在 GitHub API 拿不到 Release 时读取。
- 无新增后台线程、无新增网络请求、无 Qt 对象生命周期变化；对 4.4.76 的切换角色 AppHang 修复零影响。

## 四、实机运行记录

- GitHub Releases API 实测（2026-12-21）：`https://api.github.com/repos/PangBai-x/dsh-pet-indesktop/releases/latest` → tag `v4.4.72`、id `490459901`、非 draft、4 个资产；`update.json` 的 size / sha256 逐字取自该响应，未手算。
- 本机历史核对：`git show e41af94^:pet/updater.py` 与 `git show e41af94^:pet/update_settings.py` 确认 4.4.52 前下载页确实打开上游；`git show 34d810b:update.json` 确认兜底清单的上游 v4.4.0 来源。
- 受影响切片：`tests/test_updater.py`、`test_update_feature.py`、`test_fork_identity_isolation.py`、`test_menu_layout.py`、`test_sprite_menu_parity.py`、`test_pack_download.py`、`test_character_packs_page.py` 共 **233 passed / 0 failed（36.73 s）**。
- 全量并行 `scripts/run_parallel_suite.py`：369 文件 / 7432 用例 **7419 passed / 0 failed / 15 skipped / 0 errors**（163.2 s）。
- `ruff check pet tests scripts` 净；`git diff --check` 净；`python scripts/ledger_index.py --check` 一致。
- **未打包、未发 Release**；外机升级到含本修复的版本需后续打包发布流程。
