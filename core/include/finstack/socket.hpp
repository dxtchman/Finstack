#pragma once

// WebSockets to servers: Jellyfin's remote control (the commands other devices send this one) and its live list of
// what plays where. The desktop opens them over the built-in HTTP client; phones through the host (finstack.h).
#include <functional>
#include <memory>
#include <string>

#include "finstack/http.hpp"

namespace finstack {

enum class SocketEvent { Open, Text, Closed };

// What happens on a socket: it opened, a text message came, or it closed (or never opened; text says why).
// Called on the transport's threads, one call at a time per socket, and never again after Closed or after the
// socket is gone.
using SocketHandler = std::function<void(SocketEvent event, const std::string& text)>;

// One open (or opening) socket. Destroying it closes it; the handler hears nothing after the destructor returns.
class Socket {
public:
    virtual ~Socket() = default;
    // Sends one text message; false when it isn't open.
    virtual bool send(const std::string& text) = 0;
};

class SocketTransport {
public:
    virtual ~SocketTransport() = default;
    // Starts opening a socket to url (ws:// or wss://) and returns at once; the handler hears how it went.
    // nullptr when it can't even start (the handler then hears nothing).
    virtual std::unique_ptr<Socket> open(const std::string& url, const Headers& headers, SocketHandler handler) = 0;
};

// The desktop's sockets (cpp-httplib); nullptr when this build has no built-in HTTP client.
std::unique_ptr<SocketTransport> makeBuiltinSocketTransport();

} // namespace finstack
