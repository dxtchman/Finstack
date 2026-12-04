#pragma once

// A pretend Jellyfin for the tests: answers the core's requests from the fixture files, and records what it was
// asked, so tests can check both directions.
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "finstack/http.hpp"

namespace fstest {

inline std::string fixture(const std::string& name) {
    std::ifstream in(std::string(FINSTACK_FIXTURES) + "/" + name, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

struct FakeJellyfin : finstack::HttpTransport {
    std::string base = "http://192.168.1.20:8096";
    std::string password = "hunter2";
    std::string productName = "Jellyfin Server";
    bool offline = false;            // every request fails as if the server were off
    bool tokenRevoked = false;       // the token stops working
    std::vector<finstack::HttpRequest> seen;
    std::mutex mutex;

    finstack::HttpResponse send(const finstack::HttpRequest& r) override {
        std::lock_guard<std::mutex> lock(mutex);
        seen.push_back(r);
        finstack::HttpResponse out;
        if (offline || r.url.rfind(base, 0) != 0) {
            out.error = "Could not establish connection";
            return out;
        }
        const std::string path = r.url.substr(base.size());
        if (path == "/System/Info/Public") {
            std::string body = fixture("jellyfin/system_info_public.json");
            const std::string from = "\"Jellyfin Server\"";
            body.replace(body.find(from), from.size(), "\"" + productName + "\"");
            return reply(200, body);
        }
        if (path == "/Users/AuthenticateByName" && r.method == "POST") {
            if (r.body.find("\"Pw\":\"" + password + "\"") == std::string::npos) return reply(401, "");
            return reply(200, fixture("jellyfin/authenticate_by_name.json"));
        }
        if (path.rfind("/UserViews", 0) == 0) {
            if (tokenRevoked || authToken(r) != "6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f") return reply(401, "");
            return reply(200, fixture("jellyfin/user_views.json"));
        }
        if (path == "/Sessions/Logout") return reply(204, "");
        return reply(404, "");
    }

    static std::string authorization(const finstack::HttpRequest& r) {
        for (const auto& [k, v] : r.headers)
            if (k == "Authorization") return v;
        return {};
    }
    static std::string authToken(const finstack::HttpRequest& r) {
        const std::string a = authorization(r);
        const auto at = a.find("Token=\"");
        if (at == std::string::npos) return {};
        return a.substr(at + 7, a.find('"', at + 7) - (at + 7));
    }

    size_t count(const std::string& pathPrefix) {
        std::lock_guard<std::mutex> lock(mutex);
        size_t n = 0;
        for (const auto& r : seen)
            if (r.url.rfind(base + pathPrefix, 0) == 0) ++n;
        return n;
    }

private:
    static finstack::HttpResponse reply(int status, std::string body) {
        finstack::HttpResponse out;
        out.status = status;
        out.body = std::move(body);
        out.headers = {{"Content-Type", "application/json"}};
        return out;
    }
};

// Hands the core a transport that it owns but that forwards to a FakeJellyfin the test keeps.
struct Forward : finstack::HttpTransport {
    explicit Forward(finstack::HttpTransport& t) : target(t) {}
    finstack::HttpResponse send(const finstack::HttpRequest& r) override { return target.send(r); }
    finstack::HttpTransport& target;
};

} // namespace fstest
