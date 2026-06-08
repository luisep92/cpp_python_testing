// The ONLY file that touches nanobind. Exposes the pure protocol/state layer
// (Layer A) to Python as the `_chat` extension module, which `chatlab`
// re-exports. This is what Mode 1 unit-tests in-process, with no network.
//
// The socket/thread-owning ChatClient (Layer B, the "device") is added in a
// later phase; that is where the GIL handling lives. Nothing here touches a
// socket, so none of these bindings need GIL care.

#include <string>
#include <vector>

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/vector.h>

#include "chat/protocol.hpp"
#include "chat/room.hpp"
#include "chat/session.hpp"

namespace nb = nanobind;
using namespace nb::literals;
using namespace chat;

NB_MODULE(_chat, m) {
    m.doc() = "Bindings for the pure chat protocol/state layer (Mode 1).";

    // ---- proto::Message ----------------------------------------------------
    // The wire key is "from"; we expose it to Python as `sender` because `from`
    // is a reserved keyword. The serialized JSON still uses "from".
    nb::class_<proto::Message>(m, "Message")
        .def(
            "__init__",
            [](proto::Message *self, std::string type, std::string sender,
               std::string text, std::vector<std::string> users,
               std::string code) {
                new (self) proto::Message{std::move(type), std::move(sender),
                                          std::move(text), std::move(users),
                                          std::move(code)};
            },
            "type"_a = "", "sender"_a = "", "text"_a = "",
            "users"_a = std::vector<std::string>{}, "code"_a = "")
        .def_rw("type", &proto::Message::type)
        .def_rw("sender", &proto::Message::from)
        .def_rw("text", &proto::Message::text)
        .def_rw("users", &proto::Message::users)
        .def_rw("code", &proto::Message::code)
        .def("__repr__", [](const proto::Message &m) {
            return "Message(type='" + m.type + "', sender='" + m.from +
                   "', text='" + m.text + "')";
        });

    // ---- encode / try_parse / ParseResult ----------------------------------
    m.def("encode", &proto::encode, "message"_a,
          "Serialize a Message to one NDJSON line (compact JSON + '\\n').");

    nb::class_<proto::ParseResult>(m, "ParseResult")
        .def_ro("ok", &proto::ParseResult::ok)
        .def_ro("message", &proto::ParseResult::message)
        .def_ro("error", &proto::ParseResult::error);

    m.def("try_parse", &proto::tryParse, "line"_a,
          "Parse one wire line into a Message. Never raises: malformed input "
          "yields ParseResult(ok=False, error='bad_json'|'not_object').");

    // ---- LineFramer --------------------------------------------------------
    nb::class_<proto::LineFramer>(m, "LineFramer")
        .def(nb::init<>())
        .def("feed", &proto::LineFramer::feed, "chunk"_a,
             "Append a chunk; return the complete lines it completes, "
             "buffering any partial trailing fragment.")
        .def_prop_ro("pending", &proto::LineFramer::pending);

    // ---- server::Target / Outbound / Room ----------------------------------
    nb::enum_<server::Target>(m, "Target")
        .value("Sender", server::Target::Sender)
        .value("Others", server::Target::Others)
        .value("All", server::Target::All);

    nb::class_<server::Outbound>(m, "Outbound")
        .def_ro("target", &server::Outbound::target)
        .def_ro("message", &server::Outbound::message)
        .def("__repr__", [](const server::Outbound &o) {
            return "Outbound(target=..., message=" + o.message.type + ")";
        });

    nb::class_<server::Room>(m, "Room")
        .def(nb::init<>())
        .def("join", &server::Room::join, "client_id"_a)
        .def("leave", &server::Room::leave, "client_id"_a)
        .def("handle_message", &server::Room::handleMessage, "client_id"_a,
             "message"_a)
        .def("users", &server::Room::users)
        .def("nick_of", &server::Room::nickOf, "client_id"_a);

    // ---- client::Session ---------------------------------------------------
    nb::class_<client::Session>(m, "Session")
        .def(nb::init<>())
        .def("compose", &client::Session::compose, "text"_a)
        .def("on_line", &client::Session::onLine, "raw_line"_a)
        .def_prop_ro("roster", &client::Session::roster);
}
