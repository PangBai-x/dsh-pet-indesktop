# PR 报告：Windows 包体回落（fork 4.4.80）

## 一、问题与根因

4.4.72 起 Windows 包比 4.4.65 大约多 123 MB；Linux 和 macOS 基本不变。

| 版本 | Windows portable | Windows setup | Linux zip | macOS zip |
|---|---:|---:|---:|---:|
| v4.4.65 | 349666786 | 299574134 | 494528874 | 348668051 |
| v4.4.72 | 475627864 | 424109160 | 494545751 | 348684615 |
| v4.4.77 | 473167139 | 422664711 | 494559777 | 348698730 |

原因：`assets/characters/xiaoke/` 是素材包的本地工作树，没有入库。
它自带 `.gitignore: *`，所以 `git ls-files` 为空。
Windows 脚本用 `--add-data assets/characters;assets/characters` 整树拷贝，把它带进了包。
CI 干净检出没有这个目录，所以 Linux 和 macOS 不受影响。

证据：4.4.77 产物里的 `_internal/assets/characters` 有 `shenshen` 149371589 B 和 `xiaoke` 123211851 B。
其中 `xiaoke`：videos 42657437 B、frameseq 78715316 B、artwork 1824731 B、其余 14367 B。
4.4.65 产物同目录只有 `shenshen` 149371589 B。不是依赖或压缩问题。

## 二、修改文件说明

| 文件 | 改动 |
|---|---|
| `scripts/bundle_assets_manifest.py`（新，+71） | 以 `pet.catalog.CHARACTERS` 为唯一来源，按变体和平台输出内置角色的 `--add-data` 条目；缺目录退出 1 |
| `scripts/build_onedir.ps1`（+15/-4） | 删除整树拷贝；PyInstaller 前读清单逐条传入；循环变量改名 `$assetEntry`，不覆盖入口变量 `$entry` |
| `scripts/build_linux.sh`（+15/-3） | 删除整树拷贝；逐条读清单；循环变量改名 `asset_entry`，不覆盖入口变量 `entry` |
| `scripts/build_macos.sh`（+15/-3） | 同 Linux |
| `tests/test_packaging_builtin_characters.py`（新，+86） | 5 条回归门：清单内容、gif 变体、未知变体、三端脚本接线且不覆盖入口变量、`xiaoke` 不进清单 |
| `docs/ONEDIR_PACKAGING.md`（+30） | 新增「只打内置角色」节 |
| `README.md`（+1） | v4.4.80 条目 |
| `docs/fork-deltas-archive.md`、`docs/fork-deltas.md` | R32 追加 4.4.80 段（32 轮 / 242 段） |
| `pet/__init__.py`、`packaging/dsh-pet.iss` | 版本 4.4.79 -> 4.4.80 |
| `AGENTS.md`、`docs/INDEX.md`、本报告 | 快照基线与报告登记 |

行为边界：`xiaoke` 仍由可下载素材包安装到用户数据目录，不随包分发；源码素材不删除。

## 三、性能分析

- 构建期：少拷贝 123 MB 素材；本机重打 5m25s，主要耗时仍为 PyInstaller 分析与 Qt 瘦身。首轮 20s 失败是循环变量覆盖入口 `$entry`，改名 `$assetEntry` 后通过。
- 包体：portable zip 349,717,471 B（333.5 MiB），比 v4.4.77 少 123,449,668 B（-26.1%），与移除的 `xiaoke` 123,211,851 B 相符；比 v4.4.65 多 50,685 B。onedir 592,830,260 B。
- 运行期：无影响。内置角色仍为 `assets/characters/dafeiyu`，角色发现、切换与素材包安装不变。

## 四、实机运行记录

- 2026-12-22 本机 Windows 重打 `build_onedir.ps1 -Variant webm-chat`：TTS 7.3.1 OK；bridge 零依赖 import OK；frameseq gate PASS（2 角色 / 120 clip）；OCR 三模型 sha256 OK。
- PyInstaller 成功；`slim_bundle_assets.py` 仅删 `dafeiyu` 的 4 个 events/random 目录（22,962 文件 / 1,325.1 MiB）；产物不含 `xiaoke`。
- `slim_bundle.py` 删 129 文件 / 释放 92.83 MB；编码检查、OCR 产物校验、TTS 1857 frozen / 27 required、DLL 链均 OK；主窗 1.0s、`--settings` 1.8s 冒烟通过。
- 产物：`_internal/assets/characters` 仅 `dafeiyu`（149 MB）；onedir 592,830,260 B；portable zip 349,717,471 B，sha256 `0f5297bee930663f1c23dd8ea283737c23feb39be0554dd8310b4828790e6b84`。未编译 setup.exe，未上传或修改 Release。
- 测试：新增 5 passed；打包/CI 切片 91 passed；全量并行 `scripts/run_parallel_suite.py` → 371 文件 / 7455 用例 **7440 passed / 0 failed / 15 skipped / 0 errors**（233.7 s）；ruff、`git diff --check`、`ledger_index.py --check` 通过。
- 遗留：Linux/macOS 未本机重打，仅 `bash -n` 与静态守门测试；setup.exe 未编译；外机升级未实测。
