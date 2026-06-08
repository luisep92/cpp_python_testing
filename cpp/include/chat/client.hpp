#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "chat/message.hpp"
#include "chat/session.hpp"

namespace chat::client {

// A real networked chat client: owns a socket and a background receive thread,
// delegates protocol/state to a pure Session. This is Layer B (I/O shell) — and
// the object the Python binding exposes as the "device" used by Mode 3.
//
// IMPORTANT (threading contract): set the message handler BEFORE connect(). The
// receive thread reads the handler without a lock for the life of the
// connection, so it must not be reassigned while connected. The binding's GIL
// choreography (acquire in the handler, release around connect/disconnect/send)
// lives entirely in the binding layer — this class never mentions Python.
class ChatClient {
public:
    using MessageHandler = std::function<void(const proto::Message&)>;

    ChatClient() = default;
    ~ChatClient();

    ChatClient(const ChatClient&) = delete;
    ChatClient& operator=(const ChatClient&) = delete;

    // Set the handler invoked for each decoded inbound message, on the receive
    // thread. Call this before connect().
    void setOnMessage(MessageHandler handler);

    void connect(const std::string& host, std::uint16_t port);  // throws on failure
    void disconnect();                                          // idempotent; joins
    bool isConnected() const { return connected_.load(); }

    // Compose `text` into a chat message and send it. The server stamps the
    // sender nick, so the client never asserts its own identity.
    void sendMessage(const std::string& text);

    // Nicknames currently in the room, from the Session's roster cache (kept up
    // to date by the server's "roster" pushes).
    std::vector<std::string> listUsers() const;

private:
    void recvLoop();

    int fd_ = -1;
    std::atomic<bool> connected_{false};
    std::thread thread_;
    mutable std::mutex mutex_;  // guards session_
    std::mutex sendMutex_;      // serializes concurrent sends
    Session session_;
    MessageHandler handler_;    // set before connect(); read unlocked by recvLoop
};

}  // namespace chat::client
