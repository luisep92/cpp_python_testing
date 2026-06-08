#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "chat/room.hpp"

namespace chat::server {

class ChatServer;

// One connected client socket plus its receive loop. Held as a shared_ptr so a
// detached receive thread can keep the object alive until its loop ends, even
// after the server has dropped it from the connection table.
class TcpConnection : public std::enable_shared_from_this<TcpConnection> {
public:
    TcpConnection(int fd, ClientId id, ChatServer* server);
    ~TcpConnection();

    void start();                          // launch the (detached) receive thread
    void send(const std::string& bytes);   // thread-safe write of raw bytes
    void closeSocket();                    // shut the fd to break a blocked recv()

    ClientId id() const { return id_; }

private:
    void recvLoop();

    int fd_;
    ClientId id_;
    ChatServer* server_;
    std::mutex sendMutex_;  // serializes concurrent writes to this socket
};

// TCP chat server: an accept loop plus a single global Room guarded by one
// mutex, one std::thread per connection. All business logic lives in Room; this
// class is the I/O shell (Layer B) and is exercised only by Modes 2 & 3.
class ChatServer {
public:
    ChatServer() = default;

    // Bind to host:port (port 0 => OS-assigned). Returns the actual bound port.
    // Throws std::runtime_error on failure.
    std::uint16_t bind(const std::string& host, std::uint16_t port);

    // Run the accept loop until stop() is called (or the listen socket closes).
    void run();
    void stop();

private:
    friend class TcpConnection;

    void onConnect(int fd);
    void onLine(ClientId id, const std::string& line);   // called by a recv thread
    void onDisconnect(ClientId id);                      // called by a recv thread

    // Resolve `out` against the live connection table (mutex_ MUST be held) into
    // a list of (connection, bytes) to send AFTER releasing the lock, so no
    // blocking write ever happens while holding the room mutex.
    using SendList =
        std::vector<std::pair<std::shared_ptr<TcpConnection>, std::string>>;
    SendList resolveLocked(ClientId trigger, const std::vector<Outbound>& out);

    int listenFd_ = -1;
    std::atomic<bool> running_{false};
    std::mutex mutex_;  // guards room_ and conns_
    Room room_;
    std::map<ClientId, std::shared_ptr<TcpConnection>> conns_;
    ClientId nextId_ = 1;
};

}  // namespace chat::server
