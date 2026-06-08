"""A small orchestration layer over the Mode-3 devices.

``ChatHarness`` is the "orchestrator with visible logic": it connects several
*real* C++ clients (the bound ``ChatClient``), records a timeline of everything
sent and received (the receive side comes in on each client's C++ callback
thread), and renders a **report** — a per-participant table plus a who-received-
what delivery matrix. Drive it from a test and assert on the report, or run it
standalone (see ``examples/run_scenario.py``) to print one.
"""

from __future__ import annotations

import threading
import time
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path

from ._chat import ChatClient  # the bound device

DEFAULT_REPORT_PATH = "reports/last_run.txt"

_REPORT_TYPES = ["chat", "notice", "roster", "join", "leave", "error"]


@dataclass
class Event:
    t: float          # seconds since the harness started
    actor: str        # participant name
    direction: str    # "send" | "recv"
    mtype: str        # message type
    text: str
    sender: str       # server-stamped nick (recv) or actor name (send)


@dataclass
class ParticipantReport:
    name: str
    sent: int
    received: int
    by_type: dict


@dataclass
class Delivery:
    sender: str            # participant that sent the message
    text: str
    recipients: list       # participant names whose callback received it
    echoed_to_sender: bool


@dataclass
class Report:
    duration: float
    message_count: int
    participants: list
    events: list

    def participant(self, name: str) -> ParticipantReport:
        for p in self.participants:
            if p.name == name:
                return p
        raise KeyError(name)

    def deliveries(self) -> list:
        """One Delivery per broadcastable message sent (commands excluded)."""
        out = []
        for e in self.events:
            if e.direction == "send" and e.mtype == "chat" and not e.text.startswith("/"):
                recipients = sorted(
                    {
                        r.actor
                        for r in self.events
                        if r.direction == "recv" and r.mtype == "chat" and r.text == e.text
                    }
                )
                out.append(Delivery(e.actor, e.text, recipients, e.actor in recipients))
        return out

    def delivery_of(self, text: str) -> Delivery:
        for d in self.deliveries():
            if d.text == text:
                return d
        raise KeyError(text)

    def render(self) -> str:
        lines = [
            f"Scenario report — {len(self.participants)} participants, "
            f"{self.duration:.2f}s, {self.message_count} messages sent",
            "",
            f"{'participant':<12}{'sent':>6}{'recv':>6}  "
            + "".join(f"{t:>8}" for t in _REPORT_TYPES),
        ]
        for p in self.participants:
            lines.append(
                f"{p.name:<12}{p.sent:>6}{p.received:>6}  "
                + "".join(f"{p.by_type.get(t, 0):>8}" for t in _REPORT_TYPES)
            )
        lines += ["", "Chat delivery (who received each message):"]
        for d in self.deliveries():
            recips = ", ".join(d.recipients) if d.recipients else "(nobody)"
            flag = "   [!] echoed to sender" if d.echoed_to_sender else ""
            lines.append(f"  {d.sender:>10}  \"{d.text}\"  ->  {recips}{flag}")
        return "\n".join(lines)

    def save(self, path: str = DEFAULT_REPORT_PATH) -> Path:
        """Write the rendered report (with a timestamp header) to `path`,
        overwriting it. Returns the path. Creates parent directories as needed."""
        p = Path(path)
        p.parent.mkdir(parents=True, exist_ok=True)
        stamp = datetime.now().astimezone().strftime("%Y-%m-%d %H:%M:%S %Z")
        p.write_text(f"# chatlab scenario report — generated {stamp}\n\n{self.render()}\n")
        return p


class ChatHarness:
    def __init__(self, host: str, port: int) -> None:
        self._host = host
        self._port = port
        self._t0 = time.monotonic()
        self._lock = threading.Lock()
        self._events: list[Event] = []
        self._devices: dict[str, ChatClient] = {}
        self._order: list[str] = []

    def _now(self) -> float:
        return time.monotonic() - self._t0

    def _record(self, actor: str, direction: str, mtype: str, text: str, sender: str) -> None:
        with self._lock:
            self._events.append(Event(self._now(), actor, direction, mtype, text, sender))

    def add_device(self, name: str) -> "ChatHarness":
        """Connect a real C++ client under `name`, logging everything it receives."""
        client = ChatClient()

        def on_message(msg, _name=name) -> None:
            self._record(_name, "recv", msg.type, msg.text, msg.sender)

        client.set_on_message(on_message)  # before connect (threading contract)
        client.connect(self._host, self._port)
        self._devices[name] = client
        self._order.append(name)
        return self

    def name(self, who: str, nick: str) -> "ChatHarness":
        return self.send(who, f"/name {nick}")

    def send(self, who: str, text: str) -> "ChatHarness":
        self._record(who, "send", "chat", text, who)
        self._devices[who].send_message(text)
        return self

    def settle(self, seconds: float = 0.3) -> "ChatHarness":
        """Let in-flight messages arrive before snapshotting the report."""
        time.sleep(seconds)
        return self

    def list_users(self, who: str) -> list:
        return self._devices[who].list_users()

    def report(self) -> Report:
        with self._lock:
            events = list(self._events)
        parts = []
        for name in self._order:
            sent = sum(1 for e in events if e.actor == name and e.direction == "send")
            recvs = [e for e in events if e.actor == name and e.direction == "recv"]
            by_type: dict = {}
            for e in recvs:
                by_type[e.mtype] = by_type.get(e.mtype, 0) + 1
            parts.append(ParticipantReport(name, sent, len(recvs), by_type))
        return Report(
            duration=self._now(),
            message_count=sum(1 for e in events if e.direction == "send"),
            participants=parts,
            events=events,
        )

    def shutdown(self) -> None:
        for client in self._devices.values():
            client.disconnect()  # joins the recv thread and breaks the ref cycle

    def __enter__(self) -> "ChatHarness":
        return self

    def __exit__(self, *exc) -> None:
        self.shutdown()
