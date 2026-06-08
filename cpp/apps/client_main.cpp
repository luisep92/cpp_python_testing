// chat-client executable: connect, print incoming messages, send stdin lines.
//
// Usage: chat-client <port> [host]
//
// The protocol/state logic lives in client::ChatClient (Layer B), the same code
// the Python binding drives as a "device" in Mode 3. Here we just wire it to a
// terminal: a handler prints received frames, the main loop reads stdin.

#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

#include "chat/client.hpp"

using namespace chat;

namespace {
void print(const proto::Message& m) {
    if (m.type == "chat") {
        std::printf("%s: %s\n", m.from.c_str(), m.text.c_str());
    } else if (m.type == "notice") {
        std::printf("* %s\n", m.text.c_str());
    } else if (m.type == "roster") {
        std::printf("* users:");
        for (const auto& u : m.users) std::printf(" %s", u.c_str());
        std::printf("\n");
    } else if (m.type == "join") {
        std::printf("* %s joined\n", m.from.c_str());
    } else if (m.type == "leave") {
        std::printf("* %s left\n", m.from.c_str());
    } else if (m.type == "error") {
        std::printf("! error (%s): %s\n", m.code.c_str(), m.text.c_str());
    }
    std::fflush(stdout);
}
}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGPIPE, SIG_IGN);

    if (argc < 2) {
        std::fprintf(stderr, "usage: chat-client <port> [host]\n");
        return 2;
    }
    const auto port = static_cast<std::uint16_t>(std::atoi(argv[1]));
    const std::string host = argc > 2 ? argv[2] : "127.0.0.1";

    client::ChatClient client;
    client.setOnMessage(print);  // set before connect (threading contract)

    try {
        client.connect(host, port);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "chat-client: %s\n", e.what());
        return 1;
    }

    std::string line;
    while (client.isConnected() && std::getline(std::cin, line)) {
        client.sendMessage(line);
    }

    client.disconnect();
    return 0;
}
