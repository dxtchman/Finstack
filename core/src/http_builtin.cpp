// The desktop HTTP client: cpp-httplib with OpenSSL. Phones and the web use the host's own HTTP instead.
#include "finstack/http.hpp"

#ifdef FINSTACK_HAS_HTTPLIB

#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
#define CPPHTTPLIB_OPENSSL_SUPPORT
#endif
#include <httplib.h>

#include "ca_bundle.hpp"
#include "finstack/url.hpp"

#include <algorithm>
#include <cctype>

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

} // namespace

std::unique_ptr<HttpTransport> makeBuiltinTransport() { return std::make_unique<HttplibTransport>(); }

} // namespace finstack

#else

namespace finstack {
std::unique_ptr<HttpTransport> makeBuiltinTransport() { return nullptr; }
} // namespace finstack

#endif
