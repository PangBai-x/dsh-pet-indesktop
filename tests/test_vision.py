# -*- coding: utf-8 -*-
"""看看屏幕：视觉模型推导 + 截图存档。"""

from pet.chat.models import ProviderConfig
from pet.vision import resolve_vision_model


def _p(model, **kw):
    raw = {'model': model}
    raw.update(kw)
    return ProviderConfig.from_dict('test', raw)


def test_deepseek_flash_maps_to_preview_vision():
    assert resolve_vision_model(_p('deepseek-v4-flash')) == 'deepseek-v4-flash-vision-exp'


def test_other_deepseek_models_use_default_vision():
    assert resolve_vision_model(_p('deepseek-v4-pro')) == 'deepseek-v4-flash-vision-exp'


def test_already_vision_model_passes_through():
    assert resolve_vision_model(_p('deepseek-v4-flash-vision-exp')) == 'deepseek-v4-flash-vision-exp'


def test_multimodal_chat_model_used_as_is():
    assert resolve_vision_model(_p('kimi-k3')) == 'kimi-k3'


def test_d83_legacy_vision_overrides_are_ignored():
    """D83：桌宠本地视觉兜底恒跟随聊天模型；旧 vision_* 字段仅兼容往返，不参与解析。"""
    p = _p('deepseek-v4-flash', vision_same_as_chat=False, vision_model='my-vl-model')
    assert resolve_vision_model(p) == 'deepseek-v4-flash-vision-exp'
    p2 = _p('kimi-k3', vision_same_as_chat=False, vision_model='glm-4.6v-flash')
    assert resolve_vision_model(p2) == 'kimi-k3'


def test_capture_screen_bytes_in_memory(tmp_path):
    import os
    if os.environ.get('QT_QPA_PLATFORM') == 'offscreen':
        import pytest
        pytest.skip('无显示环境下不截屏')
    from pet.vision import capture_screen_bytes
    data = capture_screen_bytes()
    assert isinstance(data, bytes) and data[:2] == b'\xff\xd8'  # JPEG SOI
    from PIL import Image
    import io
    with Image.open(io.BytesIO(data)) as img:
        assert max(img.size) <= 768
    # 铁律：截图不落盘——调用后目标目录不得出现任何截图文件
    assert not list(tmp_path.glob('screen-*.jpg'))


def test_endpoint_glm_v4_base():
    from pet.chat.providers import normalize_chat_endpoint
    assert normalize_chat_endpoint('https://open.bigmodel.cn/api/paas/v4') == \
        'https://open.bigmodel.cn/api/paas/v4/chat/completions'


def test_endpoint_openai_v1_base():
    from pet.chat.providers import normalize_chat_endpoint
    assert normalize_chat_endpoint('https://api.openai.com/v1') == \
        'https://api.openai.com/v1/chat/completions'


def test_endpoint_full_url_passthrough():
    from pet.chat.providers import normalize_chat_endpoint
    assert normalize_chat_endpoint('https://api.deepseek.com/v1/chat/completions') == \
        'https://api.deepseek.com/v1/chat/completions'


def test_endpoint_bare_host_appends_default_path():
    from pet.chat.providers import normalize_chat_endpoint
    assert normalize_chat_endpoint('https://api.deepseek.com') == \
        'https://api.deepseek.com/v1/chat/completions'


def test_vision_overrides_always_ignored_d83():
    """D83：本地兜底恒用聊天端点/凭据，旧 vision_* 覆盖一律不参与请求。"""
    import inspect
    from pet import vision
    src = inspect.getsource(vision._post_vision_request)
    assert 'vision_same_as_chat' not in src
    assert 'base_url = p.base_url' in src
    assert 'api_key = p.api_key' in src


class _FakeResponse:
    def __init__(self, payload):
        self._payload = payload
    def __enter__(self):
        return self
    def __exit__(self, *args):
        return False
    def read(self, *args):
        import json
        return json.dumps(self._payload).encode('utf-8')


def test_legacy_vision_fields_never_divert_chat_key(monkeypatch):
    """D83：旧独立端点/空视觉 Key 不得把聊天 Key 带去别的厂商；本地兜底恒走聊天面。"""
    from pet import vision
    from pet.chat.models import ProviderConfig

    captured = {}
    monkeypatch.setattr("urllib.request.urlopen", lambda req, **kw: captured.update(
        url=req.full_url, headers=dict(req.header_items()),
    ) or _FakeResponse({"choices": [{"message": {"content": "好"}, "finish_reason": "stop"}]}))

    p = ProviderConfig.from_dict("test", {
        "model": "deepseek-v4-flash",
        "api_key": "sk-chat-secret",
        "vision_same_as_chat": False,
        "vision_base_url": "https://open.bigmodel.cn/api/paas/v4",
        "vision_api_key": "",
        "vision_api_key_ref": "",
    })
    assert vision._post_vision_request(b"fake-jpeg", "code.exe | t", "sys", p) == "好"
    assert captured["url"].startswith("https://api.deepseek.com/"), "旧视觉地址不参与组包"
    assert captured["headers"].get("Authorization") == "Bearer sk-chat-secret"


def test_legacy_vision_key_never_replaces_chat_key(monkeypatch):
    """D83：旧视觉 Key 仅兼容往返，不参与鉴权；本地兜底仍用聊天 Key。"""
    from pet import vision
    from pet.chat.models import ProviderConfig

    called_with = {}

    def fake_urlopen(req, timeout=None, context=None):
        called_with["url"] = req.full_url
        called_with["headers"] = dict(req.header_items())
        return _FakeResponse({"choices": [{"message": {"content": "好呀"}, "finish_reason": "stop"}]})

    monkeypatch.setattr("urllib.request.urlopen", fake_urlopen)

    p = ProviderConfig.from_dict("test", {
        "model": "deepseek-v4-flash",
        "api_key": "sk-chat-secret",
        "vision_same_as_chat": False,
        "vision_base_url": "https://open.bigmodel.cn/api/paas/v4",
        "vision_api_key": "sk-vision-secret",
    })
    reply = vision._post_vision_request(b"fake-jpeg", "code.exe | t", "sys", p)
    assert reply == "好呀"
    assert called_with["url"] == "https://api.deepseek.com/v1/chat/completions"
    auth = called_with["headers"].get("Authorization")
    assert called_with["headers"].get("User-agent", "").startswith("Mozilla/")
    assert auth == "Bearer sk-chat-secret"
    assert "sk-vision-secret" not in str(auth)


def test_vision_request_includes_self_recognition_hint(monkeypatch):
    """视觉请求 user 文本应携带自我识别提示（认出截图里的桌宠是自己）。"""
    import json
    from pet import vision
    from pet.chat.models import ProviderConfig

    captured = {}

    def fake_urlopen(req, timeout=None, context=None):
        captured["body"] = json.loads(req.data.decode("utf-8"))
        return _FakeResponse({"choices": [{"message": {"content": "好"}, "finish_reason": "stop"}]})

    monkeypatch.setattr("urllib.request.urlopen", fake_urlopen)
    p = ProviderConfig.from_dict("test", {"model": "deepseek-v4-flash", "api_key": "sk-x"})
    vision._post_vision_request(b"fake-jpeg", "code.exe | t", "sys", p, pet_name="大肥鱼")
    user_msg = captured["body"]["messages"][1]["content"][0]["text"]
    assert "那就是你自己「大肥鱼」" in user_msg
    # 系统提示词不被污染：提示只加在 user 文本里
    assert captured["body"]["messages"][0]["content"] == "sys"


def test_look_worker_receives_snapshot_and_does_not_mutate_shared_config(monkeypatch):
    """回归测试：看看屏幕 worker 接收快照，不改写主线程 ProviderConfig 共享对象。"""
    from pet.chat.models import ProviderConfig, ChatSettings
    from pet.window import PetWindow
    from pet.config import Config
    from types import SimpleNamespace

    shared_provider = ProviderConfig.from_dict("test-p", {
        "model": "deepseek-v4-flash",
        "api_key": "unresolved_or_empty",
    })
    shared_settings = ChatSettings(providers={"test-p": shared_provider}, active_provider="test-p")

    win = PetWindow.__new__(PetWindow)
    win.cfg = SimpleNamespace(
        chat_settings=lambda: shared_settings,
        resolve_api_key=lambda p: "sk-resolved-secret",
        get=lambda k, d=None: d,
        # Config.character_display_name：用户别名优先（回归：识屏链路曾直取默认名）
        character_display_name=lambda cid: "小鲸鱼",
    )
    win._last_look_ts = 0.0
    win._look_busy = False
    bubbles = []
    win.show_bubble = lambda msg, *a, **k: bubbles.append(msg)
    threads = []
    monkeypatch.setattr("threading.Thread", lambda **kwargs: SimpleNamespace(start=lambda: threads.append(kwargs)))

    win._on_look_screen()

    assert len(threads) == 1
    passed_args = threads[0]["args"]
    # D81：四个位置参数——provider 快照 / 系统提示 / 角色名 / DSH 连接（本用例为 None）
    passed_provider, passed_system_prompt, passed_pet_name, passed_dsh = passed_args
    assert passed_dsh is None  # DSH 未启用 → 仍走本地视觉
    # 传递给 worker 的 provider 是快照，含有已解析的 key
    assert passed_provider.api_key == "sk-resolved-secret"
    assert passed_provider is not shared_provider
    # 自我识别提示用别名解析后的角色名
    assert passed_pet_name == "小鲸鱼"
    # 共享对象未被污染改写
    assert shared_provider.api_key == "unresolved_or_empty"


def test_post_vision_messages_keeps_endpoint_and_messages(monkeypatch):
    """messages 自带入口（截图问答多轮浮窗）与单轮共用同一条本地兜底路径：
    D83 后恒走聊天端点/凭据；旧视觉 Key 为空也不再拦请求，组好的 messages 原样发出。
    """
    import json

    from pet import vision
    from pet.chat.models import ProviderConfig

    captured = {}

    def fake_urlopen(req, timeout=None, context=None):
        captured["url"] = req.full_url
        captured["headers"] = dict(req.header_items())
        captured["body"] = json.loads(req.data.decode("utf-8"))
        return _FakeResponse(
            {"choices": [{"message": {"content": "像是日报模板"}, "finish_reason": "stop"}]})

    monkeypatch.setattr("urllib.request.urlopen", fake_urlopen)

    messages = [
        {"role": "system", "content": "人设台词"},
        {"role": "user", "content": [
            {"type": "text", "text": "这是什么？"},
            {"type": "image_url", "image_url": {"url": "data:image/jpeg;base64,AAAA"}},
        ]},
    ]
    p = ProviderConfig.from_dict("test", {
        "model": "deepseek-v4-flash",
        "api_key": "sk-chat-secret",
        "vision_same_as_chat": False,
        "vision_base_url": "https://open.bigmodel.cn/api/paas/v4",
        "vision_api_key": "sk-vision-secret",
    })

    assert vision.post_vision_messages(messages, p) == "像是日报模板"
    assert captured["url"] == "https://api.deepseek.com/v1/chat/completions"
    assert captured["headers"].get("Authorization") == "Bearer sk-chat-secret"
    assert captured["body"]["messages"] == messages, "调用方组好的整条 messages 必须原样发出"
    assert captured["body"]["stream"] is False

