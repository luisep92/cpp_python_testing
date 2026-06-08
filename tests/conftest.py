"""Shared pytest fixtures for the network-based modes (2 & 3).

Two flakiness killers drive the design (see DECISIONS.md / the article):

1. **No hard-coded ports.** ``chat-server`` binds port 0 and prints ``READY
   <port>``; we read the port back from that sentinel. No port collisions, ever.
2. **No ``time.sleep`` for readiness.** A daemon thread reads the server's stdout,
   signals the port via a queue (which also *drains* stdout so the pipe buffer
   never fills and deadlocks the child), and we wait on that signal with a timeout.

Teardown signals the whole process *group* (``os.killpg`` after ``start_new_session``)
and escalates to SIGKILL, so no orphaned server survives a test.

The server fixture is **function-scoped** on purpose: the single global room
keeps state across tests, so each test gets a fresh server.
"""

from __future__ import annotations

import os
import queue
import signal
import subprocess
import sys
import threading
import time
from pathlib import Path
from typing import Callable, Optional

import pytest

import chatlab
from chatlab.mock_client import MockClient

SERVER_BIN = "chat-server"
READY_TIMEOUT = 10.0
TERM_GRACE = 2.0


def _find_server() -> str:
    """Locate the chat-server executable: next to the venv's python (where the
    editable build installs it), else on PATH, else in a plain build/ tree."""
    beside_python = Path(sys.executable).parent / SERVER_BIN
    if beside_python.exists():
        return str(beside_python)

    import shutil

    on_path = shutil.which(SERVER_BIN)
    if on_path:
        return on_path

    in_build = Path(__file__).resolve().parents[1] / "build" / SERVER_BIN
    if in_build.exists():
        return str(in_build)

    raise RuntimeError(
        f"{SERVER_BIN} not found. Build the project first "
        f"(pip install -e . or cmake --build build)."
    )


def _pump(proc: subprocess.Popen, ready: "queue.Queue[int]") -> None:
    """Read the server's stdout forever: signal the first READY line's port, and
    keep reading afterwards so the OS pipe buffer never fills."""
    signaled = False
    assert proc.stdout is not None
    for raw in proc.stdout:
        if not signaled:
            text = raw.decode(errors="replace").strip()
            if text.startswith("READY "):
                ready.put(int(text.split()[1]))
                signaled = True


def _terminate_group(proc: subprocess.Popen) -> None:
    if proc.poll() is not None:
        return
    try:
        pgid = os.getpgid(proc.pid)
        os.killpg(pgid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        proc.wait(timeout=TERM_GRACE)
    except subprocess.TimeoutExpired:
        try:
            os.killpg(pgid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        proc.wait(timeout=TERM_GRACE)


class ServerHandle:
    def __init__(self, proc: subprocess.Popen, host: str, port: int) -> None:
        self.proc = proc
        self.host = host
        self.port = port

    @property
    def address(self) -> tuple[str, int]:
        return (self.host, self.port)


@pytest.fixture
def chat_server() -> ServerHandle:
    exe = _find_server()
    proc = subprocess.Popen(
        [exe, "0"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        start_new_session=True,  # own process group -> clean group kill
    )
    ready: "queue.Queue[int]" = queue.Queue()
    threading.Thread(target=_pump, args=(proc, ready), daemon=True).start()

    try:
        port = ready.get(timeout=READY_TIMEOUT)
    except queue.Empty:
        _terminate_group(proc)
        raise RuntimeError("chat-server did not announce READY in time")

    handle = ServerHandle(proc, "127.0.0.1", port)
    try:
        yield handle
    finally:
        _terminate_group(proc)


@pytest.fixture
def new_client(chat_server: ServerHandle):
    """Factory: connect a MockClient to the running server. Every client created
    is closed at teardown. Use it for the Mode-2 driver and the Mode-3
    observer/injector alike."""
    clients: list[MockClient] = []

    def _make(**kwargs) -> MockClient:
        c = MockClient(chat_server.host, chat_server.port, **kwargs)
        clients.append(c)
        return c

    yield _make

    for c in clients:
        c.close()


class Device:
    """A real C++ chat client (the bound `chatlab.ChatClient`) driven from Python.

    The on_message callback fires on the C++ receive thread, so the recorded
    messages are guarded by a lock. This is the Mode-3 "device": real client
    code, instantiated and observed entirely from the orchestrator.
    """

    def __init__(self, host: str, port: int) -> None:
        self._client = chatlab.ChatClient()
        self._lock = threading.Lock()
        self.received: list = []
        self._client.set_on_message(self._on_message)  # before connect()
        self._client.connect(host, port)

    def _on_message(self, msg) -> None:
        with self._lock:
            self.received.append(msg)

    def messages(self, type: Optional[str] = None) -> list:
        with self._lock:
            msgs = list(self.received)
        return [m for m in msgs if type is None or m.type == type]

    def wait_for(self, predicate: Callable[[object], bool], timeout: float = 2.0):
        """Poll the recorded messages until one matches, or timeout (returns None)."""
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            with self._lock:
                hit = next((m for m in self.received if predicate(m)), None)
            if hit is not None:
                return hit
            time.sleep(0.01)
        return None

    def send(self, text: str) -> None:
        self._client.send_message(text)

    def list_users(self) -> list:
        return self._client.list_users()

    def is_connected(self) -> bool:
        return self._client.is_connected()

    def disconnect(self) -> None:
        self._client.disconnect()


@pytest.fixture
def bound_device(chat_server: ServerHandle):
    """Factory: a connected Mode-3 Device backed by the real C++ ChatClient.
    Every device is disconnected (clean thread join) at teardown."""
    devices: list[Device] = []

    def _make() -> Device:
        d = Device(chat_server.host, chat_server.port)
        devices.append(d)
        return d

    yield _make

    for d in devices:
        d.disconnect()
