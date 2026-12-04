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

inline bool startsWith(const std::string& s, const std::string& prefix) { return s.rfind(prefix, 0) == 0; }

// The value of one query parameter, still percent-encoded ("" when absent).
inline std::string queryValue(const std::string& url, const std::string& key) {
    const auto q = url.find('?');
    if (q == std::string::npos) return {};
    std::string rest = url.substr(q + 1);
    size_t at = 0;
    while (at <= rest.size()) {
        size_t amp = rest.find('&', at);
        if (amp == std::string::npos) amp = rest.size();
        const std::string pair = rest.substr(at, amp - at);
        const auto eq = pair.find('=');
        if (eq != std::string::npos && pair.substr(0, eq) == key) return pair.substr(eq + 1);
        at = amp + 1;
    }
    return {};
}

struct FakeJellyfin : finstack::HttpTransport {
    static constexpr const char* kToken = "6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f";
    static constexpr const char* kUserId = "0f1e2d3c4b5a69788796a5b4c3d2e1f0";
    static constexpr const char* kMoviesLibrary = "f137a2dd21bbc1b99aa5c0f6bf02a805";
    static constexpr const char* kShowsLibrary = "a656b907eb3a73532e40e44b968d0225";

    std::string base = "http://192.168.1.20:8096";
    std::string password = "hunter2";
    std::string productName = "Jellyfin Server";
    bool offline = false;              // every request fails as if the server were off
    bool tokenRevoked = false;         // the token stops working
    bool legacy = false;               // a Jellyfin 10.8: the 10.9 routes answer 404
    bool transcode = false;            // PlaybackInfo says the file must be converted
    bool nextUpEmpty = false;          // nothing in progress
    bool quickConnectApproved = false; // someone typed the code on a signed-in device
    bool quickConnectGetOnly = false;  // a Jellyfin 10.8: /QuickConnect/Initiate is a GET
    bool favorite = false;             // the movie's favourite flag, changed by the client
    std::vector<finstack::HttpRequest> seen;
    std::mutex mutex;

    finstack::HttpResponse send(const finstack::HttpRequest& r) override {
        std::lock_guard<std::mutex> lock(mutex);
        seen.push_back(r);
        finstack::HttpResponse out;
        if (offline || !startsWith(r.url, base)) {
            out.error = "Could not establish connection";
            return out;
        }
        const std::string full = r.url.substr(base.size());
        const std::string path = full.substr(0, full.find('?'));
        const std::string& m = r.method;
        const std::string users = std::string("/Users/") + kUserId;

        // ---- no sign-in needed
        if (path == "/System/Info/Public") {
            std::string body = fixture("jellyfin/system_info_public.json");
            const std::string from = "\"Jellyfin Server\"";
            body.replace(body.find(from), from.size(), "\"" + productName + "\"");
            return reply(200, body);
        }
        if (path == "/Users/AuthenticateByName" && m == "POST") {
            if (r.body.find("\"Pw\":\"" + password + "\"") == std::string::npos) return reply(401, "");
            return reply(200, fixture("jellyfin/authenticate_by_name.json"));
        }
        if (path == "/QuickConnect/Enabled") return reply(200, "true");
        if (path == "/QuickConnect/Initiate") {
            if (quickConnectGetOnly && m != "GET") return reply(405, "");
            if (!quickConnectGetOnly && m != "POST") return reply(405, "");
            return reply(200, fixture("jellyfin/quick_connect_initiate.json"));
        }
        if (path == "/QuickConnect/Connect") {
            if (queryValue(full, "secret") != "5ecre75ecre75ecre75ecre75ecre75e") return reply(404, "");
            return reply(200, std::string("{\"Authenticated\":") + (quickConnectApproved ? "true" : "false") + "}");
        }
        if (path == "/Users/AuthenticateWithQuickConnect" && m == "POST") {
            if (!quickConnectApproved || r.body.find("5ecre75ecre75ecre75ecre75ecre75e") == std::string::npos)
                return reply(400, "");
            return reply(200, fixture("jellyfin/authenticate_by_name.json"));
        }

        // ---- everything else needs the token
        if (tokenRevoked || authToken(r) != kToken) return reply(401, "");
        if (path == "/Sessions/Logout") return reply(204, "");
        if (startsWith(path, "/Sessions/Playing")) return reply(204, "");

        if (path == "/UserViews" && !legacy) return reply(200, fixture("jellyfin/user_views.json"));
        if (path == users + "/Views") return reply(200, fixture("jellyfin/user_views.json"));

        if ((path == "/UserItems/Resume" && !legacy) || path == users + "/Items/Resume")
            return reply(200, fixture("jellyfin/resume.json"));
        if (path == "/Shows/NextUp")
            return reply(200, nextUpEmpty ? R"({"Items":[],"TotalRecordCount":0})" : fixture("jellyfin/next_up.json"));
        if ((path == "/Items/Latest" && !legacy) || path == users + "/Items/Latest") {
            const std::string parent = queryValue(full, "parentId");
            if (parent == kMoviesLibrary) return reply(200, fixture("jellyfin/latest_movies.json"));
            if (parent == kShowsLibrary) return reply(200, fixture("jellyfin/latest_shows.json"));
            return reply(200, "[]");
        }
        if (path == "/Items") return reply(200, fixture("jellyfin/items_movies.json"));
        if (path == "/Persons") return reply(200, fixture("jellyfin/persons.json"));
        if (path == "/Genres") return reply(200, fixture("jellyfin/genres.json"));
        if (startsWith(path, "/Shows/") && path.size() > 8 && path.substr(path.size() - 8) == "/Seasons")
            return reply(200, fixture("jellyfin/seasons.json"));
        if (startsWith(path, "/Shows/") && path.size() > 9 && path.substr(path.size() - 9) == "/Episodes")
            return reply(200, fixture("jellyfin/episodes.json"));
        if (startsWith(path, "/Items/") && path.size() > 8 && path.substr(path.size() - 8) == "/Similar")
            return reply(200, fixture("jellyfin/items_movies.json"));
        if (startsWith(path, "/Items/") && path.size() > 13 && path.substr(path.size() - 13) == "/PlaybackInfo" &&
            m == "POST")
            return reply(200, fixture(transcode ? "jellyfin/playback_info_transcode.json" : "jellyfin/playback_info.json"));
        if (startsWith(path, "/MediaSegments/")) {
            if (legacy) return reply(404, "");
            return reply(200, fixture("jellyfin/media_segments.json"));
        }
        if ((startsWith(path, "/UserPlayedItems/") && !legacy) || startsWith(path, users + "/PlayedItems/")) {
            std::string body = fixture("jellyfin/user_data_played.json");
            if (m == "DELETE") body.replace(body.find("\"Played\": true"), 14, "\"Played\": false");
            return reply(200, body);
        }
        if ((startsWith(path, "/UserFavoriteItems/") && !legacy) || startsWith(path, users + "/FavoriteItems/")) {
            favorite = m == "POST";
            return reply(200, std::string("{\"IsFavorite\":") + (favorite ? "true" : "false") +
                                  ",\"Played\":true,\"PlayCount\":2,\"PlaybackPositionTicks\":0}");
        }
        if ((startsWith(path, "/Items/") && !legacy) || startsWith(path, users + "/Items/"))
            return reply(200, fixture("jellyfin/item_movie.json"));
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
            if (startsWith(r.url, base + pathPrefix)) ++n;
        return n;
    }

    // The last request whose path starts with pathPrefix.
    finstack::HttpRequest last(const std::string& pathPrefix) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto it = seen.rbegin(); it != seen.rend(); ++it)
            if (startsWith(it->url, base + pathPrefix)) return *it;
        return {};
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
