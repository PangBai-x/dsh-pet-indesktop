# 桌宠 C++ 重构 PR 报告：M4-T11R2——真机验收六条反馈修复（4.4.102 / C++ 0.15.2）

| 日期 | 分支 | 版本 | 作者 |
|---|---|---|---|
| 2026-12-23 | main | fork `4.4.102`（C++ 工程 `0.15.2`） | 吴八哥（WorkBuddy Agent） |

## 1. 概要

用户真机验收 M4-T11R 后提出六条反馈，本轮逐条修复：

1. **弹弓方向反了、弹道线也反了；松开鼠标弹射出去时会触发打开右键菜单** —— 根因：C++ 版把拉拽矢量写成 `cursor - anchor_cursor`，而旧版 `sprite_slingshot.update_pull` 口径是 **`pull = anchor_cursor - cursor`（往后拉、往前飞）**；fire 与轨迹预览同步翻向。菜单误触根因：瞄准中按住的右键在**发射后松开**，走 Windows `WM_CONTEXTMENU` 弹菜单——加 600ms 发射/取消保护窗。
2. **桌宠设置比重构前少很多东西、分类里的功能也不一致** —— 分类对齐旧版一级域：**常规 / 桌宠行为 / 互动 / DSH 连接 / 功能 / 更新与关于**（快捷键归「互动」、文件识别归「功能」、回复朗读归「DSH 连接」、角色与导入归「桌宠行为 → 显示」，均为旧版口径）。
3. **悬浮在功能上时颜色与背景色一致，视觉效果很差** —— 侧栏 hover 从 `#eef1f6`（与侧栏底 `#f7f8fb` 只差 9/255，旧版注释里修过的同款问题）压深到 `#e2e6ee` + 文字压深；按钮 hover 补浅灰底 `#eef2f9`。
4. **AI 对话没有左侧对话列表、只能显示一个功能的对话、文件解读对话不见了** —— ChatWindow 补左侧会话列表（AI 对话 / 文件识别 / 看看屏幕 / 截图提问，即 DSH 四入口），**各会话独立气泡区**；文件解读回合写进「文件识别」会话（此前本来就进对话窗但混在 AI 转写里看不出）；识屏回合（此前只弹气泡不留记录）也记入「看看屏幕 / 截图提问」会话。
5. **自言自语、点击互动没有图片了** —— 补齐旧版**气泡配图**链路（`self_talk_image_dir/chance/scale` 三键同名移植）：点击/定时自言自语按概率掷骰出**纯图气泡**（旧 `pick_self_talk_choice` 二选一口径），默认池 `assets/big_blue_fat_fish`，设置「互动 → 自言自语」可配目录/概率/大小。
6. **功能名不要瞎改，重构前是什么名字就保持什么名字** —— 右键菜单树整体对齐旧版 `modern-default-v1`：「AI 对话」「桌宠设置」「立即报时」「隐藏桌宠」「厉害了我的鲸」（原「打开对话…/设置…/报时一下/隐藏到托盘/来点趣图」全部改回）；并补齐旧版菜单结构：**播放动画、切换角色（子菜单）、桌宠控制子菜单**（拖动物理/不移动/窗口置顶/开机自启/回到右下角/隐藏桌宠，全接真配置）、**工具与帮助子菜单**（检查更新/GitHub 项目页）、语音报时/节日提醒勾选切换；托盘菜单文案同步。

旧 Python 版与 DSH 插件未动；主仓零改动。

## 2. 核心特性

| # | 特性 | 说明 |
|---|---|---|
| 1 | **弹弓方向修正** | `fireSlingshot`/`paintEvent` 轨迹预览统一改为 `pull = anchorCursor - cursor`（旧 update_pull:295 同式）；形变轴向不变（拉伸轴与拉拽轴共线） |
| 2 | **发射保护窗** | `m_contextMenuSuppressUntilNs`（m_clock 计时 600ms）：`fireSlingshot` 成功与 `cancelSlingshot(resumeDrag=true)` 时设置，`contextMenuEvent` 开头检查——瞄准中按住的右键在发射/取消后松开不再误弹菜单 |
| 3 | **设置域对齐** | 六页重排（旧版域口径）；新增「更新与关于」页（当前版本 + GitHub 项目页按钮 + 手动检查更新入口说明）；配图三项进「互动 → 自言自语」 |
| 4 | **悬停对比度** | settingsStyleSheet：sidebar hover `#e2e6ee`/文字 `#22252b`；dialogStyleSheet：QPushButton:hover 补 `#eef2f9` 底色 |
| 5 | **会话列表** | ChatWindow：`chatSidebar`（QListWidget，四入口）+ `QStackedWidget` 每入口独立气泡宿主（SessionView：host/layout/empty/scroll）；`switchSession(entry)` 切换并按需建视图；`transcriptPlainText()` 聚合当前会话；流式指针跨会话保持有效（delta 由控制器先 `switchSession(m_replyEntry)`） |
| 6 | **识屏会话记录** | AppController vision 分支：回合完成后 `switchSession(entry)` + `appendUserMessage(【看看屏幕】/【截图提问】)` + `appendAssistantMessage(text)`——识屏结果除气泡外进会话记录 |
| 7 | **气泡配图** | `SpeechBubble::showImage`（圆角裁剪绘制 + 白衬边，基准宽 240 × scale%）；PetWindow `maybeShowSelfTalkImage`（掷骰 → 池缓存扫描 png/jpg/jpeg/webp/gif/bmp）；`onSelfTalkTimeout` 与 `triggerClickReaction` 同链路；Config +4 键（`on_top` + 配图三项，knownKeys 52→56） |
| 8 | **菜单树对齐** | 右键菜单：厉害了我的鲸 / AI 对话 / 看看屏幕 / 截图提问 / 播放动画 / 切换角色▸ / 桌宠控制▸（四个勾选开关全接真配置）/ 工具与帮助▸ / 立即报时 / 语音报时✓ / 今日节日 / 节日提醒✓ / 抽支签 / 桌宠设置 / 退出；新信号 `configToggled`/`characterSwitchRequested`/`checkUpdateRequested`/`githubProjectRequested`；Config +`onTop`（窗口置顶切换即时生效，`setWindowFlag` + show） |

## 3. 修改文件说明

| 类别 | 文件 |
|---|---|
| 修改（UI） | `PetWindow.h/.cpp`（弹弓方向 + 保护窗 + 菜单树 + 配图掷骰 + onTop）；`ChatWindow.h/.cpp`（会话列表 + 分入口气泡区）；`SettingsDialog.h/.cpp`（六页域重排 + 配图三项 + 关于页）；`SpeechBubble.h/.cpp`（`showImage` 配图气泡）；`UiTheme.cpp`（hover 对比度 + chat 侧栏样式） |
| 修改（app） | `AppController.h/.cpp`（菜单信号接线 + `onConfigToggled`/`onCharacterSwitch` + 会话切换 + 识屏记录 + 托盘文案） |
| 修改（core） | `Config.h/.cpp`（+4 键）；`LegacyConfigImport.cpp`（knownKeys 52→56） |
| 版本 | `CMakeLists.txt` → 0.15.2（`test_core.cpp` 断言同步）；`pet/__init__.py`、`packaging/dsh-pet.iss` → 4.4.102（BOM+CRLF 保持） |

## 4. 性能分析

| 项 | 分析 |
|---|---|
| 弹弓 | 方向翻向是两次向量减法交换，零开销；保护窗为一次整数比较 |
| 会话列表 | 四会话各一个 QScrollArea+QLabel 列表（QSS 共享）；非当前页零渲染；内存增量 KB 级/会话 |
| 配图掷骰 | 图片池目录扫描带缓存（目录不变不重扫，`m_selfTalkImageDirCache`）；QPixmap 按需加载即抛（不缓存图，单次 <5ms）；气泡尺寸计算 O(1) |
| 菜单 | 菜单树构建仅右键打开时执行（角色列表目录扫描毫秒级）；勾选状态读内存配置 |
| 设置窗 | 六页一次性构建（打开 ~30ms 级无感知）；QStackedWidget 非当前页零开销 |

## 5. 实机运行记录

| # | 项目 | 结果 |
|---|---|---|
| 1 | 六套 Qt Test | **41 / 9 / 12 / 11 / 13 / 11 passed**（0.15.2 断言同步；`petWindowSelfTalkOnTimeout` 显式关配图掷骰锁文本链路；knownKeys 56 断言对齐） |
| 2 | 编译 | 全量零 error |
| 3 | 离屏截图自检 | 对话窗左侧四会话 + 文件识别独立记录 ✓；设置窗「互动」页三卡片（含配图三项）✓ |
| 4 | 打包链 | 部署自检 **99 PASS**（exit 0）；部署目录 **141.1 MB**（0.15.2）；安装包 `whale-pet-cpp-0.15.2-setup.exe` **92.2 MB** |
| 5 | 过程修复 | LegacyConfigImport 键表为 QStringLiteral 包装（首轮 replace 未命中，knownKeys 52≠56 断言暴露） |
| 6 | 真机预览 | 六条修复待用户真机验收（弹弓手感 / 菜单树 / 会话切换 / 配图观感） |

## 6. 已知限制

- 菜单树是旧版 `modern-default-v1` 的**能力交集**：旧版的播放速率/大小/边缘探头/Agent 联动/主动识屏/待办/免打扰/回收内存/天气/网络信息/打开网页版 DeepSeek 等入口 C++ 尚无对应能力，未摆空壳。
- 会话列表是**入口级**（四个 DSH 入口各一），不是旧版的完整历史会话管理（session store / 多会话增删）；「AI 对话」历史回放仍只恢复最近一次。
- 识屏回合的会话记录不含截图本体（只记【看看屏幕】占位行 + 回复文本）。
- 配图出图即纯图气泡（旧版二选一口径），不做「文+图」并列。

## 7. 遗留与下一步

- 用户真机验收六条修复 → 不满意处继续迭代。
- M4-T9-3 Linux/macOS 打包与 CI（前置：平台层真实实现）；T10-9 overlay 单独立项（不变）。
