// The ONLY file that touches nanobind. Exposes the pure protocol/state layer
// (Layer A) to Python as the `_chat` extension module, which `chatlab`
// re-exports. This is what Mode 1 unit-tests in-process, with no network.
//
// The socket/thread-owning ChatClient (Layer B, the "device") is added in a
// later phase; that is where the GIL handling lives. Nothing here touches a
// socket, so none of these bindings need GIL care.

#include <cstdint>
#include <string>
#include <vector>

#include <nanobind/nanobind.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/vector.h>

#include "chat/client.hpp"
#include "chat/protocol.hpp"
#include "chat/room.hpp"
#include "chat/session.hpp"

namespace nb = nanobind;
using namespace nb::literals;
using namespace chat;

namespace {

// Owns a real C++ ChatClient and bridges its receive thread to a Python
// callback. ALL the GIL choreography lives here; chat_core never sees Python.
struct BoundClient {
    chat::client::ChatClient inner;

    ~BoundClient() {
        // nanobind runs this destructor with the GIL HELD. The C++ receive
        // thread may be blocked trying to ACQUIRE the GIL to call the Python
        // handler, so joining it while holding the GIL would deadlock. Release
        // the GIL across the stop+join; it is re-acquired when `rel` goes out of
        // scope, BEFORE `inner` (which owns the Python callable) is destroyed —
        // so that callable is released with the GIL held.
        nb::gil_scoped_release rel;
        inner.disconnect();
    }
};

}  // namespace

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

    // ---- client::ChatClient — the bound "device" (Layer B) -----------------
    // A real networked C++ client driven from Python, with a Python on_message
    // listener invoked from the C++ receive thread. The GIL handling is the
    // teaching payoff: blocking calls release the GIL, the handler re-acquires
    // it, and ~BoundClient releases it across the join (see above).
    nb::class_<BoundClient>(m, "ChatClient")
        .def(nb::init<>())
        .def(
            "set_on_message",
            [](BoundClient& c, nb::callable cb) {
                // Set BEFORE connect(): the receive thread reads the handler
                // unlocked for the life of the connection.
                c.inner.setOnMessage([cb](const proto::Message& m) {
                    nb::gil_scoped_acquire gil;  // foreign C++ thread -> Python
                    cb(m);
                });
            },
            "callback"_a)
        .def(
            "connect",
            [](BoundClient& c, const std::string& host, std::uint16_t port) {
                c.inner.connect(host, port);
            },
            "host"_a, "port"_a, nb::call_guard<nb::gil_scoped_release>())
        .def("disconnect", [](BoundClient& c) {
            {
                nb::gil_scoped_release rel;  // release across the join: no deadlock
                c.inner.disconnect();
            }
            // The receive thread is joined; now clear the handler with the GIL
            // held. This releases the captured Python callable and BREAKS the
            // reference cycle device -> ChatClient -> handler -> device's bound
            // method -> device, which Python's GC cannot see through C++.
            c.inner.setOnMessage(nullptr);
        })
        .def("is_connected",
             [](BoundClient& c) { return c.inner.isConnected(); })
        .def(
            "send_message",
            [](BoundClient& c, const std::string& text) {
                c.inner.sendMessage(text);
            },
            "text"_a, nb::call_guard<nb::gil_scoped_release>())
        .def(
            "list_users", [](BoundClient& c) { return c.inner.listUsers(); },
            nb::call_guard<nb::gil_scoped_release>());
}
