"""会话缓存文件的形状兼容（D124：桌宠不再有本地 LLM 路径之后）。

``ChatSession`` 的 ``provider_id`` / ``system_prompt`` 是上游本地模型时代的字段：
新写的缓存行恒为空串，但旧文件必须照常读得进来、读的时候不被改写——
「DSH 接入前的老本地会话，文件保留，不删」（models.ChatSession 的注释口径）。
"""
from __future__ import annotations

import json
from datetime import datetime, timezone

from pet.chat.models import ChatMessage, ChatSession
from pet.chat.session_store import SessionStore


def test_old_session_file_with_provider_fields_loads_and_is_not_rewritten(tmp_path):
    """带着 provider_id / system_prompt / created_at 的旧文件原样可读，读不改写。"""
    path = tmp_path / "sessions" / "cat" / "abc.json"
    path.parent.mkdir(parents=True)
    raw = {
        "session_id": "abc", "character_id": "cat", "provider_id": "openai-main", "system_prompt": "旧人设",
        "created_at": "2026-09-12T08:31:40.200080+00:00", "updated_at": "2026-09-12T08:32:00+00:00",
        "title": "", "pinned": False,
        "messages": [
            {"role": "user", "content": "旧问题", "created_at": "2026-09-12T08:31:40.200080+00:00", "message_id": "m1"},
            {"role": "assistant", "content": "旧回答", "created_at": "2026-09-12T08:31:50.000000+00:00", "message_id": "m2"},
        ],
    }
    path.write_text(json.dumps(raw, ensure_ascii=False), encoding="utf-8")
    before = path.read_bytes()

    session = SessionStore(tmp_path).load("abc")

    assert session is not None
    assert (session.provider_id, session.system_prompt) == ("openai-main", "旧人设")
    assert [m.content for m in session.messages] == ["旧问题", "旧回答"]
    assert path.read_bytes() == before


def test_new_cache_rows_leave_provider_fields_empty(tmp_path):
    """新缓存行不再捏造服务商 / 人设：两个字段恒为空串（人格在 DSH）。"""
    session = SessionStore(tmp_path).create("cat")
    assert (session.provider_id, session.system_prompt) == ("", "")
    assert session.dsh_session_id == ""


def test_create_keeps_old_three_argument_form_working():
    """上游调用形状 ``create(character_id, provider_id, system_prompt)`` 仍可用（字段留在文件格式里）。"""
    session = ChatSession.create("cat", "legacy-id", "legacy prompt")
    assert (session.provider_id, session.system_prompt) == ("legacy-id", "legacy prompt")


def test_new_messages_record_timestamps():
    msg = ChatMessage("user", "hi")
    parsed = datetime.fromisoformat(msg.created_at)
    assert parsed.tzinfo is not None
    assert abs((datetime.now(timezone.utc) - parsed).total_seconds()) < 60
