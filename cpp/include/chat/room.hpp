#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "chat/message.hpp"

namespace chat::server {

using ClientId = std::uint64_t;

// Where an Outbound should go, relative to the client that triggered it. The
// I/O shell (ChatServer) resolves these against its live connection table.
enum class Target {
    Sender,  // only the originating client
    Others,  // everyone except the originating client
    All      // everyone, including the originating client
};

struct Outbound {
    Target target;
    proto::Message message;
};

// Pure chat-room business logic: the roster of nicknames plus reactions to
// messages (commands and keywords). No sockets, no threads — fully testable
// in-process (Mode 1). The I/O shell owns the mutex and the actual sending.
class Room {
public:
    // Register a newly-connected client; assigns provisional nick "guest-N".
    // Returns the join + roster Outbounds to emit.
    std::vector<Outbound> join(ClientId id);

    // Remove a client. Returns the leave + roster Outbounds (to the others).
    std::vector<Outbound> leave(ClientId id);

    // Handle one decoded inbound message from `id`: applies commands (/name,
    // /who), the keyword reaction (ping -> pong) and normal broadcast.
    std::vector<Outbound> handleMessage(ClientId id, const proto::Message& in);

    // Connected nicknames, in join order (ClientIds are monotonic).
    std::vector<std::string> users() const;

    // Nick currently assigned to `id`, or "" if unknown.
    std::string nickOf(ClientId id) const;

private:
    std::vector<Outbound> handleCommand(ClientId id, const std::string& text);
    proto::Message rosterMessage() const;

    std::map<ClientId, std::string> nicks_;  // id -> nick, ordered by id
    std::uint64_t guestCounter_ = 0;
};

}  // namespace chat::server
