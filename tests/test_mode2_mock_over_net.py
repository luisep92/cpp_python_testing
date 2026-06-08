"""Mode 2 — mock over network.

The Python ``MockClient`` drives the *real* C++ server over a real TCP socket,
speaking the same NDJSON wire protocol the C++ client does. This is where we
exercise things the C++ client can't produce: malformed JSON, partial frames.

Every client receives a ``roster`` frame on connect (the server pushes it), so
most tests drain that initial chatter with ``recv_until_idle()`` before acting.
"""


def test_server_announces_ready_with_port(chat_server):
    assert chat_server.port > 0


def test_chat_broadcasts_to_other_clients_not_sender(new_client):
    a = new_client()
    b = new_client()
    a.recv_until_idle()  # drain join/roster chatter
    b.recv_until_idle()

    a.send_json({"type": "chat", "text": "hello"})

    chats_b = [f for f in b.recv_until_idle() if f.get("type") == "chat"]
    assert chats_b, "the other client should receive the broadcast"
    assert chats_b[0]["text"] == "hello"
    assert chats_b[0]["from"], "the server stamps a sender nick"

    chats_a = [f for f in a.recv_until_idle() if f.get("type") == "chat"]
    assert not chats_a, "the sender should not receive its own message echoed"


def test_ping_keyword_gets_pong_over_wire(new_client):
    a = new_client()
    a.recv_until_idle()

    a.send_json({"type": "chat", "text": "ping"})

    pongs = [
        f
        for f in a.recv_until_idle()
        if f.get("type") == "notice" and f.get("text") == "pong"
    ]
    assert pongs, "the server should react to the 'ping' keyword with 'pong'"


def test_malformed_json_line_returns_error_frame_not_crash(new_client):
    a = new_client()
    a.recv_until_idle()

    a.send_raw(b"this is not json\n")

    errors = [f for f in a.recv_until_idle() if f.get("type") == "error"]
    assert errors and errors[0]["code"] == "bad_json"

    # The server must still be alive and serving this connection.
    a.send_json({"type": "chat", "text": "/who"})
    assert any(f.get("type") == "notice" for f in a.recv_until_idle())


def test_who_lists_connected_nicknames(new_client):
    a = new_client()
    b = new_client()
    a.recv_until_idle()
    b.recv_until_idle()

    a.send_json({"type": "chat", "text": "/name alice"})
    a.recv_until_idle()

    b.send_json({"type": "chat", "text": "/who"})
    notices = [f for f in b.recv_until_idle() if f.get("type") == "notice"]
    assert notices
    listed = " ".join(n.get("text", "") for n in notices)
    assert "alice" in listed


def test_partial_frame_then_completion_is_parsed(new_client):
    a = new_client()
    b = new_client()
    a.recv_until_idle()
    b.recv_until_idle()

    # One logical frame split across two writes: the server's LineFramer must
    # reassemble it across recv() boundaries.
    a.send_raw(b'{"type":"chat","te')
    a.send_raw(b'xt":"split"}\n')

    chats = [
        f
        for f in b.recv_until_idle()
        if f.get("type") == "chat" and f.get("text") == "split"
    ]
    assert chats, "a frame split across two sends must still be parsed"
