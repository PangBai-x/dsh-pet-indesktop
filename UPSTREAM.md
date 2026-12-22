# UPSTREAM · fork 来源与对齐政策

> 上游仓库：`MerZlin/dsh-pet-indesktop`（蓝色大肥鱼桌宠，v4.4.0，MIT）
> 本项目对它是**分叉自养**：上游仅作参考，不跟随更新。

## Remote 布局（本仓库根，工作区里在 `vendor/dsh-pet-indesktop/`）

```
upstream  = https://github.com/MerZlin/dsh-pet-indesktop   ← 只 fetch 做对比，永不 merge、永不 push
origin    = https://github.com/PangBai-x/dsh-pet-indesktop  ← 我们自己的仓库（2026-12-16 起已公开）；只往这里推，只推 main、不推标签
```

- 基座：`v4.4.0` 标签（`59c8bda3`）+ 上游 1 个 update.json 元数据提交（`34d810b1`，即 `upstream/main`）；此后的提交都是 fork 自己的，逐笔记在本仓 `docs/fork-deltas-archive.md`（归档卷）。
- **不推标签（发版 tag 例外）**：本地有 18 个上游 `v*` 标签；另有 `assets-v1` / `desktop-pet` 两个非版本标签（旧自建发布标签 `v4.4.61` / `v4.4.65` / `v4.4.72` / `v4.4.77` 已随旧 Release 删除）。三条 `build-*.yml` 见到 `v*` 标签就会自动构建并发布 Release——所以只有**发版**时才主动推自建 tag，平时一律只推 `main`。
- **永不执行 `git merge upstream/main`**。上游有新修复时：`git fetch upstream` → `git diff upstream/main -- <我们动过的路径>` → 手动摘取需要的补丁。
- **`upstream` 的 push 地址已置为不可用**（`git remote set-url --push upstream DISABLED_never_push_upstream`，2026-12-14），误推会直接被 git 拒。这是**本地 `.git/config` 设置，不入库、不随 clone 传播**——新 clone 或 GitHub Desktop 缓存的那份要自己设一次；纪律本身仍是「永不 push upstream」。

## 改动约束（为"将来还能手动对齐"服务）

- 改动尽量集中在少数模块：`pet/chat/`、`features.py`、设置页、菜单；避免重命名与大改目录结构。
- **每改一处就记一笔**——写进 `docs/fork-deltas-archive.md`（归档卷）里所属的轮次条目末尾（写成 `**R<n> / <日期> 追加：标题**`，不占号；D 编号已冻结在 D190），再跑 `python scripts/ledger_index.py` 刷新目录 `docs/fork-deltas.md`（按模块一句话：改了什么、为什么）。半年后 `git diff` 全是噪音，只有这份清单还能用。**台账随桌宠仓走（R29 / 2026-12-17 起）**：改桌宠只动本仓；插件 / 主仓文档侧改动记 `dsh-pet-suite` 仓的 `docs/pet-suite-changes.md`，不再写这里。
- 版本号方案：`v4.4.N`（2026-12-14 起；此前写作 `v4.4.0-whale.N`，对照 `whale.N` = `4.4.N`）——前两段跟上游，第三段 N 是 fork 序号，每合并一笔功能改动 +1；三段各自是十进制整数、不进位（4.4.99 之后是 4.4.100）。与上游区分靠第三段（上游停在 4.4.0）。
- 保留上游 `LICENSE` 的 MIT 版权与许可声明（`MIT` 硬要求：原样保留在 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节），发布物注明修改来源与上游地址。

## 许可证

上游 [MerZlin/dsh-pet-indesktop](https://github.com/MerZlin/dsh-pet-indesktop) 为 **MIT**
（Copyright (c) 2026 Merzlin），其版权与许可原文保留在仓根 `NOTICE` 与
`THIRD_PARTY_NOTICES.md` 第 0 节（MIT 硬要求，不得删改）。本仓库（鲸鱼娘 fork）的
衍生部分自 **v4.4.82** 起改按 **AGPL-3.0-or-later** 发布（仓根 `LICENSE` + `NOTICE`），
与主仓 `dsh-pet-suite` 一致。v4.4.77 及更早的旧 Release 与旧 tag 已删除，
仓库历史已于 2026-12-22 重置为单条 AGPL 初始提交（用户确认旧版均为自建测试
下载）；上游 MIT 声明仍原样保留。第三方素材与组件（如角色动画素材 CC BY-NC-SA 类、xiaoke 素材包
CC BY-NC-SA 4.0）保留各自许可，不在 AGPL 授权范围内；详见 `THIRD_PARTY_NOTICES.md`。
发布物须随包携带 `LICENSE` / `NOTICE` / `THIRD_PARTY_NOTICES.md` 并注明修改来源与上游地址。
