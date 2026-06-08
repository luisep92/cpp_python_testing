"""Run a small multi-party scenario through the orchestrator and print a report.

Spawns a real chat-server, connects three real C++ clients (the bound device),
drives a short conversation, and renders who-saw-what. This is the orchestrator's
visible logic — run it directly:

    python examples/run_scenario.py
"""

from chatlab.harness import ChatHarness
from chatlab.server_process import ServerProcess


def main() -> None:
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
            path = report.save()  # writes reports/last_run.txt
            print(f"\nReport saved to {path}")


if __name__ == "__main__":
    main()
