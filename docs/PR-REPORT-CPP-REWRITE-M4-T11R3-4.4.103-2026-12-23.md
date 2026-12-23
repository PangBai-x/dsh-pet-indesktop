# 桌宠 C++ 重构 PR 报告：M4-T11R3——弹射姿态/彩蛋图片池/台词朗读（4.4.103 / C++ 0.15.3）

| 日期 | 分支 | 版本 | 作者 |
|---|---|---|---|
| 2026-12-23 | main | fork `4.4.103`（C++ 工程 `0.15.3`） | 吴八哥（WorkBuddy Agent） |

## 1. 概要

用户真机验收 T11R2 后三条反馈，逐条修复：

1. **弹射时应保持桌宠站立，不要来回翻转** —— 弹弓发射不再触发「扔蛋彩蛋」的整帧旋转链路（4.4.102 之前弹射即 arm 扔蛋：飞行中头随速度方向旋转）。用户裁定弹射保持站立；旧 throw_egg 代码保留但不触发。
2. **自言自语/互动不出图；「厉害了我的鲸」提示没有可读取的彩蛋图片** —— 根因：**打包链没把彩蛋图片池随包**。`assets/big_blue_fat_fish`（24 张）只存在于仓库，部署目录/安装包里没有 → 趣图窗与配图掷骰双双落空。修复：`package_windows.py` step_assets 把 `big_blue_fat_fish` 随包（缺失即 fail-fast），素材 49.7 → 65.5 MB。
3. **点击互动不会生成语音** —— 旧版「点击台词朗读」（`self_talk_speak_enabled`）补齐：点击/自动自言自语弹台词时同步朗读（PetWindow 出台词处 emit `selfTalkShown`，AppController 接信号走既有回复朗读通道 `ReplySpeechReader::speakNow`）；Config +1 键（knownKeys 56→57），设置「互动 → 自言自语」加「朗读台词」勾选（默认关，与旧版默认一致）。

旧 Python 版与 DSH 插件未动；主仓零改动。

## 2. 核心特性

| # | 特性 | 说明 |
|---|---|---|
| 1 | **弹射站立** | `fireSlingshot` 删除 `m_throwEggActive = true` 触发段；throw_egg 旋转/回正代码保留（后续做开关可复用），弹弓链路不再进入 |
| 2 | **彩蛋池随包** | step_assets 新增 `assets/big_blue_fat_fish → deploy/assets/`（copytree + 体积日志 + 缺失 die）；趣图窗与配图掷骰共用这一个池（M4-T10-3/T11R3 口径统一） |
| 3 | **台词朗读** | Config `self_talk_speak_enabled`（旧版同名键，默认 false）；`triggerClickReaction` 弹台词处补 `emit selfTalkShown(text)`（自动链路已有）；AppController `selfTalkShown` → `selfTalkSpeakEnabled` 时 `speakNow(text, "", "pet-ai")`；设置页互动卡勾选 |

## 3. 修改文件说明

| 类别 | 文件 |
|---|---|
| 修改（UI） | `PetWindow.cpp`（弹射去翻转 + 点击台词 emit）；`SettingsDialog.h/.cpp`（「朗读台词」勾选） |
| 修改（app） | `AppController.cpp`（`selfTalkShown` → 朗读接线） |
| 修改（core） | `Config.h/.cpp`（+`self_talk_speak_enabled`）；`LegacyConfigImport.cpp`（knownKeys 56→57） |
| 修改（打包） | `cpp/scripts/package_windows.py`（彩蛋池随包 + fail-fast） |
| 版本 | `CMakeLists.txt` → 0.15.3（断言同步）；`pet/__init__.py`、`packaging/dsh-pet.iss` → 4.4.103（BOM+CRLF 保持） |

## 4. 性能分析

| 项 | 分析 |
|---|---|
| 弹射 | 去掉一次布尔置位与旋转分支，飞行渲染每帧少一次旋转变换 |
| 彩蛋池 | 15.8 MB 静态资产随包（安装包 +15.7 MB）；运行期按需加载单张（即抛不缓存），配图掷骰路径不变 |
| 台词朗读 | 弹台词时一次信号 + 一次 TTS 请求（与回复朗读同通道复用，无新线程/新连接） |

## 5. 实机运行记录

| # | 项目 | 结果 |
|---|---|---|
| 1 | 六套 Qt Test | **41 / 9 / 12 / 11 / 13 / 11 passed**（0.15.3 断言同步；knownKeys 57） |
| 2 | 打包链 | 部署自检 **99 PASS**；`deploy/assets/big_blue_fat_fish` **24 张**随包验证 ✓；素材 65.5 MB、部署 **157.0 MB**、安装包 `whale-pet-cpp-0.15.3-setup.exe` **107.9 MB** |
| 3 | 真机预览 | 三条修复待用户验收（弹射姿态 / 趣图与配图出图 / 台词朗读） |

## 6. 已知限制

- 台词朗读走回复朗读同一 TTS 通道（本地 edge 兜底/DSH 合成），无旧版的本地音频预缓存（`self_talk_voice_precache_enabled` 未移植）。
- 彩蛋池安装包增量 +15.7 MB（24 张图全量随包）；后续可按需裁剪或压缩。
- 扔蛋彩蛋链路保留但不触发（用户裁定弹射站立）；如需保留彩蛋可加独立开关。

## 7. 遗留与下一步

- 用户验收三条修复。
- M4-T9-3 Linux/macOS 打包与 CI（前置：平台层真实实现）；T10-9 overlay 单独立项（不变）。
