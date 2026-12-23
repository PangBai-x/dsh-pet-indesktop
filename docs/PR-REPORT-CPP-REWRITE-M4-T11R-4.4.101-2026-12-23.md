# 桌宠 C++ 重构 PR 报告：M4-T11R——设置窗分类分页 + 对话窗真圆角气泡（4.4.101 / C++ 0.15.1）

| 日期 | 分支 | 版本 | 作者 |
|---|---|---|---|
| 2026-12-23 | main | fork `4.4.101`（C++ 工程 `0.15.1`） | 吴八哥（WorkBuddy Agent） |

## 1. 概要

用户验收 M4-T11 后两条反馈：「**设置页分类好，像重构前那样**」「**AI 对话也不美观，和重构前没法比**」。本轮按重构前 Python 版（`modern_settings_dialog.py` 的侧栏分类骨架 + `chat/modern_styles.qss` 的 phone-shell 视觉）做两处返工：

1. **设置窗**：单页长滚动 `QGroupBox` 堆叠 → **左侧分类导航 + 右侧分页**（常规 / 桌宠行为 / 自言自语 / DSH 连接 / 语音 / 快捷键 / 主动播报 七页），每页大标题 + 白卡片分节，样式对齐重构前的视觉骨架。全部控件与 `accept()` 保存逻辑逐行保留，只重排布局。
2. **对话窗**：`QTextBrowser` HTML 色块气泡 → **widget 真圆角气泡列表**（QLabel + `border-radius` QSS），头部加状态点 + 角色徽标 + 会话行，composer 圆角输入区 + 主题色圆形「发送」按钮；流式回复、活动行、错误卡、附件 chip 全部气泡化；空会话显示空态提示。

旧 Python 版与 DSH 插件未动；主仓零改动。

## 2. 核心特性

| # | 特性 | 说明 |
|---|---|---|
| 1 | **设置窗分类分页**（`SettingsDialog::makePage/makeCard/makeHint`） | `QListWidget#settingsSidebar` 七项（常规/桌宠行为/自言自语/DSH 连接/语音/快捷键/主动播报）→ `QStackedWidget` 分页；每页 `QScrollArea`（内容多的页可滚动）+ `settingsPageTitle` 大标题 + `QFrame#settingsCard` 白卡片（分节标题 + 表单行）；侧栏品牌位「鲸鱼娘 + C++ 桌宠版本」；选中行浅主题底 + 3px 主色左条 |
| 2 | **对话窗气泡列表**（`ChatWindow::addBubble/addRow`） | 消息区 `QScrollArea#chatScroll` + `chatBubbleHost`（VBox 行列表，尾部 stretch）；用户消息**右对齐**中性灰蓝气泡、AI 消息左对齐浅主题底气泡 + `bubbleMeta` 角色名署名；QLabel `RichText` + wordWrap + 最大宽 460px；每行把「署名：正文」存 `transcriptRow` 属性供 `transcriptPlainText()` 聚合 |
| 3 | **流式回复气泡化**（`beginAssistantReply/appendAssistantDelta/finishAssistantReply`） | 开始回复即创建「大肥鱼 · 正在输入」署名的流式气泡，delta 追加正文并同步 transcriptRow；结束时署名复位为角色名、空回复补「（这轮没有返回内容）」；转写行固定「鲸鱼娘：」前缀（与旧版口径/测试契约一致，气泡署名仍自适应角色名） |
| 4 | **头部与 composer** | 头部：`chatStatusDot`（连接绿/断开橙，动态属性 + repolish）+ `chatTitle`（角色名 · AI 对话）+ `chatSubtitle` 连接信息 + `chatSessionLabel` 会话行；composer：`QFrame#chatComposer` 圆角容器包输入框 + 主题色圆角「发送」+ 描边「停止」，工具行「空闲/正在回复…」+ 图片…/朗读/停止朗读；附件标签升级 chip 样式 |
| 5 | **UiTheme 重构** | 删 `userBubbleHtml/assistantBubbleHtml`（QTextDocument 色块时代退役）；`settingsStyleSheet` 新增（侧栏/卡片/标题/hint）；`chatStyleSheet` 重写（气泡/composer/头部/工具按钮全 objectName 化）；`dialogStyleSheet` 底座保留 |
| 6 | **空态与清理** | 空会话居中「和{角色名}聊点什么吧～」，首条消息隐藏、清空转写恢复；`clearTranscript` 只清中间行（emptyLabel/stretch 固定首尾） |

## 3. 修改文件说明

| 类别 | 文件 |
|---|---|
| 重构 | `cpp/src/ui/SettingsDialog.h/.cpp`（分类分页骨架 + 三 helper；控件/保存逻辑逐行保留） |
| 重构 | `cpp/src/ui/ChatWindow.h/.cpp`（QTextBrowser → 气泡 widget 列表；公开 API/信号全部保留） |
| 修改 | `cpp/src/ui/UiTheme.h/.cpp`（删两个气泡 HTML 函数；+`settingsStyleSheet`；`chatStyleSheet` 重写） |
| 版本 | `CMakeLists.txt` → 0.15.1（`test_core.cpp` client-version 断言同步）；`pet/__init__.py`、`packaging/dsh-pet.iss` → 4.4.101（BOM+CRLF 保持） |

## 4. 性能分析

| 项 | 分析 |
|---|---|
| 样式应用 | 设置窗/对话窗 QSS 仍为构造/换主题时一次性 `setStyleSheet`；七页控件一次性构建（窗口打开 ~30ms 级，无感知）；非当前页在 QStackedWidget 中零渲染开销 |
| 气泡渲染 | QLabel 气泡 vs QTextBrowser：少一层富文本布局引擎，长会话滚动更轻；每气泡一个 widget（百条消息 = 百个 QLabel，内存 KB 级/个，与重构前 QFrame 气泡同数量级）；流式 delta 每次全量 `setText`（单条正文 KB 级，微秒级） |
| 转写聚合 | `transcriptPlainText()` 遍历布局读属性（懒聚合，仅测试/导出调用）；流式期间不重复拼接 |
| 内存 | 新增常驻：每条消息 1-2 个 QLabel（QSS 共享，无 per-widget 样式拷贝）；删除 QTextBrowser 后单会话常驻反而下降 |

## 5. 实机运行记录

| # | 项目 | 结果 |
|---|---|---|
| 1 | 六套 Qt Test | **41 / 9 / 12 / 11 / 13 / 11 passed**（`transcriptPlainText` 契约、流式 `lastAssistantText`、朗读按钮刷新、0.15.1 client-version 断言全绿） |
| 2 | 编译 | 重新 configure + Release 全量零 error（`PET_CPP_VERSION` 注入侧栏版本标签） |
| 3 | **离屏截图自检** | 临时 preview 工程三窗 grab：设置窗侧栏 7 分类 + 白卡片分页（常规页 + 主动播报页三卡片）✓；对话窗用户气泡右对齐 / AI 浅主题气泡 + 署名 / 流式「正在输入」/ composer 主题色发送 ✓；小克橙白主题自适应 ✓（截图后临时产物已清理） |
| 4 | 过程修复 | ① `formHost` 预设 QVBoxLayout 致 QFormLayout 安装失败、控件失控叠印（截图暴露）→ 移除预装；② 用户气泡 stretch 边写反 → 右对齐修正；③ 侧栏被 stretch 挤压只显示一半 → 列表占满；④ `finishAssistantReply` 补 `updateReadButtons`（流式结束恢复朗读按钮） |
| 5 | Python 侧 | 本轮零 Python 逻辑改动（仅 `__init__.py` 版本行）；iss BOM+CRLF 复核保持 |

## 6. 已知限制

- 气泡最大宽固定 460px，不随窗口等比缩放（重构前同口径）；会话行/连接信息超宽截断不做省略号。
- 设置窗七页为 C++ 现有功能全集，重构前的「外观 / 菜单 / 更新」页对应能力（菜单布局编辑器、更新卡片等）尚未移植，移植后各归其页。
- 分源配色（live 通知 accents）仍不上气泡（沿 T10 口径）。
- 样式审美待用户真机验收，色值/圆角/间距全部集中在 `ui/UiTheme.cpp` QSS 常量，一行级可改。

## 7. 遗留与下一步

- 用户验收两处返工观感 → 继续按 UiTheme 常量迭代。
- M4-T9-3 Linux/macOS 打包与 CI（前置：平台层真实实现）；T10-9 overlay 单独立项（不变）。
