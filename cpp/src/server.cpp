#include "chat/server.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <stdexcept>
#include <string_view>
#include <thread>

#include "chat/protocol.hpp"

// macOS lacks MSG_NOSIGNAL; SIGPIPE is ignored process-wide in the exe instead.
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace chat::server {

// ---------------------------------------------------------------------------
// TcpConnection
// ---------------------------------------------------------------------------
TcpConnection::TcpConnection(int fd, ClientId id, ChatServer* server)
    : fd_(fd), id_(id), server_(server) {}

TcpConnection::~TcpConnection() {
    if (fd_ >= 0) ::close(fd_);
}

void TcpConnection::start() {
    // Keep `this` alive for the whole loop by handing the thread a shared_ptr;
    // the thread is detached, so nothing ever needs to join it.
    auto self = shared_from_this();
    std::thread([self]() { self->recvLoop(); }).detach();
}

void TcpConnection::send(const std::string& bytes) {
    std::lock_guard<std::mutex> lk(sendMutex_);
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        const ssize_t n =
            ::send(fd_, bytes.data() + sent, bytes.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) return;  // peer gone mid-write; drop silently
        sent += static_cast<std::size_t>(n);
    }
}

void TcpConnection::closeSocket() {
    ::shutdown(fd_, SHUT_RDWR);
}

void TcpConnection::recvLoop() {
    proto::LineFramer framer;
    char buf[4096];
    while (true) {
        const ssize_t n = ::recv(fd_, buf, sizeof(buf), 0);
        if (n <= 0) break;  // 0 = orderly close, <0 = error
        for (const auto& line :
             framer.feed(std::string_view(buf, static_cast<std::size_t>(n)))) {
            server_->onLine(id_, line);
        }
    }
    server_->onDisconnect(id_);
}

// ---------------------------------------------------------------------------
// ChatServer
// ---------------------------------------------------------------------------
std::uint16_t ChatServer::bind(const std::string& host, std::uint16_t port) {
    listenFd_ = ::socket(AF_INET, SOCK_STREAM, 0);
    if (listenFd_ < 0) throw std::runtime_error("socket() failed");

    int opt = 1;
    ::setsockopt(listenFd_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
        throw std::runtime_error("invalid host: " + host);

    if (::bind(listenFd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0)
        throw std::runtime_error("bind() failed");
    if (::listen(listenFd_, 16) < 0)
        throw std::runtime_error("listen() failed");

    sockaddr_in actual{};
    socklen_t len = sizeof(actual);
    ::getsockname(listenFd_, reinterpret_cast<sockaddr*>(&actual), &len);
    return ntohs(actual.sin_port);
}

void ChatServer::run() {
    running_ = true;
    while (running_) {
        const int fd = ::accept(listenFd_, nullptr, nullptr);
        if (fd < 0) break;  // stop() shut the listen socket, or a fatal error
        onConnect(fd);
    }
}

void ChatServer::stop() {
    running_ = false;
    if (listenFd_ >= 0) ::shutdown(listenFd_, SHUT_RDWR);  // unblock accept()
}

void ChatServer::onConnect(int fd) {
    std::shared_ptr<TcpConnection> conn;
    SendList sendlist;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        const ClientId id = nextId_++;
        conn = std::make_shared<TcpConnection>(fd, id, this);
        conns_[id] = conn;
        sendlist = resolveLocked(id, room_.join(id));
    }
    for (auto& [c, bytes] : sendlist) c->send(bytes);
    conn->start();
}

void ChatServer::onLine(ClientId id, const std::string& line) {
    const proto::ParseResult pr = proto::tryParse(line);
    SendList sendlist;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        std::vector<Outbound> out;
        if (pr.ok) {
            out = room_.handleMessage(id, pr.message);
        } else {
            proto::Message err;
            err.type = "error";
            err.code = pr.error;
            err.text = "could not parse line";
            out.push_back({Target::Sender, err});
        }
        sendlist = resolveLocked(id, out);
    }
    for (auto& [c, bytes] : sendlist) c->send(bytes);
}

void ChatServer::onDisconnect(ClientId id) {
    SendList sendlist;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        sendlist = resolveLocked(id, room_.leave(id));  // Others: excludes id
        conns_.erase(id);
    }
    for (auto& [c, bytes] : sendlist) c->send(bytes);
}

ChatServer::SendList ChatServer::resolveLocked(ClientId trigger,
                                               const std::vector<Outbound>& out) {
    SendList result;
    for (const auto& o : out) {
        const std::string bytes = proto::encode(o.message);
        for (const auto& [id, conn] : conns_) {
            bool include = false;
            switch (o.target) {
                case Target::Sender: include = (id == trigger); break;
                case Target::Others: include = (id != trigger); break;
                case Target::All:    include = true;            break;
            }
            if (include) result.emplace_back(conn, bytes);
        }
    }
    return result;
}

}  // namespace chat::server
