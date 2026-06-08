#include "chat/protocol.hpp"

#include <nlohmann/json.hpp>

namespace chat::proto {

using nlohmann::json;

void to_json(json& j, const Message& m) {
    // Emit only the fields relevant to `type`. Keys come out sorted because
    // nlohmann's default object is a std::map (see message.hpp).
    j = json::object();
    j["type"] = m.type;
    if (!m.from.empty()) j["from"] = m.from;
    if (!m.text.empty()) j["text"] = m.text;
    if (!m.code.empty()) j["code"] = m.code;
    if (m.type == "roster") j["users"] = m.users;
}

void from_json(const json& j, Message& m) {
    // Tolerant reads: missing fields default to empty rather than throwing.
    m.type = j.value("type", "");
    m.from = j.value("from", "");
    m.text = j.value("text", "");
    m.code = j.value("code", "");
    if (j.contains("users") && j.at("users").is_array()) {
        m.users = j.at("users").get<std::vector<std::string>>();
    } else {
        m.users.clear();
    }
}

std::string encode(const Message& m) {
    const json j = m;        // via to_json
    return j.dump() + "\n";  // compact (no indent) => sorted, separator-free
}

ParseResult tryParse(std::string_view line) {
    // Non-throwing parse: a syntax error yields a "discarded" value instead of
    // throwing, so a bad line never crashes a connection thread.
    const json j = json::parse(line.begin(), line.end(), /*cb=*/nullptr,
                               /*allow_exceptions=*/false);
    if (j.is_discarded()) return {false, {}, "bad_json"};
    if (!j.is_object()) return {false, {}, "not_object"};

    ParseResult r;
    r.ok = true;
    r.message = j.get<Message>();  // via from_json
    return r;
}

std::vector<std::string> LineFramer::feed(std::string_view chunk) {
    buffer_.append(chunk.data(), chunk.size());

    std::vector<std::string> lines;
    std::size_t start = 0;
    for (std::size_t nl = buffer_.find('\n', start); nl != std::string::npos;
         nl = buffer_.find('\n', start)) {
        lines.emplace_back(buffer_.substr(start, nl - start));
        start = nl + 1;
    }
    buffer_.erase(0, start);  // keep only the unterminated tail
    return lines;
}

}  // namespace chat::proto
