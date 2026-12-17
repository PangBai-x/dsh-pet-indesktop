# -*- coding: utf-8 -*-
"""语音报时设置页的呈现回归：本地引擎参数折叠、凭据组、文案与默认引擎。

机主 2026-10-13 原话：「现在语音界面的各种信息太复杂了，需要整理，写得更人性化和简洁一点」。
D54（2026-11-27 用户口径）后本地引擎只剩 **edge / Windows 本地（sapi）** 两个
（doubao / mimo 退役；插件合成不占引擎下拉）。这一组用例锁五件事：

1. 当前引擎的字段平铺在最上面，其余引擎**折起来但看得见**（折叠头 + 展开按钮）；
2. 换引擎时当前引擎排到最前，其余引擎回到收起态；
3. 凭据字段（用假 provider 代位——内置引擎已全部免凭据）单独进「要你自己去拿的
   凭据」组，界面不出现接口地址 / 资源号 / 错误码这类技术细节；
4. 默认引擎是免凭据的 edge（面向公众发包时开箱即有声）；
5. 「使用插件的语音合成」开关出现在语音合成卡上（插件侧才是音色/供应商配置）。

行会被「语音」域收进一张平卡（现代设置对话框的域收集机制只搬 ``SettingRow``），
所以折叠必须落在行上——这些用例既看设置页自身，也在真实对话框里看搬家之后的样子。
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))

from pet import tts  # noqa: E402
from pet.settings_widgets import SettingRow, SettingsCard  # noqa: E402
from pet.voice_chime import DEFAULT_BACKEND, clean_backend, default_chime_config  # noqa: E402
from pet.voice.chime_settings import VoiceChimeSettingsPage  # noqa: E402
from pet.voice_chime_tts_panel import (  # noqa: E402
    COLLAPSE_TEXT,
    CREDENTIAL_HINT,
    CREDENTIAL_TITLE,
    DISABLED_SUFFIX,
    EXPAND_TEXT,
)

#: 设置页上不许再出现的技术细节（2026-10-13 机主口径：那些只留在 provider 的
#: docstring/注释里，界面不讲课）。
TECHNICAL_MARKERS = (
    "http",
    ".com",
    "www.",
    "seed-tts",
    "uranus",
    "55000000",
    "voices.md",
    "ark-skills",
    "接口",
    "错误码",
    "资源号",
    "uuid",
    "sapi5",
    "ffmpeg",
    "comtypes",
    "keyring",
)

BACKEND_IDS = ("edge", "sapi")


def _qapp():
    from PySide6.QtWidgets import QApplication

    return QApplication.instance() or QApplication([])


def _page(tmp_path, backend: str | None = None) -> VoiceChimeSettingsPage:
    from pet.config import Config

    _qapp()
    cfg = Config(base=tmp_path)
    if backend is not None:
        cfg.set("voice_chime_tts_backend", backend)
    return VoiceChimeSettingsPage(cfg)


@pytest.fixture
def fake_secret_provider():
    """注册一个带钥匙串字段的假引擎（内置引擎已全部免凭据，凭据组代位用例）。"""
    from pet.tts.base import TtsField, TtsProvider, register, unregister

    class _FakeKeyed(TtsProvider):
        id = "fake-keyed"
        label = "假凭据引擎"
        fields = (
            TtsField(
                "model", "voice_chime_fake_model", "模型",
                "假引擎的模型名。",
                kind="text", default="",
            ),
            TtsField(
                "api_key", "voice_chime_fake_api_key", "API Key",
                "假引擎的钥匙。",
                kind="secret", default="", secret_ref="tts/fake-keyed",
            ),
        )

        def plan(self, values):
            return {"provider": self.id, "ext": "wav"}

    register(_FakeKeyed())
    try:
        yield tts.get("fake-keyed")
    finally:
        unregister("fake-keyed")


# ============================================================ 折叠
def _block_card(page) -> SettingsCard:
    """承载「本地语音引擎」参数块的设置卡（家页与域平卡都是它）。"""
    from pet.settings_widgets import SettingsSection

    for section in page.findChildren(SettingsSection):
        card = section.findChildren(SettingsCard)
        if card and any(row.objectName() == "settingRow_voice_chime_tts_backend" for row in card[0].rows):
            return card[0]
    raise AssertionError("找不到本地语音引擎的参数卡")


def _keys(card: SettingsCard) -> list[str]:
    return [row.objectName().replace("settingRow_", "") for row in card.rows]


def _fold_header(page, provider_id: str) -> SettingRow:
    return page.findChild(SettingRow, f"settingRow_tts_backend_fold_{provider_id}")


def test_current_backend_fields_are_flat_and_the_rest_are_hidden(tmp_path):
    """默认（edge）：它的字段可见，其余后端的行与折叠头**都不显示**（D94 机主口径）。"""
    page = _page(tmp_path)
    assert page.backend_select.currentData() == "edge"

    for spec in tts.get("edge").fields:
        assert page._field_rows[("edge", spec.name)].isVisibleTo(page), (
            f"当前后端 edge 的 {spec.name} 必须平铺可见"
        )

    for provider_id in ("sapi",):
        header = _fold_header(page, provider_id)
        assert not header.isVisibleTo(page), "未启用的后端不该在界面上留展开项"
        for spec in tts.get(provider_id).fields:
            assert not page._field_rows[(provider_id, spec.name)].isVisibleTo(page), (
                f"非当前后端 {provider_id} 的 {spec.name} 必须隐藏"
            )


def test_folded_backend_rows_stay_reachable_programmatically(tmp_path):
    """折叠机制仍在（搜索命中要能露出字段），但界面上没有可点的展开头。"""
    page = _page(tmp_path)
    header = _fold_header(page, "sapi")
    assert not header.isVisibleTo(page), "头行只是占位，不呈现"
    assert page._tts_panel.is_expanded("sapi") is False

    # 搜索命中折叠里的行时走的就是这条程序化展开路径
    page._tts_panel.expand("sapi")
    for spec in tts.get("sapi").fields:
        assert page._field_rows[("sapi", spec.name)].isVisibleTo(page), (
            f"程序化展开后 {spec.name} 必须可见"
        )

    # 切到该后端：它的字段平铺（折叠状态在换后端时统一复位）
    page.backend_select.setCurrentData("sapi")
    assert page._tts_panel.is_expanded("sapi") is False
    for spec in tts.get("sapi").fields:
        assert page._field_rows[("sapi", spec.name)].isVisibleTo(page)

    # 再切走：旧的回到隐藏态（不需要用户手动收起）
    page.backend_select.setCurrentData("edge")
    for spec in tts.get("sapi").fields:
        assert not page._field_rows[("sapi", spec.name)].isVisibleTo(page)


def test_switching_backend_puts_it_on_top_and_folds_the_others(tmp_path):
    """换后端：它的字段紧跟引擎下拉，其余后端折叠且按注册顺序排在后面。"""
    page = _page(tmp_path)
    page.backend_select.setCurrentData("sapi")

    card = _block_card(page)
    keys = _keys(card)
    backend = keys.index("voice_chime_tts_backend")
    plain = [spec.key for spec in tts.get("sapi").fields if spec.kind != "secret"]
    assert keys[backend + 1] == "tts_backend_fold_sapi", (
        "当前后端的折叠头只该是隐藏着占位，紧跟其后才是它的字段"
    )
    start = backend + 2
    assert keys[start : start + len(plain)] == plain, "当前后端的字段必须平铺在最上面"
    assert not _fold_header(page, "sapi").isVisibleTo(page)

    # 其余后端：各自的折叠头紧挨自己的字段，且顺序不随切换乱掉
    for provider_id in ("edge",):
        header_at = keys.index(f"tts_backend_fold_{provider_id}")
        own = [spec.key for spec in tts.get(provider_id).fields if spec.kind != "secret"]
        assert keys[header_at + 1 : header_at + 1 + len(own)] == own


def test_voice_master_switch_is_gone(tmp_path):
    """4.4.62：语音总开关删除——TTS 域只剩本地引擎配置，不再有总开关控件/行。"""
    page = _page(tmp_path)
    assert not hasattr(page, "voice_enabled_check")
    keys = [row.objectName() for row in page.tts_rows]
    assert "settingRow_voice_enabled" not in keys
    assert "settingRow_voice_chime_tts_backend" in keys
    page.apply_to_config()
    assert page.config.get("voice_enabled") is None


# ============================================================ 凭据组（假引擎代位）


def test_credential_field_sits_in_its_own_titled_group(tmp_path, fake_secret_provider):
    """有 Key 的引擎：凭据行单独跟一个组标题，标题直说用途、说明只讲存在哪。"""
    page = _page(tmp_path, backend="fake-keyed")

    header = page.credential_group_row
    assert header is not None
    assert header.label.text() == CREDENTIAL_TITLE
    assert header.hint_label.text() == CREDENTIAL_HINT
    assert "钥匙串" in CREDENTIAL_HINT and "配置文件" in CREDENTIAL_HINT
    assert header.isVisibleTo(page)

    card = _block_card(page)
    keys = _keys(card)
    assert keys[keys.index("tts_credentials") + 1] == "voice_chime_fake_api_key"
    assert page._field_rows[("fake-keyed", "api_key")].isVisibleTo(page)


def test_builtin_engines_need_no_credentials(tmp_path):
    """内置引擎（edge/sapi）全部免凭据：默认界面不出现凭据组。"""
    page = _page(tmp_path, backend="edge")
    assert page.credential_group_row is None, "D54 后内置引擎无凭据字段，凭据组整组不建"
    for provider_id in BACKEND_IDS:
        assert not tts.secret_fields(tts.get(provider_id))


def test_secret_row_hint_tells_where_it_is_saved(tmp_path, fake_secret_provider, monkeypatch):
    """凭据行只说状态（已保存 / 还没设置 / 没保存上），存放位置交给组标题那一句。"""
    from pet import tts_secrets

    monkeypatch.setattr(tts_secrets, "get", lambda ref: "")
    monkeypatch.setattr(tts_secrets, "persisted", lambda ref: False)
    page = _page(tmp_path, backend="fake-keyed")
    key_row = page._field_rows[("fake-keyed", "api_key")]
    assert key_row.hint_label.text().endswith("还没设置")

    monkeypatch.setattr(tts_secrets, "get", lambda ref: "already-saved")
    monkeypatch.setattr(tts_secrets, "persisted", lambda ref: True)
    page._refresh_secret_hints()
    assert key_row.hint_label.text().endswith("已保存")

    # 值只在当前进程内存里（钥匙串没写成）≠「已保存」：行里必须直说本进程临时。
    monkeypatch.setattr(tts_secrets, "persisted", lambda ref: False)
    page._refresh_secret_hints()
    hint = key_row.hint_label.text()
    assert "已保存" not in hint, f"没写进钥匙串就不能说「已保存」：{hint}"
    assert "仅本次运行" not in hint, f"独立设置进程退出后这次运行也就结束了：{hint}"
    assert "本进程" in hint and "重启" in hint


def test_secret_write_failure_is_reported_and_never_claims_saved(
    tmp_path, fake_secret_provider, monkeypatch
):
    """系统钥匙串写失败（模块在、系统拒绝写）：必须报失败，不得说「已保存」。

    修前的两种假话都出在这里：``_apply_secret`` 丢掉 ``set()`` 的返回值，行状态由
    「keyring 模块在不在」推导——模块在就报「已保存」（明明没保存进钥匙串），模块不在
    就报「已保存（仅本次运行）」（而设置页默认跑在独立进程里，主程序根本读不到）。
    """
    from PySide6.QtWidgets import QApplication, QMessageBox

    from pet import tts_secrets

    app = QApplication.instance() or QApplication([])
    warnings: list = []
    monkeypatch.setattr(QMessageBox, "warning", lambda *a, **k: warnings.append(a))

    class _BrokenKeyring:
        def get_password(self, service, ref):
            return None

        def set_password(self, service, ref, value):
            raise RuntimeError("system refused")

        def delete_password(self, service, ref):
            pass

    monkeypatch.setattr(tts_secrets, "_keyring_module", lambda: _BrokenKeyring())
    tts_secrets.reset_memory()

    page = _page(tmp_path, backend="fake-keyed")
    # 密钥字段的可编辑框单独登记在 _secret_edits（容器 widget 是「输入框+清除按钮」）
    page._secret_edits["voice_chime_fake_api_key"].setText("sk-new")
    page.apply_to_config()
    app.processEvents()

    assert warnings, "凭据没能保存上时必须有一条看得见的提示"
    assert "没能保存上" in str(warnings[0][2])
    assert "本进程" in str(warnings[0][2])
    assert page._secret_edits["voice_chime_fake_api_key"].text() == "", (
        "值已收进内存，输入框照旧清空（不把明文留在控件里）"
    )
    hint = page._field_rows[("fake-keyed", "api_key")].hint_label.text()
    assert "已保存" not in hint, f"没写进钥匙串就不能说「已保存」：{hint}"
    assert "没能保存上" in hint


# ============================================================ 文案


def test_field_copy_is_human_and_short():
    """字段名说人话（音色/语速/音调），提示一句话且不超过 20 字。"""
    for provider in tts.settings_providers():
        assert provider.fields, f"{provider.id} 必须有字段"
        for spec in provider.fields:
            assert len(spec.label) <= 8, f"{spec.key} 字段名太长：{spec.label}"
            assert 0 < len(spec.hint) <= 20, (
                f"{spec.key} 的提示必须是一句话且不超过 20 字：{spec.hint}"
            )


def _page_rows(page) -> list[SettingRow]:
    return page.findChildren(SettingRow)


def test_page_never_teaches_technical_details(tmp_path):
    """接口地址 / 资源号 / 错误码 / 外部文档这类细节一个字都不许出现在界面上。"""
    page = _page(tmp_path, backend="sapi")
    assert _page_rows(page)
    for row in _page_rows(page):
        text = f"{row.label.text()} {row.hint_label.text()}".lower()
        for marker in TECHNICAL_MARKERS:
            assert marker not in text, f"{row.objectName()} 又把技术细节摆上界面了：{text}"


def test_provider_docstrings_keep_the_technical_details():
    """删掉的技术细节必须还在 provider 模块里（换个地方存档，不是丢掉）。"""
    from pet.tts import edge

    assert "NoAudioReceived" in edge.__doc__


# ============================================================ 默认后端


def test_default_backend_is_edge_and_free_of_credentials(tmp_path):
    """默认引擎＝edge（免凭据）：陌生人开箱就有声，失败照走既有自动回退。"""
    from pet.config import Config

    assert DEFAULT_BACKEND == "edge"
    assert Config(base=tmp_path).data["voice_chime_tts_backend"] == "edge"
    assert default_chime_config()["voice_chime_tts_backend"] == "edge"
    assert clean_backend("") == "edge" and clean_backend("NoSuchBackend") == "edge"
    assert clean_backend("dsh") == "edge", "插件合成不是本地引擎选项（D54）"
    assert clean_backend("sapi") == "sapi"
    assert tts.get("edge").is_fallback is True, "edge 必须仍是后备后端"
    assert tts.get("sapi").is_fallback is True, "sapi 必须能接住 edge 失败（本地兜底）"
    assert not tts.secret_fields(tts.get("edge")), "默认后端不得要求任何凭据"


# ============================================================ 域平卡（真实对话框）


def test_domain_card_keeps_the_current_backend_on_top(tmp_path, monkeypatch):
    """行被搬进 TTS 域的平卡后，折叠与行序仍然成立（容器在那一步会散架）。"""
    from pet import modern_settings_dialog as settings_mod
    from pet.config import Config
    from pet.modern_settings_dialog import ModernSettingsDialog

    app = _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = ModernSettingsDialog(Config(tmp_path), include_ai=True)
    try:
        labels = [dialog.sidebar.item(i).text() for i in range(dialog.sidebar.count())]
        voice_page = dialog.pages.widget(labels.index("TTS"))
        card = _block_card(voice_page)

        keys = _keys(card)
        backend = keys.index("voice_chime_tts_backend")
        assert keys[backend + 1] == "tts_backend_fold_edge"
        assert keys.index("voice_chime_voice") == backend + 2, (
            "默认引擎 edge 的字段必须紧跟引擎下拉（没有失败自动回退开关）"
        )
        # 展示用的折叠头也得落在「语音」域，不能被「待分类（开发期）」收走
        for key in tuple(f"tts_backend_fold_{provider_id}" for provider_id in BACKEND_IDS):
            row = dialog.findChild(SettingRow, f"settingRow_{key}")
            assert row is not None, f"{key} 行必须存在"
            assert voice_page.isAncestorOf(row), f"{key} 必须在 TTS 域"
    finally:
        dialog.reject()
        app.processEvents()


def test_search_reveals_a_row_inside_a_folded_backend(tmp_path, monkeypatch):
    """搜索命中折叠里的行：必须自动展开，否则「搜到了却看不见」。"""
    from pet import modern_settings_dialog as settings_mod
    from pet.config import Config
    from pet.modern_settings_dialog import ModernSettingsDialog

    app = _qapp()
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = ModernSettingsDialog(Config(tmp_path), include_ai=True)
    try:
        labels = [dialog.sidebar.item(i).text() for i in range(dialog.sidebar.count())]
        voice_page = dialog.pages.widget(labels.index("TTS"))
        match_key = "settingRow_voice_chime_sapi_rate"
        assert not dialog.findChild(SettingRow, match_key).isVisibleTo(voice_page), (
            "前提：默认（edge）下 Windows 本地引擎的字段是收起的"
        )

        # 挑一个只落在该字段行的词：fold 头是引擎 label，字段 hint 只有它自己有
        dialog.search_edit.setText("最慢")
        app.processEvents()
        matched = dialog._search_matches[dialog._search_index]
        assert matched.objectName() == match_key
        assert matched.isVisibleTo(voice_page), "命中折叠里的行必须自动展开"
        assert dialog.sidebar.currentItem().text() == "TTS"
    finally:
        dialog.reject()
        app.processEvents()
