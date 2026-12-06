// The desktop HTTP client and WebSockets: cpp-httplib with OpenSSL. Phones and the web use the host's own instead.
#include "finstack/http.hpp"
#include "finstack/socket.hpp"

#ifdef FINSTACK_HAS_HTTPLIB

#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include <httplib.h>

#include "ca_bundle.hpp"
#include "finstack/url.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <thread>

namespace finstack {
namespace {

bool isContentType(const std::string& name) {
    static const std::string ct = "content-type";
    return name.size() == ct.size() && std::equal(name.begin(), name.end(), ct.begin(), [](unsigned char a, char b) {
               return std::tolower(a) == b;
           });
}

class HttplibTransport : public HttpTransport {
public:
    HttpResponse send(const HttpRequest& request) override {
        HttpResponse out;
        auto url = Url::parse(request.url);
        if (!url) {
            out.error = "Not a valid address: " + request.url;
            return out;
        }

        httplib::Client client(url->origin());
        const int seconds = std::max(1, request.timeoutMs / 1000);
        client.set_connection_timeout(std::min(seconds, 10), 0);
        client.set_read_timeout(seconds, 0);
        client.set_write_timeout(seconds, 0);
        client.set_follow_location(true);
        client.enable_server_certificate_verification(true);
        if (const auto& ca = caBundleFile(); !ca.empty()) client.set_ca_cert_path(ca);

        httplib::Headers headers;
        std::string contentType = "application/octet-stream";
        for (const auto& [k, v] : request.headers) {
            if (isContentType(k)) {
                contentType = v;
            } else {
                headers.emplace(k, v);
            }
        }

        httplib::Request req;
        req.method = request.method;
        req.path = url->path;
        req.headers = headers;
        if (!request.body.empty() || request.method == "POST" || request.method == "PUT") {
            req.body = request.body;
            req.set_header("Content-Type", contentType);
        }

        httplib::Response res;
        httplib::Error err = httplib::Error::Success;
        if (!client.send(req, res, err)) {
            out.error = httplib::to_string(err);
            if (err == httplib::Error::SSLServerVerification || err == httplib::Error::SSLServerHostnameVerification)
                out.error += " (the server's certificate is not trusted)";
            return out;
        }
        out.status = res.status;
        out.body = std::move(res.body);
        for (const auto& [k, v] : res.headers) out.headers.emplace_back(k, v);
        return out;
    }
};

// A WebSocket on a thread of its own: it connects, then reads (waking each second to see whether it should stop),
// handing each text message to the handler.
class HttplibSocket : public Socket {
public:
    HttplibSocket(std::string url, const Headers& headers, SocketHandler handler)
        : url_(std::move(url)), handler_(std::move(handler)) {
        for (const auto& [k, v] : headers) headers_.emplace(k, v);
        thread_ = std::thread([this] { run(); });
    }

    ~HttplibSocket() override {
        stop_ = true;
        if (thread_.joinable()) thread_.join();
    }

    bool send(const std::string& text) override {
        std::lock_guard<std::mutex> lock(mutex_);
        return open_ && client_ && client_->send(text);
    }

private:
    void run() {
        std::unique_ptr<httplib::ws::WebSocketClient> client;
        try {
            client = std::make_unique<httplib::ws::WebSocketClient>(url_, headers_);
        } catch (const std::exception&) {
        }
        if (!client || !client->is_valid()) {
            if (!stop_) handler_(SocketEvent::Closed, "Not a socket address: " + url_);
            return;
        }
        client->set_connection_timeout(8, 0);
        client->set_read_timeout(10, 0);  // the handshakes; reads wake each second once it's open
        client->set_write_timeout(10, 0);
        client->set_websocket_ping_interval(30);
        client->enable_server_certificate_verification(true);
        if (const auto& ca = caBundleFile(); !ca.empty()) client->set_ca_cert_path(ca);
        const auto result = client->connect();
        if (!result) {
            std::string why = httplib::to_string(result.error());
            if (result.status() > 0) why = "the server answered " + std::to_string(result.status());
            if (!stop_) handler_(SocketEvent::Closed, why);
            return;
        }
        client->set_read_timeout(1, 0);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            client_ = std::move(client);
            open_ = true;
        }
        if (!stop_) handler_(SocketEvent::Open, "");
        std::string why = "closed";
        while (!stop_) {
            std::string message;
            const auto r = client_->read(message);
            if (r == httplib::ws::ReadResult::Timeout || r == httplib::ws::ReadResult::Binary) continue;
            if (r == httplib::ws::ReadResult::Text) {
                if (!stop_) handler_(SocketEvent::Text, message);
                continue;
            }
            why = client_->close_reason().empty() ? "the connection dropped" : client_->close_reason();
            break;
        }
        std::unique_ptr<httplib::ws::WebSocketClient> done;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            open_ = false;
            done = std::move(client_);
        }
        done.reset();  // says goodbye to the server when it's still there
        if (!stop_) handler_(SocketEvent::Closed, why);
    }

    std::string url_;
    httplib::Headers headers_;
    SocketHandler handler_;
    std::atomic<bool> stop_{false};
    std::mutex mutex_;  // guards client_ and open_ against send()
    std::unique_ptr<httplib::ws::WebSocketClient> client_;
    bool open_ = false;
    std::thread thread_;
};

class HttplibSockets : public SocketTransport {
public:
    std::unique_ptr<Socket> open(const std::string& url, const Headers& headers, SocketHandler handler) override {
        return std::make_unique<HttplibSocket>(url, headers, std::move(handler));
    }
};

} // namespace

std::unique_ptr<HttpTransport> makeBuiltinTransport() { return std::make_unique<HttplibTransport>(); }
std::unique_ptr<SocketTransport> makeBuiltinSocketTransport() { return std::make_unique<HttplibSockets>(); }

} // namespace finstack

#else

namespace finstack {
std::unique_ptr<HttpTransport> makeBuiltinTransport() { return nullptr; }
std::unique_ptr<SocketTransport> makeBuiltinSocketTransport() { return nullptr; }
} // namespace finstack

#endif
