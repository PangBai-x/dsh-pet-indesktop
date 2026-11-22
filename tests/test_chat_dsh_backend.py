"""pet/chat/dsh_backend 单测（M2.3 Slice 1）。

覆盖：SSE 帧解析（跨 chunk/CRLF/注释）、事件映射（token/tool/done/error →
delta/StreamEvent/end/fail）、最新用户文本提取、以及 DshProvider 在本地
HTTP 测试服务器上的端到端行为（会话解析缓存、SSE 消费、显式报错、取消）。

DshProvider 契约 = provider 兼容（stream 生成器 yield str / StreamEvent），
ChatService._Worker 零改动切换后端（设计稿 §14.2：不保留本地 provider 回退）。
"""

from __future__ import annotations

import json
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

import pytest

from pet.chat.dsh_backend import (
    DshBackendError,
    DshProvider,
    DshSettings,
    SseFrameParser,
    extract_user_text,
    map_sse_event,
)
from pet.chat.providers import StreamEvent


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
    assert settings.base_url == "http://127.0.0.1:3080"
    assert settings.entry == "pet-ai"
    assert settings.token == ""
    assert DshSettings.from_dict(settings.to_dict()).to_dict() == settings.to_dict()


def test_dsh_settings_normalizes_url():
    settings = DshSettings.from_dict({"base_url": "http://127.0.0.1:3080/", "entry": "PET-AI"})
    assert settings.base_url == "http://127.0.0.1:3080"
    assert settings.entry == "pet-ai"


# ── 测试 HTTP 服务器：/pet/v1 三路由的最小实现 ──────────────────────────────

class _FakeDshServer:
    """pet 插件 /pet/v1 的最小桩：health / sessions / messages(SSE)。"""

    def __init__(self):
        self.session_posts = 0
        self.seen_clients: list[str] = []
        self.error_frame = False
        self.abort_after_first_token = False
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
                    rows = [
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
                    self._json({"ok": True, "sessionId": "session-stub-1", "created": False})
                    return
                if self.path.endswith("/messages"):
                    outer.seen_clients.append(auth)
                    body = json.loads(raw.decode("utf-8") or "{}")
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


def test_chat_provider_for_switches_backend():
    from pet.chat.models import ChatSettings, DshSettings
    from pet.chat.dsh_backend import DshProvider, chat_provider_for
    from pet.chat.providers import OpenAICompatibleProvider

    local = ChatSettings.defaults()
    assert isinstance(chat_provider_for(local), OpenAICompatibleProvider)
    dsh_on = ChatSettings.defaults()
    dsh_on.dsh = DshSettings(enabled=True)
    assert isinstance(chat_provider_for(dsh_on), DshProvider)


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
