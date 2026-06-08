#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace chat::proto {

// A single chat protocol message. One flat struct, discriminated by `type`.
// Only the fields relevant to a given `type` are populated/emitted:
//
//   chat   (client -> server): {"text":"hi","type":"chat"}
//   chat   (server -> clients): {"from":"alice","text":"hi","type":"chat"}
//   notice (server reaction):   {"from":"server","text":"pong","type":"notice"}
//   roster (server push):       {"type":"roster","users":["alice","guest-2"]}
//   join / leave:               {"from":"alice","type":"join"}
//   error:                      {"code":"bad_json","text":"...","type":"error"}
//
// Kept deliberately minimal — this is teaching substrate, not a real protocol.
struct Message {
    std::string type;                // discriminator (always present)
    std::string from;                // sender nick (server-stamped on broadcast)
    std::string text;                // message body / notice / error text
    std::vector<std::string> users;  // roster snapshot (type == "roster")
    std::string code;                // error code (type == "error")
};

// ADL (de)serialization hooks for nlohmann/json. to_json emits only the fields
// relevant to `type`, so the compact wire form matches the documented schema.
// Because nlohmann's default object is a std::map, dump() emits keys sorted
// lexicographically — which is exactly what the Python mock reproduces with
// json.dumps(..., sort_keys=True, separators=(",", ":")). See DECISIONS.md.
void to_json(nlohmann::json& j, const Message& m);
void from_json(const nlohmann::json& j, Message& m);

}  // namespace chat::proto
