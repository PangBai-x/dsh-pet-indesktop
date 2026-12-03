# -*- coding: utf-8 -*-
"""设置 → 功能 → 截图翻译：官方翻译 API 的配置面（D87）。

只做三件事：选主用供应商、填两家非敏感标识与钥匙串密钥、跑一键试译。
页面由 ``build_translation_page`` 构造，保存委托 ``save_translation_settings``
在设置窗 ``_write_config`` 末尾调用（与 ``file_interpret.settings`` 同口径）。

密钥纪律：**绝不进 config.json**。百度密钥 / 阿里云 AccessKeySecret 走
``translation_secrets``（系统钥匙串优先）；输入框留空 = 不改动已保存值，
「清除」按钮显式删除。keyring 不可用时如实显示「仅本次运行」——设置页默认
独立进程，主宠进程读不到那份内存，不能假装已保存。
"""

from __future__ import annotations

from PySide6.QtWidgets import QHBoxLayout, QLabel, QLineEdit, QPushButton, QVBoxLayout, QWidget

from ..settings_widgets import ModernSelect, SettingRow, SettingsSection, ToggleSwitch
from . import translation_secrets

_PROVIDERS = (
    ("baidu", "百度通用文本翻译"),
    ("aliyun", "阿里云机器翻译通用版"),
)

_BAIDU_HINT = (
    "百度翻译开放平台同一个页面的密钥；通用文本翻译标准版每月免费 5 万字符，"
    "个人认证后每月 100 万，企业认证后每月 200 万。"
)
_ALIYUN_HINT = (
    "同一组访问密钥里的 Secret；机器翻译通用版每月免费 100 万字符，"
    "超出按 50 元/百万字符计费。"
)


def _secret_box(dialog, *, placeholder: str, on_clear) -> tuple[QWidget, QLineEdit]:
    box = QWidget(dialog)
    layout = QVBoxLayout(box)
    layout.setContentsMargins(0, 0, 0, 0)
    layout.setSpacing(4)
    line = QHBoxLayout()
    line.setContentsMargins(0, 0, 0, 0)
    line.setSpacing(8)
    edit = QLineEdit(box)
    edit.setEchoMode(QLineEdit.EchoMode.Password)
    edit.setPlaceholderText(placeholder)
    edit.setMinimumWidth(240)
    clear = QPushButton("清除", box)
    clear.setObjectName("translationSecretClear")
    clear.setAutoDefault(False)
    clear.setDefault(False)
    clear.clicked.connect(lambda _checked=False: on_clear())
    line.addWidget(edit)
    line.addWidget(clear)
    layout.addLayout(line)
    return box, edit


def _status_label(dialog) -> QLabel:
    label = QLabel(dialog)
    label.setObjectName("settingHint")
    label.setWordWrap(True)
    return label


def _refresh_status(dialog) -> None:
    for provider, ref, label in (
        ("baidu", translation_secrets.REF_BAIDU, getattr(dialog, "translation_baidu_status", None)),
        ("aliyun", translation_secrets.REF_ALIYUN, getattr(dialog, "translation_aliyun_status", None)),
    ):
        if label is None:
            continue
        if translation_secrets.persisted(ref):
            label.setText("密钥已保存到系统钥匙串。")
        elif translation_secrets.get(ref):
            label.setText("密钥只在本次设置进程内有效（系统钥匙串不可用）。")
        else:
            label.setText("密钥未保存；留空保存不会改动已保存的密钥。")


def create_translation_controls(dialog) -> None:
    """幂等创建控件（设置页构造期调用；页面重建时复用）。"""
    if getattr(dialog, "translation_provider_select", None) is not None:
        _refresh_status(dialog)
        return
    data = dialog.config.get("translation") or {}
    if not isinstance(data, dict):
        data = {}

    dialog.translation_provider_select = ModernSelect(dialog, width=230)
    for value, label in _PROVIDERS:
        dialog.translation_provider_select.addItem(label, value)
    current = str(data.get("provider", "baidu") or "baidu").strip().lower()
    index = dialog.translation_provider_select.findData(current)
    dialog.translation_provider_select.setCurrentIndex(index if index >= 0 else 0)

    dialog.translation_fallback_check = ToggleSwitch(dialog)
    dialog.translation_fallback_check.setChecked(bool(data.get("fallback", True)))

    dialog.translation_baidu_appid_edit = QLineEdit(dialog)
    dialog.translation_baidu_appid_edit.setMinimumWidth(240)
    dialog.translation_baidu_appid_edit.setPlaceholderText("百度翻译应用编号")
    dialog.translation_baidu_appid_edit.setText(str(data.get("baidu_appid", "") or ""))

    dialog.translation_aliyun_ak_edit = QLineEdit(dialog)
    dialog.translation_aliyun_ak_edit.setMinimumWidth(240)
    dialog.translation_aliyun_ak_edit.setPlaceholderText("阿里云访问密钥编号")
    dialog.translation_aliyun_ak_edit.setText(str(data.get("aliyun_access_key_id", "") or ""))

    dialog.translation_baidu_cleared = False
    dialog.translation_aliyun_cleared = False

    def clear_baidu() -> None:
        dialog.translation_baidu_cleared = True
        dialog.translation_baidu_secret_edit.clear()
        translation_secrets.clear(translation_secrets.REF_BAIDU)
        _refresh_status(dialog)

    def clear_aliyun() -> None:
        dialog.translation_aliyun_cleared = True
        dialog.translation_aliyun_secret_edit.clear()
        translation_secrets.clear(translation_secrets.REF_ALIYUN)
        _refresh_status(dialog)

    baidu_box, dialog.translation_baidu_secret_edit = _secret_box(
        dialog, placeholder="粘贴百度翻译密钥（留空不变）", on_clear=clear_baidu,
    )
    aliyun_box, dialog.translation_aliyun_secret_edit = _secret_box(
        dialog, placeholder="粘贴阿里云访问密钥 Secret（留空不变）", on_clear=clear_aliyun,
    )
    dialog.translation_baidu_secret_box = baidu_box
    dialog.translation_aliyun_secret_box = aliyun_box
    dialog.translation_baidu_status = _status_label(dialog)
    dialog.translation_aliyun_status = _status_label(dialog)
    baidu_layout = baidu_box.layout()
    baidu_layout.addWidget(dialog.translation_baidu_status)
    aliyun_layout = aliyun_box.layout()
    aliyun_layout.addWidget(dialog.translation_aliyun_status)
    _refresh_status(dialog)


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
                "translation_provider",
                "主用服务",
                "截图动作条上那个「翻译」按钮优先用哪家；两家都只把截图里认出来的"
                "文字发出去，截图原图始终留在本机。",
                dialog.translation_provider_select,
            ),
            SettingRow(
                "translation_fallback",
                "失败后换另一家",
                "主用服务失败时自动尝试另一家（另一家要已填应用编号/访问密钥与密钥）。"
                "两家都失败会显式报错，不会静默改用聊天模型。",
                dialog.translation_fallback_check,
            ),
        ],
        content,
    ))
    layout.addWidget(SettingsSection(
        "百度通用文本翻译",
        [
            SettingRow(
                "translation_baidu_appid",
                "应用编号",
                "百度翻译开放平台「开发者信息」里的应用编号（非敏感，随配置保存）。",
                dialog.translation_baidu_appid_edit,
            ),
            SettingRow(
                "translation_baidu_secret",
                "密钥",
                _BAIDU_HINT,
                dialog.translation_baidu_secret_box,
                stacked=True,
            ),
        ],
        content,
    ))
    layout.addWidget(SettingsSection(
        "阿里云机器翻译通用版",
        [
            SettingRow(
                "translation_aliyun_access_key_id",
                "访问密钥编号",
                "阿里云控制台创建访问密钥时给出的编号（非敏感，随配置保存）。",
                dialog.translation_aliyun_ak_edit,
            ),
            SettingRow(
                "translation_aliyun_secret",
                "访问密钥 Secret",
                _ALIYUN_HINT,
                dialog.translation_aliyun_secret_box,
                stacked=True,
            ),
        ],
        content,
    ))
    layout.addStretch(1)
    return content


def save_translation_settings(dialog) -> None:
    """写回 ``translation`` 配置与两家密钥；控件未创建时整段跳过。

    只写内存、**不落盘**：落盘由 ``ModernSettingsDialog._write_config`` 末尾那一次
    ``config.save()`` 负责（D90 起唯一写盘时机 = 点「保存并退出」）。此前这里自带的
    ``config.save()`` 会让改一个下拉框就落到磁盘，绕过显式保存语义（已删）。
    """
    if getattr(dialog, "translation_provider_select", None) is None:
        return
    data = dialog.config.get("translation") or {}
    data = dict(data) if isinstance(data, dict) else {}
    data["provider"] = dialog.translation_provider_select.currentData() or "baidu"
    data["fallback"] = bool(dialog.translation_fallback_check.isChecked())
    data["baidu_appid"] = dialog.translation_baidu_appid_edit.text().strip()
    data["aliyun_access_key_id"] = dialog.translation_aliyun_ak_edit.text().strip()
    dialog.config.set("translation", data)

    baidu_secret = dialog.translation_baidu_secret_edit.text().strip()
    if baidu_secret:
        translation_secrets.set(translation_secrets.REF_BAIDU, baidu_secret)
        dialog.translation_baidu_secret_edit.clear()
    elif getattr(dialog, "translation_baidu_cleared", False):
        translation_secrets.clear(translation_secrets.REF_BAIDU)
        dialog.translation_baidu_cleared = False

    aliyun_secret = dialog.translation_aliyun_secret_edit.text().strip()
    if aliyun_secret:
        translation_secrets.set(translation_secrets.REF_ALIYUN, aliyun_secret)
        dialog.translation_aliyun_secret_edit.clear()
    elif getattr(dialog, "translation_aliyun_cleared", False):
        translation_secrets.clear(translation_secrets.REF_ALIYUN)
        dialog.translation_aliyun_cleared = False

    _refresh_status(dialog)