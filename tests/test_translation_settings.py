# -*- coding: utf-8 -*-
"""D87/D92/D93「设置 → 功能 → 截图翻译」配置面的离线验收。

D93 形态：供应商是**可以重复添加的实例列表**——「添加供应商」下拉里始终列着
百度通用文本翻译 / 阿里云机器翻译通用版（加过也不消失，因为用户可能有多个
账号），每加一家多一张卡，卡标题按位置编号 + 服务全称（「供应商 1 · 百度通用文本翻译」），
上移/下移
改优先级。每个实例有稳定 id（``baidu`` / ``baidu-2``…），密钥按 id 存钥匙串。

钉住：添加不消耗下拉选项、可重复添加同类型、顺序只改内存、保存写
``translation.providers``（实例列表；旧 ``provider``/``fallback``/顶层编号键不再
写回）、密钥只进钥匙串（不进 config）且设置页**预填已存 key 的密文**（默认打码，
点框尾眼镜按钮切明文）、「填入新值 = 替换 / 清空 = 删除 / 没动过 = 不碰」、移除的
实例在保存那一刻才清密钥、出厂默认**一个供应商都没有**（4.4.61）。
"""

from __future__ import annotations

import os

import pytest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

pytest.importorskip("PySide6")

from PySide6.QtWidgets import QApplication, QLineEdit, QPushButton, QWidget  # noqa: E402

from pet.config import Config  # noqa: E402
from pet.screen_capture import translation_secrets, translation_settings  # noqa: E402

app = QApplication.instance() or QApplication([])


@pytest.fixture
def host(tmp_path, monkeypatch):
    config = Config(base=tmp_path)
    config.set("translation", {"providers": [
        {"id": "baidu", "type": "baidu", "appid": "baidu-app"},
        {"id": "aliyun", "type": "aliyun", "access_key_id": "aliyun-ak"},
    ]})
    stored = {
        translation_secrets.ref_for("baidu"): "old-baidu",
        translation_secrets.ref_for("aliyun"): "old-aliyun",
    }
    calls: list[tuple[str, str, str]] = []

    monkeypatch.setattr(translation_secrets, "persisted", lambda ref: bool(stored.get(ref)))
    monkeypatch.setattr(translation_secrets, "get", lambda ref: stored.get(ref, ""))
    monkeypatch.setattr(
        translation_secrets, "set",
        lambda ref, value: calls.append(("set", ref, value)) or True,
    )
    monkeypatch.setattr(
        translation_secrets, "clear",
        lambda ref: calls.append(("clear", ref, "")) or stored.__setitem__(ref, ""),
    )
    widget = QWidget()
    widget.config = config
    translation_settings.create_translation_controls(widget)
    yield widget, config, stored, calls
    widget.close()


def _ids(widget) -> list[str]:
    return [entry["id"] for entry in widget.translation_provider_entries]


def _title(widget, entry_id: str) -> str:
    return widget.translation_provider_cards[entry_id]["section"].title_label.text()


def _card(widget, entry_id: str) -> dict:
    return widget.translation_provider_cards[entry_id]


def _add(widget, kind: str) -> None:
    select = widget.translation_add_provider_select
    select.setCurrentIndex(select.findData(kind))
    widget.translation_add_provider_btn.click()


# ---------------------------------------------------------------- 加载与清单
def test_both_services_stay_in_the_menu_after_they_are_added(host):
    """D93 的核心口径：加过一家，下拉里它**不消失**（可能有第二个账号）。"""
    widget, _config, _stored, _calls = host
    select = widget.translation_add_provider_select
    assert select.count() == 3
    assert [select.itemData(index) for index in range(select.count())] == [
        "baidu", "baidu_llm", "aliyun"
    ]
    assert widget.translation_add_provider_btn.isEnabled() is True


def test_cards_are_numbered_by_position(host):
    widget, _config, _stored, _calls = host
    assert _ids(widget) == ["baidu", "aliyun"]
    assert _title(widget, "baidu") == "供应商 1 · 百度通用文本翻译"
    assert _title(widget, "aliyun") == "供应商 2 · 阿里云机器翻译通用版"
    assert "第 1 优先" in _card(widget, "baidu")["order_row"].hint_label.text()
    assert "最后一家" in _card(widget, "aliyun")["order_row"].hint_label.text()
    assert _card(widget, "baidu")["cred_edit"].text() == "baidu-app"
    # 已存密钥预填密文 + 框尾眼镜按钮（点一下才显示明文）
    card = _card(widget, "baidu")
    secret = card["secret_edit"]
    assert secret.text() == "old-baidu", "已保存的 key 必须打码回填，不能空框"
    assert secret.echoMode() == QLineEdit.EchoMode.Password
    assert secret.placeholderText() == "key"
    assert card["secret_action"].objectName() == "translationSecretReveal"
    assert card["secret_action"].toolTip() == "显示密钥"
    assert _card(widget, "aliyun")["cred_edit"].text() == "aliyun-ak"
    # 密钥行的状态只在该提醒时占一行（已持久化 → 留白，不打扰）
    assert _card(widget, "baidu")["secret_row"].hint_label.text() == ""


def test_default_config_has_no_provider_cards(tmp_path, monkeypatch):
    """4.4.61：新安装一个供应商都没有（旧版默认两家空账号已废弃）。"""
    monkeypatch.setattr(translation_secrets, "persisted", lambda ref: False)
    monkeypatch.setattr(translation_secrets, "get", lambda ref: "")
    widget = QWidget()
    widget.config = Config(base=tmp_path)
    translation_settings.create_translation_controls(widget)
    try:
        assert _ids(widget) == []
        assert widget.translation_provider_cards == {}
        assert widget.translation_empty_hint.isHidden() is False
        assert widget.translation_add_provider_select.count() == 3
    finally:
        widget.close()


def test_old_factory_default_empty_pair_is_dropped_on_load(tmp_path, monkeypatch):
    """从未配置过的升级用户盘上是旧默认「两家空账号」：读入即丢，不显示两张空卡。"""
    monkeypatch.setattr(translation_secrets, "persisted", lambda ref: False)
    monkeypatch.setattr(translation_secrets, "get", lambda ref: "")
    config = Config(base=tmp_path)
    config.set("translation", {"providers": [
        {"id": "baidu", "type": "baidu", "appid": ""},
        {"id": "aliyun", "type": "aliyun", "access_key_id": ""},
    ]})
    widget = QWidget()
    widget.config = config
    translation_settings.create_translation_controls(widget)
    try:
        assert _ids(widget) == []
        assert widget.translation_empty_hint.isHidden() is False
    finally:
        widget.close()


# ---------------------------------------------------------------- 增删移
def test_config_accepts_baidu_llm_but_default_has_no_cards(tmp_path):
    """R20 追加：可选类型多了大模型版；4.4.61 起出厂默认空列表。"""
    from pet.config import _default_translation_data

    assert _default_translation_data()["providers"] == []
    config = Config(base=tmp_path)
    config.set("translation", {"providers": [
        {"id": "baidu_llm", "type": "baidu_llm", "appid": "llm-app"},
        {"id": "baidu", "type": "baidu", "appid": "normal-app"},
    ]})
    assert config.save() is True
    reloaded = Config(base=tmp_path)
    assert reloaded.get("translation")["providers"] == [
        {"id": "baidu_llm", "type": "baidu_llm", "appid": "llm-app"},
        {"id": "baidu", "type": "baidu", "appid": "normal-app"},
    ]


def test_adding_a_second_account_of_the_same_service(host):
    widget, _config, _stored, _calls = host
    _add(widget, "baidu")
    assert _ids(widget) == ["baidu", "aliyun", "baidu-2"]
    assert _title(widget, "baidu-2") == "供应商 3 · 百度通用文本翻译"
    # 下拉仍是完整清单，且按钮照常可用（还能再加第三个账号）
    assert widget.translation_add_provider_select.count() == 3
    assert widget.translation_add_provider_btn.isEnabled() is True

    _add(widget, "baidu")
    assert _ids(widget) == ["baidu", "aliyun", "baidu-2", "baidu-3"]
    assert _title(widget, "baidu-3") == "供应商 4 · 百度通用文本翻译"


def test_baidu_llm_is_a_separate_chain_entry(host):
    """R20 追加：大模型文本翻译是独立实例（独立 id/密钥），可和通用版并存、各自排序。"""
    widget, config, stored, calls = host
    _add(widget, "baidu_llm")

    assert _ids(widget) == ["baidu", "aliyun", "baidu_llm"]
    assert _title(widget, "baidu_llm") == "供应商 3 · 百度大模型文本翻译"
    # 编号字段与通用版一样是 appid
    assert _card(widget, "baidu_llm")["cred_edit"].placeholderText() == "appid"

    _card(widget, "baidu_llm")["cred_edit"].setText("llm-app")
    _card(widget, "baidu_llm")["secret_edit"].setText("llm-secret")
    _card(widget, "baidu_llm")["up"].click()  # 提到第二位
    translation_settings.save_translation_settings(widget)
    assert config.save() is True

    assert config.get("translation")["providers"] == [
        {"id": "baidu", "type": "baidu", "appid": "baidu-app"},
        {"id": "baidu_llm", "type": "baidu_llm", "appid": "llm-app"},
        {"id": "aliyun", "type": "aliyun", "access_key_id": "aliyun-ak"},
    ]
    assert ("set", translation_secrets.ref_for("baidu_llm"), "llm-secret") in calls
    assert "llm-secret" not in config.path.read_text(encoding="utf-8")


def test_move_and_remove_renumber_the_cards(host):
    widget, config, _stored, _calls = host
    before = dict(config.get("translation"))
    _add(widget, "aliyun")
    assert _ids(widget) == ["baidu", "aliyun", "aliyun-2"]
    assert _title(widget, "aliyun-2") == "供应商 3 · 阿里云机器翻译通用版"

    # 上移第三个 → 变成第二优先，标题跟着位置走
    _card(widget, "aliyun-2")["up"].click()
    assert _ids(widget) == ["baidu", "aliyun-2", "aliyun"]
    assert _title(widget, "aliyun-2") == "供应商 2 · 阿里云机器翻译通用版"
    assert _title(widget, "aliyun") == "供应商 3 · 阿里云机器翻译通用版"
    assert _card(widget, "baidu")["up"].isEnabled() is False
    assert _card(widget, "aliyun")["down"].isEnabled() is False

    # 移除中间那张 → 剩下的重新编号
    widget.findChild(QPushButton, "translationProviderRemove_aliyun-2").click()
    assert _ids(widget) == ["baidu", "aliyun"]
    assert _title(widget, "aliyun") == "供应商 2 · 阿里云机器翻译通用版"
    assert "aliyun-2" not in widget.translation_provider_cards
    assert config.get("translation") == before, "顺序/增删改动不得在保存前写盘"


def test_removing_every_card_shows_the_empty_hint(host):
    widget, _config, _stored, _calls = host
    for entry_id in ("baidu", "aliyun"):
        widget.findChild(QPushButton, f"translationProviderRemove_{entry_id}").click()
    assert _ids(widget) == []
    assert widget.translation_provider_cards == {}
    assert widget.translation_empty_hint.isHidden() is False
    assert widget.translation_add_provider_select.count() == 3, "空列表时清单照旧完整"


# ---------------------------------------------------------------- 保存
def test_save_writes_the_instance_list_and_keeps_secrets_out_of_config(host):
    widget, config, _stored, calls = host
    _add(widget, "baidu")  # → 供应商 3 · 百度（第二个百度账号）
    _card(widget, "baidu-2")["cred_edit"].setText("second-app")
    _card(widget, "baidu-2")["secret_edit"].setText("second-secret")
    _card(widget, "aliyun")["cred_edit"].setText("new-ak")
    _card(widget, "aliyun")["secret_edit"].setText("new-aliyun-secret")
    _card(widget, "baidu-2")["up"].click()  # 顺序也一起验证：baidu-2 提到第二

    translation_settings.save_translation_settings(widget)
    # D90：委托只写内存，落盘归「保存并退出」那一次 config.save()——这里手动补上，
    # 继续验证"密钥不进 config 文件"。
    assert config.save() is True

    data = config.get("translation")
    assert data["providers"] == [
        {"id": "baidu", "type": "baidu", "appid": "baidu-app"},
        {"id": "baidu-2", "type": "baidu", "appid": "second-app"},
        {"id": "aliyun", "type": "aliyun", "access_key_id": "new-ak"},
    ]
    for retired in ("provider", "fallback", "baidu_appid", "aliyun_access_key_id"):
        assert retired not in data, f"旧键 {retired} 不再写回"
    dumped = config.path.read_text(encoding="utf-8")
    assert "second-secret" not in dumped
    assert "new-aliyun-secret" not in dumped
    assert ("set", translation_secrets.ref_for("baidu-2"), "second-secret") in calls
    assert ("set", translation_secrets.ref_for("aliyun"), "new-aliyun-secret") in calls
    # 保存后框里仍是刚写入的密钥（密文显示，所见即所得），再保存一次不重复写
    assert _card(widget, "baidu-2")["secret_edit"].text() == "second-secret"
    assert _card(widget, "aliyun")["secret_edit"].text() == "new-aliyun-secret"
    assert _card(widget, "baidu-2")["secret_edit"].echoMode() == QLineEdit.EchoMode.Password
    calls.clear()
    translation_settings.save_translation_settings(widget)
    assert calls == [], "没动过的密钥框不该产生任何钥匙串写入"


def test_saving_an_empty_list_is_legal(host):
    widget, config, _stored, _calls = host
    for entry_id in ("baidu", "aliyun"):
        widget.findChild(QPushButton, f"translationProviderRemove_{entry_id}").click()
    translation_settings.save_translation_settings(widget)
    assert config.get("translation")["providers"] == []


def test_removed_instance_secret_is_cleared_only_on_save(host):
    """移除一张卡：保存那一刻才删钥匙串条目（关窗不保存 = 什么都没发生）。"""
    widget, _config, _stored, calls = host
    widget.findChild(QPushButton, "translationProviderRemove_aliyun").click()
    assert ("clear", translation_secrets.ref_for("aliyun"), "") not in calls

    translation_settings.save_translation_settings(widget)
    assert ("clear", translation_secrets.ref_for("aliyun"), "") in calls


def test_removed_id_is_not_reused_by_a_new_account(host):
    """移除后再加同一家：新卡拿新 id，旧账号的密钥不会被新密钥顶掉或被清空。"""
    widget, _config, _stored, calls = host
    widget.findChild(QPushButton, "translationProviderRemove_aliyun").click()
    _add(widget, "aliyun")
    assert _ids(widget) == ["baidu", "aliyun-2"]
    _card(widget, "aliyun-2")["secret_edit"].setText("new-account-secret")

    translation_settings.save_translation_settings(widget)
    assert ("set", translation_secrets.ref_for("aliyun-2"), "new-account-secret") in calls
    # 旧 aliyun 的条目照常清掉，且不会把刚写进去的新密钥再删一次
    assert ("clear", translation_secrets.ref_for("aliyun"), "") in calls
    assert ("clear", translation_secrets.ref_for("aliyun-2"), "") not in calls


# ---------------------------------------------------------------- 密钥纪律
def test_cleared_key_field_deletes_saved_secret(host):
    """密文框被清空 = 用户明确删除这条密钥（空框不再等于「不改动」）。"""
    widget, _config, _stored, calls = host
    field = _card(widget, "baidu")["secret_edit"]
    assert field.text() == "old-baidu"
    field.clear()
    translation_settings.save_translation_settings(widget)
    assert ("clear", translation_secrets.ref_for("baidu"), "") in calls
    assert ("set", translation_secrets.ref_for("baidu"), "") not in calls


def test_untouched_key_field_is_not_written_even_when_keyring_is_empty(tmp_path, monkeypatch):
    """钥匙串读不出来时框是空的：普通保存不能把「空」当成用户要清除。"""
    monkeypatch.setattr(translation_secrets, "persisted", lambda ref: False)
    monkeypatch.setattr(translation_secrets, "get", lambda ref: "")
    calls: list[tuple[str, str, str]] = []
    monkeypatch.setattr(
        translation_secrets, "set",
        lambda ref, value: calls.append(("set", ref, value)) or True,
    )
    monkeypatch.setattr(
        translation_secrets, "clear",
        lambda ref: calls.append(("clear", ref, "")),
    )
    widget = QWidget()
    widget.config = Config(base=tmp_path)
    translation_settings.create_translation_controls(widget)
    try:
        translation_settings.save_translation_settings(widget)
        assert calls == [], "没动过的空框不该触发清除或写入"
    finally:
        widget.close()


def test_saved_key_is_masked_and_eye_reveals_plaintext(host):
    """已存 key 必须以密文出现，眼镜按钮把同一框切到明文、再点切回密文。"""
    widget, _config, _stored, _calls = host
    for entry_id in ("baidu", "aliyun"):
        card = _card(widget, entry_id)
        field = card["secret_edit"]
        action = card["secret_action"]
        assert field.text() == _stored[translation_secrets.ref_for(entry_id)]
        assert field.echoMode() == QLineEdit.EchoMode.Password
        assert action.objectName() == "translationSecretReveal"
        assert action.isCheckable() is True
        assert action.toolTip() == "显示密钥"
        action.trigger()
        assert field.echoMode() == QLineEdit.EchoMode.Normal, "点眼镜要看明文"
        assert field.text() == _stored[translation_secrets.ref_for(entry_id)]
        assert action.toolTip() == "隐藏密钥"
        action.trigger()
        assert field.echoMode() == QLineEdit.EchoMode.Password, "再点回密文"
        assert action.toolTip() == "显示密钥"


def test_fresh_provider_key_field_starts_empty_and_keeps_typed_value(host):
    """新加的供应商没有存过 key：空框 + 眼镜按钮；输入保存后密文留在框里。"""
    widget, _config, _stored, calls = host
    _add(widget, "baidu_llm")
    card = _card(widget, "baidu_llm")
    fresh = card["secret_edit"]
    assert fresh.text() == ""
    assert fresh.placeholderText() == "key"
    assert fresh.echoMode() == QLineEdit.EchoMode.Password
    assert card["secret_action"].objectName() == "translationSecretReveal"
    fresh.setText("typed-secret")
    translation_settings.save_translation_settings(widget)
    assert ("set", translation_secrets.ref_for("baidu_llm"), "typed-secret") in calls
    assert fresh.text() == "typed-secret"
    assert fresh.echoMode() == QLineEdit.EchoMode.Password


def test_appid_and_key_rows_are_built_the_same_way(host):
    """两行都是「左标题 + 右输入框」的非堆叠行：控件同宽、右对齐，视觉上才对齐。"""
    widget, _config, _stored, _calls = host
    rows = _card(widget, "baidu")["section"].rows
    cred_row, secret_row = rows[1], rows[2]
    for row in (cred_row, secret_row):
        assert row.property("responsiveStacked") is False, f"{row.objectName()} 不该独占一行"
        assert isinstance(row.control, QLineEdit)
    assert cred_row.control.minimumWidth() == secret_row.control.minimumWidth()
    assert cred_row.label.text() == "appid"
    assert secret_row.label.text() == "key"


# ---------------------------------------------------------------- 旧形状迁移
@pytest.mark.parametrize("legacy,expected", [
    ({"provider": "aliyun", "fallback": False}, [("aliyun", "aliyun", "access_key_id", "")]),
    (
        {"providers": ["baidu"], "baidu_appid": "kept-app"},
        [("baidu", "baidu", "appid", "kept-app")],
    ),
    (
        {"providers": ["baidu", "aliyun"], "baidu_appid": "b", "aliyun_access_key_id": "a"},
        [("baidu", "baidu", "appid", "b"), ("aliyun", "aliyun", "access_key_id", "a")],
    ),
])
def test_legacy_shapes_migrate_into_instances(tmp_path, monkeypatch, legacy, expected):
    monkeypatch.setattr(translation_secrets, "persisted", lambda ref: False)
    monkeypatch.setattr(translation_secrets, "get", lambda ref: "")
    config = Config(base=tmp_path)
    config.set("translation", dict(legacy))  # 走 Config.set 的归一化路径
    widget = QWidget()
    widget.config = config
    translation_settings.create_translation_controls(widget)
    try:
        assert [
            (entry["id"], entry["type"], *[(field, entry[field]) for field in ("appid", "access_key_id") if field in entry])
            for entry in widget.translation_provider_entries
        ] == [
            (entry_id, kind, (field, value))
            for entry_id, kind, field, value in expected
        ]
        assert "provider" not in config.get("translation")
        assert "baidu_appid" not in config.get("translation")
    finally:
        widget.close()
