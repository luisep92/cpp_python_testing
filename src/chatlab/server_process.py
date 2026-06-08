"""Spawn the ``chat-server`` executable as a subprocess — for the orchestrator
and the pytest fixtures alike.

The two flakiness killers live here: the server binds port 0 and we read the
actual port back from its ``READY <port>`` sentinel (no hard-coded ports, no
``sleep``), and teardown signals the whole process *group* (``os.killpg`` after
``start_new_session``) with a SIGKILL escalation. A daemon thread drains stdout
so the OS pipe buffer can never fill and deadlock the child.
"""

from __future__ import annotations

import os
import queue
import signal
import subprocess
import sys
import threading
from pathlib import Path

SERVER_BIN = "chat-server"


def find_server() -> str:
    """Locate the chat-server executable: next to the venv's python (where the
    editable build installs it), else on PATH, else in a plain build/ tree."""
    beside_python = Path(sys.executable).parent / SERVER_BIN
    if beside_python.exists():
        return str(beside_python)

    import shutil

    on_path = shutil.which(SERVER_BIN)
    if on_path:
        return on_path

    in_build = Path(__file__).resolve().parents[2] / "build" / SERVER_BIN
    if in_build.exists():
        return str(in_build)

    raise RuntimeError(
        f"{SERVER_BIN} not found. Build the project first "
        f"(pip install -e . or cmake --build build)."
    )


class ServerProcess:
    """A running chat-server. Use as a context manager or call start()/stop()."""

    def __init__(self, ready_timeout: float = 10.0, term_grace: float = 2.0) -> None:
        self.host = "127.0.0.1"
        self.port = 0
        self._ready_timeout = ready_timeout
        self._term_grace = term_grace
        self._proc: subprocess.Popen | None = None

    @property
    def address(self) -> tuple[str, int]:
        return (self.host, self.port)

    def start(self) -> "ServerProcess":
        exe = find_server()
        self._proc = subprocess.Popen(
            [exe, "0"],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            start_new_session=True,  # own process group -> clean group kill
        )
        ready: "queue.Queue[int]" = queue.Queue()
        threading.Thread(target=self._pump, args=(ready,), daemon=True).start()
        try:
            self.port = ready.get(timeout=self._ready_timeout)
        except queue.Empty:
            self.stop()
            raise RuntimeError("chat-server did not announce READY in time")
        return self

    def _pump(self, ready: "queue.Queue[int]") -> None:
        signaled = False
        assert self._proc is not None and self._proc.stdout is not None
        for raw in self._proc.stdout:
            if not signaled:
                text = raw.decode(errors="replace").strip()
                if text.startswith("READY "):
                    ready.put(int(text.split()[1]))
                    signaled = True

    def stop(self) -> None:
        proc = self._proc
        if proc is None or proc.poll() is not None:
            return
        try:
            pgid = os.getpgid(proc.pid)
            os.killpg(pgid, signal.SIGTERM)
        except ProcessLookupError:
            return
        try:
            proc.wait(timeout=self._term_grace)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(pgid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait(timeout=self._term_grace)

    def __enter__(self) -> "ServerProcess":
        return self.start()

    def __exit__(self, *exc) -> None:
        self.stop()
