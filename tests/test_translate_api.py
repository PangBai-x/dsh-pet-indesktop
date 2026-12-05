# -*- coding: utf-8 -*-
"""D87 截图翻译官方 API 的纯函数/请求形态验收。

全部离线：请求层（``_read_json``）与钥匙串读取都打桩，钉住的是签名算法、分块、
供应商链与错误文案——真机出网不属于单测（§17 待额度）。
"""

from __future__ import annotations

import json
import urllib.parse

import pytest

from pet.screen_capture import translate_api, translation_secrets


@pytest.fixture(autouse=True)
def _clean_secrets():
    translation_secrets.reset_memory()
    yield
    translation_secrets.reset_memory()


def _ready_secrets(monkeypatch, *names: str) -> None:
    mapping = {getattr(translation_secrets, name): f"secret-{name}" for name in names}
    monkeypatch.setattr(translation_secrets, "get", lambda ref: mapping.get(ref, ""))


# ------------------------------------------------------------------ 纯函数
def test_baidu_sign_matches_the_documented_vector():
    """百度文档示例：AppID + q + salt + 密钥的 MD5（q 不先 URL encode）。"""
    assert translate_api.baidu_sign(
        "2015063000000001", "apple", "1435660288", "12345678"
    ) == "f89f9594663708c1605f3d736d01d2d4"


def test_aliyun_signature_matches_a_fixed_vector():
    params = {
        "Action": "TranslateGeneral",
        "Version": "2018-10-12",
        "AccessKeyId": "testid",
        "SourceText": "你好 world",
        "TargetLanguage": "en",
        "SignatureNonce": "abc",
        "Timestamp": "2026-12-02T00:00:00Z",
    }
    assert translate_api.aliyun_signature(params, "testsecret") == "9qeQC/EEiYvEwTqYxzVl6xy5i4g="


def test_split_text_respects_limit_and_keeps_line_boundaries():
    text = "第一行\n" + "长" * 30 + "\n最后"
    chunks = translate_api.split_text(text, 20)
    assert chunks
    assert all(len(chunk) <= 20 for chunk in chunks)
    assert "".join(chunks).replace("\n", "") == text.replace("\n", "")
    # 硬切的长行不丢内容
    assert any("长" in chunk for chunk in chunks)


def test_resolve_target_label_auto_and_explicit_aliases():
    assert translate_api.resolve_target_label("这是中文文本", None) == "English"
    assert translate_api.resolve_target_label("hello world", "auto") == "中文"
    assert translate_api.resolve_target_label("hello", "英文") == "English"
    assert translate_api.resolve_target_label("hello", "ja") == "日本語"
    assert translate_api.resolve_target_label("hello", "中文（简体）") == "中文"
    with pytest.raises(translate_api.TranslateApiError, match="不支持的目标语言"):
        translate_api.resolve_target_label("hello", "klingon")


# ------------------------------------------------------------------ 百度请求
def test_baidu_translation_sends_sign_and_joins_line_results(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU")
    seen = {}

    def fake_read(request, provider):
        seen["body"] = dict(urllib.parse.parse_qsl(request.data.decode()))
        return {"trans_result": [{"dst": "你好"}, {"dst": "世界"}]}

    monkeypatch.setattr(translate_api, "_read_json", fake_read)
    result = translate_api._translate_baidu(
        "hello\nworld", {"id": "baidu", "type": "baidu", "appid": "appid"}, "中文"
    )
    assert result == "你好\n世界"
    assert seen["body"]["appid"] == "appid"
    assert seen["body"]["from"] == "auto"
    assert seen["body"]["to"] == "zh"
    assert seen["body"]["sign"] == translate_api.baidu_sign(
        "appid", "hello\nworld", seen["body"]["salt"], "secret-REF_BAIDU"
    )


def test_baidu_error_code_maps_to_a_readable_message(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU")
    monkeypatch.setattr(translate_api, "_read_json", lambda request, provider: {"error_code": "54001"})
    with pytest.raises(translate_api.TranslateApiError, match="签名错误"):
        translate_api._translate_baidu("hello", {"id": "baidu", "type": "baidu", "appid": "appid"}, "中文")


def test_baidu_empty_translation_is_an_error_not_success(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU")
    monkeypatch.setattr(
        translate_api, "_read_json",
        lambda request, provider: {"trans_result": [{"dst": ""}]},
    )
    with pytest.raises(translate_api.TranslateApiError, match="没有返回译文"):
        translate_api._translate_baidu("hello", {"id": "baidu", "type": "baidu", "appid": "appid"}, "中文")


def test_baidu_chunks_are_translated_separately(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU")
    sleeps = []
    monkeypatch.setattr(translate_api.time, "sleep", lambda seconds: sleeps.append(seconds))
    chunks = translate_api.split_text("a" * (translate_api.BAIDU_CHUNK_CHARS * 2 + 5), translate_api.BAIDU_CHUNK_CHARS)
    calls = []

    def fake_read(request, provider):
        body = dict(urllib.parse.parse_qsl(request.data.decode()))
        calls.append(body["q"])
        return {"trans_result": [{"dst": body["q"][:2]}]}

    monkeypatch.setattr(translate_api, "_read_json", fake_read)
    assert translate_api._translate_baidu(
        "a" * (translate_api.BAIDU_CHUNK_CHARS * 2 + 5),
        {"id": "baidu", "type": "baidu", "appid": "appid"},
        "中文",
    )
    assert len(calls) == len(chunks)
    assert sleeps == [translate_api.BAIDU_CHUNK_INTERVAL_S] * (len(chunks) - 1)


# ------------------------------------------------------------------ 阿里云请求
def test_aliyun_translation_sends_expected_params_and_reads_translated(monkeypatch):
    _ready_secrets(monkeypatch, "REF_ALIYUN")
    seen = {}

    def fake_read(request, provider):
        seen["params"] = dict(urllib.parse.parse_qsl(request.data.decode()))
        return {"Code": "200", "Data": {"Translated": "你好"}}

    monkeypatch.setattr(translate_api, "_read_json", fake_read)
    assert translate_api._translate_aliyun(
        "hello", {"id": "aliyun", "type": "aliyun", "access_key_id": "ak"}, "中文"
    ) == "你好"
    params = seen["params"]
    assert params["Action"] == "TranslateGeneral"
    assert params["Version"] == "2018-10-12"
    assert params["FormatType"] == "text"
    assert params["Scene"] == "general"
    assert params["SourceLanguage"] == "auto"
    assert params["TargetLanguage"] == "zh"
    assert params["SourceText"] == "hello"
    assert params["Signature"] == translate_api.aliyun_signature(
        {key: value for key, value in params.items() if key != "Signature"},
        "secret-REF_ALIYUN",
        method="POST",
    )


def test_aliyun_error_code_maps_to_a_readable_message(monkeypatch):
    _ready_secrets(monkeypatch, "REF_ALIYUN")
    monkeypatch.setattr(
        translate_api, "_read_json",
        lambda request, provider: {"Code": "10008", "Message": "text too long"},
    )
    with pytest.raises(translate_api.TranslateApiError, match="文本过长"):
        translate_api._translate_aliyun("hello", {"id": "aliyun", "type": "aliyun", "access_key_id": "ak"}, "中文")


# ------------------------------------------------------------------ 供应商链
def _config(**overrides):
    data = {
        "providers": [
            {"id": "baidu", "type": "baidu", "appid": "appid"},
            {"id": "aliyun", "type": "aliyun", "access_key_id": "ak"},
        ],
    }
    data.update(overrides)
    return {"translation": data}


def test_no_configured_provider_returns_none_so_the_caller_reports(monkeypatch):
    """一家都没添加 → 返回 None：调用方据此显式报「要先添加翻译服务」（D124 起没有聊天模型兜底）。"""
    monkeypatch.setattr(translation_secrets, "get", lambda ref: "")
    assert translate_api.translate_with_api("hello", {"translation": {}}) is None


def test_primary_failure_falls_back_to_the_other_provider(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU", "REF_ALIYUN")

    def fail(*args, **kwargs):
        raise translate_api.TranslateApiError("百度挂了")

    monkeypatch.setattr(translate_api, "_translate_baidu", fail)
    monkeypatch.setattr(translate_api, "_translate_aliyun", lambda *args, **kwargs: "备用译文")
    assert translate_api.translate_with_api("hello", _config()) == "备用译文"


def test_single_provider_failure_is_final(monkeypatch):
    """链里只有一家时失败即终局：没添加的供应商不参与（D92：没有 fallback 开关）。"""
    _ready_secrets(monkeypatch, "REF_BAIDU", "REF_ALIYUN")
    called = []
    monkeypatch.setattr(
        translate_api, "_translate_baidu",
        lambda *args, **kwargs: (_ for _ in ()).throw(translate_api.TranslateApiError("百度挂了")),
    )
    monkeypatch.setattr(
        translate_api, "_translate_aliyun",
        lambda *args, **kwargs: called.append(True) or "备用译文",
    )
    with pytest.raises(translate_api.TranslateApiError, match="百度挂了"):
        translate_api.translate_with_api(
            "hello", _config(providers=[{"id": "baidu", "type": "baidu", "appid": "appid"}]))
    assert called == []


def test_order_decides_priority(monkeypatch):
    """D92：列表顺序就是优先级——阿里云排前面就先调阿里云。"""
    _ready_secrets(monkeypatch, "REF_BAIDU", "REF_ALIYUN")
    called: list[str] = []
    monkeypatch.setattr(translate_api, "_translate_baidu",
                        lambda *args, **kwargs: called.append("baidu") or "百度译文")
    monkeypatch.setattr(translate_api, "_translate_aliyun",
                        lambda *args, **kwargs: called.append("aliyun") or "阿里云译文")
    result = translate_api.translate_with_api("hello", _config(providers=[
        {"id": "aliyun", "type": "aliyun", "access_key_id": "ak"},
        {"id": "baidu", "type": "baidu", "appid": "appid"},
    ]))
    assert result == "阿里云译文"
    assert called == ["aliyun"]


def test_unready_provider_is_skipped_in_the_chain(monkeypatch):
    """加了但没配齐（缺密钥）的供应商跳过，由下一家顶上。"""
    _ready_secrets(monkeypatch, "REF_ALIYUN")  # 百度缺密钥
    monkeypatch.setattr(
        translate_api, "_translate_baidu",
        lambda *args, **kwargs: (_ for _ in ()).throw(AssertionError("不该调用百度")),
    )
    monkeypatch.setattr(translate_api, "_translate_aliyun", lambda *args, **kwargs: "阿里云译文")
    assert translate_api.translate_with_api("hello", _config()) == "阿里云译文"


def test_configured_secondary_is_used_when_primary_is_missing(monkeypatch):
    _ready_secrets(monkeypatch, "REF_ALIYUN")
    monkeypatch.setattr(
        translate_api, "_translate_aliyun", lambda *args, **kwargs: "只有阿里云"
    )
    assert translate_api.translate_with_api("hello", _config()) == "只有阿里云"


def test_same_provider_twice_uses_its_own_secret(monkeypatch):
    """D93：同一家可以加两个账号——各自按实例 id 取密钥，前一个失败才轮到后一个。"""
    mapping = {
        translation_secrets.ref_for("baidu"): "secret-1",
        translation_secrets.ref_for("baidu-2"): "secret-2",
    }
    monkeypatch.setattr(translation_secrets, "get", lambda ref: mapping.get(ref, ""))
    seen: list[tuple[str, str]] = []

    def fake(text, entry, label):
        seen.append((entry["id"], entry["appid"]))
        if entry["id"] == "baidu":
            raise translate_api.TranslateApiError("第一个账号额度用完了")
        return "第二个账号的译文"

    monkeypatch.setattr(translate_api, "_translate_baidu", fake)
    config = {"translation": {"providers": [
        {"id": "baidu", "type": "baidu", "appid": "app-1"},
        {"id": "baidu-2", "type": "baidu", "appid": "app-2"},
    ]}}
    assert translate_api.translate_with_api("hello", config) == "第二个账号的译文"
    assert seen == [("baidu", "app-1"), ("baidu-2", "app-2")]
    # 同一家在链上出现两次是合法的（不是去重后的「一家一次」）
    assert translate_api.configured_provider_ids(config) == ["baidu", "baidu"]


def test_legacy_string_providers_are_still_understood(monkeypatch):
    """D92 的字符串列表（+ 顶层编号键）不经 Config 归一也要能跑（旧配置/旧调用）。"""
    _ready_secrets(monkeypatch, "REF_BAIDU")
    monkeypatch.setattr(translate_api, "_translate_baidu", lambda *args, **kwargs: "旧形状译文")
    legacy = {"translation": {"providers": ["baidu"], "baidu_appid": "appid"}}
    assert translate_api.translate_with_api("hello", legacy) == "旧形状译文"


def test_explicit_target_is_passed_to_the_provider(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU")
    labels = []

    def fake(text, data, label):
        labels.append(label)
        return "translated"

    monkeypatch.setattr(translate_api, "_translate_baidu", fake)
    assert translate_api.translate_with_api("hello", _config(), target="English") == "translated"
    assert labels == ["English"]


def test_unknown_target_is_reported_before_any_request(monkeypatch):
    _ready_secrets(monkeypatch, "REF_BAIDU")
    monkeypatch.setattr(
        translate_api, "_translate_baidu",
        lambda *args, **kwargs: pytest.fail("不应发出请求"),
    )
    with pytest.raises(translate_api.TranslateApiError, match="不支持的目标语言"):
        translate_api.translate_with_api("hello", _config(), target="klingon")