# Next steps

## Now

- Nothing in flight — the demo is feature-complete (all three modes green).

## Possible follow-ups (not required)

- Generate `.pyi` stubs via `nanobind_add_stub` for a fully typed public API.
  Deferred: it needs the stub target wired into `build.targets`/install and adds
  a build step that imports the freshly-built module; low value for a gitignored
  artifact, so skipped to keep the editable build simple.
- Expand the article draft (README) into the full luisep.dev post.

## Done

- Phase 0: scaffolding + discipline files.
- Phase 1: pure C++ core (`Message`/`encode`/`tryParse`/`LineFramer`/`Room`/
  `Session`) + ctest (35 checks green).
- Phase 2: nanobind binding of the pure layer, `chatlab` package, `wire.py` codec,
  editable install, Mode 1 (10 tests green, incl. byte-for-byte encode guard).
- Phase 3: `ChatServer`/`TcpConnection` I/O shell (thread-per-connection, one
  mutex, sends outside the lock, `shared_from_this` keep-alive) + `chat-server`
  exe (`READY <port>` sentinel, SIGPIPE-safe). Installed onto the venv PATH.
- Phase 4: `MockClient` (stdlib socket; `send_raw` for malformed/partial frames;
  bounded `recv_until_idle`) + `conftest.py` (`chat_server` subprocess fixture
  with sentinel wait + daemon stdout drain + `os.killpg` teardown; `new_client`
  factory) + Mode 2 (6 tests green: broadcast-not-sender, ping->pong, malformed
  ->error, /who, split-frame reassembly).
- Phase 5: bound `ChatClient` device (connect/disconnect/is_connected/
  send_message/list_users/on_message) with full GIL choreography + cycle break;
  `chat-client` exe; `Device`/`bound_device` fixture; Mode 3 (5 tests green:
  callback delivery, ping reaction, malformed injection, user spoof, roster
  join/leave). 21 tests total + ctest green, no nanobind leaks.
- Phase 6: README walkthrough of the three modes (article draft) + GIL/cycle
  subsection, LICENSE (MIT), GitHub Actions CI (Linux + macOS, py3.10/3.12).
- Orchestrator: `ServerProcess` (server lifecycle, shared by fixtures + demo) and
  `ChatHarness` — connects real C++ devices, records a timeline, renders a report
  (per-participant table + delivery matrix). `examples/run_scenario.py` prints one;
  Mode-3 orchestrated tests assert on the report. 23 tests green.
