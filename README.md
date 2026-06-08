# chatlab — testing modes for hybrid C++/Python systems

A minimal but realistic chat — a C++ server and a C++ client, JSON over TCP — used
as substrate to demonstrate **three ways to test a hybrid C++/Python system from
Python**, and to argue which one to reach for when.

The chat itself is deliberately small. The interesting part is the testing modes
built on top, and one thesis:

> The hard question in a hybrid system isn't *"how do I write the bindings."* It's
> *"given C++ code, how do I test it from Python without lying to myself."* The
> common answer — bolt a test-only RPC channel onto the C++ process and
> reimplement the protocol in Python to assert against — gives you **two copies of
> the protocol that share bugs (false-green tests) plus an untested RPC layer in
> the trust path of every test.** That homegrown RPC is the anti-pattern. This repo
> shows the alternative: exercise the *real* code, three ways.

Built with **nanobind**, **scikit-build-core**, **CMake**, **nlohmann/json**, and
**pytest**. C++17, Python 3.10+, Linux + macOS.

---

## The substrate

A single global chat room. Messages are newline-delimited JSON (NDJSON): one
compact JSON object per line. The server has just enough business logic to make
tests interesting:

- provisional nicknames on connect (`guest-N`), changeable with `/name <nick>`
- `/who` lists the room
- the keyword `ping` makes the server announce `pong` to everyone
- a normal message is broadcast to **everyone except the sender**

```jsonc
// client -> server
{"type":"chat","text":"hello"}
{"type":"chat","text":"/name alice"}
// server -> clients
{"from":"alice","text":"hello","type":"chat"}
{"from":"server","text":"pong","type":"notice"}
{"type":"roster","users":["alice","guest-2"]}
```

### The one design decision that makes it all work: two strict layers

```text
                 ┌─────────────────────────── Layer A: PURE (no sockets, no threads)
                 │   proto::Message  encode()/tryParse()  LineFramer
   bound to ─────┤   server::Room   (nicknames, /name, /who, ping→pong, broadcast)
   Python        │   client::Session (compose, roster cache)
   (Mode 1)      │        ▲
                 │        │ the SAME pure code …
                 └────────┼───────────────────
                          │
                 ┌────────┴─────────────────── Layer B: I/O SHELL (sockets, threads)
   bound as ─────┤   server::ChatServer / TcpConnection   (accept loop, 1 thread/conn)
   the "device" ─┤   client::ChatClient                   (socket + recv thread)
   (Mode 3)      └───────────────────────────
```

Layer A has zero socket or thread code. That is the seam everything hangs off:
Mode 1 unit-tests it in-process with no network, and the Python mock replicates
its single framing implementation on the wire. **If I/O leaks into Layer A, Mode 1
dies and the thesis collapses** — so `Room`/`Session` never call `recv()`.

---

## The three modes

### Mode 1 — bindings direct

Import the bound C++ and call it in-process. No sockets, no subprocess. This is the
cheapest, fastest layer: it tests the protocol/state logic as **the same object
code that ships**, not a Python rewrite of it.

```python
import chatlab

def test_room_ping_yields_pong():
    room = chatlab.Room()
    room.join(1)
    out = room.handle_message(1, chatlab.Message(type="chat", text="ping"))
    pongs = [o for o in out
             if o.message.type == "notice" and o.message.text == "pong"]
    assert pongs and pongs[0].target == chatlab.Target.All
```

A network mock *does* need a second, Python implementation of the framing
(`chatlab.wire`). That's unavoidable — but instead of pretending it doesn't exist,
a Mode-1 test pins it to the C++ encoder **byte-for-byte**, so the two can never
silently diverge:

```python
def test_encode_matches_mock_builder_byte_for_byte():
    msg = chatlab.Message(type="chat", sender="alice", text="hi")
    assert chatlab.encode(msg).encode() == chatlab.wire.encode(
        {"type": "chat", "from": "alice", "text": "hi"})
```

- **Use it for:** parsing, framing, business-logic branches, edge cases — anything
  that doesn't *need* the network. Microsecond tests, no flakiness.
- **Not for:** anything about real sockets — accept loops, broadcast fan-out,
  partial reads across `recv()` boundaries, concurrency. Those are real only over a
  real connection.
- **Trade-off:** you must keep the pure logic genuinely free of I/O. That
  discipline is the cost; testability is the payoff.

### Mode 2 — mock over network

A stdlib-only Python `MockClient` drives the **real C++ server** over a real TCP
socket, speaking the real wire protocol. Because it builds frames by hand it can do
what the C++ client deliberately *can't*: send malformed JSON, send a frame split
across two writes, capture every received byte.

```python
def test_malformed_json_line_returns_error_frame_not_crash(new_client):
    a = new_client()
    a.recv_until_idle()                  # drain the join/roster chatter

    a.send_raw(b"this is not json\n")     # the C++ client could never produce this

    errors = [f for f in a.recv_until_idle() if f.get("type") == "error"]
    assert errors and errors[0]["code"] == "bad_json"
    # …and the server is still alive on this connection:
    a.send_json({"type": "chat", "text": "/who"})
    assert any(f.get("type") == "notice" for f in a.recv_until_idle())
```

- **Use it for:** the wire contract and server robustness — broadcast semantics,
  malformed/partial input, "does a bad client crash the server."
- **Not for:** asserting the *C++ client's* behavior (it isn't in the loop here).
- **Trade-off:** real sockets and a real subprocess mean real flakiness risk. The
  fixtures kill it (port 0 + a `READY <port>` sentinel instead of `sleep`,
  `os.killpg` teardown) — see [tests/conftest.py](tests/conftest.py).

### Mode 3 — hybrid harness

Real C++ clients **and** a Python mock against the real server. The C++ client is
exposed to Python as a **device** (`chatlab.ChatClient`) with a real interface —
`connect`/`send_message`/`list_users` — and a Python `on_message` listener the C++
receive thread calls back into. So the orchestrator *instantiates real client code
from Python and observes it through callbacks* — not by scraping subprocess stdout
(the classic capture race). The mock plays observer/injector.

```python
def test_injector_spoofs_user_and_clients_see_it(bound_device, new_client):
    alice = bound_device()                       # a REAL C++ client, driven from Python
    alice.send("/name alice")
    assert alice.wait_for(lambda m: m.type == "roster" and "alice" in m.users)

    victim = bound_device()
    injector = new_client()                      # the Python mock as injector
    injector.send_json({"type": "chat", "text": "/name alice"})   # trust-the-client!
    injector.send_json({"type": "chat", "text": "I am not really alice"})

    spoofed = victim.wait_for(lambda m: m.type == "chat"
                              and m.sender == "alice"
                              and m.text == "I am not really alice")
    assert spoofed is not None     # the victim sees a message attributed to "alice"
```

- **Use it for:** end-to-end behavior with real clients, multi-party scenarios, and
  fault injection a well-behaved client can't express (malformed frames, user
  spoofing under a trust-the-client identity model).
- **Not for:** a first line of defense — it's the slowest, most concurrent layer.
  Push as much as possible down to Modes 1 and 2; keep Mode 3 for what only it can
  show.
- **Trade-off:** real threads calling into Python means GIL handling (below). Done
  wrong it deadlocks or corrupts refcounts; done right it's invisible.

### The orchestrator: visible logic, not just asserts

`pytest` is only the runner. The orchestration is its own layer: `ChatHarness`
connects N real C++ devices, records a timeline from their callbacks, and renders
a **report** — a per-participant table plus a who-received-what delivery matrix.
Tests assert on the report (`report.delivery_of("hello").recipients`); you can also
run it standalone, which prints the report and writes it to `reports/last_run.txt`:

```bash
chatlab-scenario          # or: python -m chatlab
```

```text
Scenario report — 3 participants, 0.60s, 6 messages sent

participant   sent  recv      chat  notice  roster    join   leave   error
alice            3    11         1       2       6       2       0       0
bob              2    10         2       2       5       1       0       0
carol            1     9         3       2       4       0       0       0

Chat delivery (who received each message):
       alice  "hi everyone"  ->  bob, carol
         bob  "hey alice"  ->  alice, carol
       alice  "ping"  ->  bob, carol
```

Notice the delivery matrix proves the broadcast-not-to-sender rule at a glance, and
the orchestration logic lives in plain Python driving the *real* clients — no
test-only control channel anywhere.

---

## The interesting binding: a socket+thread-owning class with a Python callback

Binding the *pure* layer is easy. The device is where it gets real: `ChatClient`
owns a socket and a background receive thread, and that C++ thread calls a Python
callback for every message. Three things have to be right, and all of them live in
the binding wrapper — `chat_core` never mentions Python:

1. **The receive thread must acquire the GIL** before touching Python. It's a
   foreign (C++-created) thread, so it holds nothing by default.
2. **Blocking calls release the GIL** — `connect`, `send_message`, and crucially the
   receive-thread **join** in `disconnect()`. Joining while holding the GIL
   *deadlocks*: the thread you're waiting for is itself blocked trying to acquire
   the GIL to deliver one last message.
3. **There is a reference cycle Python's GC can't see:** the device holds the
   `ChatClient`, whose C++ `std::function` holds the Python callback, which (as a
   bound method) holds the device. The `std::function`→callback edge lives in C++,
   invisible to the cyclic collector, so nothing is ever freed (nanobind reports
   leaked instances at shutdown). We **break the cycle explicitly** on
   `disconnect()` by clearing the handler — with the GIL held, after the join.

See [bindings/chat_bind.cpp](bindings/chat_bind.cpp) and the rationale in
[DECISIONS.md](DECISIONS.md). This is the part everyone gets subtly wrong and
nobody documents; it's the reason nanobind's stricter model is a feature here, not
an obstacle.

---

## Build & run

```bash
python -m venv .venv && source .venv/bin/activate

# one-time: build tooling for the editable, no-build-isolation install
pip install nanobind scikit-build-core ninja pytest pytest-timeout

# build the C++ static lib, the two executables, and the Python module from
# one CMake tree, and install editable (rebuilds C++ on import)
pip install --no-build-isolation -Ceditable.rebuild=true -ve .

pytest -q                  # run all three modes
chatlab-scenario           # run the orchestrator demo -> prints + saves a report
```

The pure C++ layer also builds and tests on its own, with no Python at all:

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

Try it by hand:

```bash
chat-server 0                  # prints: READY <port>
chat-client <port>             # another terminal; type messages, try "ping", "/who"
```

---

## Layout

```text
cpp/
  include/chat/ src/   # chat_core: message, protocol, room, session (pure) + server, client (I/O)
  apps/                # chat-server / chat-client executables
  tests/               # ctest unit tests for the pure layer
bindings/chat_bind.cpp # the ONLY nanobind file
src/chatlab/           # _chat re-exports, wire codec, MockClient, ServerProcess, ChatHarness
tests/                 # conftest fixtures + test_mode{1,2,3}_*.py
examples/run_scenario.py  # standalone orchestrator demo (prints a report)
```

## Non-goals

No TLS, auth, or persistence; one global room; no PyPI wheels (so no nanobind
stable-ABI); POSIX only (the fixtures use `os.killpg`/`start_new_session`). This is
teaching material — clear over clever; performance is explicitly not a goal.
