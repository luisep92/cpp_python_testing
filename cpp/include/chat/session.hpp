#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "chat/message.hpp"
#include "chat/protocol.hpp"

namespace chat::client {

// Pure client-side protocol/state logic: turn user input into outbound messages
// and turn inbound wire lines into decoded events, caching the roster. No
// sockets — this is what Mode 1 unit-tests and what the bound ChatClient drives.
class Session {
public:
    // Build the outbound Message for a line of user input. Text starting with
    // '/' is still a plain "chat" message — the server interprets commands, so
    // the client need not know the command set.
    proto::Message compose(const std::string& text) const;

    // Feed one raw inbound line; returns the decoded result. Updates the cached
    // roster when a "roster" message arrives.
    proto::ParseResult onLine(std::string_view rawLine);

    // Last roster snapshot seen (from "roster" messages).
    std::vector<std::string> roster() const { return roster_; }

private:
    std::vector<std::string> roster_;
};

}  // namespace chat::client
