# PR 报告：桌宠 C++（Qt 6.12）重构 M2b-2——图片附件、文件解读、会话缺失自愈与真实 DSH 联调（fork 4.4.89，2026-12-23）

## 一、问题与范围

M2b-1（4.4.88）交付了 DSH 连接配置、HTTP/SSE 桥接与对话窗；用户随后启动 DSH 并回复「我已经连上 dsh 了，继续吧」。
本轮（M2b-2）按路线图补齐最后一块聊天能力，并用真实插件完成联调：

1. **图片附件**：对话窗拖入图片文件 /「图片…」按钮 / Ctrl+V 粘贴 → 待发送附件（≤5 张、单张 ≤10 MB）→ 发送时逐张
   `POST /pet/v1/sessions/{id}/attachments` 上传，引用随 `messages.attachments` 发出；纯图消息文本兜底「请看看这张图片。」。
2. **文件解读**：拖文本文件到对话窗或桌宠主窗（或「图片…」选文本文件）→ 有界读取 + 拼装「文件清单 + 代码块 + 解读指令」→
   固定发 `pet-files` 入口（D126，插件单列「桌宠·文件识别」会话）→ 流式回复显示在对话窗；超预算/读不出显式提示；
   `file_interpret.enabled` 配置（设置页 DSH 区开关）。
3. **会话缺失自愈**：发消息 / 拉历史遇到 404 或「会话不在 pet 映射中」→ 两段式 `forget-session`（首段无码取 `confirmCode`，
   20 秒内带码重发）→ 清入口缓存 → 重新解析 → 重试一次；仍失败才显式报错。
4. **真实插件对齐**：真机联调发现插件 `POST /pet/v1/sessions` 响应的 `slot` 是 id 字符串（不是对象），M2b-1 取 `slot.name`
   恒为空；改为从 `GET /pet/v1/sessions` 总览补查档名，并按入口分别缓存 标题/档名/角色卡名、切换入口时标题栏同步。
5. **真实 DSH 联调**：用环境变量门控的集成测试对真实插件验证 health、会话解析、历史与一次真实发送（模型回复「收到。」）。

## 二、修改文件说明

### 新增（`cpp/`）

- `src/core/FileInterpret.h/.cpp`：文件解读纯工具——文本后缀白名单（txt/md/json/csv/log/yaml/yml/xml/py/js/ts/jsx/tsx/html/css/sql/sh/bat/ps1/ini/toml/cfg/conf/java/c/h/cpp/go/rs/rb）、
  图片后缀（png/jpg/jpeg/webp/gif）、`interpretInstruction()`、`buildRequest(paths, maxChars=18000)`：顺序有界读取（每文件最多读
  `remaining*4+4` 字节，UTF-8 容错解码）、超预算截断并标注「已截断，超出单次解读预算」、空文本/读失败/预算耗尽记入 `skipped`，
  拼装旧 Python 同格式文本（`本次拖入的文件：…` / `以下文件超出预算，本次未读取：…` / `【文件：名】` 代码块 / 指令）。
- 测试（`cpp/tests/test_core.cpp` 新增 4 个用例 + 1 个门控真实联调用例；`src/main.cpp` 自检新增 4 项）：
  - `dshConfigFileInterpretFlag`：`file_interpret.enabled` 读取 / 落盘 / 脏值回退默认 true。
  - `dshClientImageAttachments`：超 10 MB 同步显式报错且不发请求；空文本 + 1 张图 → 兜底文本 → 解析会话 → 上传（base64/name 校验）→
    `messages.attachments[0].attachment.attachmentId` 引用；3 个请求的顺序与路径断言。
  - `dshClientSessionHealRetry`：假服务器旧会话 404 → `forget-session` 第一段 409 带 `confirmCode` → 第二段带码成功 →
    重新解析新会话 → 重试完成；断言 6 个请求序列、确认码、最终 `finished("completed")`、`failed=0`、token「复活」、缓存更新。
  - `fileInterpretBuildRequest`：后缀判定、单文件拼装/字数、预算截断（15 字）与后续文件 skipped、空文件/不存在不出请求。
  - `dshRealServerProbe`（默认 skip）：设 `PET_CPP_DSH_URL` 才跑；只读 health + 解析 pet-ai + 拉 5 条历史；再设
    `PET_CPP_DSH_SEND=<文本>` 才真的发一条并等待 SSE 完成。
- `src/ui/ChatWindow.*`：新增待发送图片（`addImageFile` / `addImageData` / `clearPendingImages` / `pendingImages`）、
  「图片…」按钮、拖放（`dragEnterEvent` / `dropEvent`，图片→附件、文本→`interpretFilesRequested`、其余提示）、
  `handlePaths` 分类、输入框 Ctrl+V 粘贴剪贴板图片（转 PNG）；`sendRequested(text, images)` 带附件；`clearInput` 同时清附件。

### 修改（`cpp/`）

- `src/core/DshProtocol.h`：新增 `ImageAttachment{name, data}` 与 metatype 声明。
- `src/core/DshClient.h/.cpp`：
  - `sendMessage(text, entry, images)`：校验数量/大小/空图 → 必要时用兜底文本 → 解析会话 → `uploadNextImage` 逐张上传
    （`POST .../attachments`，120 s 超时，解析 `attachment` 引用）→ `startStream` 带 `attachments`；
  - 每入口缓存 标题/档名/角色卡名（`m_titles`/`m_slots`/`m_cards`），缓存命中发消息或拉历史时重新发 `sessionResolved`；
  - `tryHealMissingSession` + `startReset`/`onResetFinished`（两段式 confirmCode）/`finishResetSuccess`/`finishResetFailure`：
    发送与历史两条路径的缺失自愈（历史只重拉一次）；重置失败显式报到 `streamFailed` / `operationFailed("history")`；
  - `startOverviewLookup`/`onOverviewFinished`：POST sessions 的 `slot` 非对象时从 `GET /pet/v1/sessions` 补档名（失败忽略）；
  - `cancelStream` 覆盖流/上传/重置/发送解析阶段；析构中止全部挂起请求。
- `src/core/Config.h/.cpp`：新增 `fileInterpretEnabled`（默认 true），JSON 嵌套 `file_interpret: {enabled}`。
- `src/ui/SettingsDialog.h/.cpp`：DSH 区新增「拖入文本文件时自动解读（pet-files 入口）」开关（随启用开关联动禁用）。
- `src/ui/PetWindow.h/.cpp`：`setAcceptDrops(true)`、`dragEnterEvent`/`dropEvent` 发出 `filesDropped(paths)`。
- `src/app/AppController.h/.cpp`：接线 `filesDropped` → `openChat` + `handlePaths`；`interpretFilesRequested` → `onInterpretFiles`
  （校验开关/连接/忙，`buildRequest`，提示 skipped，发 `pet-files`）；`onChatSend(text, images)`（纯图兜底文本、附件数显示、传附件）。
- `src/main.cpp`：自检新增 4 项（文件/图片分类、请求拼装、待发送图片附件、默认开关）。
- `CMakeLists.txt`：工程版本 `0.4.0`→`0.5.0`，新增 `FileInterpret.*`。
- `cpp/README.md`：现状、目录、路线图（M2b-2 ✅ 4.4.89）、M2b-2 已知限制。

### 文档与版本（桌宠仓）

- 本报告（已登记 `docs/INDEX.md`）；`docs/fork-deltas-archive.md` R32 追加 + `ledger_index.py` 重建/`--check`；
  `README.md` 变更日志 v4.4.89；`AGENTS.md` 状态快照（版本/基线/下一步/报告清单/C++ 行）；
  `pet/__init__.py` 与 `packaging/dsh-pet.iss` 4.4.88→4.4.89（保留 BOM/CRLF）；Python 行为未改。

### 主仓（`dsh-pet-suite`）同步

- `AGENTS.md` / `docs/DEVELOPMENT.md` 配套桌宠快照 4.4.88→4.4.89；`docs/pet-suite-changes.md` 追加本轮段落。插件未改。

## 三、性能分析

- 常驻内存（部署版真实桌面采样）：t+6 s 工作集 **57.5 MB** / 私有 **33.6 MB** / 线程 **10**；t+14 s **57.8 MB** / **33.6 MB** / 线程 10，
  与 M2b-1（57.3→57.6 MB）基本持平；新增的 ChatWindow 附件列表/文件读取仅在交互瞬间占用。
- 部署目录 **158 MB** 不变（未新增运行库；仅链接代码增加）。
- 文件解读：每文件最多读 `remaining*4+4` 字节（预算 18,000 字 → 单文件 ≤72 KB），绝不整文件读入；超出预算后续文件只记名不再打开。
- 图片附件：单张 ≤10 MB、每条消息最多 5 张；上传为一次 base64 JSON POST（服务端上限 10 MB/张），发送时串行上传再发消息。
- 真实 DSH 发送一次（含解析缓存命中后 1 次 POST messages + SSE）：端到端 9.6 s（含模型生成），期间 GUI 线程不阻塞（Qt Network 异步 + 增量 SSE 解析）。
- 会话缺失自愈只在 404/映射缺失时触发，额外 2 次 admin/bindings + 1 次 sessions 解析 + 1 次重发，正常路径零开销。

## 四、实机运行记录

### 真实 DSH 插件联调（本机 DSH 0.3.0 宿主 + pet-suite 0.1.0，监听 `192.168.1.170:3001`）

- `curl http://192.168.1.170:3001/pet/v1/health` → `{"ok":true,"plugin":"dsh-pet-suite","version":"0.1.0","coreReady":true,"rows":["core"],"auth":{"mode":"local-open"},"revision":4,...}`。
- 注意：同一时刻 `http://127.0.0.1:3001` 连接被拒——该 DSH 只绑定了局域网地址；`127.0.0.1` 不可达。桌宠设置里的「DSH 地址」需填
  `http://192.168.1.170:3001`（或让 DSH 同时监听回环地址）。默认仍与旧 Python 版一致为 `http://127.0.0.1:3001`。
- 真实联调测试（`PET_CPP_DSH_URL=http://192.168.1.170:3001`，`pet_cpp_tests.exe dshRealServerProbe`，离屏）：
  - health = `DSH 在线（0.1.0）`；
  - 会话解析：`session=session-ef47bd3c-4c52-491a-89f2-62d0702aae87`，档 = **桌宠c**（由总览补查），
    角色 = **小鲸鱼群聊版 proplus+**，标题 = **桌宠·对话**；
  - 历史拉取 5 行成功（真实插件返回 `attachments/attachmentNames/usage/interrupted` 字段，投影跳过 tool 行正常）；
  - 真实发送 `PET_CPP_DSH_SEND="你好，这是 C++ 版桌宠的连通性测试，回一句「收到」就行。"` → `DSH 发送消息：entry=pet-ai session=… len=30 图片=0` →
    SSE 流完成（`reason=completed`），模型回复 **`收到。`**，总耗时 9.6 s，退出码 0。
- 该轮真实联调同时暴露并修复：插件 `slot` 为字符串导致档名为空（改走总览补查）。

### 构建与测试

| 项目 | 结果 |
|---|---|
| Qt Test（离屏，不设环境变量） | **35 passed / 0 failed / 1 skipped**（6478 ms；跳过项为真实 DSH 门控用例；含 init/cleanup 共 36 项） |
| Qt Test 真实 DSH 门控用例 | **3 passed / 0 failed**（health + 解析 + 历史 109 ms；加发送用例共 9628 ms） |
| `--self-test`（源码构建离屏） | **64 PASS / exit 0** |
| `--self-test`（部署目录真实 Windows 平台） | **64 PASS / exit 0** |
| 部署目录 | `cpp/build/deploy` **158 MB**（`whale-pet-cpp.exe` 时间戳 02:16 后重新部署，含 `Qt6Network.dll`） |
| 真实桌面冒烟/内存采样 | 启动正常（构建 `whale-pet-cpp 0.5.0`；主窗显示、托盘可用、DSH 对话窗就绪；未接 DSH 配置的临时数据目录）；采样后由测试方停止 |
| Python 侧基线 | `ruff check pet tests scripts` → `All checks passed!`；`scripts/run_parallel_suite.py` → 372 文件 / 7496 用例，**7481 passed / 0 failed / 15 skipped / 0 errors**（174.5 s） |

## 五、结论与下一步

- M2b 全部收口（M2b-1 + M2b-2）：桌宠 C++ 版已具备 连接配置 / 对话窗 / 流式回复 / 工具活动 / 历史 / 图片附件 / 文件解读 / 会话自愈，
  并与真实 DSH 插件完成只读与真实发送联调。
- 已知限制：文件解读仅文本类后缀（PDF/Word 等二进制文档不支持）；对话窗只拉最近 50 条；口令明文存 `cpp-config.json`；
  本机 DSH 只监听局域网地址时需在设置里改地址（默认 `127.0.0.1:3001` 与旧版一致）。
- 下一步：**M3**（语音：DSH TTS 主链 + 本地 edge 兜底 QtWebSockets、全局热键 Raw Input、OCR、报时/节日/每日一签/主动唤醒）→
  **M4**（主动识屏/截屏、旧配置全量迁移、三端打包与 CI）。
