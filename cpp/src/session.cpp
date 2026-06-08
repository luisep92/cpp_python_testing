#include "chat/session.hpp"

namespace chat::client {

proto::Message Session::compose(const std::string& text) const {
    proto::Message m;
    m.type = "chat";
    m.text = text;
    return m;
}

proto::ParseResult Session::onLine(std::string_view rawLine) {
    proto::ParseResult r = proto::tryParse(rawLine);
    if (r.ok && r.message.type == "roster") {
        roster_ = r.message.users;
    }
    return r;
}

}  // namespace chat::client
