"""Mode 3 — hybrid harness.

Real C++ clients (the bound ``chatlab.ChatClient`` "device", driven from Python
with a Python ``on_message`` listener) run against the real C++ server, while a
Python ``MockClient`` acts as observer/injector. Message delivery is verified
through the device's recorded callbacks — never by scraping subprocess stdout,
which is the classic capture race.

The device exercises the full GIL bridge: its receive thread (C++) calls back
into Python for every frame, and teardown joins that thread cleanly.
"""

import time


def _wait_until(predicate, timeout: float = 2.0, interval: float = 0.01) -> bool:
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        if predicate():
            return True
        time.sleep(interval)
    return False


def test_bound_client_receives_broadcast_via_on_message_callback(bound_device):
    a = bound_device()
    b = bound_device()

    a.send("hello from a")

    got = b.wait_for(lambda m: m.type == "chat" and m.text == "hello from a")
    assert got is not None, "B should receive A's broadcast via its callback"
    assert got.sender, "the server stamps a sender nick"

    # The sender does not receive its own message echoed back.
    assert not [m for m in a.messages("chat") if m.text == "hello from a"]


def test_real_client_reacts_to_server_pong(bound_device):
    a = bound_device()
    a.send("ping")
    pong = a.wait_for(lambda m: m.type == "notice" and m.text == "pong")
    assert pong is not None, "the real client should receive the server's pong"


def test_injected_malformed_frame_does_not_disrupt_real_clients(
    bound_device, new_client
):
    a = bound_device()
    b = bound_device()

    injector = new_client()  # a raw MockClient, not a real client
    injector.recv_until_idle()
    injector.send_raw(b"}{ totally broken json\n")

    errs = [f for f in injector.recv_until_idle() if f.get("type") == "error"]
    assert errs and errs[0]["code"] == "bad_json"

    # The real clients keep working: A broadcasts, B still receives it.
    a.send("still works")
    assert b.wait_for(lambda m: m.type == "chat" and m.text == "still works")


def test_injector_spoofs_user_and_clients_see_it(bound_device, new_client):
    alice = bound_device()
    alice.send("/name alice")
    assert alice.wait_for(lambda m: m.type == "roster" and "alice" in m.users)

    victim = bound_device()

    injector = new_client()
    injector.recv_until_idle()
    # Trust-the-client model: nicks are not unique, so the injector can take the
    # name "alice" and the server will attribute its messages to "alice".
    injector.send_json({"type": "chat", "text": "/name alice"})
    injector.recv_until_idle()
    injector.send_json({"type": "chat", "text": "I am not really alice"})

    spoofed = victim.wait_for(
        lambda m: m.type == "chat"
        and m.sender == "alice"
        and m.text == "I am not really alice"
    )
    assert spoofed is not None, (
        "the victim sees a message attributed to 'alice' that the injector sent"
    )


def test_list_users_reflects_join_and_leave(bound_device):
    a = bound_device()
    assert _wait_until(lambda: len(a.list_users()) == 1)

    b = bound_device()
    assert _wait_until(lambda: len(a.list_users()) == 2), (
        "A's roster cache should pick up B joining"
    )

    b.disconnect()
    assert _wait_until(lambda: len(a.list_users()) == 1), (
        "A's roster cache should pick up B leaving"
    )
