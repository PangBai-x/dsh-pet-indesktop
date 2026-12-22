# -*- coding: utf-8 -*-
"""设置 → 功能 → 截图翻译：官方翻译 API 的配置面（D87，D92 有序链，D93 多账号实例）。

**D93 形态**：供应商是**可以重复添加的实例列表**——「添加供应商」下拉里始终
列着百度通用文本翻译 / 阿里云机器翻译通用版，加过一家它也不消失（用户可能
有多个百度账号）。加进来的每一家是一张卡，标题按位置编号（「供应商 1 · 百度」
「供应商 2 · 阿里云」…），卡片上的上移/下移改顺序，列表顺序就是优先级：
排在前面的先尝试，失败才换下一家；一家都没添加时截图翻译退回聊天模型。

每个实例有**稳定 id**（第一家 ``baidu``，之后 ``baidu-2`` / ``baidu-3``…），
密钥按 id 存钥匙串（``translate.<id>.secret``），所以调整顺序不会让凭据错位、
同一家的两个账号也各存各的。

只做三件事：增删/排序供应商实例、填每家的非敏感编号与钥匙串密钥、把列表写回
配置。页面由 ``build_translation_page`` 构造，保存委托
``save_translation_settings`` 在设置窗 ``_write_config`` 末尾调用
（与 ``file_interpret.settings`` 同口径）。

密钥纪律：**绝不进 config.json**。百度密钥 / 阿里云 AccessKeySecret 走
``translation_secrets``（系统钥匙串优先）。密钥框**预填已存值**（默认打码，
框尾的眼镜按钮可临时明文），所以保存语义就是所见即所得：填入新值 = 替换、
清空 = 删除、没动过 = 一个字节都不碰（钥匙串读不出来时不会误清）。keyring
不可用时如实显示「仅本次运行」——设置页默认独立进程，主宠进程读不到那份内存，
不能假装已保存。

出厂默认**空列表**（4.4.61）：新安装一张供应商卡都没有，由用户按需点「添加」。
"""

from __future__ import annotations

from PySide6.QtCore import QPointF, QRectF, Qt
from PySide6.QtGui import QAction, QColor, QIcon, QPainter, QPen, QPixmap
from PySide6.QtWidgets import (
    QHBoxLayout,
    QLabel,
    QLineEdit,
    QPushButton,
    QVBoxLayout,
    QWidget,
)

from ..settings_widgets import ModernSelect, SettingRow, SettingsSection
from . import translation_secrets

#: 下拉与卡片标题用的正式名（含「哪一版接口」，避免选错成图片翻译/文档翻译）。
_PROVIDER_LABELS = {
    "baidu": "百度通用文本翻译",
    "baidu_llm": "百度大模型文本翻译",
    "aliyun": "阿里云机器翻译通用版",
}
#: 添加清单与展示顺序（与 config.TRANSLATION_PROVIDER_TYPES 同源语义）。
_PROVIDER_ORDER = ("baidu", "baidu_llm", "aliyun")
#: 类型 → 条目里的编号字段（行键也是 ``translation_<id>_<字段>``）。
_CRED_FIELD = {"baidu": "appid", "baidu_llm": "appid", "aliyun": "access_key_id"}
#: 两行的标题：直接写字段名（机主口径：不用中文长名、不加解释）。
_CRED_LABEL = {"baidu": "appid", "baidu_llm": "appid", "aliyun": "access_key_id"}
_SECRET_LABEL = "key"
_CRED_PLACEHOLDER = {"baidu": "appid", "baidu_llm": "appid", "aliyun": "access_key_id"}
_SECRET_PLACEHOLDER = "key"

_ADD_HINT = "可以重复添加同一家的多个账号（例如两个百度账号）；列表顺序就是优先级，排在前面的先尝试。"
_EMPTY_HINT = "还没有添加翻译服务：此时截图翻译会提示先添加服务。用上面的「添加」把服务加进来。"


def _eye_icon(*, crossed: bool = False) -> QIcon:
    """画一枚眼镜图标（不依赖字体：emoji 字形在部分环境会掉成方框）。"""
    pixmap = QPixmap(18, 18)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing)
    pen = QPen(QColor("#8a94a6"))
    pen.setWidthF(1.3)
    painter.setPen(pen)
    painter.setBrush(Qt.BrushStyle.NoBrush)
    painter.drawEllipse(QRectF(1.5, 5.0, 15.0, 8.0))
    painter.setBrush(QColor("#8a94a6"))
    painter.drawEllipse(QRectF(7.0, 7.0, 4.0, 4.0))
    if crossed:
        painter.drawLine(QPointF(2.5, 15.0), QPointF(15.5, 3.0))
    painter.end()
    return QIcon(pixmap)


def _secret_field(dialog) -> tuple[QLineEdit, QAction]:
    """密钥输入框 + 框内尾部的眼镜按钮（行内动作，不额外占宽度）。

    做成 ``QLineEdit`` 的 trailing action 而不是旁边再放一个按钮：这样 appid 与 key
    两行的控件都是**同一种、同宽度的**输入框，右对齐后两行的框自然上下对齐。
    """
    edit = QLineEdit(dialog)
    edit.setEchoMode(QLineEdit.EchoMode.Password)
    edit.setPlaceholderText(_SECRET_PLACEHOLDER)
    edit.setMinimumWidth(240)
    eye = edit.addAction(_eye_icon(), QLineEdit.ActionPosition.TrailingPosition)
    eye.setObjectName("translationSecretReveal")
    eye.setCheckable(True)
    # QAction 没有 setAccessibleName：读屏拿的是 tooltip，所以文案要写全
    eye.setToolTip("显示密钥")
    eye.triggered.connect(
        lambda shown, field=edit, action=eye: _toggle_reveal(field, action, shown))
    return edit, eye


def _toggle_reveal(edit: QLineEdit, action: QAction, shown: bool) -> None:
    edit.setEchoMode(QLineEdit.EchoMode.Normal if shown else QLineEdit.EchoMode.Password)
    action.setIcon(_eye_icon(crossed=shown))
    action.setToolTip("隐藏密钥" if shown else "显示密钥")


def _status_text(ref: str) -> str:
    """密钥行的状态：**只在需要提醒时**占一行（正常情况留白，不打扰）。"""
    if translation_secrets.persisted(ref):
        return ""
    if translation_secrets.get(ref):
        return "仅在本次运行有效（系统钥匙串不可用）。"
    return ""


def _refresh_status(dialog) -> None:
    for entry_id, card in getattr(dialog, "translation_provider_cards", {}).items():
        card["secret_row"].hint_label.setText(
            _status_text(translation_secrets.ref_for(entry_id)))


def _fresh_id(dialog, kind: str) -> str:
    """新实例的稳定 id：``baidu`` → ``baidu-2`` → ``baidu-3``…（与 Config 同规则）。

    已被移除但还没保存的 id 也算占用：否则「移除阿里云 → 再加一个阿里云」会复用
    同一个 id，保存时「先写新密钥、后清旧条目」把刚填的密钥清掉。
    """
    taken = {str(entry.get("id", "")) for entry in dialog.translation_provider_entries}
    taken.update(getattr(dialog, "translation_removed_ids", ()))
    if kind not in taken:
        return kind
    index = 2
    while f"{kind}-{index}" in taken:
        index += 1
    return f"{kind}-{index}"


def _order_buttons(dialog, entry_id: str) -> tuple[QWidget, dict[str, QPushButton]]:
    """供应商的「上移 / 下移 / 移除」按钮组（顺序即优先级）。"""
    box = QWidget(dialog)
    layout = QHBoxLayout(box)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(6)
    buttons: dict[str, QPushButton] = {}
    for action, text in (("up", "上移"), ("down", "下移"), ("remove", "移除")):
        button = QPushButton(text, box)
        button.setObjectName(f"translationProvider{action.capitalize()}_{entry_id}")
        button.setAutoDefault(False)
        button.setDefault(False)
        layout.addWidget(button)
        buttons[action] = button
    layout.addStretch(1)
    buttons["up"].clicked.connect(
        lambda _checked=False, eid=entry_id: _move_provider(dialog, eid, -1))
    buttons["down"].clicked.connect(
        lambda _checked=False, eid=entry_id: _move_provider(dialog, eid, +1))
    buttons["remove"].clicked.connect(
        lambda _checked=False, eid=entry_id: _remove_provider(dialog, eid))
    return box, buttons


def _entry_index(dialog, entry_id: str) -> int:
    for index, entry in enumerate(dialog.translation_provider_entries):
        if entry.get("id") == entry_id:
            return index
    return -1


def _move_provider(dialog, entry_id: str, step: int) -> None:
    entries: list[dict] = dialog.translation_provider_entries
    index = _entry_index(dialog, entry_id)
    if index < 0:
        return
    target = index + step
    if not 0 <= target < len(entries):
        return
    entries[index], entries[target] = entries[target], entries[index]
    _sync_provider_ui(dialog)


def _remove_provider(dialog, entry_id: str) -> None:
    entries: list[dict] = dialog.translation_provider_entries
    index = _entry_index(dialog, entry_id)
    if index < 0:
        return
    entries.pop(index)
    dialog.translation_removed_ids.append(entry_id)
    _sync_provider_ui(dialog)


def _add_provider(dialog) -> None:
    select = dialog.translation_add_provider_select
    kind = str(select.currentData() or "").strip().lower()
    if kind not in _PROVIDER_ORDER:
        return
    entry_id = _fresh_id(dialog, kind)
    dialog.translation_provider_entries.append({
        "id": entry_id,
        "type": kind,
        _CRED_FIELD[kind]: "",
    })
    _sync_provider_ui(dialog)


def _build_card(dialog, entry: dict) -> dict:
    """按条目造一张卡：顺序行 + 编号行 + 密钥行（标题 = 供应商 N · 服务全称）。"""
    entry_id = entry["id"]
    kind = entry["type"]
    field = _CRED_FIELD[kind]
    ref = translation_secrets.ref_for(entry_id)

    cred_edit = QLineEdit(dialog)
    cred_edit.setMinimumWidth(240)
    cred_edit.setPlaceholderText(_CRED_PLACEHOLDER[kind])
    cred_edit.setText(str(entry.get(field, "") or ""))

    # 预填已存密钥（默认打码、眼镜按钮切明文）：所见即所得。没动过 = 一个字节
    # 都不碰；清空 = 删除；填新值 = 替换。读不到（钥匙串不可用）就是空框，
    # 保存时按「未改动」处理，不会误清。
    secret_edit, secret_action = _secret_field(dialog)
    initial_secret = translation_secrets.get(ref)
    secret_edit.setText(initial_secret)

    buttons_box, buttons = _order_buttons(dialog, entry_id)
    order_row = SettingRow(
        f"translation_{entry_id}_order",
        "顺序",
        "列表顺序就是优先级。",
        buttons_box,
    )
    # 两行都是「左标题 + 右输入框」的同一种行：控件同宽、右对齐，上下自然对齐。
    cred_row = SettingRow(
        f"translation_{entry_id}_{field}",
        _CRED_LABEL[kind],
        "",
        cred_edit,
    )
    secret_row = SettingRow(
        f"translation_{entry_id}_secret",
        _SECRET_LABEL,
        _status_text(ref),
        secret_edit,
    )
    title = f"供应商 {_entry_index(dialog, entry_id) + 1} · {_PROVIDER_LABELS[kind]}"
    section = SettingsSection(
        title,
        [order_row, cred_row, secret_row],
        dialog.translation_provider_list,
    )
    # 运行时新加的卡不在 ``apply_descriptions`` 那次遍历里，描述在这里补上
    # （文案仍只有 ``settings_page_guide`` 一份来源）。
    from ..settings_page_guide import guide_text  # noqa: PLC0415 —— 避免启动期循环导入

    section.set_description(guide_text(title))
    return {
        "section": section,
        "order_row": order_row,
        "secret_row": secret_row,
        "up": buttons["up"],
        "down": buttons["down"],
        "remove": buttons["remove"],
        "cred_edit": cred_edit,
        "secret_edit": secret_edit,
        "secret_action": secret_action,
        "initial_secret": initial_secret,
    }


def _sync_provider_ui(dialog) -> None:
    """按当前顺序重排供应商卡片、刷新标题/优先序号/按钮可用态与空态提示。"""
    entries: list[dict] = dialog.translation_provider_entries
    cards: dict[str, dict] = dialog.translation_provider_cards
    container = dialog.translation_provider_list
    layout = container.layout()

    alive = {entry["id"] for entry in entries}
    for entry_id in [eid for eid in cards if eid not in alive]:
        card = cards.pop(entry_id)
        layout.removeWidget(card["section"])
        card["section"].setParent(None)
        card["section"].deleteLater()

    for index, entry in enumerate(entries):
        entry_id = entry["id"]
        card = cards.get(entry_id)
        if card is None:
            card = _build_card(dialog, entry)
            cards[entry_id] = card
        section = card["section"]
        layout.removeWidget(section)
        layout.insertWidget(index, section)
        section.setVisible(True)
        section.set_title(f"供应商 {index + 1} · {_PROVIDER_LABELS[entry['type']]}")
        hint = card["order_row"].hint_label
        if index == len(entries) - 1:
            hint.setText(f"当前第 {index + 1} 优先（最后一家）；前面都失败才用它。")
        else:
            hint.setText(f"当前第 {index + 1} 优先；失败才换下一家。")
        card["up"].setEnabled(index > 0)
        card["down"].setEnabled(index < len(entries) - 1)
        card["secret_row"].hint_label.setText(
            _status_text(translation_secrets.ref_for(entry_id)))

    select = dialog.translation_add_provider_select
    select.blockSignals(True)
    select.clear()
    for kind in _PROVIDER_ORDER:
        select.addItem(_PROVIDER_LABELS[kind], kind)
    select.blockSignals(False)
    dialog.translation_add_provider_btn.setEnabled(True)
    dialog.translation_add_hint.setText(_ADD_HINT)
    dialog.translation_empty_hint.setVisible(not entries)


def _load_entries(dialog) -> list[dict]:
    """从配置读供应商条目（含 D92/D15 旧形状的就地迁移）。"""
    data = dialog.config.get("translation") or {}
    if not isinstance(data, dict):
        data = {}
    raw = data.get("providers")
    if not isinstance(raw, list):
        legacy_keys = ("provider", "fallback", "baidu_appid", "aliyun_access_key_id")
        if not any(key in data for key in legacy_keys):
            raw = []
        else:
            primary = "aliyun" if str(data.get("provider", "baidu")).strip().lower() == "aliyun" else "baidu"
            other = "baidu" if primary == "aliyun" else "aliyun"
            raw = [primary, other] if bool(data.get("fallback", True)) else [primary]
    entries: list[dict] = []
    taken: set[str] = set()
    for item in raw:
        if isinstance(item, dict):
            kind = str(item.get("type") or "").strip().lower()
            if kind not in _PROVIDER_ORDER:
                continue
            field = _CRED_FIELD[kind]
            entry = {
                "id": str(item.get("id") or "").strip().lower() or kind,
                "type": kind,
                field: str(item.get(field, "") or "").strip(),
            }
        else:
            kind = str(item or "").strip().lower()
            if kind not in _PROVIDER_ORDER:
                continue
            field = _CRED_FIELD[kind]
            legacy_key = {"baidu": "baidu_appid", "aliyun": "aliyun_access_key_id"}.get(kind, "")
            entry = {
                "id": kind,
                "type": kind,
                field: str(data.get(legacy_key, "") or "").strip(),
            }
        base = entry["id"]
        index = 2
        while entry["id"] in taken:
            entry["id"] = f"{base}-{index}"
            index += 1
        taken.add(entry["id"])
        entries.append(entry)
    # 旧版出厂默认 = 百度通用 + 阿里云各一条空账号：读入即丢（新装/未配置过应为空）。
    if (
        len(entries) == 2
        and [(e["id"], e["type"], e.get(_CRED_FIELD[e["type"]], "")) for e in entries]
        == [("baidu", "baidu", ""), ("aliyun", "aliyun", "")]
    ):
        return []
    return entries


def create_translation_controls(dialog) -> None:
    """幂等创建控件（设置页构造期调用；页面重建时复用）。"""
    if getattr(dialog, "translation_provider_entries", None) is not None:
        _refresh_status(dialog)
        _sync_provider_ui(dialog)
        return
    dialog.translation_provider_entries = _load_entries(dialog)
    dialog.translation_provider_cards: dict[str, dict] = {}
    dialog.translation_removed_ids: list[str] = []

    # ---- 添加供应商（下拉 + 按钮）：清单**始终**是全部服务，加过也不消失 ----
    dialog.translation_add_provider_select = ModernSelect(dialog, width=230)
    dialog.translation_add_provider_btn = QPushButton("添加", dialog)
    dialog.translation_add_provider_btn.setObjectName("translationProviderAdd")
    dialog.translation_add_provider_btn.setAutoDefault(False)
    dialog.translation_add_provider_btn.setDefault(False)
    dialog.translation_add_provider_btn.clicked.connect(
        lambda _checked=False: _add_provider(dialog))
    add_box = QWidget(dialog)
    add_layout = QHBoxLayout(add_box)
    add_layout.setContentsMargins(0, 0, 0, 0)
    add_layout.setSpacing(8)
    add_layout.addWidget(dialog.translation_add_provider_select)
    add_layout.addWidget(dialog.translation_add_provider_btn)
    add_layout.addStretch(1)
    dialog.translation_add_hint = QLabel(dialog)
    dialog.translation_add_hint.setObjectName("settingHint")
    dialog.translation_add_hint.setWordWrap(True)
    dialog.translation_add_widget = add_box

    # ---- 供应商卡片列表：卡按条目动态造，随列表顺序重排 ----
    dialog.translation_provider_list = QWidget(dialog)
    list_layout = QVBoxLayout(dialog.translation_provider_list)
    list_layout.setContentsMargins(0, 0, 0, 0)
    list_layout.setSpacing(18)

    dialog.translation_empty_hint = QLabel(_EMPTY_HINT, dialog)
    dialog.translation_empty_hint.setObjectName("settingHint")
    dialog.translation_empty_hint.setWordWrap(True)

    _refresh_status(dialog)
    _sync_provider_ui(dialog)


def build_translation_page(dialog) -> QWidget:
    """「功能 → 截图翻译」标签页内容。"""
    create_translation_controls(dialog)
    content = QWidget(dialog)
    layout = QVBoxLayout(content)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(18)
    layout.addWidget(SettingsSection(
        "翻译服务",
        [
            SettingRow(
                "translation_add_provider",
                "添加供应商",
                "截图动作条上那个「翻译」按钮按下面的顺序依次尝试；这些服务都只把"
                "截图里认出来的文字发出去，截图原图始终留在本机。",
                dialog.translation_add_widget,
                stacked=True,
            ),
        ],
        content,
    ))
    layout.addWidget(dialog.translation_provider_list)
    layout.addWidget(dialog.translation_empty_hint)
    layout.addStretch(1)
    _sync_provider_ui(dialog)
    return content


def save_translation_settings(dialog) -> None:
    """写回 ``translation`` 配置与各实例密钥；控件未创建时整段跳过。

    只写内存、**不落盘**：落盘由 ``ModernSettingsDialog._write_config`` 末尾那一次
    ``config.save()`` 负责（D90 起唯一写盘时机 = 点「保存并退出」）。此前这里自带的
    ``config.save()`` 会让改一个下拉框就落到磁盘，绕过显式保存语义（已删）。
    """
    if getattr(dialog, "translation_provider_entries", None) is None:
        return
    data = dialog.config.get("translation") or {}
    data = dict(data) if isinstance(data, dict) else {}

    providers: list[dict] = []
    for entry in dialog.translation_provider_entries:
        entry_id = entry["id"]
        kind = entry["type"]
        field = _CRED_FIELD[kind]
        card = dialog.translation_provider_cards.get(entry_id)
        if card is None:  # 理论上不会发生（卡随条目造）；保守跳过而不是造半条
            continue
        providers.append({
            "id": entry_id,
            "type": kind,
            field: card["cred_edit"].text().strip(),
        })
        # 密钥框预填的是已存值：与预填值不同才算用户改过——
        # 改过且非空 = 替换，改过且为空 = 清除，没动过 = 一个字节都不碰
        # （否则钥匙串读不出来时，一次普通保存就会把密钥清掉）。
        secret = card["secret_edit"].text().strip()
        if secret != card["initial_secret"]:
            ref = translation_secrets.ref_for(entry_id)
            if secret:
                translation_secrets.set(ref, secret)
            else:
                translation_secrets.clear(ref)
            card["initial_secret"] = secret

    data["providers"] = providers
    # 迁移后不再写回：D15 的 provider/fallback、D92 的顶层两个编号键。
    for retired in ("provider", "fallback", "baidu_appid", "aliyun_access_key_id"):
        data.pop(retired, None)
    dialog.config.set("translation", data)

    # 移除的实例：保存那一刻才清掉它的钥匙串条目（关窗不保存 = 什么都没发生）。
    # 仍在列表里的 id 不清——防御「移除后又加回同一家」把新密钥误删。
    kept = {entry["id"] for entry in providers}
    for entry_id in list(getattr(dialog, "translation_removed_ids", [])):
        if entry_id in kept:
            continue
        translation_secrets.clear(translation_secrets.ref_for(entry_id))
    dialog.translation_removed_ids = []

    _refresh_status(dialog)
