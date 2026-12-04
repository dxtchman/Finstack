#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace finstack {

using Headers = std::vector<std::pair<std::string, std::string>>;

struct HttpRequest {
    std::string method = "GET";
    std::string url;
    Headers headers;
    std::string body;
    int timeoutMs = 15000;
};

struct HttpResponse {
    int status = 0;         // 0: no answer (see error)
    Headers headers;
    std::string body;
    std::string error;      // why there was no answer

    bool answered() const { return status != 0; }
    bool ok() const { return status >= 200 && status < 300; }
    // First header with this name, case-insensitive; empty when absent.
    std::string header(const std::string& name) const;
};

// Sends requests. Implementations: the built-in desktop client (cpp-httplib), and the host's own HTTP passed
// in through finstack.h on phones and the web. Must be safe to call from several threads at once.
class HttpTransport {
public:
    virtual ~HttpTransport() = default;
    virtual HttpResponse send(const HttpRequest& request) = 0;
};

// The desktop client; nullptr when this build has none (FINSTACK_WITH_HTTPLIB off).
std::unique_ptr<HttpTransport> makeBuiltinTransport();

// "Name: value" lines joined by '\n', as finstack.h passes them.
std::string joinHeaderLines(const Headers& headers);
Headers splitHeaderLines(const std::string& lines);

} // namespace finstack
