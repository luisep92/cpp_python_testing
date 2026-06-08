# Decisions log

Each entry: decision, alternatives considered, reason. Updated in the same commit
as the decision it records.

## 2026-06-08 — Initial architecture decisions

### Binding library: nanobind (over pybind11)

- **Decision:** nanobind 2.x for the C++↔Python bindings.
- **Alternatives:** pybind11 3.0 (the established standard, more examples).
- **Reason:** same author as pybind11; its C++17 floor matches our constraint
  exactly; ~4x faster compiles, ~5x smaller binaries, ~10x lower call overhead;
  the binding surface is small and self-authored (nanobind's niche). We ship no
  wheels, so the stable-ABI caveat (needs 3.12+) is irrelevant. The stricter
  GIL/ownership model becomes a deliberate teaching subsection. We'd only prefer
  pybind11 for a header-only no-CMake build or to wrap fighting third-party C++ —
  neither applies.

### Wire protocol: NDJSON (over length-prefix framing)

- **Decision:** one compact UTF-8 JSON object per line, `\n`-terminated, no
  pretty-print, compact separators.
- **Alternatives:** length-prefixed binary framing.
- **Reason:** humans and the Python mock can trivially produce and inspect lines,
  and `LineFramer` is a few lines to replicate. Compact separators are mandatory
  so the C++ `encode()` and the Python mock builder agree byte-for-byte (guarded
  by a Mode-1 test). Length headers are unjustified plumbing for a localhost demo.

### JSON: nlohmann/json with non-throwing parse

- **Decision:** nlohmann/json (header-only via FetchContent); decode via
  `json::parse(line, nullptr, false)` + `is_discarded()`.
- **Reason:** single-header, ergonomic ADL (de)serialization; the non-throwing
  path turns malformed input into an `error` Outbound instead of an exception
  escaping a per-connection thread (which would crash the server).

### nlohmann/json fetched via release tarball, not git clone

- **Decision:** `FetchContent` with `URL` pointing at the v3.11.3 release
  `json.tar.xz` (~110 KB), hash-pinned with `URL_HASH SHA256=...`.
- **Alternatives:** `GIT_REPOSITORY` + `GIT_TAG v3.11.3` (+ `GIT_SHALLOW`).
- **Reason:** CMake clones a *tag* with `git clone --depth 1 --no-single-branch`,
  which fetches the tip of *every* branch (~50 MB) — slow on every clean build and
  in CI (observed: minutes). The curated tarball is tiny, fast and reproducible
  via the SHA256. Discovered the hard way during Phase 2.

### Python property name `sender` for the wire key `from`

- **Decision:** the bound `Message` exposes the `from` field as `.sender`.
- **Reason:** `from` is a reserved Python keyword. The serialized JSON still uses
  `"from"`; only the Python attribute differs.

### Build: scikit-build-core + CMake + Ninja, one tree, shared static lib

- **Decision:** a single CMake tree builds `chat_core` (STATIC, PIC on), the two
  executables, and the `_chat` Python module, all linking the same `chat_core`.
- **Reason:** all three test modes exercise the same code — the teaching payoff.
  Separate builds would let the artifacts drift. PIC is mandatory to link the
  static lib into the `.so` (the trap that only errors on the module target).

### Threading: thread-per-connection + one mutex over a single global room

- **Decision:** one `std::thread` per connection; a single mutex guards the `Room`.
- **Alternatives:** poll/select/epoll event loop.
- **Reason:** clearest teaching code at localhost scale. epoll is named as the
  scaling path, not built now.

### Broadcast semantics: to everyone except the sender

- **Decision:** a chat message is broadcast to all other clients, not echoed back
  to the sender. Tests assert this explicitly.
- **Reason:** typical chat behavior; makes the Mode 2/3 assertions unambiguous.

### Identity model: server-assigned provisional nick, `/name` to change

- **Decision:** on connect the server assigns `guest-N`; `/name <nick>` overrides;
  `/who` lists the roster. Clients do not assert their own identity on each msg —
  the server stamps `from`. Roster is `Room` state.
- **Reason:** gives the roster something real to show; keeps the message schema
  minimal; makes user-spoofing by the Mode-3 injector a deliberate, demonstrable
  fault-injection angle (trust-the-client model).

### Bound ChatClient: GIL choreography + breaking the C++↔Python ref cycle

- **Decision:** `chat_core` stays Python-free (`ChatClient` only holds a
  `std::function`). All GIL handling lives in the binding's `BoundClient` wrapper:
  blocking calls (`connect`/`send_message`/`list_users`) and the receive-thread
  *join* release the GIL; the Python `on_message` handler re-acquires it; the
  handler is set **before** `connect()` so the receive thread reads it lock-free;
  and `disconnect()` clears the handler (under the GIL, after the join) to break
  the reference cycle device → ChatClient → handler → device's bound method.
- **Reason / failure modes this avoids:**
  - Joining the receive thread while holding the GIL **deadlocks** (the thread is
    blocked trying to acquire the GIL to call the handler) — so the wrapper
    destructor and `disconnect()` release the GIL across the join.
  - The C++ `std::function` holding a Python callable is **invisible to Python's
    cyclic GC**, so the device never gets collected — nanobind reports leaked
    `ChatClient`/`Message` instances at shutdown. Clearing the handler on
    `disconnect()` breaks the cycle explicitly. (Great teaching artifact.)
  - Destroying the captured `nb::callable` off-GIL corrupts refcounts — so we
    never copy the handler on the receive thread, and clear it only with the GIL.

### Orchestrator is a thin Python reporting layer over the real devices

- **Decision:** the orchestration logic lives in `chatlab.harness.ChatHarness` —
  it connects real C++ devices, records a timeline from their callbacks, and
  renders a report (per-participant table + delivery matrix). `pytest` is just the
  runner; `ServerProcess` (shared with the fixtures) manages the server subprocess.
- **Reason:** makes the orchestration *visible* and assertable (tests check the
  report, e.g. `delivery_of(text).recipients`) and runnable standalone
  (`examples/run_scenario.py`). It drives the real clients over the real protocol —
  reinforcing the thesis: no test-only control channel, no parallel protocol.

### Non-goals (explicit)

- No wheels to PyPI → no nanobind `STABLE_ABI`.
- No TLS/auth/persistence; one global room; POSIX-only (Linux+macOS).
