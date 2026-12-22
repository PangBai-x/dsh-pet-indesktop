# -*- coding: utf-8 -*-
"""打包面：收费 TTS 凭据要能真的存住，第三方许可要真的随包走。

两条都是**发布阻断级**的缺陷，共同点是「产品界面看不出来」：

1. **keyring 被 no-chat 变体排除**（``build_onedir.ps1`` 与两个 shell 脚本原本把
   ``keyring`` 和 ``pet.chat`` 一起排除）。可语音报时设置页在 chat / no-chat 两条链路上
   都注册（它刻意不依赖 ``pet.chat``），MiMo / 豆包这两个收费后端照旧出现、照旧收
   API Key——只是那个 Key 永远只能落进**写它的进程**的内存里。设置页默认跑在独立
   进程（``settings_process_isolation``），真正合成的 ``VoiceChimeService`` 在主宠
   进程，于是用户填完 Key、界面报「已保存」，而收费后端永远自报「没配 Key」。
   跨进程读不到这件事本身的行为回归在 ``tests/test_tts_secrets.py``，本文件只钉
   **构建参数清单**：四个变体一个都不能少 keyring，且不许再排除它。
2. **LICENSE / THIRD_PARTY_NOTICES.md 不随包**。内置点击音
   （``assets/sounds/duck/Ya1.mp3`` + ``Ya2.mp3``，MIT，MeteorNOX）的许可正文只写在
   仓根 ``THIRD_PARTY_NOTICES.md`` 里，而三端构建只打 ``assets/sounds``、``--add-data``
   里没有那份声明；APK 侧同样只把 ``android/NOTICE.txt`` 拷进资产，MIT 正文靠一句
   「见源码仓库的 THIRD_PARTY_NOTICES.md」交代——那不是随包分发，是给用户一个
   他手里没有的链接。MIT 要求许可正文随复制件一起走。
"""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO))

PS1 = REPO / "scripts" / "build_onedir.ps1"
SHELLS = {
    "linux": REPO / "scripts" / "build_linux.sh",
    "macos": REPO / "scripts" / "build_macos.sh",
}
BUILD_SCRIPTS = [PS1, *SHELLS.values()]
ANDROID_EXPORT = REPO / "scripts" / "export_android_assets.py"
ANDROID_GRADLE = REPO / "android" / "app" / "build.gradle.kts"
ANDROID_NOTICE = REPO / "android" / "NOTICE.txt"
NOTICES = REPO / "THIRD_PARTY_NOTICES.md"

#: 随包分发的三份声明（仓根）：项目自身的 AGPL 许可（LICENSE）+ NOTICE（AGPL 声明与上游 MIT 声明）
#: + 第三方素材/组件声明。
BUNDLED_NOTICES = ("LICENSE", "NOTICE", "THIRD_PARTY_NOTICES.md")
#: D54（2026-11-27 用户口径）后内置 TTS 引擎只剩 edge（4.4.64 起 SAPI 亦删），**全部免凭据**；
#: keyring 仍随每个变体走（构建断言不变），理由改为「凭据机制本身（``pet/tts_secrets``、
#: 第三方 provider 即插即拔）+ `chat.dsh.token` 钥匙串」，不再依赖收费后端的存在。
MIT_GRANT = "Permission is hereby granted, free of charge"
METEORNOX_COPYRIGHT = "Copyright (c) 2025 MeteorNOX"


def _args_block(text: str) -> str:
    """shell 脚本里的 PyInstaller 参数数组（``args=(`` … ``)``）。"""
    start = text.index("args=(")
    return text[start : text.index(")\n", start)]


def _pyinstaller_command(text: str) -> str:
    """Windows 脚本里真正交给 PyInstaller 的那段命令（不认注释里的字样）。"""
    return text[text.index("python -m PyInstaller") : text.index("$entry\n")]


# ==================================================== 一、keyring 必须随每个变体走


def test_builtin_tts_engines_need_no_credentials_but_keyring_stays():
    """前提更新（D54）：内置引擎全部免凭据，keyring 仍无条件随每个变体。

    旧前提「收费 TTS 后端的凭据字段对每个变体可见」已随 doubao/mimo 退役不成立；
    构建断言（collect-all keyring）保留的理由：``pet/tts_secrets`` 的凭据机制本身
    （第三方 provider 即插即拔）与 ``chat.dsh.token`` 钥匙串仍在，且按变体分叉
    收集参数带来的维护成本大于收益。
    """
    from pet import tts

    for provider in tts.settings_providers():
        assert not tts.secret_fields(provider), (
            f"{provider.id} 免凭据是 D54 口径的前提，出现凭据字段要回来改本文件的叙事"
        )

    page = (REPO / "pet" / "voice" / "chime_settings.py").read_text(encoding="utf-8")
    assert "pet.chat" not in page and "from .chat" not in page, (
        "语音报时设置页刻意不依赖 pet.chat（no-chat 变体也要能打开），别把它接回 chat 链"
    )
    dialog = (REPO / "pet" / "modern_settings_dialog.py").read_text(encoding="utf-8")
    assert "self.voice_chime_page = VoiceChimeSettingsPage(self.config, self)" in dialog, (
        "语音报时页必须在设置对话框里无条件构造（不是 chat 分支里）"
    )


def test_windows_build_collects_keyring_for_every_variant():
    text = PS1.read_text(encoding="utf-8")

    assert "'--collect-all', 'keyring'" in text, "keyring 的收集参数不见了"
    assert "'--exclude-module', 'keyring'" not in text, (
        "keyring 一旦被排除，no-chat 变体的收费后端凭据就只能留在设置进程内存里"
    )
    assert "$keyringCollect = if ($noChat)" not in text, (
        "keyring 不许再按变体分叉：no-chat 变体同样有收费后端"
    )
    assert "@keyringCollect" in _pyinstaller_command(text), "收集参数没真的交给 PyInstaller"


def test_windows_build_has_only_chat_variants():
    """2026-12-18 起三端只发 Chat 变体：no-chat 入口与 pet.chat 排除分支都已删除。"""
    text = PS1.read_text(encoding="utf-8")

    assert "pet_entry_no_chat" not in text
    assert "'--exclude-module', 'pet.chat'" not in text
    assert "'webm-chat'" in text and "'gif-chat'" in text


def _load_tts_gate():
    """按文件路径加载产物侧自检脚本（``scripts/`` 不是包，import 不进来）。"""
    spec = importlib.util.spec_from_file_location(
        "verify_bundle_tts", REPO / "scripts" / "verify_bundle_tts.py")
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules["verify_bundle_tts"] = module
    spec.loader.exec_module(module)
    return module


def test_the_product_gate_demands_keyring_in_every_bundle():
    """产物侧清单（`verify_bundle_tts.MINIMUM_MODULES`）必须要求 keyring。

    只钉构建脚本「写了 --collect-all keyring」不够：`--collect-all` 在包装不上的时候
    只打一行 WARNING 就继续（这正是这个脚本存在的理由）。清单里有了它，任何变体少带
    keyring 都会在构建期以退出码 4 中止——真产物实测（`.scratch/packaging-final-20261017`）：
    修复后的参数 `keyring` 在包里，修复前的参数（`--exclude-module keyring`）判缺。
    """
    gate = _load_tts_gate()
    assert "keyring" in gate.MINIMUM_MODULES

    # 这份清单必须真的被构建调用（三端产物出包之后各跑一次）
    for script in BUILD_SCRIPTS:
        text = script.read_text(encoding="utf-8")
        anchor = text.index("python -m PyInstaller") if script == PS1 else text.index("-m PyInstaller")
        call = "verify_bundle_tts.py --app-dir"
        assert call in text, f"{script.name} 没跑产物侧 TTS 清单自检"
        assert text.index(call) > anchor, f"{script.name} 的清单自检必须在产物出来之后跑"


@pytest.mark.parametrize("name", sorted(SHELLS))
def test_shell_builds_collect_keyring_for_every_variant(name):
    text = SHELLS[name].read_text(encoding="utf-8")

    assert "--collect-all keyring" in text, "keyring 的收集参数不见了"
    assert "keyring" in _args_block(text), "收集参数必须在无条件的 args 数组里"
    assert "--exclude-module keyring" not in text, (
        "keyring 一旦被排除，no-chat 变体的收费后端凭据就只能留在设置进程内存里"
    )
    assert "pet.chat,keyring" not in text, "no-chat 变体只该排除 pet.chat"
    assert "--collect-all keyring" not in text[text.index('if [[ "$name" == *-chat ]]') :], (
        "keyring 不许再挂在 *-chat 条件分支里"
    )


# ==================================================== 二、许可与声明必须随包


@pytest.mark.parametrize("script", BUILD_SCRIPTS, ids=lambda p: p.name)
def test_desktop_builds_carry_the_license_and_the_notices(script):
    """三端构建都要把仓根的 LICENSE 与 THIRD_PARTY_NOTICES.md 打进包。

    目标目录是包的数据根（onedir 的 ``_internal``）——内置点击音的 MIT 正文就在
    THIRD_PARTY_NOTICES.md 里，只打 ``assets/sounds`` 等于只分发素材、不分发许可。
    """
    text = script.read_text(encoding="utf-8")
    separator = ";" if script == PS1 else ":"
    command = _pyinstaller_command(text) if script == PS1 else _args_block(text)

    for name in BUNDLED_NOTICES:
        target = f"{name}{separator}."
        assert target in text, f"{script.name} 没有把 {name} 打进包（声明必须随产物分发）"
        wired = [
            line for line in command.splitlines()
            if "add-data" in line and target in line
        ]
        assert wired, (
            f"{script.name} 里的 {name} 没挂在 --add-data 上（写进源码但不交给 "
            f"PyInstaller 等于没写）"
        )


def test_notices_carry_the_full_mit_text_for_the_click_sounds():
    """声明文件里必须有内置点击音的完整 MIT 正文（不是只有一行署名）。"""
    text = NOTICES.read_text(encoding="utf-8")
    section = text.split("## 1. DeepSeek Balance Whale Widget Sound Assets", 1)[1].split(
        "\n---\n", 1
    )[0]
    assert "assets/sounds/duck/Ya1.mp3" in section and "assets/sounds/duck/Ya2.mp3" in section
    assert METEORNOX_COPYRIGHT in text
    assert MIT_GRANT in text


def _load_android_exporter():
    """按文件路径加载导出脚本（``scripts/`` 不是包，import 不进来）。"""
    spec = importlib.util.spec_from_file_location("export_android_assets", ANDROID_EXPORT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    sys.modules["export_android_assets"] = module
    spec.loader.exec_module(module)
    return module


def test_android_export_carries_the_notices_into_the_apk_assets(tmp_path):
    """APK 资产里要有声明文件本体，且 MIT 正文真的在资产里（不是一句链接）。"""
    module = _load_android_exporter()
    output = tmp_path / "assets"
    output.mkdir()

    written = module.copy_notices(output)

    names = sorted(path.name for path in written)
    assert names == ["LICENSE-AGPL-3.0.txt", "LICENSE-APACHE-2.0.txt",
                   "NOTICE-PROJECT.txt", "NOTICE.txt", "THIRD_PARTY_NOTICES.md"]
    for name in names:
        assert (output / name).is_file(), f"{name} 没有真的落进资产"

    exported = (output / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")
    assert METEORNOX_COPYRIGHT in exported
    assert MIT_GRANT in exported
    assert "THE SOFTWARE IS PROVIDED \"AS IS\"" in exported, "MIT 正文不完整"


def test_android_notice_points_at_a_file_that_ships_inside_the_apk():
    """NOTICE.txt 里那段 MIT 说明不许再指向"源码仓库"（用户手里只有 APK）。"""
    text = ANDROID_NOTICE.read_text(encoding="utf-8")
    paragraph = text.split("Click sound pair bundled", 1)[1].split("\n\n", 1)[0]

    assert METEORNOX_COPYRIGHT in paragraph
    assert "THIRD_PARTY_NOTICES.md" in paragraph
    assert "source repository" not in paragraph, (
        "声明不能把用户指向他手里没有的源码仓库——那份文件现在就在 APK 资产里"
    )


def test_android_gradle_tracks_the_notice_input():
    """Gradle 的输入清单要含声明文件，否则改了声明不会触发资产重导出。"""
    text = ANDROID_GRADLE.read_text(encoding="utf-8")
    assert 'inputs.file(repository.resolve("THIRD_PARTY_NOTICES.md"))' in text
    assert 'inputs.file(repository.resolve("LICENSE"))' in text
    assert 'inputs.file(repository.resolve("NOTICE"))' in text


def test_packaging_doc_registers_the_keyring_rule_and_the_notices():
    """文档面：这两条都是"漏了也不报错"的静默失效，必须写进打包文档。"""
    doc = (REPO / "docs" / "ONEDIR_PACKAGING.md").read_text(encoding="utf-8")
    assert "keyring" in doc
    assert "THIRD_PARTY_NOTICES.md" in doc
    assert "LICENSE" in doc


# ==================================================== 三、构建脚本的编码契约


def test_windows_build_script_keeps_its_utf8_bom():
    """`build_onedir.ps1` 必须带 UTF-8 BOM。

    PowerShell 5.1 **没有** BOM 时按系统 ANSI 码页读 `.ps1`，而这份脚本里全是中文
    注释与中文报错——GBK 环境下会被解成乱码，重则破坏引号配对（脚本里那段"可执行
    字符串保持纯 ASCII"的警告讲的就是这件事）。本轮改这个文件时就踩过一次：BOM 在
    编辑器往返里丢了，而 `Parser::ParseFile` 在本机（中文系统 + UTF-8 环境）**照样
    通过**，diff 里只表现为"首行变了"——只有当构建真在别的中文机器上跑才会暴露。
    """
    assert PS1.read_bytes().startswith(b"\xef\xbb\xbf"), (
        "build_onedir.ps1 的 UTF-8 BOM 丢了；PowerShell 5.1 会按 ANSI 码页读它"
    )


# ==================================================== 四、keyring 的 Windows 后端依赖
def test_build_scripts_collect_keyring_windows_backend_dependency():
    """`--collect-all keyring` 收的是 keyring 自己，不带它的 Windows 后端依赖。

    归因纠正（2026-10-19 实测 PYZ）：4.3.3 的包**并不缺** `win32ctypes`——`_internal`
    目录里没有，但 exe 内嵌 PYZ 里有 27 个 `win32ctypes.*` 模块（PyInstaller 自带的
    hook 收的），冻结包里可以正常导入。所以"缺这个模块"不是那次 401 的根因。
    显式收集仍然要留：隐式 hook 一旦与 keyring 版本失配就会静默丢，症状是钥匙串后端
    不可用（凭据只活在写它的进程内存里）。
    """
    repo = Path(__file__).resolve().parents[1]
    script = (repo / "scripts" / "build_onedir.ps1").read_text(encoding="utf-8")
    assert "win32ctypes" in script, "构建脚本必须显式收集 win32ctypes"
    assert "--collect-all', 'win32ctypes'" in script, (
        "要以 --collect-all 收集（它自己的子模块也要带）")

    verifier = (repo / "scripts" / "verify_bundle_tts.py").read_text(encoding="utf-8")
    assert "WINDOWS_ONLY_MODULES" in verifier and "win32ctypes.pywin32.win32cred" in verifier, (
        "构建期兜底清单要钉住它（按目标平台生效）：Windows 包缺了就以退出码 4 中止")

    requires = (repo / "requirements.txt").read_text(encoding="utf-8")
    assert "pywin32-ctypes" in requires, "运行时依赖要显式声明（不靠 keyring 带）"


# ==================================================== 四、许可证与上游 MIT 声明（v4.4.82，2026-12-22）


def test_project_license_is_agpl_and_notice_keeps_the_upstream_mit_grant():
    """仓根 LICENSE 为 AGPL-3.0 全文；NOTICE 保留上游 MerZlin 的 MIT 声明全文。"""
    license_text = (REPO / "LICENSE").read_text(encoding="utf-8")
    assert "GNU AFFERO GENERAL PUBLIC LICENSE" in license_text
    assert "Version 3, 19 November 2007" in license_text

    notice = (REPO / "NOTICE").read_text(encoding="utf-8")
    assert "GNU Affero General Public License" in notice
    assert "PangBai-x/dsh-pet-indesktop" in notice
    assert "section 7(b)" in notice
    assert "Copyright (c) 2026 Merzlin" in notice, "上游 MIT 版权行必须保留"
    assert MIT_GRANT in notice, "上游 MIT 许可正文必须原样保留"
    assert "v4.4.77" in notice and "withdrawn" in notice, (
        "旧的 v4.4.77 及更早 Release 已撤回删除的说明要留着")
    assert "repository history was reset" in notice, "历史重置为单条 AGPL 初始提交要写明"
    assert "CC BY-NC-SA" in notice, "非 AGPL 授权的第三方素材要写明"


def test_third_party_notices_keeps_upstream_mit_section_zero():
    """THIRD_PARTY_NOTICES 第 0 节保留上游 MIT 版权与许可全文。"""
    text = NOTICES.read_text(encoding="utf-8")
    assert "## 0. Upstream Project" in text
    section0 = text.split("## 0. Upstream Project", 1)[1].split("## 1. DeepSeek", 1)[0]
    assert "MerZlin/dsh-pet-indesktop" in section0
    assert "Copyright (c) 2026 Merzlin" in section0
    assert MIT_GRANT in section0


def test_readme_and_upstream_doc_state_the_agpl_switch():
    readme = (REPO / "README.md").read_text(encoding="utf-8")
    assert "AGPL-3.0-or-later" in readme
    assert "v4.4.82" in readme
    upstream = (REPO / "UPSTREAM.md").read_text(encoding="utf-8")
    assert "AGPL-3.0-or-later" in upstream
    assert "MIT" in upstream and "MerZlin" in upstream
