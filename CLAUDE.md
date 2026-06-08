# Project: Testing modes for hybrid C++/Python systems

## What this is
A minimal but realistic chat application (C++ server + C++ client, JSON over TCP)
used as substrate to demonstrate three testing approaches from Python:

1. **Mode 1 — bindings direct**: unit-test the *real* C++ protocol/state logic
   in-process via nanobind, with no network.
2. **Mode 2 — mock over network**: a stdlib-only Python `MockClient` speaks the
   same NDJSON wire protocol over TCP against the real C++ server (and can do
   what the C++ client can't, e.g. send malformed JSON).
3. **Mode 3 — hybrid harness**: real C++ clients (the bound `ChatClient`
   "device", driven from Python with a Python `on_message` listener) plus the
   Python mock as observer/injector against the real server.

The chat is intentionally minimal. The interesting part is the three testing
modes built on top, and the thesis: *expose the real logic via bindings and test
the real wire protocol — never reimplement the protocol in Python to assert
against, and never bolt a test-only RPC side-channel onto the binaries.*

## What this is NOT
- A production chat system. Don't optimize for performance, scale, or features.
- A tutorial on nanobind syntax. Focus on architectural decisions and the
  testing modes, not language mechanics.
- A wrapper around any proprietary code. Everything here is generic and public.

## Audience
Senior engineers building hybrid C++/Python systems who need to decide how to
test them. Assume they know pytest and basic C++.

## Discipline
- Atomic commits. One concern per commit. Each feature in NEXT_STEPS is 1-3
  commits, not one giant one.
- `DECISIONS.md` is updated in the same commit as the decision it records.
- `NEXT_STEPS.md` tracks in-flight work. Update when state changes; close each
  session by updating both files.
- If a rewrite of existing work is proposed, record it as a proposal in
  `DECISIONS.md` and decide later — don't silently redo it.
- Public repo: no secrets, no client info.
- Code style: clear over clever. This is teaching material.
- Confirm every new dependency. No Conan/vcpkg — native CMake + pip is enough.

## Tech choices (fixed — see DECISIONS.md for rationale)
- Build: scikit-build-core + CMake + Ninja, one CMake tree, shared `chat_core`
  static lib (PIC on) linked by both exes and the Python module.
- C++ standard: C++17.
- Python: 3.10+.
- Bindings: nanobind.
- JSON: nlohmann/json (header-only via FetchContent), non-throwing parse.
- Wire protocol: NDJSON (one compact JSON object per line, `\n`-terminated).
- Networking: raw sockets, thread-per-connection + one mutex over the room.
- Test framework: pytest (+ pytest-timeout) and ctest for the pure C++ layer.

## Architecture (two strict layers)
- **Layer A — pure** (no sockets/threads): `proto::Message`, `proto::encode`,
  `proto::tryParse`/`ParseResult`, `proto::LineFramer`, `server::Room`/`Outbound`,
  `client::Session`. This is what gets bound to Python and what the mock
  replicates on the wire. The single framing implementation lives here.
- **Layer B — I/O shell** (sockets/threads): `server::ChatServer`/`TcpConnection`,
  `client::ChatClient`. Drives Layer A over real sockets. `ChatClient` is also
  bound to Python as the "device" (connect/send/listener), which is where the
  GIL/threading teaching subsection lives.

Never put socket/recv calls in Layer A — I/O leaking into the pure layer kills
Mode 1 and the article thesis.

## Out of scope
- TLS, authentication, persistence.
- Cross-platform beyond Linux + macOS (POSIX: uses os.killpg/start_new_session).
- Performance benchmarks. Multiple rooms (one global room is enough).
- Wheels to PyPI (so: no nanobind STABLE_ABI).
