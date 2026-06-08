# Next steps

## Now

- Phase 3: `ChatServer`/`TcpConnection` (thread-per-connection, mutex over the
  Room) + `chat-server` exe that binds port 0 and prints `READY <port>`.
  Milestone: the server starts, announces its port, accepts a raw connection.

## Next

- Phase 4: `MockClient` (stdlib socket; can send malformed JSON) + `conftest.py`
  fixtures (`free_port`, `chat_server` with daemon stdout drain + sentinel wait,
  `os.killpg` teardown) + `tests/test_mode2_mock_over_net.py`.

## Later (not now)

- Phase 5: bound `ChatClient` device (connect/disconnect/is_connected/send_message/
  list_users/on_message) with GIL handling + `chat-client` exe +
  `tests/test_mode3_hybrid.py` (observer/injector/spoof).
- Phase 6: `README.md` walkthrough of the three modes (article draft), GIL/ownership
  subsection, anti-pattern thesis, GitHub Actions Linux+macOS, generated stubs.

## Done

- Phase 0: scaffolding + discipline files.
- Phase 1: pure C++ core (`Message`/`encode`/`tryParse`/`LineFramer`/`Room`/
  `Session`) + ctest (35 checks green).
- Phase 2: nanobind binding of the pure layer, `chatlab` package, `wire.py` codec,
  editable install, Mode 1 (10 tests green, incl. byte-for-byte encode guard).
