# Next steps

## Now
- Phase 1: implement the pure C++ core (`Message`, `encode`, `tryParse`,
  `LineFramer`, `Room`, `Session`) in `chat_core` + `cpp/tests/test_protocol.cpp`
  wired to ctest. Milestone: `cmake -S . -B build && cmake --build build && ctest`
  green, no Python, no sockets.

## Next
- Phase 2: bind the pure layer (`bindings/chat_bind.cpp`), `src/chatlab` package,
  editable install, `tests/test_mode1_bindings.py` incl. the byte-for-byte
  `encode == mock builder` assertion.
- Phase 3: `ChatServer`/`TcpConnection` + `chat-server` exe (port 0, prints
  `READY <port>`).
- Phase 4: `MockClient` + `conftest.py` fixtures + `tests/test_mode2_mock_over_net.py`.

## Later (not now)
- Phase 5: bound `ChatClient` device (connect/disconnect/is_connected/send_message/
  list_users/on_message) with GIL handling + `chat-client` exe +
  `tests/test_mode3_hybrid.py` (observer/injector/spoof).
- Phase 6: `README.md` walkthrough of the three modes (article draft), GIL/ownership
  subsection, anti-pattern thesis, GitHub Actions Linux+macOS, generated stubs.
