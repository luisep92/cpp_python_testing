#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "chat/message.hpp"

namespace chat::proto {

// Serialize a Message to one NDJSON line: compact JSON + a single '\n'.
std::string encode(const Message& m);

// Outcome of parsing one wire line into a Message. Never carries an exception.
struct ParseResult {
    bool ok = false;        // true iff `message` is valid
    Message message;        // valid iff ok
    std::string error;      // error code iff !ok ("bad_json" | "not_object")
};

// Parse exactly one line (newline already stripped) into a Message.
// Never throws: malformed input yields {ok=false, error=...} so a parse failure
// can become an "error" frame instead of an exception escaping a socket thread.
ParseResult tryParse(std::string_view line);

// Reassembles newline-delimited frames from arbitrary TCP chunks. A single JSON
// object can split across recv() calls, and several can arrive in one read, so
// feed() returns the complete lines and retains any partial trailing fragment
// for the next call. This is the ONLY framing implementation; the Python mock
// replicates this exact behavior.
class LineFramer {
public:
    // Append a raw chunk; return the complete lines it completes (newline
    // stripped), retaining an incomplete trailing fragment for the next feed().
    std::vector<std::string> feed(std::string_view chunk);

    // Number of buffered bytes not yet terminated by '\n'.
    std::size_t pending() const { return buffer_.size(); }

private:
    std::string buffer_;
};

}  // namespace chat::proto
