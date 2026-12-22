# -*- coding: utf-8 -*-
"""功能模块卡片：构造 + staged 写回的测试。

seam 是真实的 ``ModernSettingsDialog`` + 真实 ``Config``（tmp_path 落盘），
与本仓库设置测试同口径（QT_QPA_PLATFORM=offscreen）。

D91：不再有独立的「功能模块」页——卡片由 ``FeaturesPage`` 统一构造与 staged
写回，分别挂到各业务域（Agent 联动 / DSH 连接 / 常规·窗口与系统 /
看看屏幕 / 文件识别）；顶部说明条、「全部开启 / 全部关闭」按钮与核心能力说明区
随模块页一起退役。

覆盖：

- 卡片构造：可停用模块全部出卡、全部由业务页承载（EXTERNAL_CARDS）；
- 卡片归属：六张卡各落在正确的域页；
- staged 语义：开关只改内存 pending 集，**不落盘**；
- ``write_to_config``：有改动才 ``config.set``、未改动不碰配置（不触发无谓写盘）；
- 「全部关闭」→ 保存后盘上 ``enabled=[]``（合法空集，不回退成全激活）；
- 硬依赖提示：只勾主动识屏不勾看看屏幕时，看看屏幕卡下出现「××需要它才能用」。
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import pytest  # noqa: E402
from PySide6.QtWidgets import QApplication, QLabel  # noqa: E402

import pet.modern_settings_dialog as settings_mod  # noqa: E402
from pet.config import Config  # noqa: E402
from pet.feature_activation import CURRENT_VERSION, pending_enabled  # noqa: E402
from pet.features import (FEATURES, MIGRATION_BASELINE,  # noqa: E402
                          toggleable_features)
from pet.settings_features import EXTERNAL_CARDS, FeaturesPage  # noqa: E402

app = QApplication.instance() or QApplication([])


def _dialog(tmp_path: Path, monkeypatch):
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    return settings_mod.ModernSettingsDialog(Config(base=tmp_path), include_ai=True)


def _page(dialog) -> FeaturesPage:
    page = dialog._features_page
    assert isinstance(page, FeaturesPage), "卡片构造器没有接线（_features_page）"
    return page


def _read_disk(config: Config) -> dict:
    """读全局 ``config.json``（``feature_activation`` 是进程级键，设置进程的配置
    路由会把它写进主配置而不是 slot 文件——见 pet/settings_slot_config.py）。"""
    path = Path(config.dir) / "config.json"
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except OSError:
        return {}


@pytest.fixture
def dialog(tmp_path, monkeypatch):
    dlg = _dialog(tmp_path, monkeypatch)
    try:
        yield dlg
    finally:
        dlg.close()


def _page_title_of(dialog, widget) -> str | None:
    """widget 所在域页的侧栏标题；未挂进任何域页返回 None。"""
    for index in range(dialog.pages.count()):
        page = dialog.pages.widget(index)
        if page.isAncestorOf(widget):
            return dialog.sidebar.item(index).text()
    return None


# ------------------------------------------------------------------ 卡片构造与归属
def test_all_toggleable_cards_built_and_relocated(dialog):
    page = _page(dialog)
    specs = toggleable_features()
    assert len(specs) == 5, (
        "可停用模块：13 - D86/D88 pinned 5（天气/抽签/节日/语音/待办）"
        " - D89 pinned 2（AI 对话/语音输入） - D96 pinned 1（系统工具）= 5，"
        "全部由业务页承载"
    )
    assert set(EXTERNAL_CARDS) == {spec.id for spec in specs}, (
        "D91：全部卡片都挂在业务页（模块页已退役），EXTERNAL_CARDS 必须覆盖全集")
    for pinned_id in ("weather", "divination", "festival", "voice", "todo", "chat",
                      "voice_input", "system_tools"):
        assert page.findChild(settings_mod.QFrame, f"featureCard_{pinned_id}") is None
    for spec in specs:
        card = page._cards[spec.id]
        assert card is page.external_cards[spec.id]
        assert card.label.text() == spec.name
        assert card.hint_label.text() == spec.desc
        if spec.id == "live":
            # D67：live 显式不进升级继承基线——未判定安装首次打开默认不激活。
            assert card.toggle.isChecked() is False
            continue
        if spec.id == "proactive":
            # D89 修订：主动识屏卡的初始勾选 = 行为总开关（出厂关），不是 pending 集。
            continue
        assert card.toggle.isChecked() is True, "老用户首次打开 pending 即全激活"


def test_cards_live_in_their_business_domains(dialog):
    """D91 的卡片去向契约：每张卡各归其业务域，谁都不许无主。

    D96：system_tools 改 pinned（入口只剩右键「回收内存」），不再有卡——
    因此也不再出现在这张去向表里。
    """
    expected = {
        "agent_link": "Agent 联动",
        "live": "DSH 连接",
        "vision": "功能",
        "proactive": "功能",
        "file_interpret": "功能",
    }
    for fid, domain in expected.items():
        card = _page(dialog)._cards[fid]
        assert _page_title_of(dialog, card) == domain, fid
        assert not card.isHidden(), f"{fid} 卡不该处于显式隐藏态（业务页已认领）"


def test_feature_cards_no_longer_have_a_modules_page(dialog):
    """模块页退役：说明条、批量按钮与核心能力说明区都不许再出现。"""
    page = _page(dialog)
    from PySide6.QtWidgets import QPushButton
    for name in ("featureEnableAll", "featureDisableAll", "featurePresetRecommended"):
        assert page.findChild(QPushButton, name) is None
    texts = " ".join(lb.text() for lb in page.findChildren(QLabel))
    assert "勾选的功能重启桌宠后生效" not in texts
    assert "始终开启的核心能力" not in texts
    # 每张卡自己的「待重启生效」标记保留（拨动后仍要能看见改动尚未生效）
    assert _page(dialog)._cards["agent_link"].pending_mark.text() == "· 待重启生效"


def test_dsh_connection_domain_sits_after_features_and_agent_after_it(dialog):
    labels = [dialog.sidebar.item(i).text() for i in range(dialog.sidebar.count())]
    assert labels.index("DSH 连接") == labels.index("功能") + 1
    assert labels.index("Agent 联动") == labels.index("DSH 连接") + 1
    assert "AI 与对话" not in labels
    assert "自动化与联动" not in labels
    assert dialog.select_page("DSH 连接") is True
    assert dialog.sidebar.currentItem().text() == "DSH 连接"


def test_badges_follow_build_constraints(dialog):
    page = _page(dialog)
    # D89：chat 卡退役，改用文件解读卡验证「对接」徽标（它同样走 DSH）
    file_card = page.external_cards["file_interpret"]
    badges = [lb.text() for lb in file_card.findChildren(settings_mod.QLabel, "settingHint")]
    assert any("对接" in text for text in badges)
    assert not any("联网" in text for text in badges)
    assert any("可能要花钱/凭据" in text for text in badges)
    # D86：只做本地联网的天气/抽签已移出功能页，剩余模块的联网能力都经 DSH，
    # 统一显示「对接」——卡片不再出现「联网」徽标。
    hints = " ".join(
        lb.text() for lb in page.findChildren(settings_mod.QLabel, "settingHint"))
    assert "联网" not in hints
    # D96：system_tools 改 pinned 后不再有卡——「会拉起外部程序」这条徽标在 D95
    # 就已随 harness 退役消失，现在连承载它的卡片都没有了。
    assert "system_tools" not in page._cards
    assert "会拉起外部程序" not in hints


# ------------------------------------------------------------------ staged 语义
def test_toggles_only_change_pending_set_and_never_touch_disk(dialog):
    page = _page(dialog)
    before = _read_disk(dialog.config)
    page._cards["file_interpret"].toggle.setChecked(False)
    app.processEvents()
    assert "file_interpret" not in page.pending()
    assert _read_disk(dialog.config) == before, "开关切换落盘了（staged 语义被破坏）"
    page._cards["file_interpret"].toggle.setChecked(True)
    app.processEvents()
    assert "file_interpret" in page.pending()
    assert _read_disk(dialog.config) == before


def test_write_to_config_sets_only_when_pending_differs(dialog, monkeypatch):
    page = _page(dialog)
    calls: list[tuple[str, object]] = []
    real_set = dialog.config.set
    monkeypatch.setattr(
        dialog.config, "set",
        lambda key, value: (calls.append((key, value)), real_set(key, value))[1])
    # 未改动：一个字都不写（避免无谓写盘触发主进程 watcher）
    page.write_to_config(dialog.config)
    assert not [key for key, _ in calls if key == "feature_activation"]
    # 有改动：整值提交一次，版本号与内容正确
    page._cards["file_interpret"].toggle.setChecked(False)
    page.write_to_config(dialog.config)
    writes = [value for key, value in calls if key == "feature_activation"]
    assert len(writes) == 1
    assert writes[0]["version"] == CURRENT_VERSION
    pinned = {fid for fid, spec in FEATURES.items() if spec.pinned}
    assert set(writes[0]["enabled"]) == set(MIGRATION_BASELINE) - pinned - {"file_interpret"}, (
        "待写集 = 升级继承基线减去 pinned（D86 恒激活）与被关的卡"
        "（live 不在基线，D67）"
    )
    # 再写一次（状态未再变）：不重复 set
    page.write_to_config(dialog.config)
    assert len([key for key, _ in calls if key == "feature_activation"]) == 1


def test_write_to_config_preserves_unknown_ids(dialog, tmp_path, monkeypatch):
    raw = {"version": CURRENT_VERSION, "enabled": ["file_interpret", "future_module_x"]}
    dialog.config.set("feature_activation", raw)
    dialog.config.save()
    # 同目录重开一个对话框：pending 来自盘上值（unknown 不进展示集）
    dialog2 = _dialog(tmp_path, monkeypatch)
    try:
        page2 = _page(dialog2)
        assert set(page2.pending()) == {"file_interpret"}
        page2._cards["agent_link"].toggle.setChecked(True)
        page2.write_to_config(dialog2.config)
        saved = dialog2.config.data["feature_activation"]
        assert saved["enabled"] == ["file_interpret", "agent_link", "future_module_x"], (
            "未知模块 ID 必须原样保留（降级/再升级恢复）")
    finally:
        dialog2.close()


def _uncheck_all(page) -> None:
    """把全部卡片拨到关（模拟用户逐卡操作；批量按钮已随模块页退役）。

    主动识屏卡的初始勾选跟行为总开关走（出厂关）但 pending 集里仍有它——
    先勾上再关掉，让 pending 真正清空（程序化 setChecked 不受置灰影响）。
    """
    for card in page._cards.values():
        card.toggle.setChecked(False)
    proactive = page._cards["proactive"].toggle
    proactive.setChecked(True)
    proactive.setChecked(False)


# ------------------------------------------------------------------ 全部关闭 = 合法空集
def test_unchecking_every_card_then_save_persists_empty_enabled_list(dialog):
    """逐卡关掉（批量按钮已随模块页退役）→ 保存后盘上 enabled=[]。"""
    page = _page(dialog)
    _uncheck_all(page)
    app.processEvents()
    assert page.pending() == []
    assert dialog._write_config() is True
    saved = _read_disk(dialog.config)["feature_activation"]
    assert saved["enabled"] == [], "合法空集被回退成了全激活"
    assert saved["version"] == CURRENT_VERSION
    # 重读：pending_enabled 把空集当明确选择，不给迁移基线
    dialog.config.reload()
    assert pending_enabled(dialog.config) == []


# ------------------------------------------------------------------ 硬依赖提示
def test_dependency_hint_names_checked_dependents(dialog):
    page = _page(dialog)
    for card in page._cards.values():
        card.toggle.setChecked(False)
    # D89：chat 恒开，不再有「缺 chat」提示；新的硬依赖是主动识屏 → 看看屏幕。
    # 真实可达路径：先开看看屏幕把主动识屏勾上，再关掉看看屏幕（卡片保留勾选但置灰）。
    vision = page._cards["vision"].toggle
    proactive = page._cards["proactive"].toggle
    vision.setChecked(True)
    proactive.setChecked(True)
    vision.setChecked(False)
    app.processEvents()
    vision_hint = page._cards["vision"].dep_hint
    assert vision_hint.text() == "「主动识屏」需要它才能用"
    assert proactive.isChecked() is True and proactive.isEnabled() is False
    # 勾回看看屏幕：提示消失，主动识屏恢复可选
    vision.setChecked(True)
    app.processEvents()
    assert page._cards["vision"].dep_hint.text() == ""
    assert page._cards["vision"].dep_hint.isVisible() is False
    assert proactive.isEnabled() is True


def test_proactive_toggle_is_not_selectable_without_vision(dialog):
    """D89：看看屏幕关着 → 主动识屏开关不可选。"""
    page = _page(dialog)
    vision = page._cards["vision"].toggle
    proactive = page._cards["proactive"].toggle
    assert proactive.isEnabled() is vision.isChecked()

    vision.setChecked(False)
    app.processEvents()
    assert proactive.isEnabled() is False, "看看屏幕关着，主动识屏不该还能选"
    assert dialog.findChild(
        settings_mod.SettingRow, "settingRow_proactive_enabled"
    ) is None, "「开启主动识屏」设置行应已退役（唯一开关 = 功能卡）"

    vision.setChecked(True)
    app.processEvents()
    assert proactive.isEnabled() is True


def test_proactive_card_initial_state_follows_behavior(dialog):
    """D89 修订：唯一开关的初始勾选 = 行为总开关（不是模块激活集）。"""
    if not hasattr(dialog, "pro_enabled_check"):
        pytest.skip("主动识屏控件只在 Windows 构造")
    page = _page(dialog)
    assert page._cards["proactive"].toggle.isChecked() is dialog.pro_enabled_check.isChecked()


def test_proactive_card_is_the_only_switch_and_drives_behavior(dialog):
    """D89：唯一开关是功能卡；拨动它同步隐藏的行为总开关（保存时落盘）。"""
    if not hasattr(dialog, "pro_enabled_check"):
        pytest.skip("主动识屏控件只在 Windows 构造")
    page = _page(dialog)
    card = page._cards["proactive"].toggle
    control = dialog.pro_enabled_check

    card.setChecked(False)
    app.processEvents()
    assert control.isChecked() is False
    card.setChecked(True)
    app.processEvents()
    assert control.isChecked() is True
    assert dialog.findChild(settings_mod.SettingRow, "settingRow_proactive_enabled") is None


def test_proactive_card_writes_behavior_even_before_module_is_active(tmp_path, monkeypatch):
    """刚勾上功能卡、模块要重启才激活：行为键也必须写进去，否则重启后开着不跑。"""
    from pet import feature_activation

    if sys.platform != "win32":
        pytest.skip("主动识屏控件只在 Windows 构造")
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    feature_activation.freeze_snapshot_for_tests([])
    dlg = None
    try:
        dlg = settings_mod.ModernSettingsDialog(Config(base=tmp_path), include_ai=True)
        card = dlg._features_page._cards["proactive"].toggle
        dlg._features_page._cards["vision"].toggle.setChecked(True)
        card.setChecked(True)
        app.processEvents()
        assert dlg._write_config() is True
        assert (dlg.config.get("proactive_screen") or {}).get("enabled") is True
    finally:
        if dlg is not None:
            dlg.close()
        feature_activation.reset_snapshot_for_tests()


def test_dependency_hint_does_not_block_saving(dialog):
    """blocked 不强制拦保存：UI 如实显示，运行时自然不可用（任务口径）。"""
    page = _page(dialog)
    _uncheck_all(page)
    page._cards["file_interpret"].toggle.setChecked(True)
    page.write_to_config(dialog.config)
    dialog.config.save()
    saved = _read_disk(dialog.config)["feature_activation"]
    assert saved["enabled"] == ["file_interpret"], "依赖提示不许变成保存拦截"


# ------------------------------------------------------------------ 取消不保存
def test_discard_on_close_without_save_keeps_disk(dialog):
    page = _page(dialog)
    before = _read_disk(dialog.config)
    page._cards["file_interpret"].toggle.setChecked(False)
    page._cards["agent_link"].toggle.setChecked(False)
    app.processEvents()
    pinned = {fid for fid, spec in FEATURES.items() if spec.pinned}
    assert set(page.pending()) == set(MIGRATION_BASELINE) - pinned - {"file_interpret", "agent_link"}
    assert _read_disk(dialog.config) == before, "未走保存链就落盘（取消丢弃语义被破坏）"


def test_card_shows_entry_names(tmp_path, monkeypatch):
    """「对应：」行告诉用户关掉卡片会消失什么。"""
    dlg = _dialog(tmp_path, monkeypatch)
    try:
        page = _page(dlg)
        file_card = page._cards["file_interpret"]
        texts = [lb.text() for lb in file_card.findChildren(QLabel)]
        assert any(t.startswith("对应：") and "拖文件" in t for t in texts)
    finally:
        dlg.close()
        app.processEvents()


def test_card_marks_pending_restart_only_after_change(dialog):
    """拨动开关立刻点亮「待重启生效」，拨回原状就熄灭（用户能看见改动没生效）。"""
    page = _page(dialog)
    card = page._cards["agent_link"]
    before = card.toggle.isChecked()
    # 页面本身没 show，用 isHidden 判显隐标记（isVisible 会连带父级）
    assert card.pending_mark.isHidden()
    card.toggle.setChecked(not before)
    assert not card.pending_mark.isHidden()
    assert "待重启生效" in card.pending_mark.text()
    card.toggle.setChecked(before)
    assert card.pending_mark.isHidden()
