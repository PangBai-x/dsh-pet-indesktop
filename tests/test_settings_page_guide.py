# -*- coding: utf-8 -*-
"""设置页「按区直找」（2026-10-08）的行为验收。

三件事一起验：

1. **被压平的子分区恢复回来**：域装配原先把旧页的行用 ``findChildren`` 一把捞出、
   整体塞进单张卡片，旧页的「总开关与节奏 / 频率参数 / 触发条件 / 白名单」等子分区
   就此消失。``sections_in_layout_order`` 走真实布局树取回它们（创建顺序 ≠ 布局顺序
   时也得对，见第一个用例的合成页）。
2. **«自动化与联动» 顶层顺序 = 装配表顺序**：倒插（``insertWidget(0/1)``）已删除，
   顺序必须是 待办提醒 → 免打扰 → 主动识屏四组 → 消费统计 → Agent 联动（折叠）→
   文案风格与模板 → 自定义台词（折叠）。
3. **行一个不漏**：拆组只换容器，不换归属；任何一行掉进「待分类（开发期）」都算红。

纪律：断言走真实 ``ModernSettingsDialog`` 这个公开 seam；布局顺序由测试自己走
``layout().itemAt(...)`` 取（不调被测函数自证）。
"""
from __future__ import annotations

import os
import sys

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

from PySide6.QtWidgets import QApplication, QLabel, QScrollArea, QVBoxLayout, QWidget

import pytest

import pet.modern_settings_dialog as settings_mod
from pet import settings_page_guide
from pet.config import Config
from pet.modern_settings_dialog import ModernSettingsDialog, SettingRow, SettingsSection
from pet.settings_widgets import CollapsibleGroup, SettingsTabContainer

app = QApplication.instance() or QApplication([])

#: «自动化与联动» 域顶层顺序（定稿口径，见 ``_rebuild_domain_navigation`` 的装配表）。
_AUTOMATION_ORDER = [
    "待办提醒",
    "免打扰",
    "主动识屏 · 节奏",
    "主动识屏 · 什么时候看",
    "主动识屏 · 看哪些软件",
    "主动识屏 · 细调（高级）",
    "box:Agent 联动",
    "文案风格与模板",
    "box:自定义台词（逐事件文案）",
]

#: 同上，去掉主动识屏四组：这四组只在 Windows 构造（``settings_pet_controls`` 的
#: 平台闸门），非 Windows 的装配表里根本没有它们。
_AUTOMATION_ORDER_WITHOUT_PROACTIVE = [
    "待办提醒",
    "免打扰",
    "box:Agent 联动",
    "文案风格与模板",
    "box:自定义台词（逐事件文案）",
]

#: 「主动识屏」四组 → 行键（顺序即组内呈现顺序）。
_PROACTIVE_GROUPS = (
    ("主动识屏 · 节奏", ("proactive_preset",)),
    ("主动识屏 · 什么时候看",
     ("proactive_require_idle", "proactive_idle_seconds", "proactive_through", "proactive_pre_cue")),
    ("主动识屏 · 看哪些软件",
     ("proactive_whitelist", "proactive_whitelist_add", "proactive_memory_clear")),
    ("主动识屏 · 细调（高级）",
     ("proactive_dry_run", "proactive_dwell", "proactive_cooldown",
      "proactive_min_interval", "proactive_daily_cap")),
)
_PROACTIVE_TITLES = frozenset(title for title, _keys in _PROACTIVE_GROUPS)


def _has_proactive(dialog) -> bool:
    """本对话框有没有构造出主动识屏控件。

    平台差异不写死在测试里（不判 ``sys.platform``），由**被测对话框的实际构造结果**
    回答：产品哪天改成别的平台也建，这些用例自动跟着跑。
    """
    return hasattr(dialog, "pro_enabled_check")


def _expected_automation_order(dialog) -> list[str]:
    return _AUTOMATION_ORDER if _has_proactive(dialog) else _AUTOMATION_ORDER_WITHOUT_PROACTIVE


def _dialog(tmp_path, monkeypatch, *, include_ai: bool = True):
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    return ModernSettingsDialog(Config(base=tmp_path), include_ai=include_ai)


def _page(dialog, domain: str) -> QWidget:
    index = next(i for i in range(dialog.sidebar.count())
                 if dialog.sidebar.item(i).text() == domain)
    return dialog.pages.widget(index)


def _content(dialog, domain: str, tab_key: str | None = None) -> QWidget:
    """域页的可滚动内容；页内标签域取指定标签的页内容。"""
    content = _page(dialog, domain).findChild(QScrollArea, "settingsScroll").widget()
    tabs = content if isinstance(content, SettingsTabContainer) else content.findChild(
        SettingsTabContainer, "settingsTaskTabs")
    if tabs is not None:
        if tab_key is not None:
            tabs.setCurrentKey(tab_key)
        content = tabs.stack.currentWidget()
    return content


def _top_level_titles(content: QWidget) -> list[str]:
    """内容里顶层块的标题，按真实布局顺序；折叠框用 ``box:`` 前缀标出。"""
    titles = []
    layout = content.layout()
    for position in range(layout.count()):
        widget = layout.itemAt(position).widget()
        if isinstance(widget, CollapsibleGroup):
            titles.append(f"box:{widget.toggle.text()}")
        elif isinstance(widget, SettingsSection):
            titles.append(_title_of(widget))
    return titles


def _title_of(section: SettingsSection) -> str:
    if section.toggle is not None:
        return section.toggle.text()
    label = section.findChild(QLabel, "sectionTitle")
    return label.text() if label is not None else ""


def _section(dialog, domain: str, title: str, tab_key: str | None = None) -> SettingsSection:
    content = _content(dialog, domain, tab_key)

    def find(node: QWidget):
        layout = node.layout()
        if layout is None:
            return None
        for position in range(layout.count()):
            widget = layout.itemAt(position).widget()
            if widget is None:
                continue
            if isinstance(widget, CollapsibleGroup):
                hit = find(widget.body)
                if hit is not None:
                    return hit
            elif isinstance(widget, SettingsSection) and _title_of(widget) == title:
                return widget
            elif type(widget) is QWidget:
                # 域装配可能先起一层普通容器再往里放卡片（2026-10-14「语音」域就是：
                # 一张语音报时平卡 + 节日页自建卡片组）。这些容器没有自己的标题，
                # 只是布局层，递归进去找，别让分组在测试眼里"消失"。
                hit = find(widget)
                if hit is not None:
                    return hit
        return None

    found = find(content)
    assert found is not None, f"「{domain}」域里没有标题为「{title}」的分区"
    return found


def _row(dialog, key: str) -> SettingRow:
    row = dialog.findChild(SettingRow, f"settingRow_{key}")
    assert row is not None, f"缺少设置行 {key}"
    return row


# ------------------------------------------------------------------ 布局顺序辅助函数
def test_layout_order_helper_follows_the_layout_not_the_creation_order():
    """创建顺序与布局顺序不一致时，取到的必须是用户在页面上看到的顺序。

    旧机制（``findChildren``）给的是创建顺序：两处偶然一致，一处不一致就静默错位
    ——这正是「按区直找」要拆掉的隐患，故用合成页正面钉住。
    """
    page = QWidget()
    layout = QVBoxLayout(page)
    built = [
        SettingsSection(title, [SettingRow(key, title, "", QWidget(), page)], page)
        for key, title in (("c", "第三"), ("a", "第一"), ("b", "第二"))
    ]
    for section in (built[1], built[2], built[0]):  # 布局顺序 第一 / 第二 / 第三
        layout.addWidget(section)

    assert page.findChildren(SettingsSection) == built, "合成页的创建顺序必须是 第三/第一/第二"
    assert [title for title, _rows in settings_page_guide.sections_in_layout_order(page)] == [
        "第一", "第二", "第三"]
    assert [row.objectName() for row in settings_page_guide.rows_in_layout_order(page)] == [
        "settingRow_a", "settingRow_b", "settingRow_c"]


def test_rows_in_layout_order_keeps_rows_outside_any_section():
    """没被分区收走的行不许静默丢失（按创建顺序垫在后面）。"""
    page = QWidget()
    layout = QVBoxLayout(page)
    loose = SettingRow("loose", "散行", "", QWidget(), page)
    section = SettingsSection("有主的", [SettingRow("owned", "有主", "", QWidget(), page)], page)
    layout.addWidget(section)
    layout.addWidget(loose)

    assert [row.objectName() for row in settings_page_guide.rows_in_layout_order(page)] == [
        "settingRow_owned", "settingRow_loose"]


# --------------------------------------------------------------------- 主动识屏四组
def test_proactive_rows_are_split_back_into_four_groups(tmp_path, monkeypatch):
    """13 行拆成 4 组（节奏 / 什么时候看 / 看哪些软件 / 细调（高级）），一个不漏。

    D83：`proactive_free`（识屏用单独的看图模型）随视觉配置归 DSH 退役，15 → 14 行；
    D89 修订：总开关行退役（唯一开关是功能卡），14 → 13 行。
    """
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        if not _has_proactive(dialog):
            pytest.skip("主动识屏控件只在 Windows 构造（settings_pet_controls 的平台闸门）")
        titles = [title for title, _rows in settings_page_guide.sections_in_layout_order(
            _content(dialog, "功能", "look_screen"))]
        for title, _keys in _PROACTIVE_GROUPS:
            assert title in titles, f"「{title}」必须作为独立分区出现在页面上"

        for title, keys in _PROACTIVE_GROUPS:
            section = _section(dialog, "功能", title, "look_screen")
            assert [row.objectName() for row in section.rows] == [
                f"settingRow_{key}" for key in keys], f"「{title}」的成员或顺序不符"
        # 只有「细调」是高级折叠组（低频参数一层披露）。
        assert _section(dialog, "功能", "主动识屏 · 细调（高级）", "look_screen").advanced is True
        for title, _keys in _PROACTIVE_GROUPS[:3]:
            assert _section(dialog, "功能", title, "look_screen").advanced is False

        # 13 行全部有主、没有漏进「待分类（开发期）」（D83 视觉配置行退役，D89 修订再删总开关行）。
        total = sum(len(keys) for _title, keys in _PROACTIVE_GROUPS)
        assert total == 13, "分组表自身必须覆盖旧页全部 13 行"
        for _title, keys in _PROACTIVE_GROUPS:
            for key in keys:
                assert _page(dialog, "功能").isAncestorOf(_row(dialog, key))
        assert "待分类（开发期）" not in [
            label.text() for label in dialog.findChildren(QLabel)]
    finally:
        dialog.close()


# --------------------------------------------------------- 自动化与联动：顶层顺序重排
def test_agent_domain_holds_the_toggle_card_and_dialogue_groups(tmp_path, monkeypatch):
    """D91：「Agent 联动」升为一级域——模块卡在最上，下面是文案风格与自定义台词
    （原「自动化与联动 → 文案与台词」整组搬进来，顺序不变）。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        content = _content(dialog, "Agent 联动")
        titles = _top_level_titles(content)
        # 顶层第一块是模块卡（FeatureCard，无组标题），随后是文案两组。
        assert titles == ["文案风格与模板", "box:自定义台词（逐事件文案）"]
        # 折叠框默认收起（口径未变）。
        assert dialog.dialogue_phrases_box.is_expanded() is False
        # 待办/DSH 连接/看看屏幕（含主动识屏设置）都在功能域。
        feature_tabs = _tabs_of(dialog, "功能")
        assert feature_tabs.keys() == ("todo", "look_screen", "file_interpret", "translation")
        assert _top_level_titles(_content(dialog, "功能", "todo")) == ["待办提醒"]
        assert "免打扰" not in [
            title for title, _widget in _all_groups(dialog)]
    finally:
        dialog.close()


def test_dialogue_phrase_box_is_mounted_in_the_agent_domain(tmp_path, monkeypatch):
    """自定义台词折叠框作为已构造好的 QWidget 直接进装配表（page_content 可收 widget）。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        dialogue_content = _content(dialog, "Agent 联动")
        assert dialog.dialogue_phrases_box.parentWidget() is dialogue_content
        # 模块卡也挂在本域
        card = dialog._features_page._cards["agent_link"]
        assert dialogue_content.isAncestorOf(card)
    finally:
        dialog.close()


# ------------------------------------------------------------------- 语音域：3 + 3 组
def test_voice_and_festival_domains_split_into_groups(tmp_path, monkeypatch):
    """语音报时与节日提醒各自**自建卡片**交给「语音」域：语音报时整组占一张平卡
    （含基础设置 / 合成后端折叠编排 / 凭据组 / 语音 / 台词歌词的全部行），节日提醒按
    何时提醒 / 提醒哪些日子 / 怎么提醒 / 你的生日 / 少用项 分卡。行数与行归属一个不变
    ——只是不再由本域按「一组行」拼小分组（那样页面容器会散架、分组标题会跟着丢）。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        # 「语音」域现在是一层自建容器：顶层放一张「语音报时」平卡 + 节日页自建的卡片组。
        # _top_level_titles 只看直接子块，所以这里分两段断言：顶层第一块是语音报时，
        # 其余（节日提醒那几张）在它下面的子容器里。
        top = _top_level_titles(_content(dialog, "语音", "chime"))
        assert top[:1] == ["语音报时"], top
        all_titles = [label.text() for label in _content(dialog, "语音", "festival").findChildren(QLabel, "sectionTitle")]
        for title in ("何时提醒", "提醒哪些日子", "怎么提醒", "你的生日", "少用项"):
            assert title in all_titles, f"「语音」域丢了卡片：{title}"
        # 语音报时整组：既有行一个不少，外加 provider 化带来的引擎/后端字段行。
        voice_rows = [row.objectName().replace("settingRow_", "")
                      for row in _section(dialog, "语音", "语音报时", "chime").rows]
        for key in ("voice_chime_enabled", "voice_chime_schedule", "voice_chime_custom_times",
                    "voice_chime_volume", "voice_chime_show_bubble", "voice_chime_show_quote",
                    "voice_chime_custom_quotes_zh", "voice_chime_custom_quotes_en",
                    "voice_chime_preview", "voice_chime_voice", "voice_chime_rate",
                    "voice_chime_pitch"):
            assert key in voice_rows, f"「语音报时」丢了既有行：{key}"
        # D54：本地引擎只剩 edge / sapi（doubao/mimo 退役）；D86：插件优先/本地兜底
        # 合并为语音总开关（voice_enabled），不占引擎参数行。
        for key in ("voice_chime_tts_backend", "voice_chime_tts_fallback",
                    "voice_enabled",
                    "voice_chime_sapi_voice", "voice_chime_sapi_rate"):
            assert key in voice_rows, f"「语音报时」缺后端字段行：{key}"
        # 节日提醒按卡归属
        expected = {
            "何时提醒": ("festival_reminder_enabled", "festival_reminder_mode",
                     "festival_reminder_count", "festival_reminder_times"),
            "提醒哪些日子": ("festival_reminder_cn", "festival_reminder_solar_terms",
                        "festival_reminder_west"),
            "怎么提醒": ("festival_reminder_speak", "festival_reminder_animation",
                     "festival_reminder_show_quote"),
            "你的生日": ("festival_birthday",),
            "少用项": ("festival_custom_quotes_cn", "festival_custom_quotes_west",
                    "festival_preview"),
        }
        for title, keys in expected.items():
            rows = [row.objectName().replace("settingRow_", "")
                    for row in _section(dialog, "语音", title, "festival").rows]
            for key in keys:
                assert key in rows, f"「{title}」丢了行：{key}"
        # 「立即试听」仍在 SettingRow 里（历史事故：没包进行里就不会被域收集搬运）。
        assert _page(dialog, "语音").isAncestorOf(_row(dialog, "voice_chime_preview"))
        assert "待分类（开发期）" not in [
            label.text() for label in dialog.findChildren(QLabel)]
    finally:
        dialog.close()



# ------------------------------------------------------- 页内标签容器（D90：跳转条已删）

def _select(dialog, domain: str, tab_key: str | None = None):
    """切到域页；页内标签域再切到指定标签（缺省保留当前标签）。"""
    index = next(i for i in range(dialog.sidebar.count())
                 if dialog.sidebar.item(i).text() == domain)
    dialog.sidebar.setCurrentRow(index)
    app.processEvents()
    page = dialog.pages.widget(index)
    scroll = page.findChild(QScrollArea, "settingsScroll")
    tabs = settings_page_guide.tab_container(scroll.widget()) if scroll is not None else None
    if tabs is not None and tab_key is not None:
        tabs.setCurrentKey(tab_key)
        app.processEvents()
    return page


def _all_groups(dialog) -> list[tuple[str, QWidget]]:
    """对话框里所有分区 / 折叠框（含折叠框里与普通容器层里的子分区），按域页布局顺序。"""
    found: list[tuple[str, QWidget]] = []

    def walk(node: QWidget) -> None:
        layout = node.layout()
        if layout is None:
            return
        for position in range(layout.count()):
            widget = layout.itemAt(position).widget()
            if isinstance(widget, CollapsibleGroup):
                found.append((widget.toggle.text(), widget))
                walk(widget.body)
            elif isinstance(widget, SettingsSection):
                found.append((_title_of(widget), widget))
            elif type(widget) is QWidget:
                # 域装配可能先起一层普通容器再往里放卡片（「语音」域 = 平卡 + 自建卡片组），
                # 里面的卡片也要算进来，否则它们的描述会被误判成"已不存在"。
                walk(widget)

    for index in range(dialog.pages.count()):
        domain = dialog.sidebar.item(index).text()
        scroll = _page(dialog, domain).findChild(QScrollArea, "settingsScroll")
        if scroll is None:
            continue
        tabs = settings_page_guide.tab_container(scroll.widget())
        if tabs is None:
            walk(scroll.widget())
            continue
        for key in tabs.keys():
            tabs.setCurrentKey(key)
            walk(tabs.stack.currentWidget())
        tabs.setCurrentKey(tabs.keys()[0])
    return found


def _tabs_of(dialog, domain: str) -> SettingsTabContainer:
    """域页的页内标签容器（不是标签域就断言失败——本用法只在标签域上）。"""
    scroll = _page(dialog, domain).findChild(QScrollArea, "settingsScroll")
    tabs = settings_page_guide.tab_container(scroll.widget())
    assert tabs is not None, f"「{domain}」应当是页内标签域"
    return tabs

# ------------------------------------------------------------------------- 组描述
def _titles_absent_on_this_platform(dialog) -> set[str]:
    """本平台**不可能出现**的组标题（``SECTION_GUIDE`` 里的这些键不算过期）。

    两处平台闸门，都由实际构造结果回答：

    - 主动识屏整页只在 Windows 构造 ⇒ 它的四组在本平台不存在；
    - 「直播捕获（高级）」装的「直播捕获兼容」只在 Windows 建（可枚举的窗口是
      Windows 专属），整组在本平台不存在。
    """
    absent = set()
    if not _has_proactive(dialog):
        absent |= _PROACTIVE_TITLES
    if sys.platform != "win32":
        absent.add("直播捕获（高级）")
    return absent


def test_every_group_has_a_description(tmp_path, monkeypatch):
    """覆盖率守卫：每个可见组都必须有一句描述（新增组漏写 = 红）。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        groups = _all_groups(dialog)
        assert len(groups) > 40, f"只扫到 {len(groups)} 个组，装配可能变了，本用例会假绿"
        missing = [title for title, widget in groups if not widget.description_label.text().strip()]
        assert not missing, f"这些组没有描述（请在 SECTION_GUIDE 里补一行）：{missing}"
    finally:
        dialog.close()


def test_section_guide_has_no_stale_entries(tmp_path, monkeypatch):
    """字典不许腐烂：每个键都得对上一个真实存在的组。

    本平台按产品闸门不可能存在的组（见 ``_titles_absent_on_this_platform``）不算过期，
    但这些键本身仍受另一条 CI 腿盯着——Windows 上它们必须全都对得上。
    """
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        titles = {title for title, _widget in _all_groups(dialog)}
        stale = sorted(
            set(settings_page_guide.SECTION_GUIDE) - titles - _titles_absent_on_this_platform(dialog))
        assert not stale, f"这些描述的组已经不存在了（请同步删除）：{stale}"
    finally:
        dialog.close()


def test_section_descriptions_pass_the_copy_lint():
    """描述也过一遍设置页黑话判据（与行文案同一把尺子）。"""
    from tests.test_settings_copy_lint import _tokens

    offenders = [
        f"{title}: {sorted(_tokens(text))}"
        for title, text in settings_page_guide.SECTION_GUIDE.items()
        if _tokens(text)
    ]
    assert not offenders, "组描述里出现黑话（改文案）：\n" + "\n".join(offenders)


def test_auto_hide_hint_mentions_quiet_mode(tmp_path, monkeypatch):
    """D88：全屏自动隐藏行必须写明它兼任免打扰（否则用户不知道提醒会被攒着）。"""
    if sys.platform != "win32":
        pytest.skip("该设置行只在 Windows 构造")
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        hint = _row(dialog, "auto_hide_fullscreen").hint_label.text()
        assert "免打扰" in hint and "退出全屏" in hint
    finally:
        dialog.close()


def test_advanced_group_shows_its_description_while_collapsed(tmp_path, monkeypatch):
    """高级组收起时也看得见「这里是什么」，否则要先展开才知道里面有没有要找的。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        dialog.resize(900, 700)
        dialog.show()
        app.processEvents()
        _select(dialog, "常规", "capture")
        advanced = _section(dialog, "常规", "直播捕获（高级）")
        assert advanced.advanced is True
        assert advanced.card.isHidden() is True
        assert advanced.description_label.isVisibleTo(advanced) is True
        assert advanced.description_label.text().strip()
    finally:
        dialog.close()


# --------------------------------------------------------- 行标题重写（2026-10-08）
#: 13 行改写后的定稿标题（行键一个都没动，只改措辞）。
#: 2026-10-08：「菜单版本（新版 / 旧版）」随旧版菜单退役整行删除（不是改名），
#: 故从本表移除——它的旧词别名也一并删除，见 OLD_WORDS 的注释。
REWRITTEN_ROW_TITLES = {
    "proactive_dry_run": "试运行（只记日志、不花钱）",
    "proactive_dwell": "在同一窗口停多久才看（秒）",
    "proactive_cooldown": "两次搭话至少间隔",
    "proactive_min_interval": "两次识屏最短间隔（秒）",
    "proactive_memory_clear": "清空陪伴记忆",
    "collision_mass_scale": "体重倍率",
    "collision_impulse_cap": "最大撞击力度",
    "collision_restitution": "撞后弹力",
}

#: 只在 Windows 存在的改名行（主动识屏整页的平台闸门）：非 Windows 上它们不存在，
#: 不算「行键丢了」，也不算别名失效。
_WINDOWS_ONLY_ROW_KEYS = frozenset(
    key for key in REWRITTEN_ROW_TITLES if key.startswith("proactive_"))

#: 改标题前用户会照着找的旧说法 → 该落在哪一行（旧词进 ``ROW_ALIASES``）。
#: 「菜单模式 → menu_template」不在本表：那一行已被删除，旧词没有去向，
#: 别名同时从 settings_search.ROW_ALIASES 移除（搜「菜单模式」0 候选是正确行为）。
OLD_WORDS = {
    "dry-run": "proactive_dry_run",
    "验证模式": "proactive_dry_run",
    "门限": "proactive_dwell",
    "冷却": "proactive_cooldown",
    "最小请求": "proactive_min_interval",
    # 「视觉配置 → proactive_free」随该行退役（D83：视觉模型配置归 DSH 插件）——
    # 旧词没有去向，别名同步从 settings_search.ROW_ALIASES 移除。
    "质量倍率": "collision_mass_scale",
    "弹性": "collision_restitution",
}


def test_rewritten_row_titles_match_the_agreed_wording(tmp_path, monkeypatch):
    """定稿措辞的行标题（只改措辞，行键一个不动；灵动岛行已随 D52 退役）。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        for key, title in REWRITTEN_ROW_TITLES.items():
            row = dialog.findChild(SettingRow, f"settingRow_{key}")
            if row is None:
                assert key in _WINDOWS_ONLY_ROW_KEYS and not _has_proactive(dialog), (
                    f"行键 {key} 不见了（本刀不许动行键）")
                continue
            assert row.label.text() == title, f"{key} 的标题与定稿不符"
    finally:
        dialog.close()


def test_old_words_still_find_the_rewritten_rows(tmp_path, monkeypatch):
    """老用户记忆里的旧说法仍要搜得到：改完标题不能把老用户关在门外。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        for query, key in OLD_WORDS.items():
            if key in _WINDOWS_ONLY_ROW_KEYS and not _has_proactive(dialog):
                continue  # 本平台没有这一行（Windows 那条 CI 腿盯住它的旧词别名）
            dialog.search_edit.setText(query)
            app.processEvents()
            hits = [row.objectName() for row in dialog._search_matches]
            assert f"settingRow_{key}" in hits, (
                f"搜「{query}」找不到 {key}（旧词要进 settings_search.ROW_ALIASES）；实得 {hits}")
    finally:
        dialog.close()


# ---------------------------------------------------- D87：功能页内的截图翻译/文件识别
def test_feature_tab_rows_are_searchable_and_switch_to_their_tab(tmp_path, monkeypatch):
    """搜「翻译」「百度翻译」「文件识别」都跳到「功能」，并自动切到对应标签。"""
    dialog = _dialog(tmp_path, monkeypatch)
    try:
        tabs = _tabs_of(dialog, "功能")
        for query, key, tab_key in (
            ("翻译", "translation_provider", "translation"),
            ("百度翻译", "translation_baidu_appid", "translation"),
            ("文件识别", "file_interpret_enabled", "file_interpret"),
        ):
            tabs.setCurrentKey("modules")
            dialog.search_edit.setText(query)
            for _turn in range(3):
                app.processEvents()
            assert dialog.sidebar.currentItem().text() == "功能", f"搜「{query}」没跳到功能域"
            assert tabs.currentKey() == tab_key, f"搜「{query}」没切到 {tab_key} 标签"
            assert _row(dialog, key).isVisibleTo(tabs) is True, f"搜「{query}」的行不可见"
        dialog.search_edit.setText("")
        app.processEvents()
    finally:
        dialog.close()
