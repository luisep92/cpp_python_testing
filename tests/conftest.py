"""Shared pytest fixtures for the network-based modes (2 & 3).

The chat-server subprocess lifecycle (port-0 + ``READY`` sentinel, daemon stdout
drain, ``os.killpg`` teardown) lives in :class:`chatlab.server_process.ServerProcess`
so the orchestrator and the tests share one implementation. The server fixture is
**function-scoped** on purpose: the single global room keeps state across tests, so
each test gets a fresh server.
"""

from __future__ import annotations

import threading
import time
from typing import Callable, Optional

import pytest

import chatlab
from chatlab.mock_client import MockClient
from chatlab.server_process import ServerProcess


@pytest.fixture
def chat_server() -> ServerProcess:
    server = ServerProcess().start()
    try:
        yield server
    finally:
        server.stop()


@pytest.fixture
def new_client(chat_server: ServerProcess):
    """Factory: connect a MockClient to the running server. Every client created
    is closed at teardown. Used for the Mode-2 driver and the Mode-3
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
def bound_device(chat_server: ServerProcess):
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
