"""The Python side of the NDJSON wire protocol.

The mock client (Modes 2 & 3) must produce and read the *same bytes* the C++
client does. This is the ONE Python implementation of the framing — and a Mode-1
test pins it to the C++ ``encode()`` byte-for-byte so the two can never silently
diverge.

That guard is the whole point: a second implementation is unavoidable for a
network mock, so we make it *provably faithful* to the real one instead of
pretending it doesn't exist. The anti-pattern the article warns against is the
opposite — reimplementing the protocol in the test layer and asserting your copy
against itself, where a shared bug yields a false-green test.
"""

from __future__ import annotations

import json


def encode(message: dict) -> bytes:
    """Serialize a message dict to one NDJSON frame: compact JSON + ``\\n``.

    Keys are sorted to match nlohmann/json's ``std::map`` ordering on the C++
    side, and separators are compact (no spaces), so the bytes are identical.
    """
    line = json.dumps(message, sort_keys=True, separators=(",", ":"))
    return (line + "\n").encode("utf-8")


def decode(line: bytes | str) -> dict:
    """Parse one wire line (trailing newline optional) into a dict."""
    if isinstance(line, bytes):
        line = line.decode("utf-8")
    return json.loads(line)
