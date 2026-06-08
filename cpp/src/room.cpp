#include "chat/room.hpp"

#include <string>

namespace chat::server {

namespace {

proto::Message notice(std::string text) {
    proto::Message m;
    m.type = "notice";
    m.from = "server";
    m.text = std::move(text);
    return m;
}

std::string trim(const std::string& s) {
    const auto first = s.find_first_not_of(" \t");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t");
    return s.substr(first, last - first + 1);
}

std::string joinWith(const std::vector<std::string>& items, const std::string& sep) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) out += sep;
        out += items[i];
    }
    return out;
}

}  // namespace

std::vector<Outbound> Room::join(ClientId id) {
    const std::string nick = "guest-" + std::to_string(++guestCounter_);
    nicks_[id] = nick;

    proto::Message joined;
    joined.type = "join";
    joined.from = nick;

    // Others learn that someone joined; everyone (incl. the newcomer, so its
    // list_users() works immediately) gets the fresh roster.
    return {{Target::Others, joined}, {Target::All, rosterMessage()}};
}

std::vector<Outbound> Room::leave(ClientId id) {
    const auto it = nicks_.find(id);
    if (it == nicks_.end()) return {};

    proto::Message left;
    left.type = "leave";
    left.from = it->second;
    nicks_.erase(it);

    // The leaver is going away; only the others are notified / re-rostered.
    return {{Target::Others, left}, {Target::Others, rosterMessage()}};
}

std::vector<Outbound> Room::handleMessage(ClientId id, const proto::Message& in) {
    const auto it = nicks_.find(id);
    if (it == nicks_.end()) return {};  // unknown client, ignore
    const std::string nick = it->second;

    // In this minimal protocol only "chat" carries client intent.
    if (in.type != "chat") return {};

    const std::string& text = in.text;

    // Commands: text starting with '/'.
    if (!text.empty() && text.front() == '/') {
        return handleCommand(id, text);
    }

    std::vector<Outbound> out;

    // Keyword reaction (additive): an exact "ping" makes the server announce
    // "pong" to the whole room, in addition to the normal broadcast below.
    if (text == "ping") {
        out.push_back({Target::All, notice("pong")});
    }

    // Normal chat: stamp the sender's nick and broadcast to the others.
    proto::Message msg;
    msg.type = "chat";
    msg.from = nick;
    msg.text = text;
    out.push_back({Target::Others, msg});
    return out;
}

std::vector<Outbound> Room::handleCommand(ClientId id, const std::string& text) {
    std::string cmd = text;
    std::string arg;
    if (const auto sp = text.find(' '); sp != std::string::npos) {
        cmd = text.substr(0, sp);
        arg = trim(text.substr(sp + 1));
    }

    if (cmd == "/name") {
        if (arg.empty()) {
            return {{Target::Sender, notice("usage: /name <nick>")}};
        }
        nicks_[id] = arg;
        return {{Target::Sender, notice("you are now " + arg)},
                {Target::All, rosterMessage()}};
    }

    if (cmd == "/who") {
        return {{Target::Sender, notice(joinWith(users(), ", "))}};
    }

    return {{Target::Sender, notice("unknown command: " + cmd)}};
}

std::vector<std::string> Room::users() const {
    std::vector<std::string> v;
    v.reserve(nicks_.size());
    for (const auto& [id, nick] : nicks_) v.push_back(nick);
    return v;
}

std::string Room::nickOf(ClientId id) const {
    const auto it = nicks_.find(id);
    return it == nicks_.end() ? std::string() : it->second;
}

proto::Message Room::rosterMessage() const {
    proto::Message m;
    m.type = "roster";
    m.users = users();
    return m;
}

}  // namespace chat::server
