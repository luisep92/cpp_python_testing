"""Runnable orchestrator demo: run a small multi-party scenario, print the
report, and save it.

    python -m chatlab            # or, after `pip install -e .`:
    chatlab-scenario             # both accept an optional output path argument
"""

from __future__ import annotations

import sys

from .harness import DEFAULT_REPORT_PATH, ChatHarness
from .server_process import ServerProcess


def main() -> None:
    out_path = sys.argv[1] if len(sys.argv) > 1 else DEFAULT_REPORT_PATH

    with ServerProcess() as server:
        print(f"chat-server ready on {server.host}:{server.port}\n")
        with ChatHarness(*server.address) as harness:
            harness.add_device("alice").add_device("bob").add_device("carol")
            harness.name("alice", "alice").name("bob", "bob").name("carol", "carol")
            harness.settle()

            harness.send("alice", "hi everyone")
            harness.send("bob", "hey alice")
            harness.send("alice", "ping")  # server reacts with a 'pong' to all
            harness.settle()

            report = harness.report()
            print(report.render())
            path = report.save(out_path)
            print(f"\nReport saved to {path}")


if __name__ == "__main__":
    main()
