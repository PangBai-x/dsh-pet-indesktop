# 桌宠 C++ 重构 PR 报告：M4-T11——三界面二次元样式与角色主题色（4.4.100 / C++ 0.15.0）

| 日期 | 分支 | 版本 | 作者 |
|---|---|---|---|
| 2026-12-23 | main | fork `4.4.100`（C++ 工程 `0.15.0`） | 吴八哥（WorkBuddy Agent） |

## 1. 概要

用户裁定：「桌宠右键菜单样式、AI 对话界面样式、桌宠设置样式和以前出入太大，现在的极其不美观。采用二次元风格，配色自适应，比如大肥鱼就用蓝白配色，小克就用橙白配色」。本轮为三处界面（右键菜单 / AI 对话窗 / 设置窗）+ 托盘菜单统一落地**二次元风格 + 角色主题色自适应**：新 `ui/UiTheme`（主题定义 + 三类 QSS + 气泡 HTML），角色素材 `manifest.json` 的 `theme_color` 字段成为主题源头（小克 `#F49B35` 已有，大肥鱼缺省蓝白），未知/导入角色回落蓝白。旧 Python 版与 DSH 插件未动。

## 2. 核心特性

| # | 特性 | 说明 |
|---|---|---|
| 1 | **角色主题色源头**（`CharacterLibrary::themeColor()`） | 加载时从 manifest.json 读 `theme_color`（小克已有 `#F49B35`）；`uitheme::themeForCharacter(id, themeColor, displayName)`：有效色值优先 → 按 id 映射（dafeiyu→`#4a90d9` 蓝白、xiaoke→`#F49B35` 橙白）→ 未知回落蓝白；深一档/浅一档由主色现算（darker 125 / lighter 172），不逐角色手调 |
| 2 | **菜单样式**（`uitheme::menuStyleSheet`） | 白底大圆角卡片（12px）+ 悬停浅主题底 + 选中深主题字 + 淡分隔线；右键菜单与托盘菜单共用一份（托盘菜单同步 `WA_TranslucentBackground` + 无系统阴影）；圆角靠半透明窗体实现 |
| 3 | **设置窗样式**（`uitheme::dialogStyleSheet`） | 浅灰白整窗（`#f4f6fb`）+ 白卡片分组（12px 圆角 + 主色标题）+ 输入控件圆角浅底聚焦主色描边 + 按钮悬停主色描边 + 滚动条主题化 |
| 4 | **对话窗样式**（`dialogStyleSheet` + `chatStyleSheet` + 气泡 HTML） | 消息区白底圆角卡片、输入框聚焦主色描边；**消息气泡化**：用户消息右对齐浅灰蓝底 + 主色署名，AI 消息浅主题底 + 角色名徽标（QTextDocument 支持子集：色块/表格对齐，不用不支持的圆角）；流式回复徽标随主题色；历史回放走同一条气泡链路 |
| 5 | **主题接线与刷新** | `PetWindow::theme()`（素材库 → 主题）；`AppController::currentTheme()`（素材库未加载时按 config 角色 id 推断，启动早期小克不错配成蓝）；保存设置后 `ChatWindow::applyTheme()` 即时刷新；设置窗每次打开按当前角色重建 |
| 6 | **新文件** | `ui/UiTheme.h/.cpp`（约 200 行，纯样式无逻辑）；CMake 登记 |

## 3. 修改文件说明

| 类别 | 文件 |
|---|---|
| 新增 | `cpp/src/ui/UiTheme.h` / `ui/UiTheme.cpp`（主题结构 + 派生 + 三类 QSS + 气泡 HTML） |
| 修改（core） | `CharacterLibrary.h/.cpp`：解析 manifest `theme_color` + `themeColor()` 访问器 |
| 修改（UI） | `PetWindow.h/.cpp`（`theme()` 访问器 + 右键菜单 QSS + 半透明窗体）；`ChatWindow.h/.cpp`（构造收主题 + `applyTheme()` + 消息气泡化 + 徽标主题色）；`SettingsDialog.h/.cpp`（构造收主题 + 整窗 QSS） |
| 修改（app） | `AppController.h/.cpp`（`currentTheme()` + ChatWindow/SettingsDialog 构造传主题 + applySettings 刷新对话窗主题 + 托盘菜单 QSS） |
| 修改（调用点适配） | `main.cpp`（自检 2 处）、`tests/test_core.cpp` / `test_m3b.cpp` / `test_m3b2.cpp` / `test_m3c1.cpp`（构造签名适配，均用蓝白默认主题）；`CMakeLists.txt`（UiTheme 登记 + 版本 0.15.0） |
| 版本 | `pet/__init__.py`、`packaging/dsh-pet.iss` → 4.4.100；`CMakeLists.txt` → 0.15.0（`test_core.cpp` client-version 断言同步） |

## 4. 性能分析

| 项 | 分析 |
|---|---|
| 样式应用 | 三处 QSS 均为构造时一次性 `setStyleSheet`（字符串拼接约 1-2 KB），运行期零重算；气泡 HTML 在消息追加时拼字符串（微秒级） |
| 主题派生 | `QColor::darker/lighter` 每次 `theme()` 调用现算（右键菜单打开时一次）；无缓存必要（调用频率极低） |
| 渲染开销 | QTextBrowser 气泡用 `<table>` 色块，比纯文本行多一层表格布局；对话窗口滚动渲染无感知差异；菜单半透明窗体仅打开期间存在 |
| 内存 | 新增常驻对象零（UiTheme 全为临时字符串）；Theme 结构 KB 级 |

## 5. 实机运行记录

| # | 项目 | 结果 |
|---|---|---|
| 1 | 六套 Qt Test | **41 / 9 / 12 / 11 / 13 / 11 passed**（构造签名适配后全绿；0.15.0 client-version 断言同步） |
| 2 | `--self-test` | **99 PASS / exit 0**（0.15.0，源码离屏） |
| 3 | 打包链 | 部署目录更新 **141 MB**（0.15.0）；ISCC 出 `whale-pet-cpp-0.15.0-setup.exe` **92.1 MB**（exit 0） |
| 4 | 编译 | 重新 configure + Release 全量零 error |
| 5 | Python 侧 | ruff 净；全量并行 **7503 passed / 0 failed / 15 skipped**（152.9s）；纪律测试 **325 passed** |
| 6 | 真机预览 | 待用户实机验收三处样式观感（本轮代码/构建全链已验证；样式审美最终以用户验收为准） |

## 6. 已知限制

- 气泡无圆角（QTextDocument 不支持 `border-radius`，用色块 + 署名行代替）；如需真圆角气泡需改自绘 item delegate，本轮不做。
- 分源配色（live 通知的 accents）仍未上气泡样式（沿 T10 口径）。
- 导入的角色包若无 `theme_color` 则回落蓝白；包作者可在 manifest.json 加 `theme_color` 字段获得专属配色。
- 样式审美待用户真机验收，不满意可按 `ui/UiTheme.cpp` 的 QSS 常量快速迭代。

## 7. 遗留与下一步

- 用户验收三处样式观感 → 不满意处按 UiTheme 常量迭代（改色值/圆角/间距都是一行级改动）。
- M4-T9-3 Linux/macOS 打包与 CI；T10-9 overlay 多宠物单独立项（不变）。
