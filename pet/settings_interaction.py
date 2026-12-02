# -*- coding: utf-8 -*-
"""设置页「互动」域：页内任务标签（点击与音效 / 定位 / 自言自语 / 天气 / 趣味 / 快捷键）。

**为什么单独一个模块**：``modern_settings_dialog.py`` 是"上帝对话框"（行数预算
反复触顶），本域的行定义与页装配搬到这里，收益是双向的——既让互动域长得像
「菜单」域那样可分页（主人反馈「单页面太多东西了」），又把 60+ 行从该文件搬出。

**为什么用页内标签而不是再拆一个侧栏域**：侧栏域清单是外部契约
（``SETTINGS_DOMAIN_NAV``，多处测试与截图脚本按索引/名称依赖）；同一个能力域内的
多个**同级任务**适合页内标签（先例：菜单域的 菜单编排 / 外观）。本域标签就是同级
任务：**点击与音效**（点击反馈）、**定位**（D87 从桌宠·动作与碰撞移入的锁定位置）、
**自言自语**（周期气泡的节奏，加上两条链路共用的台词与配图）、**天气**、**趣味**
（卡片名仍是「抽签」）、**快捷键**——后三个都是"用户主动拉一次、桌宠给一个结果"的
互动面（快捷键是"怎么唤出它"），行与控件由各自模块构建（本模块只挂页）。

D87 起「输入」组随「鼠标穿透」行删除（该开关的唯一入口 = 托盘右键，避免两套
开关）；配置键 ``mouse_through`` 与平台穿透逻辑保持不变。

**接线契约**（与 ``settings_file_interpret`` 同口径）：

- 行在本模块构建、由 ``build_interaction_domain`` 挂进「互动」域；
- 行**不在** ``_rebuild_domain_navigation`` 开头的 ``all_rows`` 快照里，因此不需要
  ``claim``，也不会被判成「待分类（开发期）」；
- ``objectName`` 仍是 ``settingRow_<配置键>``，所以显隐联动（``_update_self_talk_controls``
  等按 objectName ``findChild``）与设置搜索索引照旧工作；
- 保存链一字不用改：``_write_config`` 全部基于控件属性。
"""

from __future__ import annotations

from PySide6.QtWidgets import QVBoxLayout, QWidget

from .settings_widgets import SettingRow, SettingsSection, SettingsTabContainer

TAB_KEYS = ("click", "position", "self_talk", "weather", "divination", "hotkeys")
TAB_LABELS = ("点击与音效", "定位", "自言自语", "天气", "趣味", "快捷键")


def _page(dialog, title: str, sections: list[tuple[str, list[SettingRow]]]) -> QWidget:
    """标签页内容 = 若干 ``SettingsSection`` 竖排（与域页里的组渲染一致）。"""
    content = QWidget(dialog)
    layout = QVBoxLayout(content)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(18)
    for section_title, rows in sections:
        layout.addWidget(SettingsSection(section_title, rows, content))
    layout.addStretch(1)
    return content


def build_click_rows(dialog) -> list[SettingRow]:
    """「点击反馈」组的行（顺序与既有渲染顺序一致，多处用例按顺序/组名断言）。"""
    rows = [
        SettingRow("click_sound", "点击音效", "点击桌宠时播放轻量反馈音效。", dialog.click_sound_check),
        SettingRow("click_sound_pack", "音效音源", "选择预设音效包、自定义音频文件或文件夹随机播放。", dialog.click_sound_picker, stacked=True),
        SettingRow("click_sound_volume", "音效音量", "调整点击音效播放音量。", dialog.click_sound_volume_spin),
        SettingRow("click_sound_preview", "试听音效", "测试当前选择的点击音效。", dialog.click_sound_preview_btn),
    ]
    # 「点击显示余额」已随 D51 余额能力退役，不再有这一行。
    from . import feature_activation as _fa

    # 「点击触发自言自语」（文字气泡）是核心交互；「读出来」两行是语音模块的
    # 增强——语音未激活时不出现（控件保留、配置不丢，重新激活原样回来）。
    rows.append(
        SettingRow("click_self_talk", "点击触发自言自语", "点击时随机显示一条自言自语内容；打开后可用下方两项把同一句读出来。", dialog.click_self_talk_check),
    )
    if _fa.is_active("voice"):
        rows.extend(
            [
                SettingRow(
                    "click_self_talk_speak",
                    "点击台词朗读",
                    "点击触发自言自语时，用语音报时的音色把这句话读出来（与报时共用音频通道，不会叠音）。",
                    dialog.click_self_talk_speak_check,
                ),
                SettingRow(
                    "click_self_talk_precache",
                    "台词自动预缓存",
                    "保存设置后，在后台把点击台词与点击动画绑定台词合成为本机语音文件，"
                    "点击时秒出、断网也能说（用与语音报时相同的语音后端和音色，可先在"
                    "语音报时里点一次试听确认能出声；不想占磁盘就保持关闭，新台词仍走在线合成）。",
                    dialog.self_talk_voice_precache_check,
                ),
            ]
        )
    rows.extend(
        [
            SettingRow("click_talk_bindings", "点击动画台词绑定", "为每个点击动画设置专属自言自语台词。", dialog.click_talk_bindings_btn),
        ]
    )
    return rows


def build_self_talk_rows(dialog) -> list[SettingRow]:
    """「自言自语」组的行（节奏 / 显示时间 / 台词 / 配图）。

    节奏与配图大小只属于周期链路（显隐只跟 ``self_talk``）；显示时间、候选内容、
    图片目录、配图概率是**两条链路共读**的同一份配置，显隐跟「周期或点击任一开启」
    （见 ``ModernSettingsDialog._update_self_talk_content_controls``）。
    """
    return [
        SettingRow(
            "self_talk_bubble_style",
            "气泡方案",
            "选择气泡视觉与相对桌宠的位置；贴近屏幕边缘时自动换位。",
            dialog.bubble_style_select,
        ),
        SettingRow("self_talk", "气泡自言自语", "让桌宠偶尔显示一条随机思考气泡。", dialog.self_talk_check),
        SettingRow("self_talk_duration", "显示时间", "每条文字或图片气泡保持显示的时间。", dialog.self_talk_duration_spin),
        SettingRow("self_talk_min", "最短间隔", "上一条气泡消失后，到下一条出现前的最短空闲时间。", dialog.min_spin),
        SettingRow("self_talk_max", "最长间隔", "上一条气泡消失后，到下一条出现前的最长空闲时间。", dialog.max_spin),
        SettingRow("self_talk_texts", "候选内容", "每行一条；留空时恢复内置文本。", dialog.texts_edit, stacked=True),
        SettingRow(
            "self_talk_images",
            "图片目录",
            "从目录中的常见图片格式随机选择；默认使用内置彩蛋图片池，留空时只显示文本。",
            dialog.self_talk_image_dir_picker,
            stacked=True,
        ),
        SettingRow("self_talk_image_scale", "配图大小", "气泡里配图的显示尺寸（100% 为默认）。", dialog.self_talk_image_scale_spin),
        SettingRow(
            "self_talk_image_chance",
            "配图概率",
            "点击/定时自言自语时显示配图的概率，其余显示文本；0% 表示只出文本。"
            "图片目录里往往有几十张图，这一项决定文本还能不能轮到（默认 30%）。",
            dialog.self_talk_image_chance_spin,
        ),
    ]


def build_interaction_domain(dialog, *, position_rows: list[SettingRow] | None = None) -> QWidget:
    """「互动」域整页：一个页内任务标签容器（六个标签各含自己的组）。

    组名 ``点击反馈`` / ``位置`` / ``自言自语`` / ``天气`` / ``抽签`` 保持不变——
    它们是对外契约，既有用例（test_menu_layout / test_desktop_pet_features /
    test_requested_regressions / test_settings_interaction_tabs）按组名硬编码断言。

    ``position_rows``：D87 从「桌宠 · 动作与碰撞」移过来的既有 ``lock_position``
    行（由 ``_rebuild_domain_navigation`` 先 claim 再传入）；独立调用/测试不传时
    现场建一行，保证标签页本身可单测。
    """
    tabs = SettingsTabContainer(dialog)
    tabs.addTab(
        TAB_KEYS[0],
        TAB_LABELS[0],
        _page(
            dialog,
            TAB_LABELS[0],
            [("点击反馈", build_click_rows(dialog))],
        ),
    )
    # D87：定位（锁定位置）从桌宠·动作与碰撞移入互动；鼠标穿透行删除后，
    # 原「输入」组不再存在（开关唯一入口 = 托盘右键）。
    if not position_rows:
        position_rows = [
            SettingRow(
                "lock_position",
                "锁定位置",
                "桌宠固定不动，无法拖动（点击互动仍有效）。",
                dialog.lock_position_check,
            )
        ]
    tabs.addTab(
        TAB_KEYS[1],
        TAB_LABELS[1],
        _page(dialog, TAB_LABELS[1], [("位置", list(position_rows))]),
    )
    tabs.addTab(
        TAB_KEYS[2],
        TAB_LABELS[2],
        _page(dialog, TAB_LABELS[2], [("自言自语", build_self_talk_rows(dialog))]),
    )
    # 第四个同级任务：天气（"桌宠替你看一眼外部数据"）。
    # 行与控件都由 settings_weather 构建（本模块只挂页，与 file_interpret 同口径）。
    # 模块未激活：标签整页不构造（其 save 在 _write_config 里同样被跳过，
    # 配置与数据保持原样，重新激活后原样回来）。
    from . import feature_activation as _fa

    if _fa.is_active("weather"):
        from .weather.settings import build_weather_tab

        tabs.addTab(TAB_KEYS[3], TAB_LABELS[3], build_weather_tab(dialog))
    # 第五个同级任务：每日一签（"用户主动拉一次、桌宠给一个结果"，同天气一族）。
    # **标签名用「趣味」**：她 2026-10-15 的归类要求是「抽签这个功能…归类为趣味」；
    # 卡片/分组名仍是「抽签」。落地形态是**页内标签而不是一级域**——只有一组的
    # 「趣味」一级域按 docs/SETTINGS-CHANGE-GATES.md 的准入不合格（新域须 ≥2 稳组，
    # 且为塞第 11 个域压缩侧栏间距会损害所有域的点击目标）。两者的区别只在容器层级：
    # 一级域要过准入，页内标签不用——她的归类意图由标签名承载。
    from .divination.settings import build_divination_tab

    if _fa.is_active("divination"):
        tabs.addTab(TAB_KEYS[4], TAB_LABELS[4], build_divination_tab(dialog))
    # 第六个同级任务：全局快捷键（"用户怎么唤出它"）。默认全不绑，见 settings_hotkeys。
    from .settings_hotkeys import build_hotkey_rows

    tabs.addTab(
        TAB_KEYS[5],
        TAB_LABELS[5],
        _page(dialog, TAB_LABELS[5], [("快捷键", build_hotkey_rows(dialog))]),
    )
    return tabs
