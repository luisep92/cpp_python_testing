# Next steps

## Now

- Phase 6: `README.md` walkthrough of the three modes (article draft), GIL/ownership
  subsection, anti-pattern thesis, GitHub Actions Linux+macOS, generated stubs.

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
