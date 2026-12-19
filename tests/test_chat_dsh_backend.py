"""pet/chat/dsh_backend 单测（M2.3 Slice 1）。

覆盖：SSE 帧解析（跨 chunk/CRLF/注释）、事件映射（token/tool/done/error →
delta/StreamEvent/end/fail）、最新用户文本提取、以及 DshProvider 在本地
HTTP 测试服务器上的端到端行为（会话解析缓存、SSE 消费、显式报错、取消）。

DshProvider 契约 = provider 兼容（stream 生成器 yield str / StreamEvent），
ChatService._Worker 零改动切换后端（设计稿 §14.2：不保留本地 provider 回退）。
"""

from __future__ import annotations

import base64
import json
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest

from pet.chat.dsh_backend import (
    DshBackendError,
    DshProvider,
    DshSettings,
    SseFrameParser,
    StreamEvent,
    extract_user_text,
    map_sse_event,
    parse_user_message,
)

PNG_B64 = "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg=="


@pytest.fixture(autouse=True)
def _isolated_secret_store(monkeypatch):
    """凭据存储进程内隔离：真实钥匙串里可能留着本机（或上次运行）的 DSH 口令。

    ``DshSettings.from_dict`` 优先读系统钥匙串，不隔离的话「默认口令为空」这类
    断言在装过凭据的机器上会红——那是环境污染，不是产品行为。
    """
    from pet.chat import models as models_mod

    store: dict[str, str] = {}

    class _MemoryStore:
        def __init__(self, *args, **kwargs):
            pass

        def get(self, ref):
            return store.get(ref, "")

        def set(self, ref, value):
            store[ref] = str(value)
            return True

        def delete(self, ref):
            store.pop(ref, None)
            return True

    monkeypatch.setattr(models_mod, "SecretStore", _MemoryStore)


# ── SseFrameParser：增量帧解析 ──────────────────────────────────────────────

def test_sse_parser_single_chunk():
    parser = SseFrameParser()
    assert parser.feed('event: token\ndata: {"text":"你"}\n\n') == [("token", '{"text":"你"}')]


def test_sse_parser_split_across_chunks():
    parser = SseFrameParser()
    assert parser.feed('event: tok') == []
    assert parser.feed('en\ndata: {"text":"好")') == []
    assert parser.feed("") == []
    assert parser.feed('\n\n') == [("token", '{"text":"好")')]


def test_sse_parser_crlf_and_comments():
    parser = SseFrameParser()
    frames = parser.feed(': ping\r\nevent: done\r\ndata: {"reason":"completed"}\r\n\r\n')
    assert frames == [("done", '{"reason":"completed"}')]


def test_sse_parser_multiple_frames_one_chunk():
    parser = SseFrameParser()
    raw = 'event: token\ndata: {"text":"a"}\n\nevent: token\ndata: {"text":"b"}\n\n'
    assert parser.feed(raw) == [("token", '{"text":"a"}'), ("token", '{"text":"b"}')]


def test_sse_parser_event_default_when_missing():
    parser = SseFrameParser()
    assert parser.feed('data: bare\n\n') == [("message", "bare")]


# ── map_sse_event：事件 → 输出动作 ──────────────────────────────────────────

def test_map_sse_token():
    assert map_sse_event("token", {"text": "你"}) == ("text", "你", None)


def test_map_sse_tool_call_and_result():
    call = map_sse_event("tool", {"phase": "call", "name": "pwsh", "callId": "c1", "arguments": "{}"})
    assert call[0] == "activity" and "pwsh" in call[1] and call[2] == "status"
    result = map_sse_event("tool", {"phase": "result", "callId": "c1", "isError": True})
    assert result[0] == "activity" and "失败" in result[1]


def test_map_sse_done_reasons():
    assert map_sse_event("done", {"reason": "completed", "turn": 3})[0] == "end"
    assert map_sse_event("done", {"reason": "aborted"})[0] == "end"
    assert map_sse_event("done", {"reason": "error"})[0] == "end"


def test_map_sse_error_and_unknown():
    ev = map_sse_event("error", {"code": "turn-watchdog", "message": "超时"})
    assert ev[0] == "fail" and "超时" in ev[1]
    assert map_sse_event("assistant/message", {})[0] == "skip"
    assert map_sse_event("unknown", None)[0] == "skip"


# ── extract_user_text：只发最新一条用户文本（历史留在 DSH） ─────────────────

def test_extract_user_text_last_plain_string():
    messages = [
        {"role": "user", "content": "第一句"},
        {"role": "assistant", "content": "回复"},
        {"role": "user", "content": "第二句"},
    ]
    assert extract_user_text(messages) == "第二句"


def test_extract_user_text_skips_multimodal_and_empty():
    messages = [
        {"role": "user", "content": [{"type": "text", "text": "多模态"}]},
        {"role": "user", "content": "   "},
        {"role": "user", "content": "有效"},
    ]
    assert extract_user_text(messages) == "有效"


def test_extract_user_text_none_when_absent():
    assert extract_user_text([]) is None
    assert extract_user_text([{"role": "assistant", "content": "x"}]) is None


# ── DshSettings：归一化与默认值 ─────────────────────────────────────────────

def test_dsh_settings_defaults_and_roundtrip():
    settings = DshSettings.from_dict({})
    assert settings.enabled is False
    assert settings.base_url == "http://127.0.0.1:3001", "D78：项目默认端口 3001"
    assert settings.entry == "pet-ai"
    assert settings.token == ""
    assert DshSettings.from_dict(settings.to_dict()).to_dict() == settings.to_dict()


def test_blank_base_url_falls_back_to_local_default_at_runtime():
    """4.4.61：配置里 base_url 留空（出厂默认）时，运行时按同机默认地址解析。"""
    settings = DshSettings.from_dict({"base_url": ""})
    assert settings.base_url == "http://127.0.0.1:3001"


def test_dsh_settings_normalizes_url():
    settings = DshSettings.from_dict({"base_url": "http://127.0.0.1:3001/", "entry": "PET-AI"})
    assert settings.base_url == "http://127.0.0.1:3001"
    assert settings.entry == "pet-ai"


def test_dsh_settings_migrates_the_legacy_default_port():
    """D78：存量配置恰为旧默认 ``http://127.0.0.1:3080`` 时一次性迁移到 3001。

    只认旧默认的精确值（含尾斜杠归一后）：显式改过的 host/端口原样保留，不做
    端口级全量改写（3080 仍是上游 `dsh web` 原生默认，用户可能明确要用）。
    """
    assert DshSettings.from_dict(
        {"base_url": "http://127.0.0.1:3080"}).base_url == "http://127.0.0.1:3001"
    assert DshSettings.from_dict(
        {"base_url": "http://127.0.0.1:3080/"}).base_url == "http://127.0.0.1:3001"
    assert DshSettings.from_dict(
        {"base_url": "http://192.168.1.5:3080"}).base_url == "http://192.168.1.5:3080"
    assert DshSettings.from_dict(
        {"base_url": "http://127.0.0.1:38080"}).base_url == "http://127.0.0.1:38080"


# ── 测试 HTTP 服务器：/pet/v1 三路由的最小实现 ──────────────────────────────

class _FakeDshServer:
    """pet 插件 /pet/v1 的最小桩：health / sessions / attachments / messages(SSE)。"""

    def __init__(self):
        self.session_posts = 0
        self.seen_clients: list[str] = []
        self.error_frame = False
        self.abort_after_first_token = False
        self.attachment_posts: list[dict] = []  # M3.2：附件上传请求体记录
        self.attachments_fail = False
        self.last_message_body: dict | None = None
        self.history_rows: list[dict] | None = None  # M3.2：历史投影桩覆盖
        self.voice_posts: list[dict] = []  # M3.3：语音输入请求体记录
        self.voice_status = 200  # M3.3：/voice 的 HTTP 状态桩（502/403/422 → 显式报错）
        self.voice_code = "stt-failed"
        self.voice_message = "STT 全链失败：openai-chat-audio: 401"
        # D110：映射指向的 DSH 会话已经不存在（插件不校验）→ /voice 500 not found
        self.voice_missing_once = False
        self.reset_done = False
        self.reset_ok = True
        self.confirm_code = "123456"
        self.admin_calls: list[dict] = []
        self.session_id = "session-stub-1"
        # D80：/pet/v1/sessions 回传的会话标题（旧插件无此字段 = None）
        self.session_title: str | None = "鲸鱼娘｜default｜桌宠·对话"
        # R26：主动唤醒取件桩（/pet/v1/proactive/claim）；claim_missing = 旧版插件没有该端点
        self.claim_posts = 0
        self.claim_payload: dict = {"ok": True, "enabled": False, "items": []}
        self.claim_missing = False
        self._server = ThreadingHTTPServer(("127.0.0.1", 0), self._make_handler())
        self._thread = threading.Thread(target=self._server.serve_forever, daemon=True)
        self._thread.start()

    @property
    def url(self) -> str:
        return f"http://127.0.0.1:{self._server.server_address[1]}"

    def stop(self):
        self._server.shutdown()
        self._server.server_close()

    def _make_handler(self):
        outer = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *args):
                pass

            def _json(self, payload, status=200):
                body = json.dumps(payload).encode("utf-8")
                self.send_response(status)
                self.send_header("content-type", "application/json")
                self.send_header("content-length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)

            def do_GET(self):
                if self.path == "/pet/v1/health":
                    self._json({"ok": True, "plugin": "dsh-pet-suite", "coreReady": True})
                    return
                if "/messages" in self.path and "/sessions/" in self.path:
                    # 倒序游标分页桩：对话面 3 行 + tool 行 + 空 assistant 行（投影应跳过）
                    from urllib.parse import parse_qs, urlparse

                    params = parse_qs(urlparse(self.path).query)
                    before = int(params.get("before", ["0"])[0] or 0)
                    rows = outer.history_rows if outer.history_rows is not None else [
                        {"seq": 5, "time": 3, "role": "assistant", "text": "回复乙"},
                        {"seq": 4, "time": 2, "role": "tool", "text": "工具结果"},
                        {"seq": 3, "time": 2, "role": "assistant", "text": ""},
                        {"seq": 2, "time": 2, "role": "assistant", "text": "回复甲"},
                        {"seq": 1, "time": 1, "role": "user", "text": "提问甲"},
                    ]
                    if before:
                        rows = [r for r in rows if r["seq"] < before]
                    self._json({"ok": True, "messages": rows})
                    return
                self._json({"ok": False}, status=404)

            def do_POST(self):
                length = int(self.headers.get("content-length") or 0)
                raw = self.rfile.read(length) if length else b"{}"
                auth = self.headers.get("authorization") or ""
                if auth != "Bearer whale-dev-token":
                    self._json({"ok": False, "error": {"code": "unauthorized", "message": "需要 token"}}, status=401)
                    return
                if self.path == "/pet/v1/sessions":
                    outer.session_posts += 1
                    payload = {"ok": True, "sessionId": outer.session_id, "created": False}
                    if outer.session_title is not None:
                        payload["title"] = outer.session_title
                    self._json(payload)
                    return
                if self.path.endswith("/attachments"):
                    body = json.loads(raw.decode("utf-8") or "{}")
                    outer.attachment_posts.append(body)
                    if outer.attachments_fail:
                        self._json(
                            {"ok": False, "error": {"code": "attachment-save-failed", "message": "存储不可用"}},
                            status=500,
                        )
                        return
                    self._json({
                        "ok": True,
                        "kind": body.get("kind") or "image",
                        "attachment": {
                            "attachmentId": "sha256:stub-" + str(len(outer.attachment_posts)),
                            "mediaType": body.get("kind") and "image/png" or None,
                            "width": 1,
                            "height": 1,
                            "bytes": 70,
                            "name": body.get("name") or "stub.png",
                        },
                    })
                    return
                if self.path.endswith("/messages"):
                    outer.seen_clients.append(auth)
                    body = json.loads(raw.decode("utf-8") or "{}")
                    outer.last_message_body = body
                    if not body.get("text") or not body.get("client_msg_id"):
                        self._json({"ok": False, "error": {"code": "missing-text", "message": "缺字段"}}, status=400)
                        return
                    self.send_response(200)
                    self.send_header("content-type", "text/event-stream")
                    self.send_header("connection", "close")
                    self.end_headers()
                    frames = [
                        ("token", {"text": "你好"}),
                        ("tool", {"phase": "call", "name": "memory", "callId": "c1"}),
                    ]
                    if not outer.abort_after_first_token:
                        frames += [("token", {"text": "呀"}), ("tool", {"phase": "result", "callId": "c1", "isError": False})]
                    else:
                        frames = frames[:1]
                    if outer.error_frame:
                        frames = [("error", {"code": "turn-watchdog", "message": "看门狗超时"})]
                    for name, data in frames:
                        self.wfile.write(f"event: {name}\ndata: {json.dumps(data, ensure_ascii=False)}\n\n".encode("utf-8"))
                        self.wfile.flush()
                    if not outer.abort_after_first_token:
                        self.wfile.write(f"event: done\ndata: {json.dumps({'reason': 'completed', 'turn': 1})}\n\n".encode("utf-8"))
                        self.wfile.flush()
                    return
                if self.path.endswith("/voice"):
                    # M3.3：语音输入路由桩——事件面与 /messages 完全同构（D17 契约）
                    outer.voice_posts.append(json.loads(raw.decode("utf-8") or "{}"))
                    if outer.voice_missing_once and not outer.reset_done:
                        self._json(
                            {"ok": False,
                             "error": {"code": "prompt-failed",
                                       "message": "session \"session-dead\" not found"}},
                            status=500,
                        )
                        return
                    if outer.voice_status != 200:
                        self._json(
                            {"ok": False,
                             "error": {"code": outer.voice_code, "message": outer.voice_message}},
                            status=outer.voice_status,
                        )
                        return
                    if outer.error_frame:
                        self.send_response(200)
                        self.send_header("content-type", "text/event-stream")
                        self.send_header("connection", "close")
                        self.end_headers()
                        self.wfile.write("event: error\ndata: {\"code\":\"stt-empty\",\"message\":\"未识别到语音内容\"}\n\n".encode("utf-8"))
                        self.wfile.flush()
                        return
                    self.send_response(200)
                    self.send_header("content-type", "text/event-stream")
                    self.send_header("connection", "close")
                    self.end_headers()
                    frames = [("token", {"text": "你好呀"})]
                    if not outer.abort_after_first_token:
                        frames.append(("done", {"reason": "completed"}))
                    for name, data in frames:
                        self.wfile.write(f"event: {name}\ndata: {json.dumps(data, ensure_ascii=False)}\n\n".encode("utf-8"))
                        self.wfile.flush()
                    return
                if self.path == "/pet/v1/admin/bindings":
                    body = json.loads(raw.decode("utf-8") or "{}")
                    outer.admin_calls.append(body)
                    if not body.get("confirmCode"):
                        self._json(
                            {"ok": False, "code": "confirm-required",
                             "confirmCode": outer.confirm_code,
                             "error": "高危操作需要二次确认（60 秒内带码重发）"},
                            status=409,
                        )
                        return
                    if not outer.reset_ok or body.get("confirmCode") != outer.confirm_code:
                        self._json({"ok": False, "error": "确认码无效或已超时"}, status=400)
                        return
                    outer.reset_done = True
                    outer.session_id = "session-stub-2"
                    self._json({"ok": True, "note": "入口会话已重置"})
                    return
                if self.path == "/pet/v1/proactive/claim":
                    if outer.claim_missing:
                        self._json({"ok": False}, status=404)
                        return
                    outer.claim_posts += 1
                    self._json(outer.claim_payload)
                    return
                self._json({"ok": False}, status=404)

        return Handler


@pytest.fixture()
def dsh_server():
    server = _FakeDshServer()
    yield server
    server.stop()


def _provider(server: _FakeDshServer, **overrides) -> DshProvider:
    settings = DshSettings.from_dict({"enabled": True, "base_url": server.url, "token": "whale-dev-token", **overrides})
    return DshProvider(settings)


def test_dsh_provider_stream_end_to_end(dsh_server):
    provider = _provider(dsh_server)
    out = list(provider.stream([{"role": "user", "content": "打个招呼"}], None, threading.Event()))
    texts = [x for x in out if isinstance(x, str)]
    activities = [x for x in out if isinstance(x, StreamEvent)]
    assert texts == ["你好", "呀"]
    assert len(activities) == 2  # tool call + result
    assert dsh_server.session_posts == 1  # 会话解析缓存：一次


def test_dsh_provider_reuses_session_cache(dsh_server):
    provider = _provider(dsh_server)
    list(provider.stream([{"role": "user", "content": "一"}], None, threading.Event()))
    list(provider.stream([{"role": "user", "content": "二"}], None, threading.Event()))
    assert dsh_server.session_posts == 1


# ── D80：会话标题（插件回传 → provider 记忆，供聊天窗头部与 DSH 一致） ──────


def test_dsh_provider_parses_session_title(dsh_server):
    provider = _provider(dsh_server)
    assert provider.session_title() == ""  # 未解析前为空
    provider.resolve_session()
    assert provider.session_title() == "鲸鱼娘｜default｜桌宠·对话"


def test_dsh_provider_title_refreshes_on_force_resolve_only(dsh_server):
    provider = _provider(dsh_server)
    provider.resolve_session()
    dsh_server.session_title = "用户在 DSH 里改的名字"
    # 缓存命中不再打网络：标题保持上次值
    assert provider.resolve_session() == "session-stub-1"
    assert provider.session_title() == "鲸鱼娘｜default｜桌宠·对话"
    provider.resolve_session(force=True)
    assert provider.session_title() == "用户在 DSH 里改的名字"


def test_dsh_provider_missing_title_keeps_previous_value(dsh_server):
    provider = _provider(dsh_server)
    provider.resolve_session()
    dsh_server.session_title = None  # 旧插件：响应不带 title
    provider.resolve_session(force=True)
    assert provider.session_title() == "鲸鱼娘｜default｜桌宠·对话"


# ── M3.2：多模态接缝（data-URL → 附件上传 → 引用随 messages） ────────────────


def test_parse_user_message_string_and_blocks():
    assert parse_user_message("纯文本") == ("纯文本", [])
    text, images = parse_user_message([
        {"type": "text", "text": "看看这个"},
        {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{PNG_B64}"}},
    ])
    assert text == "看看这个"
    assert len(images) == 1
    mime, data = images[0]
    assert mime == "image/png"
    assert isinstance(data, bytes) and len(data) > 0


def test_parse_user_message_skips_non_image_and_broken_urls():
    text, images = parse_user_message([
        {"type": "text", "text": "a"},
        {"type": "image_url", "image_url": {"url": "data:application/pdf;base64,AAAA"}},  # 非图片
        {"type": "image_url", "image_url": {"url": "http://example.com/x.png"}},  # 非 data URL
        {"type": "image_url"},  # 异形
        "裸字符串块",
    ])
    assert text == "a\n裸字符串块"
    assert images == []


def test_parse_user_message_empty():
    assert parse_user_message(None) == ("", [])
    assert parse_user_message([]) == ("", [])


def test_extract_user_text_reads_block_content():
    # 多模态消息（content 为块数组）里的文本也要能取到——否则带图消息在 DSH
    # 模式下报"没有可发送的用户文本"
    messages = [
        {"role": "user", "content": [{"type": "text", "text": "块里的文本"}, {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{PNG_B64}"}}]},
    ]
    assert extract_user_text(messages) == "块里的文本"


def test_dsh_provider_stream_with_image_uploads_and_references(dsh_server):
    provider = _provider(dsh_server)
    messages = [{
        "role": "user",
        "content": [
            {"type": "text", "text": "看看这张图"},
            {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{PNG_B64}"}},
        ],
    }]
    out = list(provider.stream(messages, None, threading.Event()))
    texts = [x for x in out if isinstance(x, str)]
    assert texts == ["你好", "呀"]
    # 上传一次（M3.1 协议：{kind, data, name?}）+ 引用随 messages 直通
    assert len(dsh_server.attachment_posts) == 1
    upload = dsh_server.attachment_posts[0]
    assert upload["kind"] == "image"
    assert upload["name"] == "image.png"
    body = dsh_server.last_message_body
    assert body["text"] == "看看这张图"
    refs = body.get("attachments") or []
    assert len(refs) == 1
    assert refs[0]["kind"] == "image"
    assert refs[0]["attachment"]["attachmentId"].startswith("sha256:stub-")


def test_dsh_provider_stream_image_upload_failure_is_explicit(dsh_server):
    dsh_server.attachments_fail = True
    provider = _provider(dsh_server)
    messages = [{
        "role": "user",
        "content": [
            {"type": "text", "text": "看看这张图"},
            {"type": "image_url", "image_url": {"url": f"data:image/png;base64,{PNG_B64}"}},
        ],
    }]
    with pytest.raises(DshBackendError):
        list(provider.stream(messages, None, threading.Event()))


def test_dsh_provider_fetch_history_renders_attachment_rows(dsh_server):
    # M3.1 消息投影实证：带图 user 行 text 为空 + attachments/attachmentNames 计名
    dsh_server.history_rows = [
        {"seq": 4, "time": 3, "role": "assistant", "text": "回复", "attachments": 1},
        {"seq": 3, "time": 2, "role": "user", "text": "", "attachments": 1, "attachmentNames": ["pet-1x1.png"]},
        {"seq": 2, "time": 1, "role": "user", "text": "带图提问", "attachments": 1, "attachmentNames": ["shot.png"]},
        {"seq": 1, "time": 0, "role": "user", "text": ""},
    ]
    provider = _provider(dsh_server)
    rows = provider.fetch_history()
    assert [r["text"] for r in rows] == [
        "回复",
        "[图片 pet-1x1.png]",       # 纯图行：占位渲染，不跳过
        "带图提问\n[图片 shot.png]",  # 文图混排：占位追加
    ]


def test_dsh_provider_aborts_before_done_raises(dsh_server):
    # done 帧缺失即断流（非取消路径）→ 显式报错（红线 7），绝不静默当完成
    provider = _provider(dsh_server)
    dsh_server.abort_after_first_token = True
    with pytest.raises(DshBackendError, match="中断"):
        list(provider.stream([{"role": "user", "content": "x"}], None, threading.Event()))


def test_dsh_provider_error_event_raises(dsh_server):
    provider = _provider(dsh_server)
    dsh_server.error_frame = True
    with pytest.raises(DshBackendError, match="看门狗超时"):
        list(provider.stream([{"role": "user", "content": "x"}], None, threading.Event()))


def test_dsh_provider_cancel_stops_stream(dsh_server):
    provider = _provider(dsh_server)
    cancel = threading.Event()
    cancel.set()
    out = list(provider.stream([{"role": "user", "content": "x"}], None, cancel))
    assert out == []


def test_dsh_provider_requires_text(dsh_server):
    provider = _provider(dsh_server)
    with pytest.raises(DshBackendError, match="没有可发送"):
        list(provider.stream([{"role": "assistant", "content": "x"}], None, threading.Event()))


def test_dsh_provider_sends_auth_and_payload(dsh_server):
    provider = DshProvider(DshSettings.from_dict({"enabled": True, "base_url": dsh_server.url, "token": "wrong"}))
    with pytest.raises(DshBackendError):
        list(provider.stream([{"role": "user", "content": "x"}], None, threading.Event()))
    ok = _provider(dsh_server)
    list(ok.stream([{"role": "user", "content": "有效载荷"}], None, threading.Event()))
    assert ok.last_client_msg_id  # 幂等键已生成


def test_chat_settings_dsh_roundtrip():
    from pet.chat.models import ChatSettings

    raw = ChatSettings.defaults().to_dict()
    assert raw['dsh']['enabled'] is False
    raw['dsh'] = {'enabled': True, 'base_url': 'http://127.0.0.1:9999/', 'token': 't1', 'entry': 'PET-FILES'}
    settings = ChatSettings.from_dict(raw)
    assert settings.dsh.enabled is True
    assert settings.dsh.base_url == 'http://127.0.0.1:9999'
    assert settings.dsh.entry == 'pet-files'
    assert ChatSettings.from_dict(settings.to_dict()).dsh == settings.dsh


def test_chat_provider_for_can_target_another_entry():
    """D126：文件解读固定走 pet-files 入口——后端按入口覆盖构造，原配置不被改写。"""
    from pet.chat.dsh_backend import DshNotEnabledProvider, chat_provider_for
    from pet.chat.models import ChatSettings

    on = ChatSettings.defaults()
    on.dsh = DshSettings(enabled=True, entry="pet-ai")
    provider = chat_provider_for(on, entry="pet-files")
    assert provider.settings.entry == "pet-files"
    assert on.dsh.entry == "pet-ai", "覆盖的是副本，不动原配置"
    # 未连接时仍是无条件报错的后端（入口覆盖不该绕过能力闸门）
    off = ChatSettings.defaults()
    assert isinstance(chat_provider_for(off, entry="pet-files"), DshNotEnabledProvider)


def test_chat_provider_for_switches_backend():
    """DSH 已启用 → DshProvider；未启用 → 占位后端（D124：桌宠没有本地 provider 可回退）。"""
    from pet.chat.models import ChatSettings
    from pet.chat.dsh_backend import DshNotEnabledProvider, chat_provider_for, dsh_settings_if_enabled

    local = ChatSettings.defaults()
    assert isinstance(chat_provider_for(local), DshNotEnabledProvider)
    assert dsh_settings_if_enabled(local) is None
    dsh_on = ChatSettings.defaults()
    dsh_on.dsh = DshSettings(enabled=True)
    assert isinstance(chat_provider_for(dsh_on), DshProvider)
    assert dsh_settings_if_enabled(dsh_on) is dsh_on.dsh


def test_not_enabled_provider_fails_explicitly_without_touching_the_network():
    """未启用 DSH 时占位后端一开口就报「还没连接 DSH」（红线 7），不发任何请求。"""
    from pet.chat.dsh_backend import DSH_NOT_ENABLED_MESSAGE, DshNotEnabledProvider

    provider = DshNotEnabledProvider()
    with pytest.raises(DshBackendError) as exc:
        list(provider.stream([{"role": "user", "content": "hi"}], None, threading.Event()))
    assert str(exc.value) == DSH_NOT_ENABLED_MESSAGE
    assert "DSH 连接" in DSH_NOT_ENABLED_MESSAGE


def test_dsh_provider_fetch_history_projects_surface(dsh_server):
    provider = _provider(dsh_server)
    rows = provider.fetch_history("session-stub-1", limit=50)
    assert [(r["role"], r["text"]) for r in rows] == [
        ("assistant", "回复乙"),
        ("assistant", "回复甲"),
        ("user", "提问甲"),
    ]
    assert rows[-1]["seq"] == 1 and rows[0]["time"] == 3
    before_rows = provider.fetch_history("session-stub-1", before=2)
    assert [r["seq"] for r in before_rows] == [1]


def test_dsh_provider_fetch_history_via_resolve(dsh_server):
    provider = _provider(dsh_server)
    rows = provider.fetch_history()  # 不传 session_id → 走 resolve 缓存
    assert [r["text"] for r in rows] == ["回复乙", "回复甲", "提问甲"]
    assert dsh_server.session_posts == 1


# ── send_voice：语音输入（M3.3，D17） ───────────────────────────────────────

def test_dsh_provider_send_voice_end_to_end(dsh_server):
    provider = _provider(dsh_server)
    out = list(provider.send_voice(b"RIFFfake-audio", None, threading.Event()))
    texts = [x for x in out if isinstance(x, str)]
    assert "".join(texts) == "你好呀"
    body = dsh_server.voice_posts[-1]
    assert body["audio"] == "UklGRmZha2UtYXVkaW8="
    assert body["client_msg_id"].startswith("pet-")
    assert "screenshot" not in body, "无截图时不得带空字段"


def test_dsh_provider_send_voice_with_screenshot(dsh_server):
    provider = _provider(dsh_server)
    shot = b"\x89PNG-fake-screen"
    out = list(provider.send_voice(b"RIFFfake", shot, threading.Event()))
    assert "".join(x for x in out if isinstance(x, str)) == "你好呀"
    body = dsh_server.voice_posts[-1]
    assert body["screenshot"] == base64.b64encode(shot).decode("ascii")
    assert body["client_msg_id"].startswith("pet-")


def test_dsh_provider_send_voice_http_error_surfaces_detail(dsh_server):
    dsh_server.voice_status = 502
    dsh_server.voice_code = "stt-failed"
    dsh_server.voice_message = "STT 全链失败：openai-chat-audio: 401"
    provider = _provider(dsh_server)
    with pytest.raises(DshBackendError, match="stt-failed"):
        list(provider.send_voice(b"RIFFfake", None, threading.Event()))


def test_dsh_provider_send_voice_sse_error_frame_raises(dsh_server):
    dsh_server.error_frame = True
    provider = _provider(dsh_server)
    with pytest.raises(DshBackendError, match="stt-empty"):
        list(provider.send_voice(b"RIFFfake", None, threading.Event()))


def test_dsh_provider_send_voice_empty_audio_rejected_locally(dsh_server):
    provider = _provider(dsh_server)
    with pytest.raises(DshBackendError, match="音频为空"):
        list(provider.send_voice(b"", None, threading.Event()))
    assert dsh_server.voice_posts == [], "空音频不许出网"


def test_dsh_provider_send_voice_screenshot_only_omits_audio_field(dsh_server):
    """没录音的「截图并发送」：只带 screenshot，不带 audio 键（2026-12-19）。"""
    provider = _provider(dsh_server)
    shot = b"\x89PNG-fake-screen"
    out = list(provider.send_voice(b"", shot, threading.Event()))
    assert "".join(x for x in out if isinstance(x, str)) == "你好呀"
    body = dsh_server.voice_posts[-1]
    assert "audio" not in body, "无音频时不得带空 audio 字段"
    assert body["screenshot"] == base64.b64encode(shot).decode("ascii")


def test_dsh_provider_send_voice_broken_stream_raises(dsh_server):
    """断流（无 done 帧）必须显式报错（红线 7）。"""
    dsh_server.abort_after_first_token = True
    dsh_server.error_frame = False
    provider = _provider(dsh_server)
    with pytest.raises(DshBackendError, match="SSE 流中断"):
        list(provider.send_voice(b"RIFFfake", None, threading.Event()))


def test_send_voice_resets_dead_session_and_retries(dsh_server):
    """映射指向的 DSH 会话已不存在：重置入口会话（两段式）后重试一次。

    用户实测：建新档后语音一直失败，必须打开一次聊天窗才恢复——根因是插件
    映射不校验会话是否还在，桌宠拿着死 id 一直 500（prompt-failed: not found）。
    """
    dsh_server.voice_missing_once = True
    provider = _provider(dsh_server)

    out = list(provider.send_voice(b"RIFFfake", None, threading.Event()))

    assert "".join(x for x in out if isinstance(x, str)) == "你好呀"
    # 第一次带码申请 + 第二次带码确认
    assert [call.get("op") for call in dsh_server.admin_calls] == ["forget-session", "forget-session"]
    assert dsh_server.admin_calls[1].get("confirmCode") == dsh_server.confirm_code
    assert len(dsh_server.voice_posts) == 2, "重置后必须真的重发一次"
    assert dsh_server.session_posts == 2, "重置后要重新解析（拿新会话 id）"


def test_send_voice_keeps_original_error_when_reset_fails(dsh_server):
    """重置失败不吞原始错误：用户仍能看到「会话不存在」的真相（红线 7）。"""
    dsh_server.voice_missing_once = True
    dsh_server.reset_ok = False
    provider = _provider(dsh_server)

    with pytest.raises(DshBackendError, match="not found"):
        list(provider.send_voice(b"RIFFfake", None, threading.Event()))
    assert len(dsh_server.voice_posts) == 1, "重置失败不该盲目重发"


def test_send_voice_does_not_reset_on_ordinary_failure(dsh_server):
    """普通 5xx（STT 挂了）不是死映射：不许顺手把入口会话重置掉。"""
    dsh_server.voice_status = 502
    provider = _provider(dsh_server)

    with pytest.raises(DshBackendError, match="stt-failed"):
        list(provider.send_voice(b"RIFFfake", None, threading.Event()))
    assert dsh_server.admin_calls == []


# ── R26：主动唤醒取件（POST /pet/v1/proactive/claim）────────────────────────


def test_claim_proactive_returns_items_and_enabled_flag(dsh_server):
    """取件：items 原样带回（非字典项丢弃），enabled 决定桌宠快/慢轮询。"""
    dsh_server.claim_payload = {
        "ok": True,
        "enabled": True,
        "time": 0,
        "items": [
            {"id": "a", "entry": "pet-ai", "slotId": "default", "text": "早呀"},
            "不是字典的脏项",
        ],
    }
    provider = _provider(dsh_server)
    assert provider.claim_proactive() == {
        "enabled": True,
        "items": [{"id": "a", "entry": "pet-ai", "slotId": "default", "text": "早呀"}],
    }
    assert dsh_server.claim_posts == 1


def test_claim_proactive_404_means_plugin_endpoint_absent(dsh_server):
    """旧版插件没有这个端点 = HTTP 404 → 当作没开，不抛错（桌宠升级先于插件时不报故障）。"""
    dsh_server.claim_missing = True
    provider = _provider(dsh_server)
    assert provider.claim_proactive() == {"enabled": False, "items": []}


def test_claim_proactive_empty_payload_shape(dsh_server):
    dsh_server.claim_payload = {"ok": True}
    provider = _provider(dsh_server)
    assert provider.claim_proactive() == {"enabled": False, "items": []}, "缺 enabled/items 键 = 没开、没货"
