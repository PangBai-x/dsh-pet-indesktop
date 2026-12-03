# -*- coding: utf-8 -*-
"""D87「设置 → 功能 → 截图翻译」配置面的离线验收。

钉住：两家非敏感字段与开关读写 ``translation`` 嵌套配置、密钥只进钥匙串（不进
config）、留空保存不覆盖已存密钥、清除按钮显式删除。
"""

from __future__ import annotations

import os

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

pytest.importorskip("PySide6")

from PySide6.QtWidgets import QApplication, QPushButton, QWidget  # noqa: E402

from pet.config import Config  # noqa: E402
from pet.screen_capture import translation_secrets, translation_settings  # noqa: E402

app = QApplication.instance() or QApplication([])


@pytest.fixture
def host(tmp_path, monkeypatch):
    config = Config(base=tmp_path)
    config.set("translation", {
        "provider": "aliyun",
        "fallback": False,
        "baidu_appid": "baidu-app",
        "aliyun_access_key_id": "aliyun-ak",
    })
    stored = {"baidu": "old-baidu", "aliyun": "old-aliyun"}
    calls: list[tuple[str, str, str]] = []

    def ref_name(ref):
        return "baidu" if ref == translation_secrets.REF_BAIDU else "aliyun"

    monkeypatch.setattr(translation_secrets, "persisted", lambda ref: bool(stored[ref_name(ref)]))
    monkeypatch.setattr(translation_secrets, "get", lambda ref: stored[ref_name(ref)])
    monkeypatch.setattr(
        translation_secrets, "set",
        lambda ref, value: calls.append(("set", ref_name(ref), value)) or True,
    )
    monkeypatch.setattr(
        translation_secrets, "clear",
        lambda ref: calls.append(("clear", ref_name(ref), "")) or stored.__setitem__(ref_name(ref), ""),
    )
    widget = QWidget()
    widget.config = config
    translation_settings.create_translation_controls(widget)
    yield widget, config, stored, calls
    widget.close()


def test_controls_load_the_nested_translation_config(host):
    widget, _config, _stored, _calls = host
    assert widget.translation_provider_select.currentData() == "aliyun"
    assert widget.translation_fallback_check.isChecked() is False
    assert widget.translation_baidu_appid_edit.text() == "baidu-app"
    assert widget.translation_aliyun_ak_edit.text() == "aliyun-ak"
    assert "密钥已保存" in widget.translation_baidu_status.text()


def test_save_writes_nested_config_and_keys_to_the_secret_store_only(host):
    widget, config, _stored, calls = host
    widget.translation_provider_select.setCurrentIndex(
        widget.translation_provider_select.findData("baidu")
    )
    widget.translation_fallback_check.setChecked(True)
    widget.translation_baidu_appid_edit.setText("new-app")
    widget.translation_aliyun_ak_edit.setText("new-ak")
    widget.translation_baidu_secret_edit.setText("new-baidu-secret")
    widget.translation_aliyun_secret_edit.setText("new-aliyun-secret")

    translation_settings.save_translation_settings(widget)
    # D90：委托只写内存，落盘归「保存并退出」那一次 config.save()——这里手动补上，
    # 继续验证"密钥不进 config 文件"。
    assert config.save() is True

    assert config.get("translation")["provider"] == "baidu"
    assert config.get("translation")["fallback"] is True
    assert config.get("translation")["baidu_appid"] == "new-app"
    assert config.get("translation")["aliyun_access_key_id"] == "new-ak"
    dumped = config.path.read_text(encoding="utf-8")
    assert "new-baidu-secret" not in dumped
    assert "new-aliyun-secret" not in dumped
    assert ("set", "baidu", "new-baidu-secret") in calls
    assert ("set", "aliyun", "new-aliyun-secret") in calls
    # 写进钥匙串后输入框清空，避免明文留在界面上
    assert widget.translation_baidu_secret_edit.text() == ""
    assert widget.translation_aliyun_secret_edit.text() == ""


def test_empty_secret_does_not_overwrite_the_saved_key(host):
    widget, _config, _stored, calls = host
    widget.translation_baidu_secret_edit.clear()
    widget.translation_aliyun_secret_edit.clear()
    translation_settings.save_translation_settings(widget)
    assert ("set", "baidu", "") not in calls
    assert ("clear", "baidu", "") not in calls


def test_clear_button_removes_the_key(host):
    widget, _config, _stored, calls = host
    buttons = widget.findChildren(QPushButton, "translationSecretClear")
    assert len(buttons) == 2
    buttons[0].click()
    assert ("clear", "baidu", "") in calls
    translation_settings.save_translation_settings(widget)
    assert ("clear", "baidu", "") in calls