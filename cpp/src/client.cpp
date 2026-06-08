#include "chat/client.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <stdexcept>
#include <string_view>

#include "chat/protocol.hpp"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

namespace chat::client {

ChatClient::~ChatClient() {
    disconnect();
}

void ChatClient::setOnMessage(MessageHandler handler) {
    handler_ = std::move(handler);
}

void ChatClient::connect(const std::string& host, std::uint16_t port) {
    if (connected_.load()) throw std::runtime_error("already connected");

    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) throw std::runtime_error("socket() failed");

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
        ::close(fd);
        throw std::runtime_error("invalid host: " + host);
    }
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        throw std::runtime_error("connect() failed");
    }

    fd_ = fd;
    connected_.store(true);
    // handler_ was set before now (the threading contract), so the receive
    // thread can read it without a lock for the life of the connection.
    thread_ = std::thread([this] { recvLoop(); });
}

void ChatClient::disconnect() {
    const bool was = connected_.exchange(false);
    (void)was;
    if (fd_ >= 0) ::shutdown(fd_, SHUT_RDWR);  // unblock the receive thread's recv()
    if (thread_.joinable()) thread_.join();
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void ChatClient::sendMessage(const std::string& text) {
    if (!connected_.load()) throw std::runtime_error("not connected");
    const std::string bytes = proto::encode(session_.compose(text));

    std::lock_guard<std::mutex> lk(sendMutex_);
    std::size_t sent = 0;
    while (sent < bytes.size()) {
        const ssize_t n =
            ::send(fd_, bytes.data() + sent, bytes.size() - sent, MSG_NOSIGNAL);
        if (n <= 0) return;  // peer gone; the receive loop will observe the close
        sent += static_cast<std::size_t>(n);
    }
}

std::vector<std::string> ChatClient::listUsers() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return session_.roster();
}

void ChatClient::recvLoop() {
    proto::LineFramer framer;
    char buf[4096];
    while (connected_.load()) {
        const ssize_t n = ::recv(fd_, buf, sizeof(buf), 0);
        if (n <= 0) break;  // 0 = closed, <0 = error

        for (const auto& line :
             framer.feed(std::string_view(buf, static_cast<std::size_t>(n)))) {
            proto::Message msg;
            bool ok = false;
            {
                std::lock_guard<std::mutex> lk(mutex_);
                const proto::ParseResult r = session_.onLine(line);  // updates roster
                ok = r.ok;
                msg = r.message;
            }
            // Call the handler WITHOUT holding mutex_ (so list_users() can't
            // deadlock against a handler that re-enters the client) and WITHOUT
            // copying it (so no Python ref is destroyed off-GIL on this thread).
            if (ok && handler_) handler_(msg);
        }
    }
    connected_.store(false);
}

}  // namespace chat::client
