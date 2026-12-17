# UPSTREAM · fork 来源与对齐政策

> 上游仓库：`MerZlin/dsh-pet-indesktop`（蓝色大肥鱼桌宠，v4.4.0，MIT）
> 本项目对它是**分叉自养**：上游仅作参考，不跟随更新。

## Remote 布局（本仓库根，工作区里在 `vendor/dsh-pet-indesktop/`）

```
upstream  = https://github.com/MerZlin/dsh-pet-indesktop   ← 只 fetch 做对比，永不 merge、永不 push
origin    = https://github.com/PangBai-x/dsh-pet-indesktop  ← 我们自己的仓库（2026-12-16 起已公开）；只往这里推，只推 main、不推标签
```

- 基座：`v4.4.0` 标签（`59c8bda3`）+ 上游 1 个 update.json 元数据提交（`34d810b1`，即 `upstream/main`）；此后的提交都是 fork 自己的，逐笔记在本仓 `docs/fork-deltas-archive.md`（归档卷）。
- **不推标签**：本地的 20 个 `v*` 标签是上游的，三条 `build-*.yml` 见到 `v*` 标签就会自动构建并发布 Release。
- **永不执行 `git merge upstream/main`**。上游有新修复时：`git fetch upstream` → `git diff upstream/main -- <我们动过的路径>` → 手动摘取需要的补丁。
- **`upstream` 的 push 地址已置为不可用**（`git remote set-url --push upstream DISABLED_never_push_upstream`，2026-12-14），误推会直接被 git 拒。这是**本地 `.git/config` 设置，不入库、不随 clone 传播**——新 clone 或 GitHub Desktop 缓存的那份要自己设一次；纪律本身仍是「永不 push upstream」。

## 改动约束（为"将来还能手动对齐"服务）

- 改动尽量集中在少数模块：`pet/chat/`、`features.py`、设置页、菜单；避免重命名与大改目录结构。
- **每改一处就记一笔**——写进 `docs/fork-deltas-archive.md`（归档卷）里所属的轮次条目末尾（写成 `**R<n> / <日期> 追加：标题**`，不占号；D 编号已冻结在 D190），再跑 `python scripts/ledger_index.py` 刷新目录 `docs/fork-deltas.md`（按模块一句话：改了什么、为什么）。半年后 `git diff` 全是噪音，只有这份清单还能用。**台账随桌宠仓走（R29 / 2026-12-17 起）**：改桌宠只动本仓；插件 / 主仓文档侧改动记 `dsh-pet-suite` 仓的 `docs/pet-suite-changes.md`，不再写这里。
- 版本号方案：`v4.4.N`（2026-12-14 起；此前写作 `v4.4.0-whale.N`，对照 `whale.N` = `4.4.N`）——前两段跟上游，第三段 N 是 fork 序号，每合并一笔功能改动 +1；三段各自是十进制整数、不进位（4.4.99 之后是 4.4.100）。与上游区分靠第三段（上游停在 4.4.0）。
- 保留上游 `LICENSE` 与版权声明（MIT 硬要求），发布物注明修改来源与上游地址。

## 许可证

上游 MIT © 上游作者。本项目衍生部分遵循同许可发布，保留声明并在
`THIRD_PARTY_NOTICES.md`（沿用上游文件）追加鲸鱼娘改动条目。
