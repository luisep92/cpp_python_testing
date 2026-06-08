// Minimal dependency-free unit tests for the pure protocol/state layer.
// Wired to ctest as a single executable that returns non-zero on any failure.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "chat/protocol.hpp"
#include "chat/room.hpp"
#include "chat/session.hpp"

using namespace chat;

static int g_checks = 0;
static int g_failures = 0;

#define CHECK(cond)                                                          \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            ++g_failures;                                                    \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__,     \
                         #cond);                                             \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!((a) == (b))) {                                                 \
            ++g_failures;                                                    \
            std::fprintf(stderr, "FAIL %s:%d: %s == %s\n", __FILE__,         \
                         __LINE__, #a, #b);                                  \
        }                                                                    \
    } while (0)

static bool contains(const std::vector<std::string>& v, const std::string& s) {
    return std::find(v.begin(), v.end(), s) != v.end();
}

static proto::Message chatMsg(std::string text) {
    proto::Message m;
    m.type = "chat";
    m.text = std::move(text);
    return m;
}

static void test_encode_roundtrip() {
    proto::Message m;
    m.type = "chat";
    m.from = "alice";
    m.text = "hi";

    const std::string line = proto::encode(m);
    CHECK(!line.empty());
    CHECK_EQ(line.back(), '\n');
    // Compact + sorted keys: from, text, type.
    CHECK_EQ(line, std::string(R"({"from":"alice","text":"hi","type":"chat"})") + "\n");

    const auto r = proto::tryParse(line.substr(0, line.size() - 1));
    CHECK(r.ok);
    CHECK_EQ(r.message.type, std::string("chat"));
    CHECK_EQ(r.message.from, std::string("alice"));
    CHECK_EQ(r.message.text, std::string("hi"));
}

static void test_parse_malformed_returns_error() {
    const auto r = proto::tryParse("{not valid json");
    CHECK(!r.ok);
    CHECK_EQ(r.error, std::string("bad_json"));
}

static void test_parse_non_object_returns_error() {
    const auto r = proto::tryParse("[1,2,3]");
    CHECK(!r.ok);
    CHECK_EQ(r.error, std::string("not_object"));
}

static void test_lineframer_buffers_partial_line() {
    proto::LineFramer f;
    const auto a = f.feed(R"({"type":"chat")");  // no newline yet
    CHECK(a.empty());
    CHECK(f.pending() > 0);

    const auto b = f.feed("\n");
    CHECK_EQ(b.size(), 1u);
    CHECK_EQ(b[0], std::string(R"({"type":"chat")"));
    CHECK_EQ(f.pending(), 0u);
}

static void test_lineframer_splits_multiple_in_one_chunk() {
    proto::LineFramer f;
    const auto v = f.feed("a\nb\nc");  // a, b complete; c pending
    CHECK_EQ(v.size(), 2u);
    CHECK_EQ(v[0], std::string("a"));
    CHECK_EQ(v[1], std::string("b"));
    CHECK_EQ(f.pending(), 1u);
}

static void test_room_ping_yields_pong() {
    server::Room room;
    room.join(1);
    const auto out = room.handleMessage(1, chatMsg("ping"));

    bool pong = false;
    for (const auto& o : out) {
        if (o.message.type == "notice" && o.message.text == "pong") {
            pong = true;
            CHECK(o.target == server::Target::All);
        }
    }
    CHECK(pong);
}

static void test_room_name_command_updates_roster() {
    server::Room room;
    room.join(1);  // guest-1
    const auto out = room.handleMessage(1, chatMsg("/name alice"));

    CHECK_EQ(room.nickOf(1), std::string("alice"));

    bool roster = false;
    for (const auto& o : out) {
        if (o.message.type == "roster") {
            roster = true;
            CHECK(contains(o.message.users, "alice"));
        }
    }
    CHECK(roster);
}

static void test_room_broadcasts_to_others_not_sender() {
    server::Room room;
    room.join(1);
    const auto out = room.handleMessage(1, chatMsg("hello"));

    bool chat = false;
    for (const auto& o : out) {
        if (o.message.type == "chat") {
            chat = true;
            CHECK(o.target == server::Target::Others);
            CHECK_EQ(o.message.from, std::string("guest-1"));
            CHECK_EQ(o.message.text, std::string("hello"));
        }
    }
    CHECK(chat);
}

static void test_session_compose_and_roster_cache() {
    client::Session s;
    const auto m = s.compose("hello");
    CHECK_EQ(m.type, std::string("chat"));
    CHECK_EQ(m.text, std::string("hello"));
    CHECK(m.from.empty());  // client does not assert its own identity

    s.onLine(R"({"type":"roster","users":["a","b"]})");
    CHECK_EQ(s.roster().size(), 2u);
    CHECK(contains(s.roster(), "a"));
    CHECK(contains(s.roster(), "b"));
}

int main() {
    test_encode_roundtrip();
    test_parse_malformed_returns_error();
    test_parse_non_object_returns_error();
    test_lineframer_buffers_partial_line();
    test_lineframer_splits_multiple_in_one_chunk();
    test_room_ping_yields_pong();
    test_room_name_command_updates_roster();
    test_room_broadcasts_to_others_not_sender();
    test_session_compose_and_roster_cache();

    std::printf("%d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
