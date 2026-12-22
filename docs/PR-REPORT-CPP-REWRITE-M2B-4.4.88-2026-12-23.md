# PR 报告：桌宠 C++（Qt 6.12）重构 M2b-1——DSH 连接与 HTTP/SSE 桥接、对话窗（fork 4.4.88，2026-12-23）

## 一、问题与范围

M2a（4.4.87）已完成待机动作池、拖拽物理、自动自言自语与设置页。按 `cpp/README.md` 路线图，M2 的剩余部分
（聊天/DSH）拆成 M2b-1（本轮：连接配置 + HTTP/SSE 桥接 + 对话窗）与 M2b-2（文件解读、图片附件、会话自愈）。

本轮目标（用户口径「继续」）：

1. **DSH 连接配置**（`chat.dsh` 嵌套形状与旧 Python `config.json` 同形，便于最后切换导入）：启用 / 地址 / 口令 / 入口。
   未启用时所有 AI 入口显式提示「还没连接 DSH：请先到「设置 → DSH 连接」打开「启用 DSH 原生后端」」——无本地模型回退（红线 7/8）。
2. **协议层**（移植 `pet/chat/dsh_backend.py` 口径）：SSE 增量帧解析、事件映射（token/tool/done/error）、历史投影、地址/入口归一化、HTTP 错误消息提取。
3. **网络客户端**（Qt Network 异步）：`POST /pet/v1/sessions` 解析并缓存入口会话（sessionId / 标题 / 档名 / 角色卡名）、
   `POST /pet/v1/sessions/{id}/messages` 发送最新一条用户文本 + `client_msg_id` 幂等键并消费 SSE、`GET .../messages` 拉历史、
   主动停止、重复发送 JSON `{duplicate:true}`、HTTP 错误与无 `done` 断流显式报错。
4. **对话窗**：标题栏显示连接状态与「档 · 角色 · 会话标题」，转写区显示历史/用户消息/流式回复/工具活动行/错误，
   输入框 Enter 发送、忙时禁用并显示「停止」；托盘与主窗右键「打开对话…」；打开即拉历史（正在回复时不覆盖）。
5. **设置页**新增「DSH 连接」区，保存归一化并实时更新客户端连接（改地址/口令清空会话缓存）。

不在本轮：文件解读、图片附件（多模态发图）、会话缺失自愈（M2b-2）；语音/热键/OCR/报时（M3）；打包发布（M4）。

## 二、修改文件说明

### 新增（`cpp/`）

- `src/core/DshProtocol.h/.cpp`：纯协议工具（无网络依赖，单测固定行为）。
  - `SseFrameParser`：`event:`/`data:` + 空行成帧，CRLF 容忍，注释行丢弃，无 data 帧不产出，跨切片缓冲。
  - `mapSseEvent`：token → Text；tool(call/result) → Activity（参数预览截 120 字加 `…`，失败标注）；done → End(reason)；error → Fail（`DSH 后端错误（code）：message`）；其余 Skip。
  - `parseHistoryMessages`：跳过 tool/空行，附件行追加 `[图片 name]` 占位（纯图行不跳过）。
  - `normalizeBaseUrl`（去末尾 `/`、旧默认 `http://127.0.0.1:3080` 迁移到 `:3001`（D78）、空串回默认）、`normalizeEntry`（小写、默认 `pet-ai`）。
  - `errorMessageFromHttp`：优先解析插件 `{ok:false,error:{code,message}}` 的 message，否则回退响应体（截 300 字）/原因。
- `src/core/DshClient.h/.cpp`：Qt Network 异步客户端（`QNetworkAccessManager`）。
  - 会话缓存按入口；`setConnection` 改地址或口令即清空缓存；`dshNotEnabledMessage()` 统一提示。
  - 流式：`readyRead` 增量喂 `SseFrameParser`（`QStringDecoder` UTF-8 跨块解码）；`Content-Type` 含 json 走 JSON 分支（重复发送 `duplicate` / 错误），否则 SSE；
    done 帧收尾；error 帧/HTTP ≥400/连接失败/无 done 断流 → `streamFailed`；`cancelStream()` → `streamFinished("cancelled")` 不算故障。
  - 请求头：`accept`、`x-pet-client-id: pet`、`x-pet-client-version: 0.4.0`、`authorization: Bearer <token>`（有口令时）；JSON 体与 SSE 流分别设 30s / 600s 超时。
- `src/ui/ChatWindow.h/.cpp`：对话窗（QDialog）。连接状态条、档/角色/会话标题条、`QTextBrowser` 转写区（用户蓝、鲸鱼娘紫、工具活动灰、错误红）、
  `QLineEdit` + 发送/停止按钮、状态栏（空闲 / 正在回复… / 出错）；`appendHistory` 整屏替换、流式增量插入文本。
- 测试（`cpp/tests/test_core.cpp` 新增 6 个用例；`src/main.cpp` 自检新增 9 项）：
  - `dshProtocolSseAndEvents`：SSE 跨切片/CRLF/注释、事件映射（含参数预览截断与错误格式）、地址与入口归一化、历史投影、HTTP 错误消息提取。
  - `dshConfigFieldsRoundTripAndLegacyUrl`：嵌套 `chat.dsh` 读取（旧端口迁移、口令 trim、入口小写）、落盘形状、脏值回退默认。
  - `dshClientFakeServerResolveAndStream`：内置假 HTTP 服务（`QTcpServer`）端到端验证：解析会话（两次请求、请求头）→ SSE 流（2 token + 1 工具活动 + done）→ 会话元数据（标题/档/角色卡）→ 拉历史（缓存会话只发 1 次 GET，投影 2 行）。
  - `dshClientErrorPathsAndDuplicate`：未启用（不发请求、显式提示）；error 帧；HTTP 401（插件中文 message）；无 done 断流（已收到的 token 保留）；重复发送 JSON → `streamFinished("duplicate")`。
  - `chatWindowStreamsAndDisplays`：连接状态/档角色会话标题/发送信号/忙时禁用与停止信号/流式转写/错误行/历史替换。
  - `settingsDialogDshFields`：设置页 DSH 字段归一化后回传。

### 修改（`cpp/`）

- `src/core/Config.h/.cpp`：新增 `chatEnabled`、`dshEnabled`、`dshBaseUrl`、`dshToken`、`dshEntry`；JSON 以嵌套 `chat` / `chat.dsh` 落盘（与旧 Python `config.json` 同形），读取容错。
- `src/ui/SettingsDialog.h/.cpp`：新增「DSH 连接（对话 / AI 能力）」区（提示文字、启用开关、地址、口令密码框、对话入口；未启用时输入框禁用）；`accept` 归一化地址/口令/入口。
- `src/ui/PetWindow.h/.cpp`：右键菜单新增「打开对话…」与 `chatRequested` 信号。
- `src/app/AppController.h/.cpp`：持有 `DshClient` 与 `ChatWindow`；托盘菜单新增「打开对话…」；连接发送/停止/会话元数据/token/活动/结束/失败/历史/操作失败信号；打开对话窗时刷新连接信息并按需拉历史；发送前校验启用状态（未启用保留输入并显示错误）；设置保存后更新客户端连接并在需要时取消旧流。
- `src/main.cpp`：`--self-test` 新增 9 项（DSH 默认配置、保存回读与旧端口迁移、SSE 帧、事件映射、历史投影、HTTP 错误提取、客户端默认态、对话窗渲染）；应用描述保持。
- `CMakeLists.txt`：工程版本 `0.3.0`→`0.4.0`；`find_package` 增加 `Network`；`pet_cpp_core` 增加新源码并链接 `Qt6::Network`。
- `cpp/README.md`：现状、目录、路线图（M2b 拆 M2b-1 ✅ 4.4.88 / M2b-2 待做）、M2b-1 已知限制。

### 文档与版本（桌宠仓）

- `docs/PR-REPORT-CPP-REWRITE-M2B-4.4.88-2026-12-23.md`（本文件，已登记 `docs/INDEX.md`）。
- `docs/fork-deltas-archive.md` R32 追加条目、`docs/fork-deltas.md` 由 `ledger_index.py` 重建。
- `README.md` 变更日志追加 v4.4.88；`AGENTS.md` 状态快照（版本/基线/下一步/报告清单/C++ 行）。
- `pet/__init__.py` `__version__` 4.4.87→4.4.88；`packaging/dsh-pet.iss` 版本号同步（保留 BOM/CRLF）。Python 行为未改。

### 主仓（`dsh-pet-suite`）同步

- `AGENTS.md`、`docs/DEVELOPMENT.md` 配套桌宠快照 4.4.87→4.4.88；`docs/pet-suite-changes.md` 追加 2026-12-23 4.4.88 段。插件版本不变。

## 三、性能分析

- 常驻内存（部署版真实桌面运行采样）：t+6 s 工作集 **57.3 MB** / 私有 **33.7 MB** / 线程 **10**；t+14 s **57.6 MB** / **33.7 MB** / 线程 10。
  较 M2a（55.8 / 33.1 MB / 10 线程）增加约 1.8 MB，来自链接 `Qt6Network.dll` 与常驻的对话窗对象；DOM/转写区为空时不额外占内存。
- 部署目录 **158 MB** 与 M2a 持平（`Qt6Network.dll` 增量很小；FFmpeg 5 个 DLL 仍占约 126 MB，为 M4 打包前的优化点）。
- 网络开销：对话窗打开时最多 1 次 `POST /pet/v1/sessions`（仅首次或改地址/口令后）+ 1 次 `GET .../messages?limit=50`；
  每条消息 1 次 `POST .../messages` SSE 流（无轮询、无后台定时器）；关闭/隐藏对话窗不发请求。
- 转写渲染：流式 token 直接追加到 `QTextDocument` 尾部（不整篇重排）；历史整屏替换仅在拉历史返回且未在回复时发生。

## 四、实机运行记录

实机记录与验证汇总：

| 项目 | 结果 |
|---|---|
| Qt Test（离屏 `pet_cpp_tests.exe`） | **31 passed / 0 failed / 0 skipped**（7991 ms；含 init/cleanup，新增 6 个用例） |
| `--self-test`（源码构建，离屏） | **60 PASS / exit 0** |
| `--self-test`（部署目录，真实 Windows 平台） | **60 PASS / exit 0** |
| 部署目录 | `cpp/build/deploy` **158 MB**（含 `Qt6Network.dll`、Qt 运行时、5 个 FFmpeg DLL、`FFmpeg-LICENSE.txt`）；旧 `deploy`（M1）与 `deploy-m2a` 已清掉 |
| 真实桌面冒烟 | 启动日志：`whale-pet-cpp 0.4.0 启动 | Windows 11 … | Qt 6.12.1`、`配置：… DSH= 未启用`、`主窗已显示 pos= 2035,1037 | 托盘= 可用 | DSH 对话窗就绪`；约 9 秒后由测试方停止，无错误日志 |
| 真实 DSH 插件联调 | 本机 `127.0.0.1:3001` 未运行（`curl /pet/v1/health` 连接被拒），**未做**；协议按插件 `api.ts` 与旧 Python 客户端对齐，由假服务器单测覆盖（解析会话 + SSE token/tool/done + 历史 + 错误路径 + duplicate） |
| Python 侧基线 | `ruff check pet tests scripts` → `All checks passed!`；`scripts/run_parallel_suite.py` → 372 文件 / 7494 用例，**7479 passed / 0 failed / 15 skipped / 0 errors**（189.5 s） |

## 五、结论与下一步

- 文件解读、图片附件上传、会话缺失自愈（404/409 重置映射）未接 → **M2b-2**。
- 对话窗只发纯文本、只拉最近 50 条历史（无上拉分页）；口令明文存 `cpp-config.json`（数据目录与旧版隔离），未接系统钥匙串。
- 与真实 DSH 插件的真机联调待用户启动 DSH 后在对话窗验证（启用开关 + 地址/口令/入口）。
- 下一步：M2b-2（文件解读 → `pet-files`、图片附件、自愈）→ M3（语音 TTS/edge 兜底、全局热键、OCR、报时/节日/一签/主动唤醒）→ M4（打包三端/迁移）。
