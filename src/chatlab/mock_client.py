"""A stdlib-only TCP client that speaks the NDJSON wire protocol.

``MockClient`` is the heart of Modes 2 & 3. It does everything the real C++
client does — connect, send well-formed frames, receive broadcasts — *plus* the
things the C++ client deliberately can't:

- ``send_raw`` arbitrary bytes: malformed JSON, partial frames, spoofed senders.
- capture every received byte for inspection.

It uses :mod:`chatlab.wire` for (de)serialization — the same codec the Mode-1
test pins byte-for-byte to the C++ ``encode()`` — so the mock and the real
server agree on the wire. Only the standard library is used otherwise.
"""

from __future__ import annotations

import socket
import time

from . import wire


class MockClient:
    def __init__(
        self,
        host: str = "127.0.0.1",
        port: int = 0,
        *,
        timeout: float = 2.0,
        connect: bool = True,
    ) -> None:
        self._host = host
        self._port = port
        self._timeout = timeout
        self._sock: socket.socket | None = None
        self._rxbuf = b""
        self._captured = bytearray()
        if connect:
            self.connect()

    # -- connection ---------------------------------------------------------
    def connect(self) -> "MockClient":
        self._sock = socket.create_connection(
            (self._host, self._port), timeout=self._timeout
        )
        self._sock.settimeout(self._timeout)
        return self

    def close(self) -> None:
        if self._sock is not None:
            try:
                self._sock.close()
            finally:
                self._sock = None

    def __enter__(self) -> "MockClient":
        if self._sock is None:
            self.connect()
        return self

    def __exit__(self, *exc) -> None:
        self.close()

    # -- sending ------------------------------------------------------------
    def send_json(self, message: dict) -> None:
        """Send one well-formed NDJSON frame built from ``message``."""
        assert self._sock is not None
        self._sock.sendall(wire.encode(message))

    def send_raw(self, data: bytes) -> None:
        """Send arbitrary bytes — malformed JSON, a partial frame, a spoofed
        sender. This is the capability the C++ client does not expose."""
        assert self._sock is not None
        self._sock.sendall(data)

    # -- receiving ----------------------------------------------------------
    def _fill(self, timeout: float) -> None:
        assert self._sock is not None
        self._sock.settimeout(timeout)
        chunk = self._sock.recv(4096)
        if not chunk:
            raise ConnectionError("server closed the connection")
        self._rxbuf += chunk
        self._captured += chunk

    def recv_json(self, timeout: float | None = None) -> dict:
        """Block until one complete frame arrives; return it as a dict."""
        t = self._timeout if timeout is None else timeout
        while b"\n" not in self._rxbuf:
            self._fill(t)
        line, _, self._rxbuf = self._rxbuf.partition(b"\n")
        return wire.decode(line)

    def recv_until_idle(self, idle: float = 0.2, timeout: float = 2.0) -> list[dict]:
        """Collect frames until no new data arrives for ``idle`` seconds, bounded
        by an overall ``timeout``. Returns a list of dicts.

        Bounded on purpose: a missing message makes the test *fail* (empty list)
        instead of hanging it. Use this to drain join/roster chatter, or to gather
        everything a broadcast produced.
        """
        frames: list[dict] = []
        end = time.monotonic() + timeout
        while True:
            while b"\n" in self._rxbuf:
                line, _, self._rxbuf = self._rxbuf.partition(b"\n")
                frames.append(wire.decode(line))
            remaining = end - time.monotonic()
            if remaining <= 0:
                break
            try:
                self._fill(min(idle, remaining))
            except (socket.timeout, TimeoutError):
                break  # quiet for `idle` seconds -> done
            except ConnectionError:
                break
        return frames

    # -- inspection ---------------------------------------------------------
    @property
    def captured_bytes(self) -> bytes:
        """Every byte received so far, exactly as it came off the wire."""
        return bytes(self._captured)
