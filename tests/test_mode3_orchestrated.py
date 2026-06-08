"""Mode 3, orchestrated: drive several real C++ clients through the ChatHarness
and assert on its *report* — the orchestrator has visible, testable logic, not
just bare asserts."""

from chatlab.harness import ChatHarness


def test_report_delivery_matrix(chat_server):
    with ChatHarness(*chat_server.address) as h:
        h.add_device("a").add_device("b").add_device("c")
        h.settle()

        h.send("a", "hello room")
        h.settle()

        report = h.report()

        # b and c received a's message via their callbacks; a did not echo.
        d = report.delivery_of("hello room")
        assert set(d.recipients) == {"b", "c"}
        assert not d.echoed_to_sender

        # per-participant stats are populated
        assert report.participant("a").sent >= 1
        assert report.participant("b").by_type.get("chat", 0) >= 1


def test_report_counts_keyword_reaction(chat_server):
    with ChatHarness(*chat_server.address) as h:
        h.add_device("a").add_device("b")
        h.settle()

        h.send("a", "ping")  # server announces 'pong' (notice) to everyone
        h.settle()

        report = h.report()
        # both participants saw a 'pong' notice
        for name in ("a", "b"):
            assert report.participant(name).by_type.get("notice", 0) >= 1

        # the report renders without error and mentions the participants
        text = report.render()
        assert "participant" in text and "a" in text and "b" in text
