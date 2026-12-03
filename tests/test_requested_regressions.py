import os
import types

import pytest
from datetime import datetime, timezone


def _slot0_config(tmp_path):
    """生产形态的配置面：slot0 身份经 ``SlotRoutedConfig`` 分流。

    每宠键（气泡文字大小、气泡方案…）的真值在 ``config-slot-0.json``：裸全局
    ``Config.set/save`` 出闸时会过滤掉它们，改不动任何一只宠。
    """
    from pet.config import Config
    from pet.settings_slot_config import route_settings_config

    return route_settings_config(Config(base=tmp_path, instance_id="slot-0"))


def test_modern_message_card_opacity_is_configurable_and_persisted(tmp_path, monkeypatch):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.chat.themes import build_modern_custom_overlay_qss
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    assert config.get("modern_chat_card_opacity") == 84

    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    row = dialog.findChild(
        settings_mod.SettingRow, "settingRow_modern_chat_card_opacity"
    )
    assert row is not None and not row.isHidden()
    dialog.ai_page.chat_ui_style.setCurrentData("classic")
    assert row.isHidden()
    dialog.ai_page.chat_ui_style.setCurrentData("modern")
    assert not row.isHidden()
    dialog.ai_page.message_card_opacity.setValue(65)
    dialog._save()

    config.reload()  # #271：写盘走路由视图另建的主配置，传入对象需重读才可见
    assert config.get("modern_chat_card_opacity") == 65
    assert "rgba(255, 255, 255, 166)" in build_modern_custom_overlay_qss(
        "#3994ff", 65
    )
    dialog.close()
    app.processEvents()


def test_modern_chat_header_uses_current_pet_image(tmp_path):
    from PySide6.QtCore import Qt
    from PySide6.QtGui import QPixmap
    from PySide6.QtWidgets import QApplication

    from pet.chat.widgets import ChatWindow
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    avatar = QPixmap(24, 24)
    avatar.fill(Qt.GlobalColor.red)

    class Pet:
        def icon_pixmap(self, size):
            assert size == 34
            return avatar

    window = ChatWindow(Config(tmp_path), "shenshen", pet_window=Pet())
    assert window.avatar_label.text() == ""
    assert not window.avatar_label.pixmap().isNull()
    window.close()
    app.processEvents()


def test_bubble_text_scale_row_persists(tmp_path, monkeypatch):
    """「气泡文字大小」设置行：默认 100%，改值保存并持久化，越界被配置清洗钳位。"""
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = _slot0_config(tmp_path)
    assert config.get("bubble_text_scale") == 100

    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    try:
        assert dialog.bubble_text_scale_spin.value() == 100
        assert dialog.bubble_text_scale_spin.minimum() == 50
        assert dialog.bubble_text_scale_spin.maximum() == 300
        assert dialog.findChild(
            settings_mod.SettingRow, "settingRow_bubble_text_scale"
        ) is not None, "设置页必须有可发现的「气泡文字大小」行"
        dialog.bubble_text_scale_spin.setValue(180)
        assert dialog._write_config() is True
    finally:
        dialog.close()
        app.processEvents()
    assert _slot0_config(tmp_path).get("bubble_text_scale") == 180


def _readme_text():
    from pathlib import Path

    return (Path(__file__).resolve().parents[1] / "README.md").read_text(encoding="utf-8")


def test_readme_documents_the_new_global_hotkey_section():
    """README 必须登记 v4.3.4 的「互动 → 快捷键」（做了就要说）。

    依据：`pet/settings_interaction.py` 的第五个页内标签 `hotkeys` →
    `pet/settings_hotkeys.build_hotkey_rows`（三个动作、默认空、必须有修饰键、
    非 Windows 只存不注册）。此前 `grep 快捷键 README.md` 一条都搜不到。
    """
    readme = _readme_text()
    assert "设置 → 互动 → 快捷键" in readme, "入口要按真实路径写（域 + 页内标签）"
    lines = readme.splitlines()
    start = next(
        (index for index, line in enumerate(lines)
         if line.startswith("#") and "全局快捷键" in line), None)
    assert start is not None, "README 缺少「全局快捷键」小节"
    end = next(
        (index for index in range(start + 1, len(lines))
         if lines[index].startswith("# ") or lines[index].startswith("## ")),
        len(lines))
    body = "\n".join(lines[start:end])
    for phrase, why in (
        ("默认全空", "默认不绑是这一版的行为基线（不绑 = 与旧版逐位相同）"),
        ("修饰键", "单个字母的全局键会抢走系统级打字，录入时就被拒"),
        ("只有 Windows", "其它平台能存不注册，用户必须知道"),
        ("AI 对话", "三个动作要逐一点名"),
        ("看看屏幕", "三个动作要逐一点名"),
        ("截图提问", "三个动作要逐一点名"),
    ):
        assert phrase in body, f"快捷键小节必须写「{phrase}」：{why}"


def test_readme_ai_config_path_matches_the_real_ui():
    """README 的 AI 配置路径要能真的走通（用户第一步就撞墙的那条）。

    依据：右键菜单模板 `pet/menu_templates/modern-default-v1.json` 里**没有**
    `ai_settings` 节点（只有 `chat`=AI 对话、`modern_settings`=桌宠设置）；whale.8 起
    托盘里的旧「AI 设置」入口也已删除，AI 配置只在设置窗「AI 与对话」页。
    设置窗里那一页叫「AI 与对话」，保存按钮是侧栏的「保存并退出」（AI 页没有存档
    按钮，`pet/settings_widgets.sidebar_save_button`）。
    """
    readme = _readme_text()
    assert "设置 → AI 与对话" in readme, "零基础配置必须写真实路径"
    assert "保存并退出" in readme, "AI 页没有「保存」按钮，存档只有侧栏这一个入口"
    for line in readme.splitlines():
        if "AI 设置" in line:
            assert "托盘" in line, (
                f"「AI 设置」只存在于托盘菜单，提到它必须写明托盘，否则用户会去右键菜单找：{line}"
            )


def test_readme_lists_the_settings_that_are_not_effective_immediately():
    """「关闭即自动保存并立即生效」必须带例外清单，且与代码同口径。

    两个例外各有出处：`settings_pet_controls.CROSS_SCREEN_HINT`（重启级）、
    `STREAM_CAPTURE_RESTART_HINT`（重启级）。（「帧率采集权限」行随灵动岛 D52 退役。）
    """
    readme = _readme_text()
    assert "少数几项要重启" in readme, "快速开始里要指向例外清单"
    exceptions = next(
        (line for line in readme.splitlines() if "两个例外" in line), None)
    assert exceptions is not None, "「立即生效」旁边必须有例外清单"
    for name in ("允许桌宠跨屏", "直播捕获兼容"):
        assert f"`{name}`" in exceptions, f"例外清单缺「{name}」"
    assert "重启" in exceptions


def test_click_sound_path_is_linked_to_enable_toggle_and_persisted(tmp_path, monkeypatch):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    row = dialog.findChild(
        settings_mod.SettingRow, "settingRow_click_sound_pack"
    )
    assert row is not None
    # 默认开启 → 音效包行可见
    assert dialog.click_sound_check.isChecked()
    assert not row.isHidden()
    dialog.click_sound_check.setChecked(False)
    assert row.isHidden()
    dialog.click_sound_check.setChecked(True)
    assert not row.isHidden()
    dialog.click_sound_picker.set_pack({"kind": "file", "id": "custom", "path": "/tmp/my-click.wav"})
    dialog._save()

    # #271：空身份会话按 slot0 分流，音效包是每宠键——真值在 config-slot-0.json，
    # 传入的空身份对象读的是主配置，从档案读回。
    from pet import pet_profiles

    assert pet_profiles.read_slot_profile(config.dir, 0).value("click_sound_pack") == {
        "kind": "file", "id": "custom", "path": "/tmp/my-click.wav"}
    dialog.close()
    app.processEvents()


def test_click_sound_path_row_hidden_initially_when_toggle_disabled(tmp_path, monkeypatch):
    """点击音效未启用时，音效包行初始就应隐藏（此前初始同步在 UI 构建前，
    findChild 找不到行导致初始状态错误显示）。"""
    import pet.modern_settings_dialog as settings_mod
    from PySide6.QtWidgets import QApplication

    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    # 本用例只验证音效包行初始隐藏，不验证音频预热；Windows headless CI 上
    # QSoundEffect 异步加载的 processEvents 可能 access violation，因此跳过预热。
    monkeypatch.setattr(
        settings_mod,
        "warm_click_sound_effects",
        lambda *args, **kwargs: None,
    )
    config = Config(tmp_path)
    # #271：空身份会话按 slot0 分流，每宠键的真值在 config-slot-0.json——
    # 内存预置对话框读不到，必须落盘（先建主配置/落种档案，再写该槽偏好）。
    config.save()
    from pet import pet_profiles

    assert pet_profiles.write_profile_settings(
        config.dir, 0, {"click_sound_enabled": False}).ok
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    row = dialog.findChild(
        settings_mod.SettingRow, "settingRow_click_sound_pack"
    )
    assert row is not None
    assert not dialog.click_sound_check.isChecked()
    assert row.isHidden()
    dialog.close()
    app.processEvents()


def test_click_sound_path_row_sits_directly_below_toggle(tmp_path, monkeypatch):
    """音效包行必须紧贴点击音效行下方（此前 click_balance 插入 index 1 把
    音效包行挤到第三位）；2026-09-17 定稿口径下这两行仍在「互动 · 点击反馈」。"""
    import pet.modern_settings_dialog as settings_mod
    from PySide6.QtWidgets import QApplication, QLabel

    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    section = next(
        s for s in dialog.findChildren(settings_mod.SettingsSection)
        if s.findChild(QLabel, "sectionTitle") is not None
        and s.findChild(QLabel, "sectionTitle").text() == "点击反馈"
    )
    card = section.findChild(settings_mod.SettingsCard)
    assert card is not None
    names = [row.objectName() for row in card.rows]
    assert names[0] == "settingRow_click_sound"
    assert names[1] == "settingRow_click_sound_pack"
    dialog.close()
    app.processEvents()


def test_settings_dialog_position_avoids_pet_window(tmp_path, monkeypatch):
    """设置窗口激活时不应遮挡桌宠：打开时移动到不与桌宠相交的位置。"""
    import pet.modern_settings_dialog as settings_mod
    from PySide6.QtCore import QRect
    from PySide6.QtWidgets import QApplication, QWidget

    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    pet = QWidget()
    pet.setGeometry(QRect(100, 100, 200, 200))
    pet.show()
    app.processEvents()
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, pet, include_ai=True)
    # 真实最小尺寸 720x500 在 offscreen 800x600 屏幕上无处可避，放宽以测试避让逻辑
    dialog.setMinimumSize(360, 260)
    dialog.resize(420, 320)
    dialog.show()
    app.processEvents()
    try:
        assert not dialog.geometry().intersects(pet.geometry())
    finally:
        dialog.close()
        pet.close()
        app.processEvents()


def test_menu_font_select_lists_system_fonts(tmp_path, monkeypatch):
    """UI 字体设置项应枚举系统可用字体，而不是硬编码少数几个。"""
    import pet.modern_settings_dialog as settings_mod
    from PySide6.QtGui import QFontDatabase
    from PySide6.QtWidgets import QApplication

    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    select = dialog.menu_font_select
    # 字体枚举延迟到事件循环空闲时填充（避免阻塞窗口打开）。
    # 测试直接同步触发填充，不等待 QTimer：QTest.qWait 的嵌套事件循环
    # 会触发 GC 析构残留测试对象，在 macOS/Windows CI 上均可致进程
    # abort（setParent_helper / QPA 平台层），同步调用则完全绕开。
    dialog._populate_menu_fonts()
    available = {select.itemData(i) for i in range(select.count())}
    system_families = set(QFontDatabase.families())
    assert "system" in available
    custom = available - {"system"}
    # 所有可选字体必须来自系统字体表
    assert custom <= system_families
    # 必须真正列出系统字体（而非只剩硬编码几项）；无系统字体的平台
    # （如 Windows offscreen CI）跳过数量断言
    if system_families:
        assert len(custom) >= 4
    dialog.close()
    app.processEvents()


def test_settings_first_paint_does_not_enumerate_system_fonts(tmp_path, monkeypatch):
    """系统字体枚举可能在 Windows 阻塞数秒，只能在用户展开字体选择器时执行。"""
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    calls = []
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    monkeypatch.setattr(
        settings_mod,
        "_system_font_families",
        lambda: calls.append("enumerated") or ("Regression Test Font",),
    )

    dialog = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=False)
    dialog.show()
    app.processEvents()
    assert calls == [], "首次显示设置窗口时不应枚举全部系统字体"

    dialog.menu_font_select.showPopup()
    assert calls == ["enumerated"]
    dialog.menu_font_select._popup.close()
    dialog.close()
    app.processEvents()


def test_settings_save_preserves_custom_font_before_selector_is_opened(tmp_path, monkeypatch):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    appearance = dict(config.get("context_menu_appearance"))
    appearance["ui_font"] = "Regression Custom Font"
    config.set("context_menu_appearance", appearance)
    # #271：空身份会话按 slot0 分流，全局键读路由视图另建的主配置（初值只取盘）
    # ——预置必须落盘。
    assert config.save() is True

    dialog = settings_mod.ModernSettingsDialog(config, include_ai=False)
    assert dialog._menu_fonts_populated is False
    assert dialog.menu_font_select.currentData() == "Regression Custom Font"
    dialog._save()
    config.reload()  # 写盘走另一份主配置对象，传入对象需重读才可见
    assert config.get("context_menu_appearance")["ui_font"] == "Regression Custom Font"
    app.processEvents()


def test_modern_select_reuses_one_popup_without_accumulating_children(tmp_path, monkeypatch):
    from PySide6.QtWidgets import QApplication, QMenu

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=False)
    select = dialog.menu_theme_select

    popup_ids = []
    for _ in range(3):
        select.showPopup()
        app.processEvents()
        popup_ids.append(id(select._popup))
        select._popup.close()
        app.processEvents()
        assert len(select.findChildren(QMenu)) == 1

    assert len(set(popup_ids)) == 1

    dialog.close()
    app.processEvents()


def test_dock_icon_row_platform_gated(tmp_path, monkeypatch):
    """「显示 Dock 图标」是 macOS 专属选项，其他平台不应显示。"""
    import sys

    import pet.modern_settings_dialog as settings_mod
    from PySide6.QtWidgets import QApplication

    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    monkeypatch.setattr(sys, "platform", "win32")
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    assert dialog.findChild(settings_mod.SettingRow, "settingRow_dock_icon") is None
    dialog.close()
    monkeypatch.setattr(sys, "platform", "darwin")
    dialog2 = settings_mod.ModernSettingsDialog(config, include_ai=True)
    assert dialog2.findChild(settings_mod.SettingRow, "settingRow_dock_icon") is not None
    dialog2.close()
    app.processEvents()


@pytest.mark.skipif(
    os.name == "nt",
    reason="Windows 无 time.tzset()，无法在测试进程内切换时区（CI runner 为 UTC）",
)
def test_new_session_title_converts_utc_creation_time_to_local(monkeypatch):
    import os
    import time

    from pet.chat.models import ChatSession
    from pet.chat.widgets import _short_title

    previous_tz = os.environ.get("TZ")
    monkeypatch.setenv("TZ", "Asia/Shanghai")
    if hasattr(time, "tzset"):
        time.tzset()
    try:
        created = datetime(2026, 8, 27, 1, 5, tzinfo=timezone.utc).isoformat()
        session = ChatSession("id", "shenshen", "provider", "", created_at=created)
        assert _short_title(session) == "新会话 · 09:05"
    finally:
        if previous_tz is None:
            monkeypatch.delenv("TZ", raising=False)
        else:
            monkeypatch.setenv("TZ", previous_tz)
        if hasattr(time, "tzset"):
            time.tzset()


def test_chat_window_left_edge_drag_resizes(tmp_path):
    """无边框聊天窗口应支持按住边缘拖拽缩放（此前无任何边缘 resize 处理）。"""
    from PySide6.QtCore import QEvent, QPointF, Qt
    from PySide6.QtGui import QMouseEvent
    from PySide6.QtWidgets import QApplication

    from pet.chat.widgets import ChatWindow
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    win = ChatWindow(Config(tmp_path), "shenshen")
    win.resize(960, 700)
    before_w = win.width()

    def mouse(kind, x, y, button):
        # 旧 5 参构造不写 globalPosition（遗留默认值），必须显式传全局坐标
        return QMouseEvent(
            kind, QPointF(x, y), QPointF(x, y), button, button,
            Qt.KeyboardModifier.NoModifier,
        )

    before_x = win.x()
    win.mousePressEvent(mouse(
        QEvent.Type.MouseButtonPress, 2, 350, Qt.MouseButton.LeftButton
    ))
    win.mouseMoveEvent(mouse(
        QEvent.Type.MouseMove, 140, 350, Qt.MouseButton.LeftButton
    ))
    # 左边缘跟随鼠标右移：窗口变窄（右边缘锚定），x 坐标右移
    assert win.x() > before_x, "按住左边缘右拖时左边缘应跟随鼠标右移"
    assert win.width() < before_w, "按住左边缘右拖应使窗口变窄（右边缘锚定）"
    win.mouseReleaseEvent(mouse(
        QEvent.Type.MouseButtonRelease, 140, 350, Qt.MouseButton.LeftButton
    ))
    win.close()
    app.processEvents()


def test_chat_window_edge_resize_clamps_position_with_size(tmp_path):
    """边缘拖拽触达最小尺寸时，位置应随尺寸回退（锚定对侧边缘），
    窗口不能被推出屏幕（此前 setGeometry 仅 clamp 尺寸不回退位置）。"""
    from PySide6.QtCore import QEvent, QPointF, Qt
    from PySide6.QtGui import QMouseEvent
    from PySide6.QtWidgets import QApplication

    from pet.chat.widgets import ChatWindow
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    win = ChatWindow(Config(tmp_path), "shenshen")
    win.resize(960, 700)
    min_w, min_h = win.minimumWidth(), win.minimumHeight()
    start_right = win.x() + win.width()
    start_bottom = win.y() + win.height()

    def mouse(kind, x, y, button):
        return QMouseEvent(
            kind, QPointF(x, y), QPointF(x, y), button, button,
            Qt.KeyboardModifier.NoModifier,
        )

    # 左边缘右拖 1000px（远超最小宽度）→ 右边缘锚定，x = 原右边缘 - 最小宽度
    win.mousePressEvent(mouse(
        QEvent.Type.MouseButtonPress, 2, 350, Qt.MouseButton.LeftButton
    ))
    win.mouseMoveEvent(mouse(
        QEvent.Type.MouseMove, 1002, 350, Qt.MouseButton.LeftButton
    ))
    assert win.width() == min_w
    # offscreen 平台对窗口几何有 1px 微调，右边缘不得超出原位置（此前会偏出 600px）
    assert abs((win.x() + win.width()) - start_right) <= 1, (
        f"拖到最小宽度时右边缘应锚定在 {start_right}，实际 {win.x() + win.width()}"
    )
    win.mouseReleaseEvent(mouse(
        QEvent.Type.MouseButtonRelease, 1002, 350, Qt.MouseButton.LeftButton
    ))

    # 顶部上拖 2000px → 高度触达最大尺寸上限，底边缘锚定（此前窗口整体移出屏幕顶部）
    max_h = win.maximumHeight()
    win.resize(960, 700)
    win.mousePressEvent(mouse(
        QEvent.Type.MouseButtonPress, 480, 2, Qt.MouseButton.LeftButton
    ))
    win.mouseMoveEvent(mouse(
        QEvent.Type.MouseMove, 480, -1998, Qt.MouseButton.LeftButton
    ))
    assert win.height() == max_h
    assert abs((win.y() + win.height()) - start_bottom) <= 1, (
        f"拖到最大高度时底边缘应锚定在 {start_bottom}，实际 {win.y() + win.height()}"
    )
    win.mouseReleaseEvent(mouse(
        QEvent.Type.MouseButtonRelease, 480, -1998, Qt.MouseButton.LeftButton
    ))
    win.close()
    app.processEvents()


def test_chat_window_edge_hover_shows_resize_cursor(tmp_path):
    from PySide6.QtCore import QEvent, QPointF, Qt
    from PySide6.QtGui import QHoverEvent
    from PySide6.QtWidgets import QApplication

    from pet.chat.widgets import ChatWindow
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    win = ChatWindow(Config(tmp_path), "shenshen")
    win.resize(960, 700)

    def hover(x: float, y: float) -> None:
        win.event(QHoverEvent(QEvent.Type.HoverMove, QPointF(x, y), QPointF(x, y)))

    # 悬停在窗口右边缘时应显示水平缩放光标
    hover(win.width() - 2, 350)
    assert win.cursor().shape() == Qt.CursorShape.SizeHorCursor, (
        "悬停在窗口右边缘时应显示水平缩放光标"
    )
    # 移入窗口内部应立即恢复箭头（回归：从窗口外进入后光标卡在缩放双箭头）
    hover(win.width() // 2, 350)
    assert win.cursor().shape() == Qt.CursorShape.ArrowCursor, (
        "离开边缘进入窗口内部应恢复箭头光标"
    )
    # 离开窗口恢复箭头
    win.event(QHoverEvent(QEvent.Type.HoverLeave, QPointF(1, 1), QPointF(1, 1)))
    assert win.cursor().shape() == Qt.CursorShape.ArrowCursor
    win.close()
    app.processEvents()


def test_ojingjing_entry_hover_survives_widget_children(monkeypatch):
    """彩蛋项 hover 不应依赖 enter 事件：菜单弹出时鼠标已在项上（无 enter）
    应合成高亮；鼠标移入子 widget 触发的 leave 不应丢高亮。"""
    from PySide6.QtCore import QEvent, QPoint, QPointF, Qt
    from PySide6.QtGui import QMouseEvent
    from PySide6.QtWidgets import QApplication, QMenu

    import pet.context_menus.fun_entry as fun_entry
    from pet.context_menus.fun_entry import OjingjingMenuEntry

    app = QApplication.instance() or QApplication([])
    menu = QMenu()
    entry = OjingjingMenuEntry(menu, {"title": "厉害了我的鲸", "hint": "请点击"})
    # offscreen QPA 的 QCursor.setPos 不生效（光标位置由平台管理）。
    # 模拟光标悬在项内时用项自身的全局坐标（mapToGlobal），而不是绝对屏幕点：
    # 菜单实际弹出位置受任务栏/DPI/多屏约束可能不在 (0, 0)，绝对点一旦落在
    # 项外，showEvent 合成 _hovered=False 反而是正确行为，测试就变成环境耦合。
    # 几何相对点保证任何 QPA/窗口管理器下合成高亮都能命中项内，验证的是
    # “不依赖 enter 事件”本身，而非菜单弹出的绝对位置。
    monkeypatch.setattr(
        fun_entry.QCursor,
        "pos",
        staticmethod(lambda: entry.mapToGlobal(QPoint(10, 10))),
    )
    # 用 popup(0, 0) 而不是 show()：Windows QPA 上 QMenu.show() 跟随真实系统
    # 光标落点（Qt C++ 内部调用不受 Python 层 QCursor.pos mock 影响）。
    menu.popup(QPoint(0, 0))
    app.processEvents()
    try:
        # 1. 菜单弹出时鼠标已悬在项上：showEvent 按光标位置合成高亮
        assert entry._hovered, "鼠标已位于项上时应合成初始高亮（无需 enter 事件）"
        # 2. 鼠标移入子 widget 触发的 leave：光标仍在项内，高亮保持
        entry.leaveEvent(QEvent(QEvent.Type.Leave))
        assert entry._hovered, "光标仍在项内时 leave 不应清除高亮"
        # 3. 跨窗口移动丢失 enter 时，mouseMove 兜底恢复高亮
        entry._hovered = False
        entry.mouseMoveEvent(QMouseEvent(
            QEvent.Type.MouseMove, QPointF(20, 20), QPointF(20, 20),
            Qt.MouseButton.NoButton, Qt.MouseButton.NoButton,
            Qt.KeyboardModifier.NoModifier,
        ))
        assert entry._hovered, "鼠标移动应恢复高亮"
    finally:
        entry.close()
        menu.close()
        app.processEvents()


def test_windows_ojingjing_children_do_not_intercept_hover():
    """Windows 按子窗口做命中测试；首项内容必须把鼠标事件透传给背景控件。"""
    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QApplication, QMenu, QWidget

    from pet.context_menus.fun_entry import OjingjingMenuEntry

    app = QApplication.instance() or QApplication([])
    menu = QMenu()
    entry = OjingjingMenuEntry(menu)
    children = [
        entry.findChild(QWidget, "ojingjingAvatar"),
        entry.findChild(QWidget, "ojingjingTitle"),
        entry.findChild(QWidget, "ojingjingClickAccessory"),
    ]
    assert all(child is not None for child in children)
    assert all(
        child.testAttribute(Qt.WidgetAttribute.WA_TransparentForMouseEvents)
        for child in children
    ), "头像、标题和提示不应截获 Windows hover 事件"
    entry.close()
    menu.close()
    app.processEvents()


def test_macos_hide_pet_respects_dock_icon_hidden_preference(tmp_path, monkeypatch):
    """macOS 关闭「显示 Dock 图标」后，隐藏桌宠不得再临时唤回 Dock 图标。

    issue #74：托盘（菜单栏）菜单已承担恢复入口（显示/隐藏、鼠标穿透、
    桌宠设置），因此隐藏桌宠应尊重用户关闭 Dock 图标的偏好，不再把
    activation policy 临时改回 Regular，也不写回配置。
    """
    import sys

    from unittest import mock

    from PySide6.QtWidgets import QWidget

    import pet.app
    from pet.config import Config
    from pet.window import PetWindow

    monkeypatch.setattr(sys, "platform", "darwin")
    monkeypatch.setattr(pet.app, "_mac_set_dock_icon_visible", mock.Mock())

    for pref in (False, True):
        with mock.patch.object(QWidget, "hide") as mock_hide:
            win = PetWindow.__new__(PetWindow)
            win.cfg = Config(tmp_path)
            win.cfg.set("show_dock_icon", pref)
            PetWindow.hide(win, notify=False)
            mock_hide.assert_called_once()
            assert win.cfg.get("show_dock_icon") is pref
            pet.app._mac_set_dock_icon_visible.assert_not_called()


def test_windows_settings_has_no_orphan_macos_dock_toggle(tmp_path, monkeypatch):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.sys, "platform", "win32")
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    config.set("show_dock_icon", False)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=False)

    assert dialog.dock_icon_check is None
    assert not any(
        isinstance(child, settings_mod.ToggleSwitch)
        for child in dialog.children()
    ), "所有开关都必须被设置行接管，不能游离在窗口左上角"
    assert dialog.findChild(
        settings_mod.SettingRow, "settingRow_auto_hide_fullscreen"
    ) is not None
    assert dialog.findChild(
        settings_mod.SettingRow, "settingRow_stream_capture"
    ) is not None

    dialog._save()
    assert config.get("show_dock_icon") is False
    app.processEvents()


# Linux 回归：Windows 专属开关不得在非 Windows 平台创建后游离到设置窗左上角。
def test_linux_settings_has_no_orphan_windows_privacy_toggle(tmp_path, monkeypatch):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.sys, "platform", "linux")
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=False)

    assert dialog.fullscreen_passthrough_check is None
    assert dialog.hide_from_capture_check is None
    assert not any(
        isinstance(child, settings_mod.ToggleSwitch)
        for child in dialog.children()
    ), "所有开关都必须被设置行接管，不能游离在窗口左上角"

    dialog.close()
    app.processEvents()


def test_hide_pet_notifies_and_dock_click_restores(tmp_path, monkeypatch):
    """用户主动隐藏：弹托盘提示 + macOS 点击 Dock 图标恢复桌宠。"""
    import sys

    from unittest import mock

    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QApplication, QWidget

    import pet.window as window_mod
    from pet.config import Config

    monkeypatch.setattr(sys, "platform", "darwin")
    app = QApplication.instance() or QApplication([])
    win = window_mod.PetWindow.__new__(window_mod.PetWindow)
    win.cfg = Config(tmp_path)
    notified = []
    win.on_hidden = lambda: notified.append(True)

    with mock.patch.object(QWidget, "hide"), mock.patch.object(
        window_mod.PetWindow, "show"
    ) as mock_show, mock.patch.object(app, "applicationStateChanged") as m_sig:
        window_mod.PetWindow.hide(win)
        assert notified, "用户主动隐藏应触发托盘提示回调"
        # 隐藏后 arm Dock 点击恢复监听
        m_sig.connect.assert_called_once()
        # 点击 Dock 图标 → 应用激活 → 自动恢复桌宠
        window_mod.PetWindow._restore_on_dock_reactivate(
            win, Qt.ApplicationState.ApplicationActive
        )
        mock_show.assert_called_once()
        # 一次性监听：再次激活不再恢复
        mock_show.reset_mock()
        window_mod.PetWindow._restore_on_dock_reactivate(
            win, Qt.ApplicationState.ApplicationActive
        )
        mock_show.assert_not_called()


def test_hide_pet_internal_replacement_skips_notify(tmp_path, monkeypatch):
    """角色切换等内部替换隐藏：不弹提示、不 arm Dock 恢复监听。"""
    import sys

    from unittest import mock

    from PySide6.QtCore import Qt
    from PySide6.QtWidgets import QApplication, QWidget

    import pet.window as window_mod
    from pet.config import Config

    monkeypatch.setattr(sys, "platform", "darwin")
    app = QApplication.instance() or QApplication([])
    win = window_mod.PetWindow.__new__(window_mod.PetWindow)
    win.cfg = Config(tmp_path)
    win.on_hidden = lambda: pytest.fail("内部替换不应弹提示")

    with mock.patch.object(QWidget, "hide"), mock.patch.object(
        window_mod.PetWindow, "show"
    ) as mock_show, mock.patch.object(app, "applicationStateChanged") as m_sig:
        window_mod.PetWindow.hide(win, notify=False)
        m_sig.connect.assert_not_called()
        window_mod.PetWindow._restore_on_dock_reactivate(
            win, Qt.ApplicationState.ApplicationActive
        )
        mock_show.assert_not_called()


def test_animation_icon_applier_updates_action_and_cleans_worker():
    """图标解码完成回调须经 GUI 线程槽更新 QAction，并清理 worker 记录。

    回归背景：ready 信号此前直连普通闭包，setIcon/update 在 QThreadPool
    工作线程执行（Qt 未定义行为）；现经 _AnimationIconApplier（挂在
    submenu 下、随菜单生命周期）队列投递回 GUI 线程。
    """
    from PySide6.QtGui import QImage
    from PySide6.QtWidgets import QApplication, QMenu

    from pet.context_menus.shared import _AnimationIconApplier

    app = QApplication.instance() or QApplication([])
    menu = QMenu()
    submenu = QMenu(menu)
    submenu._animation_icon_workers = []
    action = submenu.addAction("测试动画")
    pump_calls = []
    worker = object()

    # 无图（解码失败/空帧）：不 setIcon，但必须移除 worker 并继续泵任务
    applier = _AnimationIconApplier(
        submenu, action, worker, lambda: pump_calls.append(1), parent=submenu
    )
    applier.on_ready(None)
    assert submenu._animation_icon_workers == []
    assert pump_calls == [1]

    # 有效图：菜单不可见（offscreen）时更新图标
    image = QImage(16, 16, QImage.Format.Format_ARGB32)
    image.fill(0xFF3366FF)
    submenu._animation_icon_workers.append(worker)
    applier2 = _AnimationIconApplier(
        submenu, action, worker, lambda: pump_calls.append(2), parent=submenu
    )
    applier2.on_ready(image)
    assert submenu._animation_icon_workers == []
    assert pump_calls == [1, 2]
    assert not action.icon().isNull()

    # 菜单已销毁：槽必须静默返回，不访问已删 C++ 对象
    menu.deleteLater()
    app.processEvents()


def test_build_scripts_bundle_menu_templates_and_chat_styles():
    """三平台打包脚本必须包含菜单模板与聊天样式资源（防漏打包回归）。

    回归背景：Linux workflow 曾漏掉 pet/menu_templates（右键菜单在冻结版
    打不开）与 legacy/modern_styles.qss（聊天窗无样式）。

    构建定义统一在本地脚本（scripts/build_*.sh / build_onedir.ps1），
    CI workflow 只调用脚本不再内联打包命令，故资源断言指向脚本而非 workflow。
    """
    from pathlib import Path

    repo = Path(__file__).resolve().parents[1]
    linux = (repo / "scripts" / "build_linux.sh").read_text(encoding="utf-8")
    macos = (repo / "scripts" / "build_macos.sh").read_text(encoding="utf-8")
    windows = (repo / "scripts" / "build_onedir.ps1").read_text(encoding="utf-8")

    for name, text in (("build_linux.sh", linux), ("build_macos.sh", macos), ("build_onedir.ps1", windows)):
        assert "menu_templates" in text, f"{name} 必须打包 pet/menu_templates"
        assert "legacy_styles.qss" in text, f"{name} 必须打包 legacy_styles.qss"
        assert "modern_styles.qss" in text, f"{name} 必须打包 modern_styles.qss"
    # 兜底：默认菜单布局 JSON 必须能按资源方式读出来（右键菜单的唯一布局来源；
    # 旧版菜单退役后 pet/menu_templates 下只剩它）
    from pet.menu_layout import load_default_menu_layout
    assert load_default_menu_layout()["layout_id"] == "modern-default-v1"


def test_store_fun_asset_keeps_bundled_paths_relative(tmp_path):
    """内置 assets 内的路径必须持久化为相对值（portable），外部文件保留绝对路径。

    回归背景：设置对话框把默认相对路径固化成安装目录绝对路径，目录移动/
    自更新后彩蛋弹窗失效。
    """
    from pet.fun_image_popup import bundled_assets_root, store_fun_asset

    default = bundled_assets_root() / "big_blue_fat_fish" / "ojingjing.jpg"
    # 绝对路径指向内置 assets → 归一化为相对值
    stored = store_fun_asset(str(default), default)
    assert stored == "assets/big_blue_fat_fish/ojingjing.jpg"
    # 相对值原样保留
    assert store_fun_asset("assets/big_blue_fat_fish", default) == "assets/big_blue_fat_fish"
    # 空值回退默认
    assert store_fun_asset("", default) == str(default)
    # 外部文件 → 绝对路径保留
    external = tmp_path / "custom" / "egg.jpg"
    external.parent.mkdir(parents=True)
    external.write_bytes(b"x")
    assert store_fun_asset(str(external), default) == str(external)


def test_popup_image_paths_survives_missing_directory(tmp_path):
    """彩蛋图片目录不存在时回退默认彩蛋池（而非抛异常或空列表）。"""
    from pet.fun_image_popup import popup_image_paths

    paths = popup_image_paths(tmp_path / "does-not-exist")
    assert paths, "缺失目录应回退默认彩蛋图片池"
    assert all(path.is_file() for path in paths)


def test_config_normalizes_polluted_absolute_easter_egg_paths(tmp_path):
    """旧配置里已固化的内置资产绝对路径在加载时归一化回相对值。"""
    from pet.fun_image_popup import bundled_assets_root
    from pet.config import Config

    bundled = bundled_assets_root()
    (tmp_path / "config.json").write_text(
        '{"version": 4, "menu_easter_egg": {"enabled": true, "avatar": "'
        + str(bundled / "big_blue_fat_fish" / "ojingjing.jpg").replace("\\", "/")
        + '", "image_dir": "'
        + str(bundled / "big_blue_fat_fish").replace("\\", "/")
        + '"}}',
        encoding="utf-8",
    )
    cfg = Config(tmp_path)
    egg = cfg.get("menu_easter_egg")
    assert egg["avatar"] == "assets/big_blue_fat_fish/ojingjing.jpg"
    assert egg["image_dir"] == "assets/big_blue_fat_fish"


def test_easter_egg_activate_defers_until_menu_closes():
    """彩蛋点击在菜单可见时排入 deferred callbacks，菜单关闭后才开窗。

    回归背景：macOS 原生 NSMenu 跟踪循环中直接开窗被 AppKit 抑制（首点无效）。
    """
    import time

    from PySide6.QtWidgets import QApplication, QMenu

    import pet.context_menus.fun_entry as fun_entry_mod
    from pet.context_menus.fun_entry import OjingjingMenuEntry

    app = QApplication.instance() or QApplication([])
    menu = QMenu()
    entry = OjingjingMenuEntry(menu, {"title": "厉害了我的鲸"})
    opened = []
    monkeypatch = __import__("pytest").MonkeyPatch()
    monkeypatch.setattr(fun_entry_mod, "open_ojingjing_window", lambda config: opened.append(config))
    try:
        # 菜单不可见：走 singleShot 延迟
        entry._activate()
        deadline = time.time() + 1
        while not opened and time.time() < deadline:
            app.processEvents()
            time.sleep(0.01)
        assert opened, "不可见菜单点击应立即排队开窗"
        opened.clear()

        # 菜单可见：排入 deferred callbacks 并关闭菜单
        menu.show()
        app.processEvents()
        entry._activate()
        callbacks = list(getattr(menu, "_deferred_callbacks", ()))
        assert callbacks, "可见菜单点击必须排入 deferred callbacks"
        assert not menu.isVisible(), "点击后菜单应被关闭"
        callbacks[0]()
        assert opened, "回调应打开彩蛋窗口"
    finally:
        monkeypatch.undo()
        menu.close()
        app.processEvents()


def test_modern_settings_save_writes_autostart_wanted(tmp_path, monkeypatch):
    """新版设置保存必须记录 autostart_wanted（启动自检提醒依赖它）。"""
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    # 不碰真实系统自启：CI runner 上写入失败会触发 QMessageBox.warning，
    # offscreen 下无人交互（实测 access violation / 挂起）。
    monkeypatch.setattr(settings_mod.autostart_mod, "set_enabled", lambda enabled: True)
    config = Config(tmp_path)
    assert config.get("autostart_wanted") is False
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    dialog.autostart_check.setChecked(True)
    dialog._save()
    config.reload()  # #271：写盘走路由视图另建的主配置，传入对象需重读才可见
    assert config.get("autostart_wanted") is True
    dialog.close()
    app.processEvents()


def test_menu_autostart_persists_wanted_flag(tmp_path, monkeypatch):
    """右键菜单的「开机自启」必须记录 autostart_wanted（启动自检提醒依赖它）。

    注册表（registry 的 autostart 项）、设置页与托盘都写这个键；共享建造器被
    直调时漏传 pet 就会只写系统登录项、不写配置——``pet/app.py`` 的自检
    （``autostart_wanted`` 为真但系统项被安全软件清掉 → 提醒用户重新启用）
    因此永远看不到用户勾过。

    真 QMenu + 真 Config + 真 PetWindow 建菜单，只把系统登录项边界（autostart
    模块）打桩；断言配置落盘，而不只是内存里的 Config 对象。
    """
    import json

    from PySide6.QtWidgets import QApplication, QMenu

    import pet.context_menus.shared as shared_mod
    import tests.test_context_menu_lifecycle as lc
    from pet.config import Config
    from pet.context_menu import populate_context_menu

    app = QApplication.instance() or QApplication([])
    applied: list[bool] = []
    monkeypatch.setattr(shared_mod.autostart_mod, "is_enabled", lambda: False)
    monkeypatch.setattr(shared_mod.autostart_mod, "set_enabled",
                        lambda enabled: applied.append(bool(enabled)) or True)
    config = Config(base=tmp_path)
    config.save()
    assert config.get("autostart_wanted") is False
    win = lc.PetWindow(lc.FakeLibrary(), config)
    menu = QMenu()
    try:
        populate_context_menu(menu, win)
        action = next(a for action in menu.actions()
                      if action.menu() is not None
                      for a in action.menu().actions() if a.text() == "开机自启")
        action.setChecked(True)
        assert applied == [True], "系统登录项照常写入"
        assert config.get("autostart_wanted") is True
        persisted = json.loads((config.dir / "config.json").read_text(encoding="utf-8"))
        assert persisted["autostart_wanted"] is True, "必须落盘（自检读的是盘上的值）"
    finally:
        menu.close()
        win.close()
        app.processEvents()


def test_dsh_token_goes_to_keyring_and_is_redacted(tmp_path, monkeypatch):
    """DSH 连接口令存系统钥匙串、写盘不落明文，读回优先钥匙串值（whale.8）。"""
    import pet.chat.models as models_mod
    from pet.chat.models import DSH_TOKEN_REF
    from pet.config import Config

    class FakeStore:
        shared: dict = {}

        def get(self, ref):
            return self.shared.get(ref, "")

        def set(self, ref, value):
            self.shared[ref] = value
            return True

        def delete(self, ref):
            self.shared.pop(ref, None)
            return True

    FakeStore.shared = {}
    monkeypatch.setattr(models_mod, "SecretStore", FakeStore)
    cfg = Config(tmp_path)
    settings = cfg.chat_settings()
    settings.dsh.token = "tok-123"
    cfg.set_chat_settings(settings)
    assert FakeStore.shared[DSH_TOKEN_REF] == "tok-123"
    assert cfg.save()
    raw = cfg.path.read_text(encoding="utf-8")
    assert "tok-123" not in raw, "连接口令不得明文落盘"
    assert Config(tmp_path).chat_settings().dsh.token == "tok-123"
    # 用户清空口令：钥匙串条目与读回值都要真的变空（不能只清内存）
    settings.dsh.token = ""
    cfg.set_chat_settings(settings)
    assert DSH_TOKEN_REF not in FakeStore.shared
    assert cfg.chat_settings().dsh.token == ""


def _answer_save_failure(monkeypatch, seen: list, *, discard: bool = False) -> None:
    """替掉保存失败框的 ``exec``，但框本体走**产品真实构造**（文案/按钮都是真的）。

    只有"用户点了哪个按钮"这一处可注入：``settings_close_flow.confirm_discard_unsaved``
    （conftest 里默认桩成"继续编辑"，这里换成取真框并读回文案的替身）。

    ``seen`` 里也收了一份标题，但**断言不许只看标题**：macOS 的 QMessageBox 走系统原生
    对话框，``windowTitle()`` 在那边恒为空（仓库既有结论与同族修法见
    ``tests/test_harness_lifecycle.py::test_confirm_dialog_text_names_pid_and_port``）。
    承载"用户看得见什么"的是 ``text`` / ``info``——标题只在 Windows/Linux 上读得到。
    """
    from pet import settings_close_flow

    def answer(parent, failure):
        box, _keep, discard_button = settings_close_flow.build_save_failure_box(parent, failure)
        try:
            seen.append({"failure": failure, "title": box.windowTitle(),
                         "text": box.text(), "info": box.informativeText(),
                         "discard": discard_button})
        finally:
            box.deleteLater()
        return discard

    monkeypatch.setattr(settings_close_flow, "confirm_discard_unsaved", answer)


def test_modern_settings_close_discards_without_writing(tmp_path, monkeypatch):
    """D90：直接关闭（X）新版设置**不落盘**，草稿丢弃。

    历史背景：旧实现"关窗自动保存"是产品口径；用户 2026-12-03 裁定改为
    「只有点『保存并退出』才保存」——关窗/ Esc 一律丢弃（见 settings_close_flow 模块头）。
    这条用例从旧口径翻转而来，同时钉住全局键与每宠键两条写盘路径都没被偷偷写回。
    """
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = _slot0_config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    dialog.bubble_style_select.setCurrentData("breath_bubble")
    dialog.light_background_picker.edit.setText("#123456")
    dialog.close()  # 不点「保存并退出」
    app.processEvents()
    assert config.get("self_talk_bubble_style") != "breath_bubble"
    assert config.get("context_menu_appearance", {}).get("light_background") != "#123456"
    # 重载磁盘验证（气泡方案是每宠键 → 走 slot0 档案；菜单外观是全局键 → 主配置）
    reloaded = _slot0_config(tmp_path)
    assert reloaded.get("self_talk_bubble_style") != "breath_bubble"

    # 对照：同一次编辑点「保存并退出」必须写进去（证明上面的"没写"不是因为编辑没生效）
    dialog2 = settings_mod.ModernSettingsDialog(reloaded, include_ai=True)
    dialog2.bubble_style_select.setCurrentData("breath_bubble")
    dialog2.light_background_picker.edit.setText("#123456")
    dialog2.save_exit_button.click()
    app.processEvents()
    reloaded2 = _slot0_config(tmp_path)
    assert reloaded2.get("self_talk_bubble_style") == "breath_bubble"
    assert reloaded2.get("context_menu_appearance", {}).get("light_background") == "#123456"


def test_modern_settings_save_failure_keeps_the_dialog_open(tmp_path, monkeypatch):
    """保存失败（点「保存并退出」）时默认（继续编辑）不关窗，草稿留在控件里。

    回归背景：磁盘写不进时静默关窗会**丢草稿**：窗口关了、改动从没落盘，用户以为保存
    成功了。2026-10-10 实机 §4 之后失败提示是 ``pet/settings_close_flow`` 的
    「继续编辑（默认）/ 放弃未保存的改动并关闭」框——这条用例钉：失败不关窗、草稿还在、
    用户看得见，默认答案必须是"继续编辑"（误触不丢草稿）。

    D90：X / Esc 已改为纯丢弃、不写盘也不弹框，所以本用例改由「保存并退出」触发写盘失败。
    """
    import shiboken6
    from PySide6.QtCore import Qt
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    seen: list = []
    _answer_save_failure(monkeypatch, seen)
    config = Config(tmp_path)
    config.path.mkdir(parents=True, exist_ok=True)   # 目标为目录 → os.replace 必失败
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=False)
    dialog.bubble_style_select.setCurrentData("breath_bubble")
    finished: list = []
    dialog.finished.connect(lambda code: finished.append(int(code)))
    dialog.show()
    app.processEvents()
    try:
        dialog.save_exit_button.click()              # D90：唯一写盘出口（这里必失败）
        app.processEvents()

        # 设置窗带 WA_DeleteOnClose：真被关掉时 C++ 对象当场销毁，isValid 立即可判
        assert finished == [], "保存失败且选继续编辑时不得关窗（草稿会丢）"
        assert shiboken6.isValid(dialog) and dialog.isVisible(), "窗口必须还在"
        assert dialog.bubble_style_select.currentData() == "breath_bubble", "草稿必须还在"
        assert seen and "配置未能写入磁盘" in seen[-1]["text"], (
            "必须给出可见的失败提示（macOS 取不到窗口标题，见本文件 _answer_save_failure 的注释）")
        assert seen[-1]["discard"].text() == "放弃未保存的改动并关闭", "出口必须可达且写明"
    finally:
        config.path.rmdir()                          # 恢复可写，收尾关窗
        if shiboken6.isValid(dialog):
            dialog.close()
        app.processEvents()


def test_modern_settings_escape_closes_without_saving(tmp_path, monkeypatch):
    """D90：Esc 直接关窗（Rejected）且**不落盘**。"""
    from PySide6.QtCore import Qt
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QApplication, QDialog

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=False)
    dialog.bubble_style_select.setCurrentData("breath_bubble")
    finished: list = []
    dialog.finished.connect(lambda code: finished.append(int(code)))
    dialog.show()
    app.processEvents()

    QTest.keyClick(dialog, Qt.Key.Key_Escape)
    app.processEvents()

    assert finished == [int(QDialog.DialogCode.Rejected)], "Esc 必须关窗"
    # #271：气泡样式是每宠键——真值在 config-slot-0.json，从档案读回。
    from pet import pet_profiles

    assert pet_profiles.read_slot_profile(config.dir, 0).value(
        "self_talk_bubble_style") != "breath_bubble", "Esc 关窗不写盘（D90）"


def test_settings_stylesheet_has_dark_overrides(monkeypatch):
    """深色系统下新版设置必须追加深色覆盖段（白底白字不可读问题）。"""
    from pet.modern_settings_dialog import _settings_stylesheet

    monkeypatch.setattr("pet.settings_theme_qss._system_dark", lambda: True)
    qss = _settings_stylesheet()
    assert "background: #202024" in qss
    assert "color: #e4e4e9" in qss
    monkeypatch.setattr("pet.settings_theme_qss._system_dark", lambda: False)
    qss_light = _settings_stylesheet()
    assert "background: #202024" not in qss_light
    # 浅色也必须显式给按钮补文字色（防深色 palette 白字）
    assert "QPushButton { color: #202020; }" in qss_light


def test_settings_window_uses_the_explicit_dark_appearance_on_a_light_system(
    tmp_path, monkeypatch,
):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod, "_system_dark", lambda: False)
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    config = Config(tmp_path)
    config.set("context_menu_appearance", {"theme": "dark"})
    # #271：空身份会话按 slot0 分流，全局键读路由视图另建的主配置（初值只取盘）
    # ——预置必须落盘。
    assert config.save() is True

    dialog = settings_mod.ModernSettingsDialog(config, include_ai=False)
    assert "QDialog { background: #202024" in dialog.styleSheet()

    dialog.close()
    app.processEvents()


def test_settings_window_rethemes_immediately_with_the_appearance_selector(
    tmp_path, monkeypatch,
):
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr("pet.settings_theme_qss._system_dark", lambda: False)
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=False)
    assert "QDialog { background: #202024" not in dialog.styleSheet()

    dialog.menu_theme_select.setCurrentData("dark")
    app.processEvents()
    assert "QDialog { background: #202024" in dialog.styleSheet()

    dialog.menu_theme_select.setCurrentData("light")
    app.processEvents()
    assert "QDialog { background: #202024" not in dialog.styleSheet()

    dialog.close()
    app.processEvents()


def test_modern_settings_finished_refreshes_only_on_accepted(tmp_path, monkeypatch):
    """D90：只有 Accepted（保存并退出）才把配置应用到桌宠；Rejected（X / Esc）零刷新。

    历史背景：旧实现里 X 关闭会自动保存，所以必须 Rejected 也刷新（否则"存了但桌宠不变"）。
    现在关窗不写盘，刷新只跟着写盘走。
    """
    from PySide6.QtWidgets import QApplication

    import pet.app as app_mod
    from pet.app import AppShell, PetInstance
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    owner = PetInstance.__new__(PetInstance)
    owner.shell = AppShell.__new__(AppShell)
    owner.modern_settings_dialog = object()
    refreshed = []

    class FakeWin:
        def refresh_pet_settings(self):
            refreshed.append(1)

        def set_bubble_suppressed(self, _suppressed):
            pass

    owner.win = FakeWin()
    owner.config = Config(tmp_path)
    # 真实壳恒有 config（应用链末尾无条件走一次台词预缓存，入口自己按开关收敛）
    owner.shell.config = owner.config
    owner.shell._apply_balance_timer = lambda: None
    owner.shell._sync_dynamic_island = lambda: None
    # Phase 1 门控后 todo 服务走 _sync_todo_service（懒启停）；测试只测桌宠刷新
    owner.shell._sync_todo_service = lambda: None
    owner.shell._sync_chime_service = lambda: None  # 语音报时同样懒启停，本用例只测桌宠刷新
    owner.shell._sync_festival_service = lambda: None  # 节日提醒同样懒启停（其内部会连带同步报时通道）
    owner.shell._sync_divination_service = lambda: None  # 每日一签同属懒启停族（无定时器，仍按开关建/释放）
    owner._refresh_chat_windows = lambda: None
    owner._sync_animation_prewarm = lambda: None
    monkeypatch.setattr(app_mod, "_mac_set_dock_icon_visible", lambda *a, **k: None)
    from PySide6.QtWidgets import QDialog

    PetInstance._modern_settings_finished(owner, QDialog.DialogCode.Rejected)  # X / Esc
    assert refreshed == [], "D90：关窗不写盘，也就不刷新桌宠"
    PetInstance._modern_settings_finished(owner, QDialog.DialogCode.Accepted)  # 保存并退出
    assert refreshed == [1], "Accepted 必须刷新桌宠"


def test_ai_page_d83_has_no_vision_config_rows(tmp_path, monkeypatch):
    """D83：设置窗不再出现视觉模型/端点/Key 行，配置唯一来源在 DSH 插件。"""
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    dialog = settings_mod.ModernSettingsDialog(Config(tmp_path), include_ai=True)
    for key in ("vision_same", "vision_model", "vision_url", "vision_key"):
        assert dialog.findChild(settings_mod.SettingRow, f"settingRow_{key}") is None, key
    assert not hasattr(dialog.ai_page, "vision_same")
    dialog.close()
    app.processEvents()


def test_modern_settings_save_warns_on_failure(tmp_path, monkeypatch):
    """保存失败（此处置目标为目录迫使 os.replace 失败）时提示用户 + 配置路径。

    提示形态自 2026-10-10 起是 ``pet/settings_close_flow`` 的失败框（自带「放弃未保存的
    改动并关闭」出口）；这一条钉的是"失败必须看得见，且看得到路径"。
    """
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    seen: list = []
    _answer_save_failure(monkeypatch, seen)
    config = Config(tmp_path)
    config.path.mkdir(parents=True, exist_ok=True)  # 目标为目录，os.replace 必失败
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=False)
    dialog._save()
    assert seen, "保存失败必须给用户可见提示"
    assert "配置未能写入磁盘" in seen[-1]["text"]
    assert str(config.path) in seen[-1]["info"]
    dialog.close()
    app.processEvents()


def test_modern_settings_autostart_applies_only_via_save(tmp_path, monkeypatch):
    """D90：开机自启开关只在「保存并退出」时应用到系统；X 关窗零副作用。"""
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    applied = []
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    monkeypatch.setattr(
        settings_mod.autostart_mod,
        "set_enabled",
        lambda enabled: applied.append(enabled) or True,
    )
    config = Config(tmp_path)

    closed = settings_mod.ModernSettingsDialog(config, include_ai=True)
    closed.autostart_check.setChecked(True)
    closed.close()  # X 关闭，不点「保存并退出」
    app.processEvents()
    assert applied == [], "关窗不写盘，也不许碰系统登录项（D90）"
    config.reload()
    assert config.get("autostart_wanted") is False

    saved = settings_mod.ModernSettingsDialog(config, include_ai=True)
    saved.autostart_check.setChecked(True)
    saved.save_exit_button.click()
    app.processEvents()
    assert applied == [True], "「保存并退出」必须应用开机自启"
    config.reload()  # #271：写盘走路由视图另建的主配置，传入对象需重读才可见
    assert config.get("autostart_wanted") is True


def test_modern_autostart_write_failure_warns(tmp_path, monkeypatch):
    """开机自启写入失败时必须弹窗提示（此前无任何反馈，用户不知自启没生效）。"""
    from PySide6.QtWidgets import QApplication

    import pet.modern_settings_dialog as settings_mod
    from pet.config import Config

    app = QApplication.instance() or QApplication([])
    monkeypatch.setattr(settings_mod.autostart_mod, "is_enabled", lambda: False)
    monkeypatch.setattr(settings_mod.autostart_mod, "set_enabled", lambda enabled: False)
    warnings = []
    monkeypatch.setattr(
        settings_mod.QMessageBox, "warning", lambda *a, **k: warnings.append(a)
    )
    config = Config(tmp_path)
    dialog = settings_mod.ModernSettingsDialog(config, include_ai=True)
    # 与初始状态不同（初始 = is_enabled() = False）→ 触发写入
    dialog.autostart_check.setChecked(True)
    dialog._apply_autostart()
    assert len(warnings) == 1
    assert "开机自启设置失败" in str(warnings[0][1])
    assert "失败" in str(warnings[0][2])
    dialog.close()
    app.processEvents()
# --- macOS Dock recovery menu regression (2026-09-03) ---


def test_macos_dock_menu_keeps_settings_reachable_when_pet_is_mouse_through(monkeypatch):
    from unittest import mock

    from PySide6.QtWidgets import QApplication

    import pet.app as app_mod

    app = QApplication.instance() or QApplication([])
    controller = app_mod.AppShell.__new__(app_mod.AppShell)
    controller.app = app
    controller.enable_chat = True
    controller.instance = app_mod.PetInstance.__new__(app_mod.PetInstance)
    controller.instance.win = mock.Mock()
    controller.instance.open_modern_settings = mock.Mock()
    controller.instance.open_chat = mock.Mock()
    monkeypatch.setattr(app_mod.sys, "platform", "darwin")

    menu = controller._install_macos_dock_menu()

    assert menu is controller.dock_menu
    assert menu.property("dockMenuInstalled") is callable(getattr(menu, "setAsDockMenu", None))
    labels = [action.text() for action in menu.actions() if not action.isSeparator()]
    assert labels[:3] == ["显示桌宠", "桌宠设置", "AI 对话"]
    next(action for action in menu.actions() if action.text() == "桌宠设置").trigger()
    controller.instance.open_modern_settings.assert_called_once_with()
    menu.close()
    app.processEvents()


# --- 评审回归：碰撞分离累计写回 / 隐藏宠退出碰撞世界（2026-10-03）---


def _make_pet_sprite(pos, scale=0.5):
    """真 PetSprite（offscreen）：假 clip 无 ffmpeg 依赖，几何 = 640x360 画布 × scale。"""
    from PySide6.QtCore import QPointF

    from pet.pet_sprite import PetSprite
    from tests.test_sprite_collision_id import FakeLibrary

    return PetSprite(FakeLibrary(), pos=QPointF(*pos), scale=scale)


def _world_members(world, sprites):
    return [world._member_from_sprite(s) for s in sprites]


def test_real_pets_separate_by_solver_cumulative_in_one_tick():
    """真 PetSprite 静止重叠：一轮 tick 的终位 = 求解器累计分离量（D9 回归）。

    旧口径按 ImpulseResult 的**末轮** dx 逐 pair 写回：本场景 40px 重叠四轮迭代
    累计每只 18.51px，实际只写回 1.86px——90% 的分离量留到下一 tick，与连续
    重叠记账 / 去抖互相打架。
    """
    from PySide6.QtWidgets import QApplication

    from pet import collision
    from pet.sprite_collision import SpriteCollisionWorld

    app = QApplication.instance() or QApplication([])
    a = _make_pet_sprite((600, 300))
    b = _make_pet_sprite((880, 300))          # 320 宽 → 重叠 40px
    id_a, id_b = a.collision_id, b.collision_id
    world = SpriteCollisionWorld()
    members = _world_members(world, (a, b))
    impulses, combined, _history = collision.solve_multi_body_collision(
        members, tick=1)

    assert abs(combined[id_a][2]) > 5 * abs(impulses[0].dx_a), \
        "前提：累计分离量远大于末轮增量（旧写回口径）"

    world.tick([a, b], 0.016)

    assert a.pos.x() == pytest.approx(600.0 + combined[id_a][2], abs=1e-6)
    assert b.pos.x() == pytest.approx(880.0 + combined[id_b][2], abs=1e-6)
    # 一轮之后只剩求解器自己的迭代残差，而不是 90% 的重叠留待下一 tick
    residual = collision.check_collision_members(
        *_world_members(world, (a, b)))[3]
    assert residual <= 0.1 * 40.0
    app.processEvents()


def test_real_hidden_pet_is_not_an_invisible_obstacle():
    """逐只隐藏的真 PetSprite 退出碰撞世界：不推可见宠、不触发碰撞反馈（D10）。"""
    from PySide6.QtCore import QPointF
    from PySide6.QtWidgets import QApplication

    from pet.sprite_collision import (
        INTERACTION_NORMAL,
        INTERACTION_THROWN,
        SpriteCollisionWorld,
    )

    app = QApplication.instance() or QApplication([])
    world = SpriteCollisionWorld()
    victim = _make_pet_sprite((600, 300))
    ghost = _make_pet_sprite((880, 300))
    ghost.set_velocity(QPointF(-800, 0))      # 高速撞向可见宠
    ghost.set_visible(False)

    assert world.tick([victim, ghost], 0.016) == []
    assert victim.pos.x() == 600.0 and victim.pos.y() == 300.0
    assert victim.velocity.x() == 0.0
    assert victim.interaction_state == INTERACTION_NORMAL

    ghost.set_visible(True)                   # 恢复可见：碰撞干净回归
    results = world.tick([victim, ghost], 0.016)
    assert [r.pair for r in results] == [
        "|".join(sorted((victim.collision_id, ghost.collision_id)))]
    assert victim.velocity.x() < 0.0          # 被撞飞
    assert victim.interaction_state == INTERACTION_THROWN
    app.processEvents()
