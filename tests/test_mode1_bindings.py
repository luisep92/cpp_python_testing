"""Mode 1 — bindings direct.

Unit-test the *real* C++ pure logic in-process, through the nanobind bindings,
with zero network. Nothing here spawns a process or opens a socket: we just
``import chatlab`` and call the bound functions and classes. This is the cheapest,
fastest layer and the article's core point — the protocol/state code is tested
as the same code that ships, not a Python reimplementation of it.
"""

import chatlab
from chatlab import wire


def test_encode_roundtrip():
    m = chatlab.Message(type="chat", sender="alice", text="hi")
    line = chatlab.encode(m)
    assert line.endswith("\n")

    r = chatlab.try_parse(line.rstrip("\n"))
    assert r.ok
    assert r.message.type == "chat"
    assert r.message.sender == "alice"
    assert r.message.text == "hi"


def test_encode_matches_mock_builder_byte_for_byte():
    """The guard that keeps the (unavoidable) Python wire codec faithful to C++."""
    cases = [
        (
            chatlab.Message(type="chat", sender="alice", text="hi"),
            {"type": "chat", "from": "alice", "text": "hi"},
        ),
        (
            chatlab.Message(type="notice", sender="server", text="pong"),
            {"type": "notice", "from": "server", "text": "pong"},
        ),
        (
            chatlab.Message(type="roster", users=["a", "b"]),
            {"type": "roster", "users": ["a", "b"]},
        ),
    ]
    for msg, as_dict in cases:
        cpp_bytes = chatlab.encode(msg).encode("utf-8")
        py_bytes = wire.encode(as_dict)
        assert cpp_bytes == py_bytes, (cpp_bytes, py_bytes)


def test_try_parse_rejects_malformed_returns_error_not_exception():
    r = chatlab.try_parse("{not valid json")
    assert not r.ok
    assert r.error == "bad_json"


def test_try_parse_rejects_non_object():
    r = chatlab.try_parse("[1,2,3]")
    assert not r.ok
    assert r.error == "not_object"


def test_lineframer_buffers_partial_line():
    f = chatlab.LineFramer()
    assert f.feed('{"type":"chat"') == []
    assert f.pending > 0

    out = f.feed("\n")
    assert out == ['{"type":"chat"']
    assert f.pending == 0


def test_lineframer_splits_multiple_objects_in_one_chunk():
    f = chatlab.LineFramer()
    out = f.feed("a\nb\nc")
    assert out == ["a", "b"]
    assert f.pending == 1


def test_room_ping_yields_pong():
    room = chatlab.Room()
    room.join(1)
    out = room.handle_message(1, chatlab.Message(type="chat", text="ping"))

    pongs = [
        o
        for o in out
        if o.message.type == "notice" and o.message.text == "pong"
    ]
    assert pongs
    assert pongs[0].target == chatlab.Target.All


def test_room_name_command_updates_roster():
    room = chatlab.Room()
    room.join(1)  # guest-1
    out = room.handle_message(
        1, chatlab.Message(type="chat", text="/name alice")
    )

    assert room.nick_of(1) == "alice"
    rosters = [o.message for o in out if o.message.type == "roster"]
    assert rosters
    assert "alice" in rosters[0].users


def test_room_broadcasts_to_others_not_sender():
    room = chatlab.Room()
    room.join(1)
    out = room.handle_message(1, chatlab.Message(type="chat", text="hello"))

    chats = [o for o in out if o.message.type == "chat"]
    assert chats
    assert chats[0].target == chatlab.Target.Others
    assert chats[0].message.sender == "guest-1"
    assert chats[0].message.text == "hello"


def test_session_compose_builds_chat_message():
    s = chatlab.Session()
    m = s.compose("hello")
    assert m.type == "chat"
    assert m.text == "hello"
    assert m.sender == ""  # the client never asserts its own identity
