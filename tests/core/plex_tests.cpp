// Plex, against a pretend plex.tv and Plex Media Server: signing in with a code, the libraries, home rows from
// On Deck, the music copy (with only what changed), ratings as favourites, playlists and streaming.
#include <map>
#include <memory>
#include <mutex>
#include <set>

#include "doctest.h"
#include "fake_server.hpp"
#include "finstack/connector.hpp"
#include "finstack/core.hpp"

using finstack::Json;

namespace {

constexpr const char* kAccountToken = "acct-token";
constexpr const char* kServerToken = "server-token";
constexpr const char* kMachine = "abc123machine";

/** plex.tv and one server: a film library (2 films), a show library, and music (2 artists, 3 albums, 60 tracks). */
struct FakePlex : finstack::HttpTransport {
    std::string base = "http://192.168.1.40:32400";
    bool linked = false;
    std::map<std::string, int> ratings;
    std::set<std::string> changed;  // tracks with updatedAt after the copy
    std::map<std::string, std::vector<std::string>> playlists{{"900", {"t-1-1", "t-2-3"}}};
    int nextId = 1000;
    std::vector<std::string> paths;
    std::mutex mutex;

    static std::string q(const std::string& url, const std::string& key) {
        std::string v = fstest::queryValue(url, key);
        for (const auto& [from, to] : {std::pair<std::string, std::string>{"%2F", "/"}, {"%3A", ":"}, {"%2C", ","}})
            for (size_t at; (at = v.find(from)) != std::string::npos;) v.replace(at, from.size(), to);
        return v;
    }
    static std::string header(const finstack::HttpRequest& r, const std::string& name) {
        for (const auto& [k, v] : r.headers)
            if (k == name) return v;
        return {};
    }
    static Json mc(Json body) { return Json{{"MediaContainer", body}}; }

    Json track(int album, int t) const {
        const std::string id = "t-" + std::to_string(album) + "-" + std::to_string(t);
        Json j{{"ratingKey", id}, {"type", "track"}, {"title", "Track " + std::to_string(t)},
               {"parentTitle", "Album " + std::to_string(album)}, {"parentRatingKey", "al-" + std::to_string(album)},
               {"grandparentTitle", "Artist " + std::to_string(album % 2 + 1)},
               {"grandparentRatingKey", "ar-" + std::to_string(album % 2 + 1)}, {"index", t}, {"parentIndex", 1},
               {"duration", 180000}, {"addedAt", 1700000000 + album}, {"updatedAt", 1700000000},
               {"parentThumb", "/library/metadata/al-" + std::to_string(album) + "/thumb/1"},
               {"Genre", Json::array({{{"tag", album == 2 ? "Jazz" : "Rock"}}})},
               {"Media", Json::array({{{"id", 5}, {"container", "flac"}, {"bitrate", 900},
                                        {"Part", Json::array({{{"key", "/library/parts/" + id + "/file.flac"}, {"size", 1000}}})}}})}};
        if (ratings.count(id)) j["userRating"] = ratings.at(id);
        if (changed.count(id)) j["title"] = "Track " + std::to_string(t) + " (remaster)";
        return j;
    }
    Json album(int a) const {
        return {{"ratingKey", "al-" + std::to_string(a)}, {"type", "album"}, {"title", "Album " + std::to_string(a)},
                {"parentTitle", "Artist " + std::to_string(a % 2 + 1)}, {"parentRatingKey", "ar-" + std::to_string(a % 2 + 1)},
                {"year", 2000 + a}, {"addedAt", 1700000000 + a}, {"leafCount", 20},
                {"thumb", "/library/metadata/al-" + std::to_string(a) + "/thumb/1"}};
    }
    Json page(std::vector<Json> all, const std::string& url) const {
        const size_t start = std::stoul(q(url, "X-Plex-Container-Start").empty() ? "0" : q(url, "X-Plex-Container-Start"));
        const size_t size = std::stoul(q(url, "X-Plex-Container-Size").empty() ? "100" : q(url, "X-Plex-Container-Size"));
        Json items = Json::array();
        for (size_t i = start; i < all.size() && i < start + size; i++) items.push_back(all[i]);
        return mc({{"size", items.size()}, {"totalSize", all.size()}, {"offset", start}, {"Metadata", items}});
    }

    finstack::HttpResponse send(const finstack::HttpRequest& r) override {
        std::lock_guard<std::mutex> lock(mutex);
        finstack::HttpResponse out;
        out.status = 200;
        const auto reply = [&](const Json& j) {
            out.body = j.dump();
            return out;
        };
        const auto status = [&](int code) {
            out.status = code;
            return out;
        };
        // ---- plex.tv
        if (fstest::startsWith(r.url, "https://plex.tv/")) {
            if (header(r, "X-Plex-Client-Identifier").empty()) return status(400);
            const std::string path = r.url.substr(16, r.url.find('?', 16) == std::string::npos ? std::string::npos : r.url.find('?', 16) - 16);
            if (path == "api/v2/pins" && r.method == "POST") return reply({{"id", 4242}, {"code", "WXYZ"}});
            if (path == "api/v2/pins/4242") return reply({{"id", 4242}, {"code", "WXYZ"}, {"authToken", linked ? Json(kAccountToken) : Json(nullptr)}});
            if (header(r, "X-Plex-Token") != kAccountToken) return status(401);
            if (path == "api/v2/user") return reply({{"id", 77}, {"username", "andy"}});
            if (path == "api/v2/resources")
                return reply(Json::array({{{"name", "Andy's Plex"}, {"clientIdentifier", kMachine}, {"accessToken", kServerToken},
                                           {"provides", "server"}}}));
            return status(404);
        }
        // ---- the server
        if (!fstest::startsWith(r.url, base)) return status(404);
        const std::string rest = r.url.substr(base.size());
        const std::string path = rest.substr(0, rest.find('?'));
        paths.push_back(r.method + " " + path);
        if (path == "/identity") return reply(mc({{"machineIdentifier", kMachine}, {"version", "1.41.0"}}));
        if (header(r, "X-Plex-Token") != kServerToken && q(r.url, "X-Plex-Token") != kServerToken) return status(401);
        if (path == "/library/sections")
            return reply(mc({{"Directory", Json::array({{{"key", "1"}, {"title", "Films"}, {"type", "movie"}},
                                                         {{"key", "2"}, {"title", "Shows"}, {"type", "show"}},
                                                         {{"key", "3"}, {"title", "Music"}, {"type", "artist"}}})}}));
        if (path == "/library/onDeck")
            return reply(mc({{"Metadata", Json::array({
                {{"ratingKey", "m1"}, {"type", "movie"}, {"title", "Heat"}, {"duration", 6000000}, {"viewOffset", 600000}},
                {{"ratingKey", "e5"}, {"type", "episode"}, {"title", "Pilot"}, {"grandparentTitle", "Severance"},
                 {"grandparentRatingKey", "sh1"}, {"parentIndex", 1}, {"index", 1}, {"duration", 3000000}}})}}));
        if (path == "/library/sections/1/recentlyAdded")
            return reply(mc({{"Metadata", Json::array({{{"ratingKey", "m2"}, {"type", "movie"}, {"title", "Dune"}, {"year", 2021}}})}}));
        if (path == "/library/sections/2/recentlyAdded" || path == "/library/sections/3/recentlyAdded")
            return reply(mc({{"Metadata", Json::array()}}));
        if (path == "/library/sections/3/all") {
            const std::string type = q(r.url, "type");
            const bool onlyChanged = rest.find("updatedAt%3E%3D") != std::string::npos || rest.find("updatedAt>=") != std::string::npos;
            const bool onlyViewed = rest.find("lastViewedAt") != std::string::npos;
            std::vector<Json> all;
            if (type == "8")
                for (int a = 1; a <= 2; a++)
                    all.push_back({{"ratingKey", "ar-" + std::to_string(a)}, {"type", "artist"}, {"title", "Artist " + std::to_string(a)}});
            if (type == "9" && !onlyChanged && !onlyViewed)
                for (int a = 1; a <= 3; a++) all.push_back(album(a));
            if (type == "10")
                for (int a = 1; a <= 3; a++)
                    for (int t = 1; t <= 20; t++) {
                        const Json j = track(a, t);
                        if (onlyViewed) continue;
                        if (onlyChanged && !changed.count(j["ratingKey"].get<std::string>())) continue;
                        all.push_back(j);
                    }
            return reply(page(all, rest));
        }
        if (fstest::startsWith(path, "/library/metadata/")) {
            const std::string id = path.substr(18);
            if (fstest::startsWith(id, "t-")) {
                const int a = std::stoi(id.substr(2, id.find('-', 2) - 2)), t = std::stoi(id.substr(id.find('-', 2) + 1));
                return reply(mc({{"Metadata", Json::array({track(a, t)})}}));
            }
            return status(404);
        }
        if (path == "/:/rate") {
            ratings[q(r.url, "key")] = std::stoi(q(r.url, "rating"));
            return status(200);
        }
        if (path == "/:/timeline" || path == "/:/scrobble") return status(200);
        if (path == "/playlists" && r.method == "GET") {
            Json lists = Json::array();
            for (const auto& [id, items] : playlists)
                lists.push_back({{"ratingKey", id}, {"type", "playlist"}, {"title", id == "900" ? "Road" : "Made"},
                                 {"leafCount", items.size()}, {"smart", false}, {"playlistType", "audio"}});
            return reply(mc({{"Metadata", lists}}));
        }
        if (path == "/playlists" && r.method == "POST") {
            const std::string uri = q(r.url, "uri");
            const std::string id = std::to_string(nextId++);
            playlists[id] = {uri.substr(uri.rfind('/') + 1)};
            return reply(mc({{"Metadata", Json::array({{{"ratingKey", id}, {"title", q(r.url, "title")}}})}}));
        }
        if (fstest::startsWith(path, "/playlists/")) {
            const std::string tail = path.substr(11);
            const std::string id = tail.substr(0, tail.find('/'));
            auto& items = playlists[id];
            if (r.method == "PUT") {
                const std::string uri = q(r.url, "uri");
                items.push_back(uri.substr(uri.rfind('/') + 1));
                return status(200);
            }
            if (r.method == "DELETE" && tail.find("/items/") != std::string::npos) {
                const size_t index = std::stoul(tail.substr(tail.rfind('/') + 1)) - 1;
                items.erase(items.begin() + index);
                return status(200);
            }
            Json list = Json::array();
            int n = 1;
            for (const auto& t : items) {
                const int a = std::stoi(t.substr(2, t.find('-', 2) - 2)), k = std::stoi(t.substr(t.find('-', 2) + 1));
                Json j = track(a, k);
                j["playlistItemID"] = n++;
                list.push_back(j);
            }
            return reply(mc({{"Metadata", list}}));
        }
        return status(404);
    }
};

struct PlexFixture {
    FakePlex server;
    std::unique_ptr<finstack::Core> core;
    std::string accountId;
    PlexFixture() {
        finstack::CoreConfig c;
        c.dataDir = ":memory:";
        c.platform = "test";
        c.deviceName = "Test phone";
        c.audioOutput = "null";
        c.retryDelayMs = 1;
        core = std::make_unique<finstack::Core>(c);
        core->setHttp(std::make_unique<fstest::Forward>(server));
    }
    Json ok(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump().substr(0, 2000));
        REQUIRE(r["ok"] == true);
        return r["result"];
    }
    Json fail(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump());
        REQUIRE(r["ok"] == false);
        return r["error"];
    }
    Json with(Json p) {
        p["accountId"] = accountId;
        return p;
    }
    void signIn() {
        Json found = ok("server.discover", {{"address", "192.168.1.40:32400"}});
        Json start = ok("auth.quickConnect.start", {{"server", found}});
        server.linked = true;
        accountId = ok("auth.quickConnect.check", {{"server", start["server"]}, {"secret", start["secret"]}})["account"]["id"];
    }
};

} // namespace

TEST_CASE("Plex: a code at plex.tv/link signs in, with this server's own token") {
    PlexFixture f;
    Json found = f.ok("server.discover", {{"address", "192.168.1.40:32400"}});
    CHECK(found["kind"] == "plex");
    CHECK(found["supported"] == true);
    CHECK(found["id"] == kMachine);
    CHECK(f.ok("auth.quickConnect.available", {{"server", found}})["available"] == true);
    CHECK(f.fail("auth.signIn", {{"server", found}, {"username", "a"}, {"password", "b"}})["code"] == "unsupported");

    Json start = f.ok("auth.quickConnect.start", {{"server", found}});
    CHECK(start["code"] == "WXYZ");
    CHECK(f.ok("auth.quickConnect.check", {{"server", start["server"]}, {"secret", start["secret"]}})["approved"] == false);
    f.server.linked = true;
    Json done = f.ok("auth.quickConnect.check", {{"server", start["server"]}, {"secret", start["secret"]}});
    CHECK(done["approved"] == true);
    CHECK(done["account"]["userName"] == "andy");
    CHECK(done["account"]["server"]["name"] == "Andy's Plex");
}

TEST_CASE("Plex: libraries, home rows from On Deck, and the music copy") {
    PlexFixture f;
    f.signIn();
    Json libs = f.ok("libraries.list", {{"refresh", true}});
    REQUIRE(libs["libraries"].size() == 3);
    CHECK(libs["libraries"][2]["tab"] == "music");

    Json home = f.ok("home.rows");
    CHECK(home["errors"].empty());
    REQUIRE(home["rows"].size() >= 3);
    CHECK(home["rows"][0]["title"] == "Continue watching");
    CHECK(home["rows"][0]["items"][0]["name"] == "Heat");
    CHECK(home["rows"][1]["title"] == "Next up");
    CHECK(home["rows"][1]["items"][0]["seriesName"] == "Severance");
    CHECK(home["rows"][2]["items"][0]["name"] == "Dune");

    Json status = f.ok("music.sync", f.with({}));
    CHECK(status["songs"] == 60);
    CHECK(status["albums"] == 3);
    CHECK(status["artists"] == 2);
    CHECK(f.ok("music.songs", f.with({{"genre", "Jazz"}}))["total"] == 20);
    Json album = f.ok("music.album", f.with({{"id", "al-1"}}));
    CHECK(album["songs"].size() == 20);
    const std::string cover = album["album"]["images"]["primary"];
    CHECK(cover.find("/photo/:/transcode?") != std::string::npos);
    CHECK(cover.find("X-Plex-Token=server-token") != std::string::npos);

    // Only what changed: one remastered track comes back, no whole copy.
    f.server.changed = {"t-2-5"};
    f.server.paths.clear();
    CHECK(f.ok("music.sync", f.with({}))["songs"] == 60);
    CHECK(f.ok("music.songs", f.with({{"search", "remaster"}}))["total"] == 1);
    size_t pages = 0;
    for (const auto& p : f.server.paths)
        if (p == "GET /library/sections/3/all") pages++;
    CHECK(pages <= 7);
}

TEST_CASE("Plex: ratings as favourites, playlists and streaming") {
    PlexFixture f;
    f.signIn();
    f.ok("libraries.list", {{"refresh", true}});
    f.ok("music.sync", f.with({}));

    CHECK(f.ok("music.setFavorite", f.with({{"id", "t-1-4"}, {"favorite", true}}))["userData"]["favorite"] == true);
    CHECK(f.server.ratings["t-1-4"] == 10);

    Json lists = f.ok("music.playlists", f.with({}));
    REQUIRE(lists["total"] == 1);
    Json road = f.ok("music.playlist", f.with({{"id", "900"}}));
    REQUIRE(road["songs"].size() == 2);
    CHECK(road["songs"][1]["playlistItemId"] == "2");
    CHECK(f.ok("music.playlist.remove", f.with({{"id", "900"}, {"entryIds", {"1"}}}))["songs"][0]["id"] == "t-2-3");
    Json made = f.ok("music.playlist.create", f.with({{"name", "Gym"}, {"ids", {"t-3-3"}}}));
    CHECK(made["songs"].size() == 1);
    CHECK(f.ok("music.playlist.add", f.with({{"id", made["playlist"]["id"]}, {"ids", {"t-3-4"}}}))["songs"].size() == 2);

    auto connector = finstack::makePlexConnector(f.server, finstack::ClientIdentity{});
    finstack::ServerInfo server = connector->probe(f.server.base);
    finstack::Session session{server, "77", kServerToken};
    finstack::PlaybackRequest req;
    req.itemId = "t-1-2";
    req.video = false;
    finstack::PlaybackInfo info = connector->playbackInfo(session, req);
    CHECK(info.url == f.server.base + "/library/parts/t-1-2/file.flac?X-Plex-Token=server-token");
    CHECK(info.container == "flac");
    CHECK(info.runtimeMs == 180000);
}
