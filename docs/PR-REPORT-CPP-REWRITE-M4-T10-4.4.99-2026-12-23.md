# 桌宠 C++ 重构 PR 报告：M4-T10——7 项周边功能移植（4.4.99 / C++ 0.14.0）

| 日期 | 分支 | 版本 | 作者 |
|---|---|---|---|
| 2026-12-23 | main | fork `4.4.99`（C++ 工程 `0.14.0`） | 吴八哥（WorkBuddy Agent） |

## 1. 概要

用户裁定：「上面7点都做」——把旧 Python 版有、C++ 重构版尚未移植的 7 项周边功能全部补齐（第 9 项 overlay 拓扑评估后推迟，见 §6）。7 项：开机自启、桌面通知、趣图弹窗、弹弓彩蛋、文件投喂、live 桌宠半表达侧、角色包管理、自动更新器（实际 8 项功能点，弹弓含扔蛋彩蛋）。旧 Python 版与 DSH 插件未动。

## 2. 核心特性

| # | 特性 | 说明 |
|---|---|---|
| 1 | **开机自启**（`platform/AutoStart.*` + win 实现） | HKCU `...\CurrentVersion\Run`（QSettings NativeFormat，免管理员）；值名 `whale-pet-cpp` 按变体隔离，与旧 Python 变体互不覆盖；命令 `cmd /c start "" /D "<exe目录>" "<exe>"`（先切工作目录）；启动时 `cleanupStaleEntries()` 清理指向已删除目录的失效项（含 10 个历史变体值名）；**系统自启配置是唯一真相**（不进 config.json）；设置页「通用」分组开关（enable 回读验证，失败显式提示）；Linux/macOS 显式失败桩 |
| 2 | **桌面通知**（`ui/NotificationPopup.*`） | 右下角自绘气泡（frameless+置顶+不抢焦点+半透明深色圆角，68px 高 / 16px 边距 / 10px 堆叠间距，同 Python 口径）；`AppController::systemNotify(title, message, onClick, durationMs)`（存活列表 + 堆叠重排 + 关闭摘除）；首个使用场景：自启失效清理完成通知 |
| 3 | **趣图弹窗**（`ui/FunImageWindow.*`） | 「厉害了我的鲸」frameless 置顶半透明白卡片（圆角 16）+ 图片 + 关闭/全部关闭；可拖拽、级联堆叠（`(n%7)*24` 居中偏移）、开新窗唤回旧窗前台；图片目录失效回退内置 `big_blue_fat_fish`；右键菜单「来点趣图」入口（`menu_easter_egg_enabled` 开关，默认开）；打包脚本素材清单含 big_blue_fat_fish 图片 |
| 4 | **弹弓彩蛋 + 扔蛋**（`Physics.*` 5 函数 + PetWindow 瞄准会话） | 拖拽中右键进瞄准（角色定锚不动）；再右键取消就地恢复拖拽；Esc 取消回锚点（grabKeyboard 保证）；松左键发射（拉拽方向 × `slingshotSpeed` ease-out，不足最小距离按取消）；瞄准 UI：橡皮带（105 alpha）+ 0.8s 抛物线轨迹预览（150 alpha 渐变、半径 2.8→1.45）+ 各向异性形变（拉伸轴投影 widget 轴）；发射走既有 Thrown 通道并 arm **扔蛋彩蛋**（飞行中整帧旋转头随速度方向：空中阈值 150 / 贴界 780 防抖，落地停稳兜底回正）；普通手动甩出不触发（旧版口径） |
| 5 | **文件投喂**（`core/Feeding.*`） | 拖文件到桌宠 = 统计（`file_eaten_stats.json` 同格式同路径，history 上限 50）+ 带预算扫描（文件数 20000 / 墙钟 2s，逐目录查钟，截断如实标记——大目录不再冻住 GUI）+ 吃动画（优先 吃Token/大口吃零食/偷吃零食被抓住 → 关键词 吃/eat/啃 → 随机兜底）+ 气泡文案（「啊呜～吃掉 X（Y），累计…」+ 副标题「放心，只是做个样子，文件没有删除或移动哦」）；文件保持不动；随后接既有解读询问链（旧 interpret_offer 接缝位置一致） |
| 6 | **live 桌宠半表达侧**（`core/LiveRelay.*` + DshClient live 三接口） | 3s 轮询三窗（`live:<房>:p0/p1/p2`），**轮询即在线心跳**（自带 `x-pet-client-id`）；seq 游标增量（首轮只定位尾部不回放）；仲裁 礼物 P0 > 主人 P1 > 弹幕 P2 同级 FIFO；呈现 = 头顶气泡（来源徽标前缀）+ 朗读投喂（speak 门）；D69 p2 弹幕合并窗（3 条 / 2s，插件 presentation 可覆盖）；**聊天窗不动（红线 6，本地零回写）**；呈现归桌宠、配置归插件（`GET /pet/v1/live/status` fail-soft 保持上次值） |
| 7 | **角色包管理**（CharacterLibrary / SettingsDialog 扩展） | 「导入角色包…」：选目录 → 校验 `videos/manifest.json` → 包名（根 character.json → manifest → 目录名）→ 拷到 `<dataDir>/characters/<id>`（重名显式拒绝）→ 重载下拉；`CharacterLibrary::load` 优先 `<userDataDir>/characters/<id>` 回退内置；角色下拉双目录扫描（内置 + [导入] 标记）；保存后重启生效 |
| 8 | **自动更新器**（`core/Updater.*`） | GitHub API `releases/latest` 优先 + `update.json` CDN 三源兜底；版本比较按段数字；**trusted URL（只认 https://github.com/PangBai-x/dsh-pet-indesktop/，上游仓库/CDN 直链一律拒绝）**；「打开下载页」归属校验（CDN 旧清单的 html_url 一律回本仓库页）；下载 → SHA-256 校验 → Inno 静默安装（/DIR=当前 exe 目录）→ 退出桌宠；**缺 size/SHA-256 显式停机不静默**；托盘「检查更新…」+ 启动 15s 自动检查（`auto_update_enabled` 默认关）+ 设置页开关 |

Config 新键 2 个：`menu_easter_egg_enabled`（默认 true）/ `auto_update_enabled`（默认 false）；`legacy::knownKeys` 同步 52 键。

## 3. 修改文件说明

| 类别 | 文件 |
|---|---|
| 新增（平台层） | `cpp/src/platform/AutoStart.h`、`platform/win/AutoStart.cpp`、`platform/linux/AutoStart.cpp`（桩）、`platform/macos/AutoStart.cpp`（桩） |
| 新增（UI） | `cpp/src/ui/NotificationPopup.h/.cpp`、`cpp/src/ui/FunImageWindow.h/.cpp` |
| 新增（core） | `cpp/src/core/Feeding.h/.cpp`、`cpp/src/core/LiveRelay.h/.cpp`、`cpp/src/core/Updater.h/.cpp` |
| 修改（core） | `Config.h/.cpp`（2 新键）、`Physics.h/.cpp`（弹弓 5 函数 + 扔蛋常量）、`CharacterLibrary.h/.cpp`（load 加 userDataDir 搜索位）、`LegacyConfigImport.cpp`（knownKeys +2）、`DshClient.h/.cpp`（live 三接口 + 3 信号 + 独立 reply 槽） |
| 修改（UI） | `PetWindow.h/.cpp`（弹弓瞄准会话 + 扔蛋旋转 + playEatingAnimation + 趣图菜单项 + userDataDir）、`SettingsDialog.h/.cpp`（通用分组：自启/自动更新；角色分组：导入角色包 + 双目录下拉 + copyDir） |
| 修改（app） | `AppController.h/.cpp`（systemNotify/openFunImages + 趣图/通知/live/更新器接线 + 自启清理 + 析构 stop）、CMakeLists（3 平台 AutoStart + 5 新模块 + 测试断言 0.14.0） |
| 测试 | `tests/test_core.cpp`：+4 用例（feedingMeasureStatsBubble / physicsSlingshotMath / updaterVersionAndTrust / autoStartRoundTrip） |
| 版本 | `pet/__init__.py`、`packaging/dsh-pet.iss` → 4.4.99（BOM 保持）；`CMakeLists.txt` → 0.14.0 |

## 4. 实机运行记录

| # | 项目 | 结果 |
|---|---|---|
| 1 | 六套 Qt Test | **41 / 9 / 12 / 11 / 13 / 11 passed**（pet_cpp_tests +4：投喂测量/统计/文案、弹弓数学、更新器版本比较与 URL 信任、自启真实 HKCU 往返） |
| 2 | `--self-test` | **99 PASS / exit 0**（源码离屏 + `build/deploy` 真实平台 0.14.0） |
| 3 | 打包链 | 端到端一次通过：模型 SHA256 复核 ✓ → 部署自检 99 PASS ✓ → ISCC 出 `whale-pet-cpp-0.14.0-setup.exe` **92.1 MB** / 部署 **141.1 MB** |
| 4 | 编译 | 重新 configure + Release 全量零 error |
| 5 | Python 侧 | ruff 净；全量并行全绿（见台账 INDEX 刷新段）；纪律测试全绿 |

## 5. 性能分析

| 项 | 分析 |
|---|---|
| 弹弓瞄准 | 瞄准期间每次 mouseMove 触发 `update()` 重绘（橡皮带/轨迹/形变），拖拽频率下（~60Hz）paintEvent 只画一层矢量 + webm 帧 transform，无量化压力；非瞄准路径零新增绘制 |
| 扔蛋旋转 | 仅 Thrown 态物理 tick（25ms）内更新角度 + 帧旋转绘制；物理 tick 本就存在，无新增定时器 |
| live 轮询 | 3s 一次（QNetworkReply 异步，不占 GUI 帧预算）；失败退避 ×2 封顶 200×（退避期约 10 分钟一轮）；DSH 未启用时直接 return，无网络开销；轮询请求自带 client-id 即在线心跳，无额外心跳端点 |
| 文件投喂 | 同步扫描受双预算封顶（20000 文件 / 2s 墙钟，逐目录查钟），大目录/网络盘截断如实标记——不会冻住 GUI 线程（旧 B03 口径保持）；统计写盘走 QSaveFile 原子 |
| 趣图窗 | 打开时读一张图（QPixmap 缩放 520px 级）；窗常驻期间无定时器；级联堆叠上限循环 7 窗 |
| 开机自启 | 启动时 `cleanupStaleEntries()` 只遍历 11 个已知值名逐个 Query（注册表开销微秒级）；设置页开关读写回读验证，非高频路径 |
| 自动更新 | 手动/15s 延迟一次；下载流式 SHA-256（单文件 ~92MB，内存 O(1)）；无轮询常驻 |
| 内存 | 新增常驻对象 = LiveRelay（QTimer + 游标哈希，KB 级）+ 通知列表（关闭即摘除）；趣图窗/通知窗关闭即销毁 |

## 6. 已知限制

- **T10-9 overlay 合成窗拓扑：评估后推迟**（见 §6）。
- live：分源配色（accents）暂未上气泡样式（SpeechBubble 无配色接口，气泡用来源徽标前缀代替）；无 `before` 参数翻页（单窗积压超 50 条/轮会截断，下轮游标续吃——插件 live row 生成节奏下不会触达）；真机联调需插件 live row + 直播会话。
- 趣图窗/投喂/弹弓真机手感未人感确认（Q 弹与形变的观感需实机）。
- 更新器：自动安装链已实现但当前无 Release 发布（安装包只在本地），「检查更新」现返回「仓库没有发布过版本」属预期。
- Linux/macOS 自启为显式失败桩（T9-3 前置补真实实现）。

## 7. T10-9 overlay 拓扑的评估结论

Python Phase 4.1 overlay 拓扑 = **全屏合成窗（逐像素穿透）+ PetSprite 粒子状态机 + 多窗架构**，是替代窗架构而非单点功能（`overlay_shell/overlay_peripherals/sprite_*` 等 10+ 文件、数千行）。C++ 版走单窗 PetWindow 架构，本轮弹弓（T10-4）与文件投喂（T10-5）已按**单窗口径**完整落地——其用户可见价值（瞄准发射、拖拽投喂）已覆盖；「多宠物 sprite 合成」属独立大项，建议单独立项（预估 2-3 个里程碑），不与功能移植混做。

## 8. 遗留与下一步

- M4-T9-3 Linux/macOS 打包与 CI（前置：平台层真实实现 + 本轮自启桩）。
- 真机人感确认：弹弓瞄准/发射手感、扔蛋旋转观感、投喂气泡、趣图窗、live 全链（需插件 live row）、开机自启重启验证、检查更新（需发 Release）。
- live 配色气泡化 / before 翻页补齐（触达时再做）。
