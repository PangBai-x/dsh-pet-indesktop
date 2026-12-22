---
AIGC:
    Label: "1"
    ContentProducer: 001191440300708461136T1XGW3
    ProduceID: e1503192c50cbf4a9392ca071882b90f_d44cd8a3b12211f18039525400461939
    ReservedCode1: 5WS8ZIlf31sY8kOZGi3OuLj7wtTR4orlRD+uQa4vpN/zbG9icu3IcPiWHfrwX3FNAnkDwfOlDoaC6pO5on6QU9u6BhQY8Zvk9FgkMQ7xBy5xT9qvgmVNFq1i/Rd205JLy3QoCQjQoilIbKr0n59e8Zxm5NeUzvEkLeDmjfwJRUMj8DxzCVnfPdOP0Hs=
    ContentPropagator: 001191440300708461136T1XGW3
    PropagateID: e1503192c50cbf4a9392ca071882b90f_d44cd8a3b12211f18039525400461939
    ReservedCode2: 5WS8ZIlf31sY8kOZGi3OuLj7wtTR4orlRD+uQa4vpN/zbG9icu3IcPiWHfrwX3FNAnkDwfOlDoaC6pO5on6QU9u6BhQY8Zvk9FgkMQ7xBy5xT9qvgmVNFq1i/Rd205JLy3QoCQjQoilIbKr0n59e8Zxm5NeUzvEkLeDmjfwJRUMj8DxzCVnfPdOP0Hs=
---

# onedir 打包流水线（绿色版 zip + Inno Setup 安装包）

Android 原生测试包使用独立 Gradle 工程，共用角色素材；其工具链、资源导出和
验收见 [Android 悬浮桌宠](ANDROID.md)，不使用下述 PyInstaller 流程。

目标：**运行期零解压**——不再产生 `C:\...\Temp\_MEIxxxxxx` 缓存。

- onefile：每次启动把全部素材解压到系统临时目录；崩溃/强杀/断电残留；启动慢（GIF 版 800MB 每次全解压）
- onedir：直接从安装目录加载，任何盘都不产生 `_MEI`，启动快，卸载即净

## 一、构建 onedir + zip 绿色版

应用图标由待机封面帧生成（`python scripts/make_icon.py` → `assets/icon.ico`），
exe、运行期窗口图标与安装包共用同一份；换形象后重新生成即可（见下面
[运行期应用图标](#运行期应用图标assetsiconico三端都带)）。

```powershell
# 变体（2026-12-18 起只有 Chat 变体；无 Chat 的 webm / gif 已删除）：
#   webm-chat（默认，三端唯一发布变体）| gif-chat（GIF 素材，本地调试用，加 -Gif 先生成）
powershell -ExecutionPolicy Bypass -File scripts\build_onedir.ps1 -Variant webm-chat
```

产物：

```
dist-onedir\dsh-pet-standalone\          ← onedir 目录（绿色版 = 整个文件夹）
dist-onedir\dsh-pet-standalone-portable.zip
```

> **产物名 vs 数据目录（4.4.68 起）**：exe / 安装包 / 便携包统一叫 `dsh-pet-standalone`；
> 配置目录、自启值名、凭据服务名仍用 `whale-pet-standalone*`——升级后旧配置、
> 已下载素材、DSH 口令都还在，也不会与上游 `dsh-pet-standalone*` 或源码运行目录
> 撞车。同一台机器装过上游版仍可并存。

> **卸载行为（4.4.60 起）**：卸载器启动时（`InitializeUninstall`）先检测当前变体
> 的 exe 是否在运行（`tasklist /FI` + `findstr`），在运行就 `taskkill /F /T /IM`
> 结束进程树并等它退出——运行中的桌宠占着安装目录里的文件，不先停会删不干净；
> 结束失败（例如桌宠以管理员权限运行而卸载器未提权）会提示先退出再中止卸载，
> 不在占用状态下删出半残目录。确认卸载后 `usUninstall` 询问一次「是否保留个人
> 配置」（`/PURGE=1` 直接彻底清理、`/PURGE=0` 直接保留；交互式默认「是」=保留；
> 静默卸载按默认走保留，安全优先不误删数据）：
> - **保留配置**：照旧删自启项、Claude hooks、DSH 桥接插件（无其他实例用时），
>   数据目录与凭据保留，重装沿用原设置；
> - **彻底清理（`--purge`）**：追加删除当前变体数据目录
>   `%APPDATA%\whale-pet-standalone-<variant>`（配置/会话/角色素材/日志/缓存在内）、
>   系统钥匙串里本产品命名空间（`whale-pet-standalone`）的凭据（DSH 口令 /
>   翻译 API Key 等）、产品临时缓存（`%TEMP%` 下 `dsh-pet`、`dsh-pet-thumbs`、
>   `dsh-pet-updates`），以及无其他实例开启任一联动时的全局
>   `%APPDATA%\dsh-pet-bridge` 事件目录。只删当前变体自己的数据目录，绝不碰上游
>   `dsh-pet-standalone*` 与同机其他 fork 变体目录（符号链接/junction 一律不跟随）。
> - **留痕**：保留配置的结果追加到数据目录 `uninstall-cleanup.log`；彻底清理会把
>   数据目录整棵删掉，结果改写 `%TEMP%\whale-pet-uninstall-cleanup.log`。
> - **中文提示（4.4.61 起）**：卸载过程四处面向用户的提示框（桌宠仍在运行 / 是否
>   保留个人设置 / 清理未完全成功 / 无法运行清理程序）全部为中文；`dsh-pet.iss`
>   存为 **UTF-8 with BOM**（Inno Setup 6 按 BOM 判定 UTF-8，无 BOM 会按系统 ANSI
>   读取导致中文乱码），`Log()` 技术日志仍保留英文。

绿色版用法：解压 zip 到任意盘（E:\、D:\、U 盘均可），双击 exe 即用；无安装、无缓存。

### 精简内置素材：core 闭包（4.4.60 起构建脚本自动执行）

**发布形态 = 精简内置（2026-10-22 定）**：发布包只带 core 闭包五类
（`idle` / `move` / `turn` / `click` / `drag`，共 11 段），`events` / `random`
由素材包按需安装。CI 在算缓存 key 之前就对源码树做同样裁剪
（`.github/workflows/build-windows.yml` 的 *Slim bundled assets to core closure*）；
本地构建此前没有这一步，`--add-data assets/characters` 是整树拷贝，构建机素材树
完整时 `frameseq/{events,random}`（实测 1.3 GB + 82 MB）与 `videos/{events,random}`
会一起进包——4.4.60 首轮实测产物 **onedir 2.0 GB / zip 1.7 GB**，当时只能人工
把素材移走、打完再搬回来。

4.4.60 起固化在脚本里：`scripts/build_onedir.ps1` 在 PyInstaller 之后、瘦身 /
冒烟 / 压 zip 之前自动调用

```powershell
python scripts\slim_bundle_assets.py --app-dir dist-onedir\<name>
```

- 只删**产物**（`<app-dir>\_internal\assets\characters*\*\frameseq\{events,random}`
  与 `...\videos\{events,random}`），**不碰源码素材树**——不需要也不应该手工移动 /
  恢复 `assets/characters`；
- 删除后自检：产物里仍有 `events` / `random` 目录即退出码 1、构建中止，绝不静默
  产出超重包；符号链接 / junction 不跟随；重复执行幂等（0 删除、退出码 0）；
- 实测（4.4.60，webm-chat）：精简后 onedir **621 MB**、portable zip **333.7 MB**
  （349,926,345 B）、setup.exe **286.0 MB**（299,836,600 B）；产物不含
  `events` / `random`（zip 内条目核对过）。
- `-KeepExtraAssets` 保留全量素材（仅非发布调试用，**不要拿去出包**）。

### 只打内置角色：不整树拷贝 `assets/characters`（4.4.80 起）

4.4.72–4.77 的 Windows 包比 4.4.65 突然大了一截，**不是依赖或清理不彻底，而是打包机
本地目录被整树拷进了产物**：`assets/characters/xiaoke/` 是 xiaoke 素材包的本地工作树
（自带 `.gitignore: *`，从未入库，`git ls-files assets/characters/xiaoke` 为空，
CI 干净检出没有它），Windows 本地构建 `--add-data assets/characters` 整树拷贝时
把它（`videos` 40.7 MB + `frameseq` 75.1 MB + `artwork` 1.7 MB，删除 events/random 后
**123,211,851 B**）一起打了进去：

| 版本 | Windows portable | Windows setup | Linux zip | macOS zip |
|---|---:|---:|---:|---:|
| v4.4.65（xiaoke 上架前构建） | 349,666,786 | 299,574,134 | 494,528,874 | 348,668,051 |
| v4.4.72（修复前） | 475,627,864 | 424,109,160 | 494,545,751 | 348,684,615 |
| v4.4.77（修复前） | 473,167,139 | 422,664,711 | 494,559,777 | 348,698,730 |

Linux/macOS 由 CI 干净检出构建，天然没有 `xiaoke` 目录，因此只随代码变化 +16 KB 左右
（几乎无变化）——这正是差异只出现在 Windows 包的原因。

4.4.80 起三端共用一个清单脚本 `scripts/bundle_assets_manifest.py`：以
`pet.catalog.CHARACTERS` 为唯一来源，按变体（`webm-chat` → `assets/characters`，
`gif-chat` → `assets/characters_gif`）逐条输出内置角色目录的 `--add-data` 条目
（Windows 用 `;` / posix 用 `:`），不再整树拷贝。可下载角色包（`dafeiyu-2.0.0`、
`xiaoke-1.0.0`）只通过素材包安装到用户数据目录，不随包分发。回归门见
`tests/test_packaging_builtin_characters.py`。

4.4.80 本机重打 webm-chat 实测：产物 `_internal/assets/characters` 只剩 `dafeiyu`
（149 MB，无 `xiaoke`），onedir **592,830,260 B**（`du` 574 MB）、portable zip
**349,717,471 B**（333.5 MiB，sha256 `0f5297bee930663f1c23dd8ea283737c23feb39be0554dd8310b4828790e6b84`），
回到 4.4.65 同量级（+50,685 B）。

### 语音依赖门禁（4.3.1）

4.3.1 的语音依赖门禁在三端构建中均强制执行：构建前运行
`python scripts/verify_bundle_tts.py --environment`，要求已安装的 edge-tts 满足
`requirements.txt` 的 `>=7.3.1,<8`；冻结后运行同脚本的 `--app-dir` 检查，
同时核对模块闭包、包内发行元数据和构建环境版本。旧版本、缺元数据或版本不一致
均中止打包。环境依赖可用 `python -m pip install -r requirements.txt` 更新。
不能只在系统 Python 升级：必须用实际运行 PyInstaller 的解释器安装和检查。
协议变更的旧版 403 对照及真实试听证据见
[4.3.1 交付报告](PR-REPORT-DESKTOP-431-2026-10-16.md)。
**`--app-dir` 那一份清单从 2026-10-17 起还要求 `keyring`**（收费后端的凭据存储，
所有变体都要有；理由见下方第四节「`keyring` 所有变体都带」）。

### 包体瘦身（默认开启，`-SkipSlim` 可关闭）

构建在 Qt runtime 复制之后、中文编码自检之前自动执行 `python scripts\slim_bundle.py`：

- **移除白名单**：Qt Quick/QML 栈（`Qt6Quick` / `Qt6Qml*`）、`Qt6VirtualKeyboard` + 平台输入法插件、`Qt6OpenGL`、`Qt6Pdf` + `qpdf.dll` 图像插件、`opengl32sw.dll`、非中英 `*.qm` 翻译（保留 12 个中英）、PIL `_avif` 扩展、OpenCV 的 FFMPEG 视频后端（`_internal/cv2/opencv_videoio_ffmpeg*.dll`，本机实测 28 MB —— 本地 OCR 只用 cv2 的图像算子，不碰视频 I/O；删掉后冻结包 OCR 实测照常认出文字，见下文「随包的本地 OCR 模型」）—— 合计 125 文件 / 81 MB；
- **安全校验**：移除前做依赖闭包校验（pefile 反向 import 检测，保留的二进制若仍引用待删文件即中止）与必需清单校验（核心运行文件齐全），任一失败即中止构建；
- **效果**：onedir 目录 309 MB → 256 MB，portable zip 176.2 MB → 146.5 MB（−12.8%）；
  **注意口径**：上表与这组数字都是 **2026-09 的实测**（当时的包体还没有本地 OCR 的
  numpy / cv2 依赖）。本地 OCR 把它们带回包之后，产品变体**没有重测过**体积；
  手边有实测数字的是 OCR 探针包（2026-10-13，`--console` 最小依赖，不是产品变体）：
  `du -sm` 334 MB，删掉那一个 OpenCV 视频后端（28 MB）后 306 MB，移除清单命中
  100 项、违例 0（证据：`.scratch/screen-capture/build_ocr_hidden.out`）。
  产品变体下次出包时应该顺手量一遍并回填这里，而不是继续引用 2026-09 的数字；
- 后续需要完整 Qt 栈（例如启用 QML 界面）时加 `-SkipSlim`；
- 冒烟建议：把配置切到 `voice_chime_schedule=every_minute` 启动 exe，确认 `%APPDATA%\whale-pet-standalone-<variant>\voice_chime_cache` 新增 mp3（edge-tts 合成落盘），验证完恢复配置。

### Linux / macOS 产物瘦身（`scripts/slim_bundle_posix.py`，2026-12-18 起）

与 Windows 侧 `slim_bundle.py` **同口径**：`scripts/build_linux.sh` 与 `scripts/build_macos.sh`
（本地与 CI 共用的唯一入口）在 `verify_bundle_tts.py` 之后、中文编码自检之前自动调用
`python scripts/slim_bundle_posix.py --app-dir <产物> --platform linux|macos`；macOS 必须在
`codesign --force --deep --sign -` **之前**（删完再签，签名覆盖最终文件集）。

- **移除白名单**（依据：全仓无 QVirtualKeyboard / QtPdf 使用，与 Windows 同一事实）：
  Linux 的 `libQt6{VirtualKeyboard*,Pdf*}.so*`，macOS 的 `Qt{VirtualKeyboard,Pdf}*.framework`
  与 `libQt6*.dylib`；对应插件 `plugins/platforminputcontexts/*virtualkeyboard*` 与
  `plugins/imageformats/libqpdf.*`；PySide6 的 `qml/` 数据目录；`translations/` 只留
  zh_CN / zh_TW / en；PIL 的 avif 插件；OpenCV 的 videoio ffmpeg 后端。
- **Linux 不删 Qt Quick / Qml / OpenGL 库（与 Windows 有意不同，2026-12-18 Linux 实跑
  50122937518 闭包校验实测）**：Linux 的 `libffmpegmediaplugin.so`（音频播放必需）NEEDED
  里带着 `libQt6OpenGL/Qml/Quick.so.6`，EglFS / wayland 插件也依赖 OpenGL——闭包校验会
  拒绝；Windows 的 `ffmpegmediaplugin.dll` 不链这几个 DLL，所以 Windows 侧照删。Linux 的
  `plugins/platforminputcontexts/` 除虚拟键盘插件外一律不动（Fcitx5 中文输入插件在那里）；
  macOS 无 `opengl32sw` 项。
- **安全校验**：移除前做依赖闭包校验（Linux `readelf -dW` 读 NEEDED，macOS `otool -L` 读依赖；
  保留的二进制若仍引用待移除项即中止；工具缺失/解析失败也中止，不静默放行）与必需清单校验
  （Qt 核心库 + PySide6 绑定 + 平台/多媒体插件，瘦身前/后都要齐）。任一不过即非零退出、构建判红。
- **重复共享库符号链接去重**：Linux 产物里同名共享库常在 `_internal/` 根与 `<pkg>.libs/` /
  `PySide6/Qt/lib/` 各有一份（实测 libopenblasp 39 MB ×2、libscipy_openblas64 25 MB ×2、
  libicudata 32 MB ×2）。内容 sha256 完全相同才处理：保留包内 libs 目录那份为规范副本，
  其余**替换为指向它的相对符号链接**（两个路径照旧都能加载，不做 RPATH 推断）；
  `build-linux.yml` 的打包命令相应改 `zip -r -y`（不加 `-y` 会跟随链接把内容再存一份），
  macOS 的 `ditto -c -k` 原生保留符号链接。
- **量级说明**：Linux 包体的大头是平台 wheel 自带物（ffmpeg-linux 172 MB、cv2 82 MB）——
  上游 v4.4.0 的 Linux zip 本就是 544.6 MB（macOS 376.1 / Windows 349.3）。
- **验证**：见 [三端发布分工报告](PR-REPORT-CI-TAG-WINDOWS-ONLY-2026-12-17.md) 的「复审追加」节
  （Linux / macOS 原生 runner 上手动 dispatch 实测瘦身字节数与全绿记录）。

### 运行期应用图标：`assets/icon.ico`（三端都带）

macOS 的正式构建在最终签名前写入 `LSUIElement=true`：独立设置进程从启动起
作为 Accessory 运行，避免先登记成 Dock 最近应用再隐藏。主进程仍按
`show_dock_icon` 显式切换 Regular / Accessory；这不是取消用户的 Dock 显示设置。
实机记录见 [macOS 多屏与 Dock 修复报告](PR-REPORT-MACOS-DESKTOP-2026-10-21.md)。

`--icon assets/icon.ico`（Windows）/ `--icon assets/icon.icns`（macOS）只决定
**可执行文件 / `.app` 的图标资源**；窗口标题栏那一个图标是运行期由
`pet/application_icon.py::load_application_icon()` 从 `<_MEIPASS>/assets/icon.ico`
读出来的（源码运行时取仓库根的同一相对路径）。所以这一份本身**也必须进包**，
三个构建脚本各有一行：

| 脚本 | 那一行 |
|---|---|
| `scripts/build_onedir.ps1` | `--add-data "assets\icon.ico;assets"` |
| `scripts/build_macos.sh` | `--add-data "assets/icon.ico:assets"` |
| `scripts/build_linux.sh` | `--add-data "assets/icon.ico:assets"` |

- **为什么 `--icon` 不算数**：它写的是**文件图标**，冻结进程里窗口图标读的是
  `_MEIPASS` 布局；而**漏掉这一行不会有任何构建报错**——包照出、图标静默没有。
  （反过来，源文件**不存在**时 PyInstaller 会直接报 `Unable to find '<源>'` 并中止
  构建：本机实测 6.22.2，文件源与目录源都是这个行为。所以这里不需要再加一道存在性
  门，要守的是"这一行在不在、指向对不对"。）
- **真机实测的落点**：`--add-data "assets/icon.ico;assets"` 在冻结进程里就是
  `<_MEIPASS>/assets/icon.ico`（onedir 的 `_MEIPASS` = 安装目录里的 `_internal`；
  本机用只带这一行的最小 onedir 探针包实测：产物 `_internal/assets/icon.ico`
  419 110 字节，冻结进程里 `is_file()` 为真）。
- **macOS 上它同样在 `_MEIPASS` 里看得见（源码级推断，未在 Mac 上跑）**：
  PyInstaller 6 把**数据**目录放 `Contents/Resources`，再把整个目录交叉链接（符号
  链接）回 `Contents/Frameworks`，而 `sys._MEIPASS` 就是 `Contents/Frameworks`
  ——两条规则写在同一段源码注释里（`PyInstaller/building/osx.py`，本机装的是
  6.22.2）。`verify_rapidocr_models.py` 找产物时同时试
  `Contents/Resources/<rel>` 与 `Contents/Frameworks/<rel>`，正是同一机制的既有证据。
  Linux 无此层，`_MEIPASS` 就是产物根。
- **Linux 上更要靠它**：PyInstaller 在 Linux 忽略 `--icon`（见 `build-linux.yml`
  的说明），窗口/任务栏图标只能来自这条 `--add-data`。
- **图标本体是构建期生成的**：`scripts/make_icon.py` 从待机封面帧出
  `assets/icon.ico`（Windows 构建第 [0/3] 步；macOS 另跑 `--icns` 出 `.icns`；
  Linux 不重生成，随包用的就是入库的那一份）。入库的是**多尺寸** ICO（实测 10 档：
  256/128/96/64/48/40/32/24/20/16，419 110 字节），只为保证干净克隆与 CI 能构建
  （`.gitignore` 里是白名单）。
- **安装包不用额外条目**：`packaging/dsh-pet.iss` 的 `[Files]` 递归拷整个 onedir
  目录，`SetupIconFile` 另用同一份 ICO 作安装包图标。
- **契约测试**：`tests/test_application_icon.py` 钉住三件事——三端脚本里的
  `--add-data` 真的挂在 PyInstaller 调用上、目标目录等于产品常量
  `pet/application_icon.py::APPLICATION_ICON_RELATIVE_PATH`（`("assets", "icon.ico")`，
  唯一真相源，脚本里不抄第二份路径）、多尺寸与生成器 `make_icon.ICON_SIZES` 一致；
  顺带钉住"没有 Qt GUI 应用时不许构造 QIcon"（真实崩溃形态：无应用时
  `QIcon(<文件>)` 让进程以退出码 127 死掉，空的 `QIcon()` 无碍）与
  "缺件/坏件只回退成空图标、不抛异常"。

### PresentMon 后端已随灵动岛退役（D52，2026-11-27）

灵动岛（含「游戏帧率」段）已整体删除，`resources/presentmon/`、
`scripts/verify_presentmon.py` 与 `pet/island/game_fps.py` / `fps_monitor.py` 同批移除，
`scripts/build_onedir.ps1` 不再校验、也不再 `--add-data` 这个后端。Windows 包不再携带
任何 PresentMon 二进制，`THIRD_PARTY_NOTICES.md` 的对应小节已删除。

### 随包的本地 OCR 模型：`resources/rapidocr_models/`

「截图提取文字」（快速识屏）走**随包**的三个 ONNX 模型，加载路径上没有任何下载分支：

| 文件 | 说明 |
|---|---|
| `resources/rapidocr_models/PP-OCRv6_det_small.onnx` | 文本检测（9.5 MiB），sha256 `090f04ab…f94f` |
| `resources/rapidocr_models/PP-OCRv6_rec_small.onnx` | 文本识别（20.2 MiB），sha256 `6f327246…4884` |
| `resources/rapidocr_models/ch_ppocr_mobile_v2.0_cls_mobile.onnx` | 方向分类（0.6 MiB），sha256 `e47acedf…215c` |
| `resources/rapidocr_models/LICENSE.txt`、`MODEL_LICENSES.md` | 上游 Apache-2.0 全文与模型许可/出处声明（逐字节拷贝，随模型进包） |
| `resources/rapidocr_models/NOTICE.md` | 本目录的出处与许可说明（本项目编写） |

三个 ONNX 合计 **30.3 MiB / 31.7 MB**（31 749 509 字节，2026-10-13 实测；
`du -sm` 报 31 MB），加上许可证与说明三份文本共 22 659 字节。

- **三端都带**：`--add-data "resources/rapidocr_models;…"` 写在三个构建脚本里
  （`build_onedir.ps1` / `build_linux.sh` / `build_macos.sh`），所有变体都有。
- **引擎模块本身还要 hidden-import**（2026-10-13 交叉审查 B1）：截图的引擎走的是
  **动态 seam**——`pet/screen_capture/actions.py::_resolve_engine` 用 `importlib` 按
  字符串（`OCR_MODULE = "ocr"`）解析 `pet.screen_capture.ocr`，仓库 `pet/` 下没有一处
  静态 import 指向它，PyInstaller 的静态分析从入口摸不到。少了这条参数，模型与配置
  都在包里、**引擎模块不在**：冻结包里解析不出引擎，产品不崩，只是右键
  「截图 → 提取文字」永远置灰（本机实测：不带那条参数的包 `ocr_engine_available()`
  为假，带上的包认出字，见 `.scratch/screen-capture/build_ocr_hidden.out`）。
  三个构建脚本因此都带 `--hidden-import pet.screen_capture.ocr`
  （守卫：`tests/test_screen_capture_packaging.py`）。
  **它还决定整条依赖链在不在包里**：`rapidocr` / `cv2` / `numpy` / `onnxruntime` 都是
  靠 `ocr.py` 的静态 import 才进图的。OCR 探针包实测：不带的产物 200 MB（本地 OCR
  整条链都不在，却还扛着 31 MB 用不上的模型），带上的 334 MB——**这条 hidden-import
  是本地 OCR 在冻结包里是否存在的那一个开关**；本地 OCR 在包里的边际体积 ≈ 134 MB
  （含 31 MB 模型；探针包口径，非产品变体）。
- **还要带 rapidocr 的两份配置数据**：`config.yaml` / `default_models.yaml` 从已装的
  `rapidocr` 包里显式取（构建脚本用 `python -c "import rapidocr; …"` 解析包目录），
  落点 `_internal/rapidocr/`（macOS 的 `.app` 按 bundle 规范落在 `Contents/Resources/`
  下同名路径——产物侧的门按"存在性"找这两处，不按平台猜）。不这么做的话冻结包里引擎
  连构造都失败（2026-10-13 实测）；
  而用 `--collect-data rapidocr` 会把它 wheel 自带的同一批 30.3 MiB 模型**再收一份**，
  所以只补这两份 yaml。
- **判据只有一份，来自 `pet/screen_capture/ocr.py`**（`MODEL_FILES` / `MODEL_SHA256` /
  `MODEL_RELATIVE_DIR`）**与 `actions.py` 的 seam**（`OCR_MODULE`，脚本用
  `required_bundle_modules()` 现算，不抄第二份字面量）。缺件或换版不会让程序崩，
  只会让识别静默变差（错字/漏行）或直接报「请重新安装」，所以必须在打包阶段拦住。
- **两道门 × 三端的实际接线**（`scripts/verify_rapidocr_models.py`）：
  1. **构建前**：`python scripts/verify_rapidocr_models.py` 校验源目录里的三个模型
     （三端都有，排在 PyInstaller 之前）；
  2. **产物里**：`python scripts/verify_rapidocr_models.py --app-dir <产物根>` 从**产物**
     里判三件事——引擎模块在不在产物的模块图里（读内嵌 PYZ 的 TOC，读不出来即判失败）、
     模型在不在且 sha256 对不对、rapidocr 的两份配置在不在。三端脚本都调了它
     （Windows 在 `build_onedir.ps1`，Linux/macOS 在各自 shell 脚本里）。
  **真机跑过的只有 Windows**：`--app-dir` 在 Windows 上实测过（正例与反例都跑过，
  见 `.scratch/screen-capture/build_ocr_hidden.out`）；Linux/macOS 那一行是按同一份
  实现接的线，**从未在本机构建或运行过**（本机是 Windows），别把它当作已验证。
- **`numpy` / `cv2` 不再是「构建机环境污染」**：本地 OCR 直接 import numpy、rapidocr
  直接 import cv2，两者都是随包依赖（`requirements.txt` 已声明）。构建脚本的
  `--exclude-module` 与 `slim_bundle.py` 的 `FORBIDDEN_GLOBS` 里的 numpy 条目都已删除
  ——留着会让**每一次**构建红在一个完全正常的产物上；而排除它们曾让冻结包的 OCR
  全线不可用（2026-10-13 实测，v3 变体）。
- **升级模型**：换文件后同时改 `pet/screen_capture/ocr.py` 的 `MODEL_FILES` /
  `MODEL_SHA256`、本节的表格与 `THIRD_PARTY_NOTICES.md` 第 7 节。文件名自带版本号
  （`PP-OCRv6_*`）就是为了不让「同名不同版」成为静默替换。

### 随包的许可与声明：`LICENSE` + `NOTICE` + `THIRD_PARTY_NOTICES.md`（2026-10-17，4.4.82 追加）

三个构建脚本各加 `--add-data`（`build_onedir.ps1` 是 `"LICENSE;."`、
`"NOTICE;."` 与 `"THIRD_PARTY_NOTICES.md;."`，两个 shell 脚本用 `:` 分隔；`NOTICE`
自 4.4.82 起加入），落在**包的数据根**——onedir 里就是 `_internal/`，安装包整目录拷贝即随分发：

| 文件 | 为什么必须随包 |
|---|---|
| `LICENSE` | 项目自身的 AGPL-3.0 许可全文（4.4.82 起；上游 MerZlin 的 MIT 声明见 `NOTICE` 与 `THIRD_PARTY_NOTICES.md` 第 0 节） |
| `NOTICE` | 版权 + AGPL-3.0-or-later 声明 + §7(b) 保留署名 + 上游 MIT 声明全文 + 旧 Release 撤回说明（4.4.82 起） |
| `THIRD_PARTY_NOTICES.md` | 第 0 节是上游 MerZlin 的 MIT 版权与许可全文；第 1 节是内置点击音（`assets/sounds/duck/Ya1.mp3` / `Ya2.mp3`，MeteorNOX）的**完整 MIT 正文**；其余各节是角色素材署名限制、OCR 模型 / lunar-python 等随包第三方组件的许可与来源 |

- **为什么不能只靠源码仓库**：`assets/sounds` 一直在打（`--add-data "assets\sounds;assets\sounds"`），
  而许可正文只在仓根那份文档里。产物是独立分发的复制件，MIT 要求许可正文随复制件一起走，
  「见源码仓库的 THIRD_PARTY_NOTICES.md」对拿到 zip / 安装包 / APK 的用户不成立。
- **漏了不报错**：`--add-data` 在源文件存在时静默拷贝，删掉这两行不会有任何构建错误，
  只是产物里少三份声明（同 `assets/icon.ico` 那类失败模式）。守卫是
  [`tests/test_packaging_keyring_notices.py`](../tests/test_packaging_keyring_notices.py)：
  三端脚本里那三行必须真的挂在 `--add-data` 上、目标目录是本节的 `.`。
- **本机实测的落点**：`_internal/LICENSE` 与 `_internal/THIRD_PARTY_NOTICES.md`
  （`_MEIPASS` 指向 `_internal`，探针源码 `probe_frozen.py` 与原始输出见
  `.scratch/packaging-final-20261017/evidence.txt`；最小探针，不是产品变体）。
- **Android 侧同一件事**：`scripts/export_android_assets.py::copy_notices` 把
  `android/NOTICE.txt`、`android/LICENSE-APACHE-2.0.txt` 与仓根
  `THIRD_PARTY_NOTICES.md` 一起拷进 APK 资产根（见 [Android 文档](ANDROID.md)）。
- **新增/替换随包素材或第三方二进制时**：同步维护 `THIRD_PARTY_NOTICES.md` 的对应小节
  （换版本要同时改产品侧常量与本节表格，见各条目的「升级路径」）。

### 游戏帧率采集权限（已随灵动岛退役，D52）

灵动岛「游戏帧率」段整体删除后，本仓库不再分发 PresentMon、不再有 `pet/fps_permission.py`
或任何提权/授权入口；Windows 包也不含 `fps-helper`。本节保留标题只为指向历史报告
[`PR-REPORT-GAME-FPS-2026-10-11.md`](PR-REPORT-GAME-FPS-2026-10-11.md)（已归档口径）。

## 二、Inno Setup 安装包（正式分发）

本机已装：`%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe`（默认用户级安装位置；具体用户名不入库）
（旧文档里的 `E:\tools\InnoSetup6\ISCC.exe` 是另一台机器的便携路径；按实际安装
位置调用，或把 ISCC 所在目录加进 PATH）。
通用脚本 `packaging\dsh-pet.iss` 用 `/D` 定义编译任意变体：

> **版本号同步**：`.iss` 的默认 `MyAppVersion` 必须等于 `pet/__init__.py` 的
> `__version__`（`tests/test_final_cleanup_boundaries.py` 断言，改版本时两处一起改）；
> 编译非默认变体时显式传 `/DMyAppVersion=<同版本>`，不要把旧版本号写进安装包。

```powershell
# webm-chat（默认值，三端唯一发布变体）
E:\tools\InnoSetup6\ISCC.exe packaging\dsh-pet.iss

# gif-chat（本地调试用，不发布）
E:\tools\InnoSetup6\ISCC.exe /DMyAppShortName=dsh-pet-standalone-gif-chat /DMyAppExeName=dsh-pet-standalone-gif-chat.exe /DMyAppDir=..\dist-onedir\dsh-pet-standalone-gif-chat "/DMyAppId={{8812b1da-aedf-4de7-9ea0-51dadf65d020}}" "/DMyAppDisplay=dsh-pet-standalone-gif-chat" packaging\dsh-pet.iss
```

产物：`dist-onedir\<shortname>-setup.exe`

**AppId 一览（fork 专属，互不冲突）**：

| 变体 | AppId | 显示名 |
|---|---|---|
| webm-chat | `{{e35c4f78-1581-45c6-be60-f875cab84a40}}`（`.iss` 默认值） | `dsh-pet-standalone` |
| gif-chat | `{{8812b1da-aedf-4de7-9ea0-51dadf65d020}}` | `dsh-pet-standalone-gif-chat` |
| ~~webm~~（已删除） | `{{b68dac08-41b9-49af-9755-787d0de4e6a0}}` | Whale Pet (WebM) |
| ~~gif~~（已删除） | `{{cccd5997-5356-451b-b8c5-42de3504b441}}` | Whale Pet (GIF) |

> 2026-12-18 起三端只发布 Chat 变体：`webm` / `gif` 两个无 Chat 变体与
> `packaging/pet_entry_no_chat.py` 已删除，对应 AppId 退役不再使用。

上游的 `{{3424d6cc-af3c-4383-8797-ab520b923aa6}}` / `{{ED2590E4-A968-4E8D-B7C4-75DFE012D0E9}}`
不再使用：AppId 是 Inno 判断“同一产品升级”的唯一依据，换新值后装 fork 不会覆盖
上游安装，上游装/卸也不会动 fork。

安装包特性：

- 免管理员（`PrivilegesRequired=lowest`），默认装 `%LOCALAPPDATA%\Programs\dsh-pet-standalone`（4.4.68 起 `MyAppShortName`；非默认变体由 `/D` 覆盖），向导中**用户可自行选择任意盘符**；`AppendDefaultDirName=no`——用户选中的目录就是最终安装目录，不再在所选目录下自动追加一层产品名子目录
- 创建开始菜单/桌面快捷方式；装完可选立即运行
- 控制面板可卸载；卸载前先结束正在运行的桌宠进程（`InitializeUninstall`：
  `tasklist` 检测 + `taskkill /F /T /IM` 进程树，结束后按 `usUninstall` 流程走），
  再在删除 exe **之前**调用 `--uninstall-cleanup`（可选询问后带 `--purge`）：
  保留配置只清自启项 / Claude hooks / DSH 桥接插件；彻底清理追加清数据目录 /
  系统钥匙串凭据 / 产品临时缓存 / 全局桥接事件目录。退出码与失败记录见 `[Code]`
  段、数据目录的 `uninstall-cleanup.log`（保留配置）或 `%TEMP%` 下的
  `whale-pet-uninstall-cleanup.log`（彻底清理）。命令行可传 `/PURGE=1`（彻底清理）
  或 `/PURGE=0`（保留配置）；静默卸载未传时默认保留。安装目录里的 `_MEI*`
  **不再按名字通配删除**（见第五节）
- 语言：简体中文 + English（卸载过程的提示框统一中文，见上文「卸载行为」）

## 三、冒烟验证清单

1. 启动 `dist-onedir\<name>\<name>.exe`，8 秒后确认进程存活
2. **系统临时目录无新增 `_MEI*`**（onedir 根本不解压）
3. exe 同目录无 `_MEI*` 残留
4. 退出后进程全部结束
5. `_internal\resources\` 下**没有** `presentmon\` / `fps-helper\`（D52 起整体退役，不随包）
6. `_internal\resources\rapidocr_models\` 下有三个 `.onnx` 与 `LICENSE.txt` /
   `MODEL_LICENSES.md`，`_internal\rapidocr\` 下有 `config.yaml` /
   `default_models.yaml`（构建期已自动校验模型名称 / sha256，见上面「随包的本地 OCR 模型」）；
   点一次「截图 → 提取文字」应能认出选区里的文字。
   **注意**：上面那三样是**资源**，看得见；第二件致命的东西是**引擎模块本身**
   （`pet.screen_capture.ocr`，动态 seam 的目标，只在产物内嵌的 PYZ 里，目录里看不到），
   它由 `verify_rapidocr_models.py --app-dir` 从模块图里读出来判——手工冒烟时如果
   「提取文字」是灰的，先跑这条门，别再去看模型目录（模型全在也照样会灰）
7. `_internal\assets\icon.ico` 在包里（419 110 字节、10 档尺寸），启动后窗口标题栏
   是桌宠图标而不是系统通用图标。缺了这一件产品不崩、构建也不报错，只是图标静默
   消失，所以接线由 `tests/test_application_icon.py` 的打包契约测试守住
   （见上面「运行期应用图标」）。
   **本机实测**（真实 `windows` 平台插件，非 offscreen）：`setWindowIcon(load_application_icon())`
   之后 `WM_GETICON(ICON_BIG)` 拿到真实 HICON 句柄，不调那一行时 big/small 都返回 0
   （= 系统通用图标）；标题栏截图见 `.scratch/appicon/titlebar.png`。
8. `_internal\LICENSE` 与 `_internal\THIRD_PARTY_NOTICES.md` 在包里，后者含内置点击音的
   完整 MIT 正文。同样是"缺了不报错"的一类，见上面「随包的许可与声明」。
   **本机实测**（最小 onedir 探针，非产品变体）：`_MEIPASS/LICENSE` 与
   `_MEIPASS/THIRD_PARTY_NOTICES.md` 都在，MIT 正文逐字命中；原始输出见
   `.scratch/packaging-final-20261017/evidence.txt`。
9. **打包产物的凭据（`keyring`）能存住**：`_internal` 里有 `keyring` 包，冻结进程里
   `keyring.get_keyring()` 解析出真实后端（Windows = WinVaultKeyring）。少了它，
   任何要 API Key 的后端在缺 keyring 的包里**永远**自报「没配 Key」，而设置页
   还会报「已保存」。**本机实测**同上（同一次探针；消融对照：修复前参数的同类探针
   `import keyring` 直接 `ModuleNotFoundError`，而**构建阶段不报任何错**）。现在这一条由
   产物侧清单兜住：`verify_bundle_tts.py --app-dir` 的 `MINIMUM_MODULES` 含 `keyring`，
   真产物实测"修复前参数判缺、修复后不缺"（同 `evidence.txt`）；构建期以退出码 4 中止。
   > **D54（fork）注**：MiMo 与豆包两个收费后端已删除，内置引擎（`dsh` / `edge`；R31 / 4.4.64 起 SAPI 亦删）全部免本地
   > API Key。`keyring` 仍随所有变体无条件收集，理由改为凭据机制本身（`pet/tts_secrets`，第三方 provider
   > 即插即用）与 `chat.dsh.token` 钥匙串——与三端构建脚本的注释同口径。

## 四、变体与 `keyring`（2026-12-18：无 Chat 变体已删除）

**2026-12-18 起三端只构建 / 发布 Chat 变体**：Windows / Linux / macOS 的构建脚本与
工作流只构建 `webm-chat`（`scripts/build_onedir.ps1` 另有本地调试用 `gif-chat`，
不发布）；无 Chat 的 `webm` / `gif` 两个变体、`packaging/pet_entry_no_chat.py`
入口与对应 CI 循环全部删除。守卫见 `tests/test_ci_workflows.py` 的
`test_windows_builds_only_chat_variant` / `test_native_workflows_build_only_chat_variant` /
`test_build_scripts_only_ship_chat_variants`。运行时 `enable_chat` 能力门控保留
（测试用轻量壳、功能模块降级仍依赖它），但打包侧不再有 no-chat 入口。

（历史：2026-12-18 之前曾提供无 Chat 变体，构建时排除 `pet.chat`；以下保留 `keyring`
口径的来由。）

### `keyring` 所有变体都带（2026-10-17 修正）

2026-10-17 之前，三个构建脚本把 `keyring` 与 `pet.chat` 一起排除在 no-chat 变体之外
（Windows 是 `--exclude-module keyring`，Linux/macOS 是 `excludes="pet.chat,keyring"`），
收集参数 `--collect-all keyring` 只挂在 `*-chat` 分支里。这个组合是错的：

- 语音报时设置页（`pet/voice_chime_settings.py`）**刻意不依赖 `pet.chat`**（历史事故：
  设置页在打包版整体打不开），它在 chat / no-chat 两条链路上都注册；MiMo 与豆包这两个
  收费后端的 API Key 字段因此对所有变体都可见；
- 凭据只走 `pet/tts_secrets`：钥匙串优先，写不进去就退化为**写它的那个进程**的内存；
- 设置页默认跑在**独立进程**（`settings_process_isolation`，见 `pet/config.py`），
  真正合成的 `VoiceChimeService` 在主宠进程。于是包外无 keyring 时：用户填了 Key、
  界面报「已保存（仅本次运行）」，主进程读到的却是空串，收费后端永远自报「没配 Key」，
  而界面上没有任何一处说得出原因。
  > **D54（fork）注**：上面「MiMo 与豆包这两个收费后端的 API Key 字段对所有变体都可见」已不成立——两个
  > 后端连同其 Key 字段都已删除；`pet/voice_chime_settings.py` 现为 `pet/voice/chime_settings.py`。
  > 保留 keyring 的现行理由见本节上文的 D54 注。

所以现在：`--collect-all keyring` 在**三端所有变体**都无条件生效，`keyring` 不再出现
在任何排除清单里（2026-12-18 起已无 no-chat 变体与 `pet.chat` 排除）。守卫是
[`tests/test_packaging_keyring_notices.py`](../tests/test_packaging_keyring_notices.py)
（构建参数清单）＋ [`tests/test_tts_secrets.py`](../tests/test_tts_secrets.py)（跨进程读不到
的行为回归）。界面对这条链路的说法：写失败时行状态是「没能保存上（只在本进程内存，重启
就没了）」并弹一次提示，**不再**出现「已保存」或「本次运行有效」这类承诺。

**产物侧还有一道门**：`scripts/verify_bundle_tts.py` 的兜底清单
（`MINIMUM_MODULES`）里加了 `keyring`——三端构建在 PyInstaller **之后**都会跑它的
`--app-dir`，少带 keyring 即以退出码 4 中止。只钉脚本里的 `--collect-all` 不够：
`--collect-all` 在包收集不到时只打一行 WARNING 就继续（这正是那个脚本存在的理由）。
真产物实测：修复后的参数 keyring 在包里、修复前的参数（`--exclude-module keyring`）判缺，
原始输出见 `.scratch/packaging-final-20261017/evidence.txt`。

打包验收至少包含：

```powershell
$env:QT_QPA_PLATFORM = "offscreen"
python -m pytest -q tests/test_config_key_migration.py
python -m pytest -q tests/test_packaging_keyring_notices.py tests/test_tts_secrets.py
```

## 五、注意事项

- **开机自启**：onedir 不需要 `start /D` 切目录（无解压），`pet/autostart.py` 现有命令无害可保留
- **`_MEI` 遗留清理按归属，不按名字**：`pet/app.py` 启动时仍调用
  `_cleanup_stale_runtime_dirs`，但 `pet/runtime_cleanup.py` 现在的候选前提是本产品
  自己的归属标记（`_MEIPASS` 里的 `.dsh-pet-runtime-owner`，两个冻结入口启动时写）：
  名字（`_MEI数字`）+ 年龄只用于筛选，**没有标记的目录一个字节都不动**——系统 Temp
  里的同名目录属于别的 PyInstaller 应用，按名字通配删除等于清别人的解包资源。
  链接/junction/重解析点不跟随，删除前复核归属与身份（防扫描与删除之间的替换）。
  因此**旧 onefile 版本留下的 `_MEI`（无标记）不会被自动清理**：这是刻意的安全降级，
  要清就人工确认后删。卸载侧同理：ISS 已去掉 `{app}\_MEI*` 通配条目
- **冻结入口的参数分流**：`--uninstall-cleanup`（可带 `--purge`）与 `--settings` 都在
  `import pet.app` 之前分流（否则会拉成一只完整桌宠）；卸载清理的退出码非 0 时，
  卸载日志记录退出码，交互式卸载还会弹提示，结果追加到配置目录的
  `uninstall-cleanup.log`（保留配置）或 `%TEMP%` 下的
  `whale-pet-uninstall-cleanup.log`（`--purge` 彻底清理，数据目录已删故不写回）
- **本机遗留旧自启项**：注册表 `HKCU\...\Run` 里的 `DesktopPet = E:\software\AI\AI的有用工具\打字统计\dist\DesktopPet.exe` 是 7 月的旧 onefile 构建（无 `start /D`、解压在 C 盘 Temp），建议删除或替换，避免开机双桌宠 + 继续污染 C 盘
- GIF 变体体积大（800MB+），zip/安装包较慢；WebM 变体约 124MB

## 六、CI 验证与三端手动构建（2026-10-11）

> **fork 最终发布分工（2026-12-17 定稿）：Windows 本地打包 + API 建 Release，
> `v*` tag 只触发 `build-linux.yml` / `build-macos.yml` 两条原生构建**，把两端
> 的 `webm-chat` zip 挂到同一个 Release（正文由本地 API 写入，CI 只加资产）。
> 2026-12-18 起三端只发布 Chat 变体（`webm-chat`），无 Chat 变体已删除。
> 此前 fork 的模块级 `ctypes.WINFUNCTYPE` 回归与 17/18 条 Windows 专属测试断言
> 已修，两端主套件在原生 runner 上验证；上游同口径、v4.4.0 三端全绿 8 资产。
> 守卫见 `tests/test_ci_workflows.py::TestBuildWorkflowStructure::test_tag_push_trigger_only_on_linux_macos`
> 与 `TestReleaseBoundary::test_native_release_step_keeps_existing_release_published`（两端
> `draft: false`：action-gh-release v2 复用已有 Release 时沿用其 draft 状态，该输入在
> 新建分支才起作用——tag 先于 Release 推送时也能 finalize 成已发布，不停在草稿）。

### 手动运行构建工作流

`build-windows.yml` / `build-macos.yml` / `build-linux.yml` 都支持
Actions → *Run workflow* 手动运行，两个输入：

| 输入 | 默认 | 作用 |
|---|---|---|
| `source_ref` | 空 | 要构建的 ref/SHA。留空 = 触发本 workflow 的 ref（事件默认检出）。三端对齐同一棵树时三端填**同一个提交** |
| `upload_artifacts` | `false` | 是否把产物上传为 Actions artifact。手动默认**不上传**（不往公共仓库堆大产物）；显式打开才上传（Linux/macOS 另有 `v*` tag 触发） |

手动运行**不会**创建或改写 Release：`Publish Release` 只在 `push` + `refs/tags/` 时执行，
手动把 ref 指到 tag 也不算。`v*` tag 推送时只有 Linux/macOS 开跑，并把 `webm-chat` zip
挂到**本地已建好并发布**的同名 Release（正文不传、`generate_release_notes: false` 保留原文；
`draft: false` 保证新建分支也会 finalize 发布）；Windows 工作流不再随 tag 开跑，产物由本地构建 + API 上传。
每个工作流会把「这次构建的是哪棵树 + 装了什么」写进 run
summary（`git rev-parse HEAD`、`github.sha`、`python --version`、`node --version`、
`pip freeze`）——三端 artifact 对不对得上，看这一步的 SHA。

`pr-test.yml` 是 PR/手动两种触发（fork 2026-12-14 起 `push` 不再触发：本仓库以私有仓库
发布，Actions 按分钟扣额度；守卫见 `tests/test_ci_workflows.py::test_main_push_does_not_trigger`）：
手动运行也有 `source_ref`，用于三端跨平台
对齐同一棵树。**PR 事件仍检出合并提交**（`refs/pull/N/merge`，见 run summary 里同时
记录的 head sha 与 merge sha）——"集成后才有红绿判定"的语义不为对齐需求让步。

### 帧序列素材在 CI 里怎么来

`assets/characters/<角色>/frameseq/` 是刻意不入库的派生产物（`.gitignore`），干净检出里
必然没有；而构建对素材整树拷贝 `assets/characters`（缺了不报错）。因此三条 build
工作流在构建前都会跑一次：

```bash
python scripts/prepare_frameseq_bundle.py --character dafeiyu
```

顺序是「先验证 → 缺才转 → 转完再验」：素材已完整（缓存命中）直接跳过转换；不完整才跑
`tools/convert_frameseq.py --character dafeiyu --include random,events`（`--include`
不可省：该 CLI 默认只转热集 11 段，而构建门要**全树 106 段**），全量冷转约 28 min。
素材只准备一次，不重复转。

- **缓存**：`actions/cache` 缓存 `assets/characters/*/frameseq`，key 由
  `python scripts/prepare_frameseq_bundle.py --print-cache-key` 算出 = 源 webm 摘要 +
  转换器/供给实现摘要 + 当前编码档 + 平台/Python/Pillow/imageio-ffmpeg 版本。命中即近零
  成本；**坏缓存不会被盲跳过**（唯一放行依据是验证器的真实退出码，陈旧档 / 半成品世代
  目录 / 源身份不符都会被判红并触发重转）。
- 缓存内容是**本仓库公开源素材的派生物**，不含任何 secret，也不是发布产物。
- **硬门在脚本里，不在 workflow 里**：`scripts/build_onedir.ps1`（非 GIF 变体）、
  `scripts/build_macos.sh`、`scripts/build_linux.sh` 都在 PyInstaller 起跑前调用
  `scripts/check_frameseq_bundle.py`，非零即中止构建。GIF 变体跳过本门：它打包
  `assets/characters_gif`（`convert_to_gif.py` 直出），没有 frameseq 这一层。
  本地构建与 CI 因此是同一口径。

### 本批未覆盖（如实）

CI 这一层只做了 test/build 门与元数据记录：**没有**新增启动/退出冒烟
（`--uninstall-cleanup` 会动 hooks 与注册表，不当冒烟用），启动与退出验证仍是实机欠项。
macOS / Linux 的真实构建必须在对应 runner 上跑过才算通过——本机（Windows）只验证了
工作流的静态结构、shell 脚本语法与素材供给入口的真实命令行为。

*（内容由AI生成，仅供参考）*
