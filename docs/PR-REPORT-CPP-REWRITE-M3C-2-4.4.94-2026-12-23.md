# PR 报告：桌宠 C++（Qt 6.12）重构 M3c-2——本地 OCR 与「看看屏幕 / 截图提问」（4.4.94）

- 日期：2026-12-23
- 仓：`PangBai-x/dsh-pet-indesktop`（只改 `cpp/`、版本号与文档；旧 Python 版与插件未动）
- 版本：`4.4.93` → `4.4.94`（C++ 工程 `0.9.0` → `0.9.1`；未打包、未发 Release）
- 用户口径：「继续」（M3c-1 收尾后按 `cpp/README.md` 路线图推进 M3c-2 OCR；M3c 至此全部完成；部署目录继续直接更新 `build/deploy`）
- 同轮台账：`docs/fork-deltas-archive.md` R32 追加

## 一、核心特性

M3c-2 落地：**纯 C++ 进程内本地 OCR（ONNXRuntime + 随包 PP-OCRv6 det/rec + cls 模型）+「看看屏幕 / 截图提问」全链路**。热键、右键菜单、托盘三个入口共用同一条链路：截主屏 → 本地 OCR（异步）→ 把截图（PNG 附件）与 OCR 文本一起发 DSH（入口 `pet-screen` / `pet-shot`）→ 气泡回复 + 按「念出回复」投喂朗读。替换 M3b-1 的占位气泡。

| # | 能力 | 说明 |
|---|---|---|
| 1 | 本地 OCR 服务 `core/OcrService.*` | 进程内 ONNXRuntime C++（1.32.0，CPU-only）依次加载 `PP-OCRv6_det_small.onnx` / `ch_ppocr_mobile_v2.0_cls_mobile.onnx` / `PP-OCRv6_rec_small.onnx`；逐项复刻 RapidOCR 0.x 预处理/后处理：`resize_image_within_bounds`（max 2000 / min 30）、`apply_vertical_padding`（宽高比 >8 或高 ≤30 时上下补黑边）、Det 限长 736（min 边缩放、round/32×32、双线性、`(v/255−0.5)/0.5` BGR→NCHW）、DB 后处理（阈值 0.3 → 2×2 膨胀 → 8 邻接连通域 → 凸包 + 旋转卡壳 `minAreaRect` → `box_score_fast` ≥0.5 → `unclip` 1.6 → 缩回原图 → `sorted_boxes` 按 y 分行、行内按 x）、透视裁剪（`QTransform::quadToQuad` + 双线性采样，高/宽 ≥1.5 时逆时针 90°）、Cls 方向分类（192×48，>0.9 判 180° 翻转）、Rec CTC 贪心解码（字符表 18710 项内嵌在 rec ONNX 元数据：blank + 18708 行 + 空格）；`score < 0.5` 或 `text.trimmed()` 为空丢弃；结果 `{ok, text, blocks[], error}` |
| 2 | 文本后处理 `ocr::readingLines / readingOrder / joinInline / renderText` | 对齐旧 Python `pet/screen_capture/ocr.py`：按 top 排序，竖向重叠 > 0.5×min(行高, 块高) 归同一行，行内按 left 排序，行按 `(span_top, min_left)` 排序；CJK 相邻不插空格、其余单空格；行间 `\n` 丢空行；`bounds()` / `center()` 供测试与后续扩展 |
| 3 | 模型目录解析 `ocr::resolveModelDir / modelProblem` | 显式目录 > 环境变量 `DSH_PET_OCR_MODEL_DIR` > 可执行文件旁 `resources/rapidocr_models` > 从可执行文件目录向上 8 级找 > 当前目录；缺文件人话文案「缺少本地 OCR 模型文件 %1（找过的目录：%2）——模型随安装包分发，缺失说明安装不完整，请重新安装」（与旧 Python `ocr_models.py` 同口径）；`OcrService::probe()` 可加载三模型并返回字符表项数 |
| 4 | 异步识别 `OcrService::recognizeAsync` | 内部单线程 `QThreadPool`（正忙返回 false、空图/关停拒绝）；结果经 `recognized(pet::OcrResult)` 队列回对象线程；同步 `recognize(image, cpuThreads=2)` 也公开（单测与自检直接用）；`shutdown()` 退出时 `waitForDone` |
| 5 | 看看屏幕（`look_screen` / `pet-screen`） | 热键 / 右键 / 托盘触发 → `QGuiApplication::primaryScreen()->grabWindow(0)` 截主屏 → 气泡「让我看看…」6000 ms → 本地 OCR → `buildLookUserText(前台应用信息, 角色名, OCR 文本)` + PNG 附件发 DSH 入口 `pet-screen` → 成功气泡 `max(4000, min(12000, 字数×150))` 并投喂 `ReplySpeechReader`（不进对话窗）；DSH 未启用显式提示；上一张未看完「上一张还没看完呢…」3200 ms；4 秒限流「喘口气嘛，刚看过啦…」3200 ms（对齐旧 Python） |
| 6 | 截图提问（`screen_capture` / `pet-shot`） | 同链路口径（旧 Python 是覆盖层框选 + 动作条四链路，C++ 版简化为整屏截图 + OCR + 问答）：气泡「让我看看这张图…」6000 ms → `buildScreenCaptureUserText` + PNG 附件发 DSH 入口 `pet-shot`；成功/空回复/非 completed/流失败全部显式气泡（「看不清啊…」+ 原因） |
| 7 | 提示词构建 `ocr::buildLookUserText / buildScreenCaptureUserText` | 对齐旧 Python `pet/vision.py::build_look_user_text`：前台应用元数据「（参考元数据：主人当前前台应用为 %1）」（Win32 `GetForegroundWindow` + 进程名 `|` 标题，拿不到则「（拿不到前台窗口信息）」）、陪伴式回应指令、OCR 附注「以下是从这张截图里用本地 OCR 识别出的文字，仅供参考，请以画面为主」、身份提示（含「%1」角色名，说明画面里的动漫桌宠就是自己）；截图提问首句说明「先简洁说明画面里主要是什么，再回答主人可能关心的问题」 |
| 8 | 构建 / 许可 / 自检 | `cpp/CMakeLists.txt` 版本 0.9.1、`PET_ONNXRUNTIME_ROOT`（缓存变量 > 环境变量 `ONNXRUNTIME_ROOT` > 默认 `F:/onnxruntime/1.32.0`，不存在配置阶段报错）、链接 `onnxruntime.lib`、POST_BUILD 拷 `onnxruntime.dll` + `onnxruntime_providers_shared.dll` 到可执行文件旁与 6 个测试目标；`THIRD_PARTY_NOTICES.md` 新增第 10 节（MIT 全文与 `ThirdPartyNotices.txt` 随包）；部署目录新增 `ONNXRuntime-LICENSE.txt` / `ONNXRuntime-ThirdPartyNotices.txt`；`--self-test` 新增 5 项 OCR 检查（**91 PASS**） |

**红线 / 不变量**：

- 识屏回复只冒气泡 + 按「念出回复」投喂 `ReplySpeechReader`，不写对话窗本地历史（红线 6）；识屏回合的 token/activity 不再追加到对话窗转写区。
- 未连 DSH / DSH 正忙 / 截屏失败 / OCR 失败 / 空回复 / 非 completed / 流失败全部显式气泡或日志，不静默（红线 7）。
- 识别全程本机内存完成，不联网、不落盘；模型目录解析没有下载分支；缺模型显式人话提示。
- 不引入 OpenCV / NumPy / Python 依赖；不新增任何 AI 配置键（红线 8）；不改旧 Python 版与插件。

## 二、修改文件说明

基线 `7514fd3`（M3c-1 / 4.4.93）；增删行数来自 `git diff --numstat` 与新增文件 `wc -l`。

### 实现

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `cpp/src/core/OcrService.h` | +128（新） | `OcrTextBlock{text, score, box, bounds(), center()}`、`OcrResult{ok, text, blocks, error}`；`namespace ocr`：`modelDirEnvVar`/`modelFiles`/`resolveModelDir`/`modelProblem`/`readingLines`/`readingOrder`/`isCjk`/`joinInline`/`renderText`/`buildLookUserText`/`buildScreenCaptureUserText`/`truncateForBubble`；`OcrService`（`isBusy`/`lastCharacterCount`/`probe`/`recognize`/`recognizeAsync`/`release`/`shutdown`/`recognized` 信号）；`Q_DECLARE_METATYPE(pet::OcrTextBlock / pet::OcrResult)` |
| `cpp/src/core/OcrService.cpp` | +1322（新） | 匿名命名空间内实现纯 C++ 图像/几何/推理管线：`BgrImage` / `toBgr` / `resizeBilinear` / `rotate180` / `rotate90Ccw` / `convexHull` / `minAreaRect`（旋转卡壳）/ `orderPointsClockwise` / `polygonArea` / `polygonLength` / `pointInPolygon` / `boxScoreFast` / `resizeWithinBounds` / `applyVerticalPadding` / `detPreprocess` / `dbPostprocess`（阈值→膨胀→连通域→凸包→最小外接矩形→box_score→unclip→缩回原图→过滤→`sorted_boxes`）/ `cropTextRegion`（`QTransform::quadToQuad` + `sampleBilinear`）/ `recClsTensor`；`OcrEngine`（`Ort::Env(ORT_LOGGING_LEVEL_FATAL)`；`SessionOptions` 1–2 线程、`DisableCpuMemArena()`、关自旋；三会话加载、字符表读取、`recognize` 全流程、`loadSession` / `loadCharacterTable` / `run`）；`pet::OcrTextBlock::bounds()/center()`；`namespace ocr` 实现（模型解析、阅读行、CJK 拼接、提示词、截断）；`OcrService`（栈上 `OcrEngine` 每次识别重建并析构、异常文案「本地 OCR 识别失败：%1」、异步池与关停） |
| `cpp/CMakeLists.txt` | +62 / −3 | 版本 `0.9.0` → `0.9.1`；新增 `PET_ONNXRUNTIME_ROOT` 定位与 FATAL_ERROR 提示；`pet_cpp_core` 加 `OcrService.cpp/.h`、include 目录、链接 `onnxruntime.lib`；新增 `pet_copy_onnxruntime_runtime()`（拷 `onnxruntime.dll`、`onnxruntime_providers_shared.dll`，缺则报错）并对 `whale_pet_cpp` 与 6 个测试目标调用；新增 `pet_cpp_m3c2_tests` 目标（`PET_CPP_TEST_DATA_DIR`）与 CTest 项 |
| `cpp/src/app/AppController.h` | +21 | 新增私有方法 `capturePrimaryScreen` / `showBubbleFor` / `lookAtScreen` / `screenCaptureAsk` / `startVisionAsk` / `onOcrRecognized` / `foregroundAppInfo` / `characterDisplayName`；成员 `m_replyFromVision`、`m_ocr`、`m_visionBusy`、`m_visionWaitingOcr`、`m_visionKind`、`m_visionEntry`、`m_visionPng`、`m_lastLookAtMs` |
| `cpp/src/app/AppController.cpp` | +273 / −10 | 创建 `OcrService` 并接 `recognized`、`PetWindow::lookScreenRequested/screenCaptureRequested`、`aboutToQuit` 关停；DSH 流式信号按 `m_replyFromVision` 分流（识屏不进对话窗转写区；`streamFinished` 成功气泡 + 投喂 `ReplySpeechReader`，空回复/非 completed 显式气泡；`streamFailed` 气泡「看不清啊…」）；`setupTray` 加「看看屏幕」「截图提问」；`onHotkeyActivated` 接 `lookAtScreen` / `screenCaptureAsk`（删除占位气泡）；实现截主屏（`grabWindow(0)` + 人话错误）、`captureScreenshotPng` 复用、Win32 前台应用信息（`GetForegroundWindow`/`GetWindowTextW`/`QueryFullProcessImageNameW`）、`lookAtScreen`（DSH 未启用 / 忙 / 4s 限流 / 日志）、`screenCaptureAsk`、`startVisionAsk`（截屏 → PNG 编码 → 置状态 → 气泡 → 异步 OCR → 失败复位）、`onOcrRecognized`（失败显式气泡；按 kind 选提示词；`dsh::ImageAttachment{"screenshot.png", png}`；`m_replyFromVision=true`；`sendMessage(prompt, entry, images)` 失败复位） |
| `cpp/src/ui/PetWindow.h` | +3 | 新增信号 `lookScreenRequested()`、`screenCaptureRequested()` |
| `cpp/src/ui/PetWindow.cpp` | +7 | 右键菜单在「打开对话…」后新增「看看屏幕」「截图提问」并发出对应信号 |
| `cpp/src/main.cpp` | +40 | `--self-test` 新增 5 项 OCR 检查：模型目录就绪（`modelProblem` 为空）、模型文件 3 个、`OcrService::probe` 字符表 18710 项、合成块阅读行与 `renderText` ==「你好 world\n第二行」、`buildLookUserText` 含 OCR 文本与「「鲸鱼娘」」；变量名 `ocrProbeOk` 避开遮蔽（C4456） |
| `cpp/tests/test_core.cpp` | +1 / −1 | `x-pet-client-version` 断言随 0.9.1 更新 |

### 测试

| 文件 | 增删 | 覆盖 |
|---|---|---|
| `cpp/tests/test_m3c2.cpp` | +386（新） | 独立 Qt Test 可执行（`pet_cpp_m3c2_tests`，11 用例）：① `readingOrderAndLines`（两行分组、行内 x 排序、`joinInline`「你好 world」/「第二行 Hello」、`renderText`、`readingOrder` 扁平、CJK 不插空格、`bounds`/`center`、竖向重叠不足半行高分行）；② `modelResolutionAndProblem`（3 个文件名、环境变量名、仓库模型目录可用、自动探测以 `rapidocr_models` 结尾、显式优先、env 覆盖 + 缺文件人话含 3 个文件名与「请重新安装」、还原后仍可探测）；③ `promptBuilders`；④ `ocrErrorPaths`（空 env 目录 → 错误含「缺少本地 OCR 模型文件」与 det 文件名；空图错误含「图像为空」；`recognizeAsync(QImage())` false）；⑤ `modelProbe`（`probe` 成功 chars == 18710；空目录失败文案）；⑥ `realOcrRecognizesChinese`（`tests/data/ocr_sample.png` 800×240：文本含「你好世界」「鲸鱼娘」「今天天气不错」「Hello」「OCR」；blocks ≥2、score ≥0.5、box 4 点、bounds > 0；`lastCharacterCount() == 18710`）；⑦ `realOcrNoText`（640×320 白图 ok、blocks 空、text 空）；⑧ `asyncOcrEmitsSignal`（QSignalSpy `recognized`、并发拒绝、两次异步）；⑨ `dshVisionRequestUsesEntryAndAttachment`（假 HTTP 服务器：`POST /pet/v1/sessions` body `channel=pet-screen` → `POST .../attachments`（kind=image,name=screenshot.png,data=base64）→ `POST .../messages`（text 含 OCR 文本、attachments 1 项）→ SSE token「我看到屏幕上写着你好世界」+ done completed） |
| `cpp/tests/data/ocr_sample.png` | 新增（17,741 B） | 合成 OCR 样本：QImage 800×240 白底、Microsoft YaHei 40px 两行「你好世界 鲸鱼娘」「今天天气不错 Hello OCR」；旧 Python OCR 基准输出 `你好世界鲸鱼娘\n今天天气不错 Hello OCR`（2.71 s） |

### 文档与版本

| 文件 | 增删 | 改动意图 |
|---|---|---|
| `THIRD_PARTY_NOTICES.md` | +13 / −2 | 第 6 节 Used by 补 `cpp/src/core/OcrService.cpp`；新增第 10 节「C++ 重构版随包运行库：ONNXRuntime（MIT，M3c-2 起）」（组件/来源/随包文件/许可/用途/隐私边界） |
| `pet/__init__.py` | +1 / −1 | `__version__` `4.4.93` → `4.4.94` |
| `packaging/dsh-pet.iss` | +1 / −1 | `#define MyAppVersion "4.4.94"`（保留 UTF-8 BOM） |
| `README.md` | +1 | 变更日志新增 v4.4.94 条目 |
| `AGENTS.md` | +N | 现状快照改 4.4.94 / C++ 0.9.1 / M3c 完成；变更历史加 4.4.94 条 |
| `cpp/README.md` | +N | 现状 M3c-2 / M3c 完成、OCR 与识屏特性小节、ONNXRuntime 开发包节、部署补 2 个 DLL 与许可文件、部署 178 MB、自检 91 项、六个测试可执行、目录树、路线图 M3c-2 ✅、M3c-2 已知限制 |
| `docs/INDEX.md` | +1 | 登记本报告 |
| `docs/fork-deltas-archive.md` / `docs/fork-deltas.md` | +N | R32 追加 M3c-2 条目；`ledger_index.py` 重建 |
| `docs/PR-REPORT-CPP-REWRITE-M3C-2-4.4.94-2026-12-23.md` | 新增 | 本报告 |

### 未改动（故意没动）

- 旧 Python 版 `pet/`（除版本号）、`tests/`、`scripts/`；插件 `pet-suite/`。
- `VoiceChannel` / `ReplySpeechReader` / `DshClient` 本体未改（M3c-2 只做调用方；附件上传与 `sendMessage(prompt, entry, images)` 复用 M2b-2 已有能力）。
- 主动识屏（旧 `pet/proactive`）与 Win32 DXGI 截屏、配置全量迁移、三端打包 → M4。

## 三、实现要点

- **为什么进程内推理而不是子进程**：旧 Python 版每次识别起一个子进程「用完就丢」，内存必然归还；C++ 版没有 Python 解释器依赖，直接链接 ONNXRuntime C++ 1.32.0（NuGet 包，GitHub Release 直连仅 ~10 KB/s，NuGet 32 MB/s）。`OcrService::recognize()` 每次在栈上构造 `OcrEngine`（三个 `Ort::Session`）识别完即析构，并设置 `DisableCpuMemArena()`、IntraOp 1–2 线程、InterOp 1 线程、关闭自旋——尽力归还内存，但**不能保证 RSS 回到识别前**（见已知限制）。
- **为什么自己写图像/几何/后处理**：RapidOCR 依赖 OpenCV + NumPy + shapely + pyclipper；C++ 版不引入这些重库，改为在 `OcrService.cpp` 里实现所需子集：双线性缩放/采样、旋转卡壳最小外接矩形、凸包、多边形面积/周长、点在多边形内、`QTransform::quadToQuad` 透视裁剪、CTC 贪心解码。所有参数逐项取自旧 Python `rapidocr/config.yaml` 与本机 rapidocr 源码，用旧 Python 对同一合成图取基准（`ocr_sample.png` → `你好世界鲸鱼娘\n今天天气不错 Hello OCR`），C++ 实测识别出同样文字（含空格位置）。
- **字符表来源**：rec ONNX 元数据 `character`（37415 字符、18708 行、`\n` 分隔无空行）；按 `[blank("")] + 18708 + [" "]` 组成 18710 项，与旧 Python 一致；`lastCharacterCount()` / `probe()` 暴露项数供自检断言。
- **识屏链路状态机**（`AppController`）：`lookAtScreen` / `screenCaptureAsk` 先判 DSH 启用 → `m_visionBusy` → 4 秒限流（仅 look）→ `startVisionAsk(kind)`：截主屏 → 编码 PNG → 置 `m_visionBusy/m_visionWaitingOcr/m_visionKind/m_visionEntry/m_visionPng` → 冒「让我看看…」→ `recognizeAsync`；`onOcrRecognized` 非等待中忽略、失败复位并气泡；成功则取前台应用信息与角色名、按 kind 选提示词、`m_replyFromVision=true`、`sendMessage(prompt, entry, images)`。DSH 流式信号在 `m_replyFromVision` 下只累积 `m_replyText`，不进对话窗；`streamFinished` 清状态并按 reason 决定成功气泡/空回复/非 completed；`streamFailed` 清状态并气泡。入口名 `pet-screen` / `pet-shot` 与旧 Python `_VISION_HOTKEY_ACTIONS` 一致。
- **前台应用信息**：Win32 `GetForegroundWindow` + `GetWindowTextW` + `GetWindowThreadProcessId` + `OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION)` + `QueryFullProcessImageNameW`，格式「进程名 | 标题」；非 Windows 或拿不到返回空串（提示词走「（拿不到前台窗口信息）」）。非 Windows 平台 `NOMINMAX` 宏保护。
- **截屏口径**：`QGuiApplication::primaryScreen()->grabWindow(0)` 主屏整屏（与 M3b-1「截图并发送」共用 `capturePrimaryScreen`）；M4 平台层再换 DXGI。截图 PNG 既作 DSH 图片附件（`screenshot.png`）也用于本地 OCR。
- **提示词**：`buildLookUserText` / `buildScreenCaptureUserText` 逐字对齐旧 Python 文案（元数据行、回应要求、OCR 附注、身份提示）；OCR 文本附在提示词里（避免只靠视觉模型读字），同时附原始截图（旧 Python 只发截图，C++ 版附加本地 OCR 文本，属有意增强）。
- **许可**：ONNXRuntime 为 MIT（Microsoft Corporation），部署目录随 `ONNXRuntime-LICENSE.txt`（取自 NuGet 包 `LICENSE`）与 `ONNXRuntime-ThirdPartyNotices.txt`（包内 `ThirdPartyNotices.txt` 原文，6,325 行）；模型仍为 Apache-2.0（第 6 节）。

## 四、性能分析

**方法（可复现）**：Windows 11 26H2 x86_64、Qt 6.12.1、MSVC 14.52 Release、ONNXRuntime 1.32.0 CPU-only；命令均在 `vendor/dsh-pet-indesktop/cpp` 下执行（去代理环境变量，`QT_QPA_PLATFORM=offscreen`、`PATH` 含 Qt bin）。

| 指标 | 实测 | 归属（热路径 / 新增 / 既有） |
|---|---|---|
| 旧 Python OCR 同一合成图（800×240，`ocr_sample.png`） | **2.71 s**（含子进程启动 + rapidocr/onnxruntime 加载 + 推理；输出 `你好世界鲸鱼娘\n今天天气不错 Hello OCR`） | 既有基准（M3c-2 对照） |
| C++ `pet_cpp_m3c2_tests` 全套 11 用例（含 2 次真实整图 OCR、2 次异步 OCR、`probe` 三模型加载、假 HTTP 服务器端到端） | **11 passed / 0 failed，6493 ms**（shell 计时 6618 ms） | 新增 |
| C++ `--self-test` 全量（含 5 项 OCR 检查：模型目录/文件/probe 三模型加载与字符表 18710/阅读行/提示词，另含 webm 解码、物理、农历等） | **91 PASS，exit 0，385 ms**（shell 计时） | 新增 + 既有 |
| 部署目录体积 | **178 MB**（原 158 MB：+`onnxruntime.dll` 20,602,168 B +`onnxruntime_providers_shared.dll` 21,816 B +许可文本 342 KB） | 新增 |
| 模型文件（仓库 `resources/rapidocr_models/`，不随 `cpp/build/deploy` 复制） | 31.7 MB（det 9.9 MB + rec 21.2 MB + cls 0.6 MB） | 既有（第 6 节） |
| 异步识别线程 | 单线程 `QThreadPool`，同一时刻至多 1 个 OCR 任务（正忙返回 false）；`OcrEngine` 栈上构造/析构，IntraOp 1–2 线程、关自旋、禁 arena | 新增 |

**结论**：

1. **稳态开销**：未启用识屏时不加载模型、不建会话、不占线程；`OcrService` 仅一个 `QThreadPool` 与原子标志，构造开销可忽略。首次识屏才加载三模型（`--self-test` 全量 385 ms 已包含一次 `probe` 加载 + 全仓其它自检，说明三模型加载在百毫秒级）。
2. **新增路径绝对成本**：一次识屏 = 主屏截图（`grabWindow(0)`）+ PNG 编码 + 进程内 OCR（三模型加载 + 检测/方向/识别推理）+ 1 次附件上传 + 1 次消息 SSE；单测整套（含 2 次整图 OCR + 2 次异步 OCR + probe）6.5 s，属「用户主动触发、单次秒级」的交互，可接受。
3. **新的系统调用 / 网络 / 磁盘 / 线程**：新增 `onnxruntime.dll` 进程内推理（CPU-only，不联网）；网络只有既有 DSH 附件上传与消息 SSE；不写 OCR 中间文件（PNG 仅在内存）；新增单线程 OCR 池，任务串行。
4. **内存与缓存**：每次识别栈上构造并析构 `OcrEngine`（三个 `Ort::Session`），`DisableCpuMemArena()` 下尽量归还；但进程内推理的分配器/运行时可能保留部分内存，**不能保证 RSS 回到识别前**（旧 Python 子进程可完全归还），如实登记在已知限制；未缓存模型会话（换取内存可归还，代价是每次识别重新加载）。

## 五、实机运行记录

**本机真实环境**：Windows 11 26H2（10.0.26300）x86_64、Qt 6.12.1、FFmpeg 8.1 LGPL、ONNXRuntime 1.32.0（`F:/onnxruntime/1.32.0`）。

| 项目 | 命令 / 现场 | 结果 |
|---|---|---|
| 编译 | `cmake --build build --config Release --parallel` | 全绿（`whale-pet-cpp.exe` + 6 个测试可执行；POST_BUILD 自动拷 `onnxruntime.dll` / `onnxruntime_providers_shared.dll`） |
| Qt Test `pet_cpp_m3c2_tests` | `QT_QPA_PLATFORM=offscreen ./build/Release/pet_cpp_m3c2_tests.exe -o ...txt` | **11 passed / 0 failed / 0 skipped**（6493 ms） |
| Qt Test `pet_cpp_tests` | 默认 | **35 passed / 0 failed / 1 skipped**（6396 ms） |
| Qt Test `pet_cpp_voice_tests` | 默认 | **8 passed / 0 failed / 1 skipped**（1880 ms） |
| Qt Test `pet_cpp_m3b_tests` | 默认 | **12 passed / 0 failed / 1 skipped**（749 ms） |
| Qt Test `pet_cpp_m3b2_tests` | 默认 | **11 passed / 0 failed / 1 skipped**（4848 ms） |
| Qt Test `pet_cpp_m3c1_tests` | 默认 | **13 passed / 0 failed / 0 skipped**（1851 ms） |
| `--self-test`（源码离屏） | `QT_QPA_PLATFORM=offscreen ./build/Release/whale-pet-cpp.exe --self-test` | **91 PASS / exit 0**（385 ms） |
| `--self-test`（部署目录真实平台） | 覆盖 `build/deploy/whale-pet-cpp.exe` 后 `./build/deploy/whale-pet-cpp.exe --data-dir <tmp> --assets-dir .../assets --self-test` | **91 PASS / exit 0**（日志 `whale-pet-cpp 0.9.1 启动 \| Windows 11 Version 26H2 x86_64 (10.0.26300) \| Qt 6.12.1`） |
| 部署目录 | `build/deploy` 直接更新 exe（0.9.0 → 0.9.1）+ 2 个 ONNXRuntime DLL + `ONNXRuntime-LICENSE.txt` + `ONNXRuntime-ThirdPartyNotices.txt` | **178 MB**；旧 Python 保留不动 |
| Python 侧基线 | `ruff check pet tests scripts` + `scripts/run_parallel_suite.py --jobs 4` | ruff 净（All checks passed）；全量并行 **372 文件 / 7508 用例 → 7493 passed / 0 failed / 15 skipped / 0 errors**（241.0 s）；`tests/test_pr_report_discipline.py` **315 passed**（3.16 s） |

**无法自动验证的能力（如实登记）**：

- **真机「看看屏幕 / 截图提问」全链路**：单测用假 HTTP 服务器验证了入口 `pet-screen`、附件上传（`screenshot.png` base64）与消息 SSE；真实桌面截屏 → 本地 OCR 识别当前屏幕中文 → 附截图发真实 DSH 视觉模型并得到回复，需要用户真机点击/热键确认（热键 `look_screen` / `screen_capture`、右键与托盘「看看屏幕」「截图提问」）。
- **真实热键 / 右键 / 托盘入口点击**：代码接线与单测/自检覆盖信号与分支，物理按键与菜单点击待真机确认。
- **多屏 / 高 DPI 场景**：当前只截主屏（`grabWindow(0)`），多屏与缩放未做专项实测。
- 真实物理热键、真实麦克风完整链路（M3b-1 遗留）仍待用户真机确认。

## 六、测试与验证

| 门 | 命令 | 结果 |
|---|---|---|
| 静态检查 | `python -m ruff check pet tests scripts` | **All checks passed!** |
| PR 报告纪律 | `QT_QPA_PLATFORM=offscreen .venv/Scripts/python.exe -m pytest tests/test_pr_report_discipline.py -q` | **315 passed**（3.16 s；含本报告） |
| 全量（并行） | `python scripts/run_parallel_suite.py --jobs 4` | **372 文件 / 7508 用例 → 7493 passed / 0 failed / 15 skipped / 0 errors**（241.0 s） |
| Qt Test（C++） | 6 个可执行（见 §五） | 全部通过（m3c2 11 / core 35+1skip / voice 8+1skip / m3b 12+1skip / m3b2 11+1skip / m3c1 13） |
| 自检（C++） | 源码离屏 + `build/deploy` 真实平台 | **91 PASS / exit 0** ×2 |

> 全量并行备注：本轮第一次/第二次全量跑时，旧 Python `tests/test_screen_capture_ocr.py` 的 `test_release_engine_aborts_a_running_worker_and_says_so` 在 4 并发负载下偶发失败（venv `python.exe` 启动器被杀后真解释器子进程成孤儿、识别线程卡在管道上不退出，pytest 进程被非守护线程拖住）；该文件单独复跑 **66 passed ×3**（19.19 / 18.71 / 18.68 s）且第三次全量通过。旧 Python 版本轮只改 `pet/__init__.py` 版本号，此偶发与 M3c-2 改动无关，按「不动旧 Python 版」约束未修测试。

## 七、已知限制与后续

- **进程内内存**：每次识别重建 `OcrEngine` 并在结束后析构，但 ONNXRuntime 进程内分配不保证 RSS 归零（旧 Python 子进程可完全归还）；若后续实测内存压力大，可改为常驻会话 + 显式 `release()` 策略。
- **每次识别重新加载三模型**：换取内存可归还；单次识屏延迟包含加载成本（百毫秒级），可接受；M4 若做常驻优化再评估。
- **只截主屏**：`grabWindow(0)` 主屏整屏；多屏、指定屏、DXGI 截屏归 M4 平台层。
- **截图提问简化**：旧 Python 是覆盖层框选 + 动作条（提取文字/翻译/问答/复制）；C++ 版为整屏截图 + OCR + 问答，未做框选、未做翻译动作、未做 OCR 文本复制。
- **OCR 仅本地**：识别结果只随提示词发给 DSH，不在本地展示/落盘；模型目录解析依赖随包 `resources/rapidocr_models` 或 `DSH_PET_OCR_MODEL_DIR`，部署目录当前未复制模型（开发期靠向上查找仓库 `resources/rapidocr_models`），M4 打包须随包携带并加校验。
- **旧 Python 版保留**：并存期不改 `pet/`；识屏回复不进对话窗（红线 6），与旧 Python 一致。
- **下一步 M4**：T7 平台层与主动识屏（Win32 DXGI 截屏）、T8 配置全量迁移（兼容导入旧 `config.json`）、T9 三端打包与瘦身（原 158 MB 中 FFmpeg 126 MB，现 +ONNXRuntime ~20.6 MB，评估精简 FFmpeg / 模型随包校验）。

## 八、风险与回滚

- **影响面**：仅 C++ 重构版（`cpp/`）与文档/版本号；旧 Python 版行为不变（除 `__version__`）；不新增配置键，无配置迁移。
- **风险点**：① ONNXRuntime DLL 与 Qt/FFmpeg DLL 同目录加载，缺失时 `OcrService` 显式报错「本地 OCR 模型加载失败…」而非崩溃（`probe` / `recognize` 均有错误文案）；② 识屏分流依赖 `m_replyFromVision`，若异常残留可能吞掉一次对话回复——`streamFinished` / `streamFailed` / 发送失败 / OCR 失败各路径均复位状态；③ 部署目录多出 ~20.6 MB DLL，M4 打包需评估瘦身。
- **回滚**：`git revert` 本提交即可（移除 `OcrService.*`、`test_m3c2.cpp`、`tests/data/ocr_sample.png`、CMake ONNXRUNTIME 配置、`AppController`/`PetWindow`/`main` 接线与自检 5 项、文档与版本号）；部署目录回滚需同时删除 `onnxruntime.dll`、`onnxruntime_providers_shared.dll` 与两份许可文本；无落盘状态残留。
