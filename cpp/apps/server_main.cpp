// chat-server executable: bind a port, print the readiness sentinel, run.
//
// Usage: chat-server [port]
//   port defaults to 0, i.e. let the OS pick a free ephemeral port. The actual
//   port is printed as "READY <port>" on stdout (flushed) AFTER bind+listen, so
//   a test harness can wait on that line instead of sleeping, then connect.

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

#include "chat/server.hpp"

using namespace chat;

namespace {
server::ChatServer* g_server = nullptr;

void handleSignal(int /*sig*/) {
    if (g_server) g_server->stop();  // unblock accept(); run() returns; clean exit
}
}  // namespace

int main(int argc, char** argv) {
    // A client vanishing mid-write must not kill us with SIGPIPE.
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    std::uint16_t port = 0;
    if (argc > 1) port = static_cast<std::uint16_t>(std::atoi(argv[1]));

    server::ChatServer srv;
    g_server = &srv;

    std::uint16_t bound = 0;
    try {
        bound = srv.bind("127.0.0.1", port);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "chat-server: %s\n", e.what());
        return 1;
    }

    std::printf("READY %u\n", static_cast<unsigned>(bound));
    std::fflush(stdout);

    srv.run();
    return 0;
}
