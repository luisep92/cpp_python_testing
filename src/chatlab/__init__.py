"""chatlab — testing modes for hybrid C++/Python systems.

Public surface:

- The pure protocol/state layer, bound from C++ via nanobind and re-exported
  here: ``Message``, ``encode``, ``try_parse``, ``ParseResult``, ``LineFramer``,
  ``Room``, ``Outbound``, ``Target``, ``Session`` (used by Mode 1).
- ``wire`` — the Python NDJSON codec the mock client speaks (Modes 2 & 3).
- ``MockClient`` — a stdlib-only TCP client that speaks the wire protocol and can
  do what the C++ client can't, e.g. send malformed JSON (Modes 2 & 3).
"""

from ._chat import (
    ChatClient,
    LineFramer,
    Message,
    Outbound,
    ParseResult,
    Room,
    Session,
    Target,
    encode,
    try_parse,
)
from . import wire
from .mock_client import MockClient
from .server_process import ServerProcess
from .harness import ChatHarness, Report

__all__ = [
    "Message",
    "encode",
    "try_parse",
    "ParseResult",
    "LineFramer",
    "Room",
    "Outbound",
    "Target",
    "Session",
    "ChatClient",
    "wire",
    "MockClient",
    "ServerProcess",
    "ChatHarness",
    "Report",
]
