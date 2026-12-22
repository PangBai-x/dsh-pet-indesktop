# PR 报告 · 点击只响不出话 / 角色包页三处 / 托盘角色名（fork 4.4.73）

> **基线**：`95beaae`（docs(pet): 记录 v4.4.72 打包与 Release 发布（R32 追加）+ README 发布链接收回本仓）
> **分支**：`main`　**日期**：`2026-12-21`
> **范围**：实现 5 个文件、测试 3 个文件（新增 13 条用例）、版本 2 个、文档 6 个（含本报告）
> **关联**：本仓台账 R32 追加；点击互动门禁的上一轮见
> [`PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md`](PR-REPORT-TTS-SINGLE-RING-FALLBACK-4.4.70-2026-12-21.md)
> 同日的 4.4.70/4.4.71（本轮不涉及插件，主仓零改动）。

## 一、核心特性

用户口径（2026-12-21，五条原文，顺序照抄）：

> 1、点击桌宠为什么点击只有音效和动作不会自言自语了，这会儿又恢复了。
> 2、角色下载完成后，不要再显示下载按钮了
> 3、如果同时有两个角色在下载，如果其中一个下载完成后，页面好像是刷新了一下，另一个角色的下载进度条就没了
> 4、系统托盘-切换角色的角色名为什么是shenshen，这里应该和桌宠右键-切换角色里的角色名一致，首次安装改名已经叫海沫了。
> 5、角色下载完成后名字都表情角色包，不是角色包的名字

逐条结论：

| # | 现象 | 根因 | 本轮处置 |
|---|------|------|----------|
| 1 | 点桌宠只有音效和动作，没有台词；过一阵又好了 | **不是偶发**。日志对得上：07:43:42 设置页进程起来 → 之后几十次点击只有点击音效；08:15:49 设置页保存关闭 → 之后每次点击都跟着一条语音合成。设置页打开期间气泡被整体抑制（上游 `9fcbe04`「设置期间暂停气泡」，v4.4.0 即如此），`bubble_blocked()` 把这个抑制位也当成拦**点击回应**的理由 | 点击回应不再受设置页抑制位拦截；飞行态照拦；周期自言自语 / 提醒 / 审批照旧被抑制 |
| 2 | 装完的包还挂着下载按钮 | `_on_loaded()` 不管装没装都给每张卡建一个 `_Downloader` 并挂上按钮；装完重铺后还是一个**能点**的新按钮 | 已装好 → 不给下载按钮；桌宠还没在用的换成「使用这套」 |
| 3 | 两个包同时下载，一个装完后另一个的进度条没了 | 装完会整段重建「可下载」区块并给每个包现做新下载器；另一个包的线程还在跑，但它的卡片被销毁，新卡片上是全新的按钮和静态信息 | 下载器跨重铺存活：进行中的下载器被续用，进度条与「下载中 x/y MB（n%）」画回新卡片，按钮保持不可点 |
| 4 | 托盘「切换角色」显示 `shenshen`，右键菜单显示「海沫」 | 托盘那段（`AppShell._build_tray`）是另写的一份，条目文字直接用角色 id；右键走 `build_character_menu` 的「别名优先」 | 两处共用 `character_menu_label()`（别名优先）；托盘弹出前重查别名，重命名后不用重建托盘 |
| 5 | 已安装的包名字都叫「标清角色包 · x.y.z」 | 标题模板 `f"{quality}角色包 · {version}"` 根本没带包名 | 标题改成「角色名 · 包名」；包名取安装凭证里的压缩包名，去掉扩展名和结尾尺寸段 |

## 二、修改文件说明

### 实现

- `pet/window_alerts.py`：新增 `click_response()`（线程内上下文标记）与 `click_response_active()`；新增 `self_talk_blocked(host, sprite=None)`——点击回应链内只看飞行态，其余时刻与 `bubble_blocked()` 逐字一致；`show_self_talk_text()` / `show_random_self_talk()` 的门禁改读它；`show_click_self_talk()` 的落地那一下包进 `click_response()`。模块 docstring 补「点击回应是唯一例外」。
- `pet/overlay_shell.py`：`_SpriteSelfTalkHost` 与 `OverlayShell` 各自的 `_show_self_talk_text()` / `_show_random_self_talk()` 四处门禁由 `self._bubble_blocked()` 改读 `window_alerts.self_talk_blocked(self)`（overlay 宿主不走 `window_alerts` 的同名函数，必须逐处改）。`show_bubble()` 那类普通气泡不动。
- `pet/context_menus/shared.py`：抽出 `character_menu_label(cfg, character_id, *, base_name=None)`；`build_character_menu()` 改用它（行为不变）。
- `pet/app.py`：托盘主菜单「切换角色」条目改用 `character_menu_label()`；角色显示名（要读盘）只在建菜单时算一次存进 `char_actions`，`sync_tray_checks()`（弹出前）只重查别名并 `setText`；多窗时每窗子菜单的条目同样改名。
- `pet/character_packs_page.py`：
  - `_Downloader`：新增 `started` 信号、`running()`、`target`、`replay(card)`；`button()` 在按钮已随旧卡片销毁时按当前状态现做一个；进度回报收进 `_report()`（记 `_last_progress` + 发两个信号）；`_on_done()` 先翻 `_running` 再回调。
  - `_DownloadSection`：新增 `config` / `on_used` 两个入参、`_live`（目标目录 → 进行中的下载器）、`_remember_download()` / `_live_downloader()` / `_add_use_button()` / `_use()`；`_on_loaded()` 改成「续用进行中的下载器 → 已装则无下载按钮 → 否则新建下载器」，徽标按 当前使用 / 已选择 / 已安装 / 未安装 四态。
  - 数据侧：`installed_packs()` 新增 `current_character` 入参与 `active` / `in_use` / `archive` / `pack_name` 四个字段；新增 `_receipt_doc()`、`_strip_archive_size()`、`pack_name()`、`pack_badge()`、`pack_title()`、`_pack_character_id()`、`current_character_of()`、`_progress_text()`；`_receipt_sha()` 改走 `_receipt_doc()`。
  - `_on_use_clicked()` 新增 `current_character` 入参并返回是否写成；成功后的按钮文字按「包属于当前角色 / 属于别的角色」分流。
  - `build_content()`：已安装卡片标题用 `pack_title()`、徽标用 `pack_badge()`，版本与画质挪到信息行；「使用这套」成功后两段一起重画。

### 测试

- `tests/test_click_self_talk_settings_open.py`（新建，7 条）：legacy 宿主设置页抑制位下点击照常冒泡、周期自言自语照旧被抑制、调用返回后门禁复原；绑定台词分支同口径；没开设置页时行为不变；飞行态照拦；宿主抛异常后标记复原；overlay 壳同样两条。
- `tests/test_process_service_identity.py`（+2）：托盘条目与右键菜单逐字一致且勾选态仍按角色 id；重命名后不重建托盘、弹出前名字跟上。
- `tests/test_character_packs_page.py`（+4，辅助函数 `_write_pack()` 加 `name` 入参）：已装的包没有下载按钮、未装的照旧有；两个包并发下载、一个装完后另一个的进度条 / 进度文字 / 不可点按钮都在，装完后从进行中清单摘除；已安装卡片标题为「角色名 · 包名」且信息行带版本；「当前使用」要求桌宠当前就是这个角色。

### 版本

- `pet/__init__.py`、`packaging/dsh-pet.iss`：`4.4.72` → `4.4.73`（**未打包**）。

### 文档

- 新建本报告；`docs/fork-deltas-archive.md` R32 追加一段；`docs/fork-deltas.md` 由 `scripts/ledger_index.py` 生成；`docs/INDEX.md` 登记本报告；`README.md` 版本说明加 4.4.73；`AGENTS.md`「Fork 现状快照」。

### 未改动（故意）

- `pet/window.py`（行数预算内，点击路径本身没有问题，问题在门禁）；`pet/modern_settings_dialog.py`（行数预算，页面本体在独立模块）；`pet/catalog.py` 的 `character_display_name()`（右键菜单的取名口径不动，托盘只是改成与它一致）。
- 「可下载」卡片的标题仍是清单里的压缩包名原样（早先口径「名字直接显示拉取到的压缩包的名字」，有用例守着）；去尺寸只用在「已安装的角色包」的新标题上。
- 「使用这套」的语义不变：只写活动包指针（重启后生效），不切换桌宠角色。

## 三、实现要点

**1. 点击回应放行——用线程内标记，不给宿主方法加参数。** 自言自语的落地口有三个宿主实现（legacy `PetWindow` 的薄委托、overlay 壳的 sprite 版、子宠 `_SpriteSelfTalkHost`），测试替身里还有 `lambda: shown.append(1) or True` 这种无参写法。给 `_show_self_talk_text()` / `_show_random_self_talk()` 加 `user_initiated=` 要连带改一批替身，而放行只需要在 `show_click_self_talk()` 那一串同步调用里有效。所以用一个 `threading.local()` 标记 + `contextmanager`：进入置位、退出（含抛异常）复原；门禁函数 `self_talk_blocked()` 在标记有效时只看 `sprite_in_flight()`。它不是宿主状态，不落盘、不跨线程，点击链外的一切照旧。

**2. 托盘取名——同一个函数，读盘的部分只做一次。** `character_menu_label()` 是右键与托盘的唯一取名口径。`catalog.character_display_name()` 要走活动指针 → 解析包索引 → core 闭包复核，实测装了包的角色 6.4 ms/次；托盘菜单在 `_build_tray` 时建好，弹出前跑 `sync_tray_checks()`。如果弹出前重算整个名字，每次弹托盘都要付「角色数 × 6 ms」。所以建菜单时把显示名算好存进 `char_actions`，弹出前只做别名字典查找（`base_name` 透传进去就不再读盘）。重命名（右键「重命名当前角色…」）只改别名，这条路径被完整覆盖。

**3. 下载器跨重铺存活。** 一个 `_Downloader` 对应一次下载线程，卡片只是它当前的落点。`_DownloadSection._live` 按「目标目录」记进行中的下载器（`started` 信号在 GUI 线程发，登记是同步的）。重铺时 `_live_downloader(target)` 取到且 `running()` 为真就续用：它的按钮加进卡片布局后是卡片的子控件，会随旧卡片被 `deleteLater` 带走，所以 `button()` 用 `shiboken6.isValid` 判断、坏了按当前状态现做（下载中 =「下载中…」不可点）；`replay(card)` 用 `_last_progress` 把进度文字和进度条画回去。`_on_done()` 先把 `_running` 翻回来再回调——重铺是在回调里发生的，这样重铺时能把刚收尾的那一个识别出来并摘除。

**4. 包名与「当前使用」。** 包名顺序：安装凭证里的压缩包名（去扩展名、去结尾尺寸段 `-\d+x\d+$`；老分件命名 `<id>-<版本>-<变体>-<WxH>.<分件>` 先去分件尾）→ 包索引的 `name`（等于角色 id 的不算名字，dafeiyu 包的 `name` 就原样写着 `shenshen`）→ 角色 id。「当前使用」从「指针指向它」收紧为「指针指向它 **且** 桌宠当前就是这个角色」：`active.json` 只决定一个角色用哪个版本，不选角色——给 xiaoke 点过「使用这套」后指针在，但桌宠还是海沫，此时标「当前使用」是在说假话。新增第三态徽标「已选择，切到这个角色后生效」，「使用这套」成功后的按钮文字也按这个分流。

## 四、性能分析

本机实测（`timeit.repeat`，5 轮取中位；真实数据目录只读）：

| 调用 | 耗时 | 说明 |
|------|------|------|
| `bubble_blocked(host)`（改前自言自语的门禁） | 0.105 µs | 基线 |
| `self_talk_blocked(host)`（改后，非点击链） | 0.442 µs | 多一次 `threading.local` 属性读；每次点击 / 每次周期自言自语各一次 |
| `click_response()` 进入 + 退出 | 0.98 µs | 每次点击一次 |
| `catalog.character_display_name('shenshen')` | 0.58 ms | 内置角色，无活动指针 |
| `catalog.character_display_name('xiaoke')` | 6.4 ms | 走活动指针 → 解析索引 → core 闭包复核（读盘） |
| `catalog.list_available_characters()` | 0.56 ms | 建托盘菜单时一次（原有） |

- 点击链每次点击合计多 **约 1.4 µs**，纯内存，无新增系统调用 / 磁盘 / 线程。
- 托盘：建菜单时每个角色多一次 `character_display_name()`（右键菜单每次打开本来就付同样的钱，托盘此前没付）；弹出前的名字刷新**不读盘**，每个角色一次字典查找 + `setText`。初版曾在弹出前重算整个名字，实测后改成现在这样。
- 角色包页：重铺时每个进行中的下载器多一次 `isValid` 与 `replay`（两个 `setText` / `setValue`），微秒级；没有新增轮询或线程。

## 五、实机运行记录

本机（Windows 11，源码运行，桌宠 `python -m pet --slot 0`，legacy 单窗拓扑）。**全程只读**：没有结束或重启运行中的桌宠，没有打开会写盘的入口，没有联网拉清单，没有调付费接口。

**1. 第 1 条的日志时间线**（`%APPDATA%\dsh-pet-standalone\pet-15096.log`）：

- 07:43:24 桌宠启动；07:43:42 设置页进程启动（`--settings --instance slot-0`）。
- 07:46:19–07:47:13、08:00:17–08:00:21：几十次点击，每次只有 `播放音效 …Ya1… caller=window.py:3256` 与 `…Ya2… caller=app.py:4726`，中间没有任何语音合成记录。
- 08:07:04：`独立设置进程已在运行，不重复拉起`（此时设置页还开着）。
- 08:15:49 `config-slot-0.json` 落盘（设置页「保存并退出」）；08:15:46 起的每次点击后面 3–5 秒都跟着一条 `语音来源：改用「edge」出声…`（点击台词的合成请求）——「这会儿又恢复了」。
- 旁证：`config-slot-0.json` 里 `self_talk_enabled=false`，周期自言自语本来就关着，这台机器上只有点击才会出话。

**2. 第 4 条的两份取名**（配置副本放进临时目录，生产同款 `route_settings_config(Config(instance_id="slot-0"))` 视图）：

- 改前：托盘 `shenshen` / `xiaoke`（直接用 id）；右键 `海沫` / `小克`。
- 改后：`character_menu_label()` → `海沫` / `小克`；`build_character_menu()` 条目 `['海沫', '小克']`，勾选 `海沫`。

**3. 第 2 / 3 / 5 条的真实数据渲染**（`PET_PACK_DIR` 指向真实 `characters/`，清单取仓库里的 `packs-index.json`，渲染前后对目录做全量列举比对）：

```
[已安装的角色包]
   海沫 · dafeiyu-2.0.0   | ● 已安装                       | 106 段动画 · 约 1416 MB · 版本 2.0.0 · 标清角色包 | 按钮=[('使用这套', True)]
   小克 · xiaoke-1.0.0    | ○ 已选择，切到这个角色后生效   | 14 段动画 · 约 102 MB · 版本 1.0.0 · 标清角色包 | 按钮=[]
[可下载]
   dafeiyu-2.0.0-640x360.zip  | ● 已安装                       | 共 1419 MB · 106 段动作 · 640×360 · 已安装 | 按钮=[('使用这套', True)]
   xiaoke-1.0.0-640x360.zip   | ○ 已选择，切到这个角色后生效   | 共 102 MB · 14 段动作 · 640×360 · 已安装 | 按钮=[]
真实目录未被改动: True
```

两个已装好的包都没有下载按钮；xiaoke 的指针在而桌宠是海沫，所以不再标「当前使用」。第 3 条的并发场景无法在不写盘的前提下在真实目录上重演，由用例 `test_rerender_keeps_the_other_downloads_progress` 用受控的假下载 / 假安装覆盖（先红后绿）。

**4. 顺手查到、本轮没改的事实**（如实登记，见「七」）：`shenshen` 没有活动指针，桌宠播的是内置素材，下载的 dafeiyu 2.0.0 包目前没在用；未路由的 slot 配置读不到全局别名（`Config(instance_id="slot-0").character_alias("shenshen")` 是空串），生产路径都走路由视图所以不受影响。

## 六、测试与验证

- **先红后绿**：第 1 条 7 条新用例先跑 6 红 1 绿（缺 `click_response_active`、点击返回 False）；第 4 条 2 条先红（托盘文字是 id）；第 2/3/5 条 4 条先红（装完仍有可点的 `下载（100 MB）`、另一个包的信息行被打回 `共 100 MB · 14 段动作 · 640×360`、标题是 `标清角色包 · 2.0.0`、`installed_packs()` 没有 `current_character`）。修复后逐条转绿。
- **断言有效性**：把托盘那段临时改回直接用 id → `test_tray_character_labels_match_context_menu` 变红，还原后转绿。并发用例的「前提」断言（装完之前 bbb 的进度条在 50%）保证它不是在空卡片上通过。
- **写用例时踩的坑（都已在用例里修掉）**：`QMenu()` / `QSystemTrayIcon` 作为临时对象不留住引用会被 PySide6 回收，子菜单随之 `already deleted`；`_RegistryLoader` 的后台线程在用例里必须按掉（它失败回报会把「可下载」整段换掉）；`_write_pack()` 原先写死 `name="深深"`。
- **相关家族**：气泡门禁 / 自言自语 9 个文件 **242 passed**；托盘与菜单 13 个文件 **321 passed**（含新 2 条）；角色包页 **28 passed**（24 原有 + 4 新增）。
- `ruff check pet tests scripts` 净。
- 全量并行 `scripts/run_parallel_suite.py`：全量并行 `scripts/run_parallel_suite.py`：368 文件 / 7417 用例 **7402 passed / 0 failed / 15 skipped / 0 errors**（169.8 s）。执行顺序如实记：这一轮全量跑在数字回填**之前**（当时文档里写的是第一轮的 171.0 s / 7400 passed）；回填只改了文档里的数字，随后复跑 `tests/test_pr_report_discipline.py` + `test_ci_workflows.py` + `test_architecture.py` **365 passed**、`ruff check pet tests scripts` 净、`python scripts/ledger_index.py --check` 一致。

## 七、已知限制与后续

1. **未打包、未发 Release**；运行中的桌宠要重启才吃到这五处改动（本轮没有动它）。
2. **行为变化**：设置页开着时点桌宠会冒泡（约 3 秒），气泡是置顶窗，可能短暂盖住设置界面。这是有意的取舍——用户亲手点出来的回应不该被吞掉；周期自言自语与各类提醒仍被抑制。
3. **「可下载」卡片标题仍带尺寸**（`dafeiyu-2.0.0-640x360.zip`）：按早先口径「显示压缩包的名字」没动；用户这次说的「640*360 这种尺寸可以不显示」只落在已安装卡片的新标题上。要不要连这里一起去掉，等用户定。
4. **新装的角色不会立刻出现在托盘「切换角色」里**：弹出前只刷新名字，不重查角色清单（重查要读盘）。换角色 / 开关子宠会重建托盘，重启也会。这是改前就有的行为。
5. **非内置角色没点过「使用这套」时，托盘切换会失败**（素材目录没有活动指针就不解析，上游既有的「不按版本号猜包」）：`switch_character()` 会先把角色写进配置再报「切换角色失败」。本轮没改语义，只在「使用这套」的按钮文字和徽标上把下一步说清楚。建议的顺序仍是：先「使用这套」，再托盘切换。
6. **设置页不随托盘切换自动刷新**：「当前使用」是渲染时按 `dialog.config` 的角色算的，托盘换了角色要重开设置页才看到新状态。
7. 早先留在台面上的问题（未动，等用户裁定）：三份真实配置里剩下的不可读旧键是否按白名单一次性清理。

## 八、风险与回滚

- **点击放行**：只放「点击回应」这一条链，且放行标记是线程内的；最坏情况是设置页开着时点击冒出的气泡盖住设置界面几秒。回滚 = 还原本提交里 `window_alerts.py` / `overlay_shell.py` 两处（其余改动互相独立）。
- **托盘取名**：改的只是条目文字，`switch_character(cid)` 传的仍是角色 id；有用例钉住「名字变了勾选态仍按 id」。
- **角色包页**：`_live` 只增不减的风险点在「线程起了但永远不回报」——`_on_done()` 一定翻 `_running`（成功 / 失败都发 `done`），重铺时 `running()` 为假即摘除。安装 / 下载 / 校验的磁盘逻辑一行没动。
- 整体回滚：revert 本提交即可，没有数据迁移、没有配置键变更。
