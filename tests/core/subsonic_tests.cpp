// Navidrome and other Subsonic servers, against a pretend Navidrome: sign-in by salted token, the music copy
// without totals, favourites, playlists and streaming.
#include <map>
#include <memory>
#include <mutex>

#include "doctest.h"
#include "fake_server.hpp"
#include "finstack/connector.hpp"
#include "finstack/core.hpp"
#include "../../core/src/md5.hpp"

using finstack::Json;

namespace {

/** A Navidrome with 3 artists, 5 albums of 50 songs (250 songs: more than one page), and one playlist. */
struct FakeNavidrome : finstack::HttpTransport {
    std::string base = "http://192.168.1.30:4533";
    std::string user = "andy";
    std::string password = "s3cret";
    std::set<std::string> starred;
    std::map<std::string, std::vector<std::string>> playlists{{"p1", {"s-1-1", "s-2-2"}}};
    std::vector<std::string> methods;
    std::mutex mutex;

    static std::string q(const std::string& url, const std::string& key) { return fstest::queryValue(url, key); }

    static Json ok(Json body) {
        body["status"] = "ok";
        body["version"] = "1.16.1";
        body["type"] = "navidrome";
        body["serverVersion"] = "0.54.0";
        body["openSubsonic"] = true;
        return Json{{"subsonic-response", body}};
    }
    static Json failed(int code, const std::string& message) {
        return Json{{"subsonic-response", {{"status", "failed"}, {"version", "1.16.1"}, {"type", "navidrome"}, {"serverVersion", "0.54.0"},
                                           {"error", {{"code", code}, {"message", message}}}}}};
    }
    Json song(int album, int t) const {
        const std::string id = "s-" + std::to_string(album) + "-" + std::to_string(t);
        Json j{{"id", id}, {"title", "Track " + std::to_string(t)}, {"album", "Album " + std::to_string(album)},
               {"albumId", "al-" + std::to_string(album)}, {"artist", "Artist " + std::to_string(album % 3 + 1)},
               {"artistId", "ar-" + std::to_string(album % 3 + 1)}, {"track", t}, {"discNumber", 1},
               {"duration", 200}, {"suffix", "flac"}, {"bitRate", 900}, {"coverArt", "al-" + std::to_string(album)},
               {"genre", album % 2 ? "Rock" : "Jazz"}, {"created", "2025-01-0" + std::to_string(album) + "T00:00:00Z"},
               {"playCount", t % 4}};
        if (starred.count(id)) j["starred"] = "2026-01-01T00:00:00Z";
        return j;
    }
    Json album(int a) const {
        return {{"id", "al-" + std::to_string(a)}, {"name", "Album " + std::to_string(a)},
                {"artist", "Artist " + std::to_string(a % 3 + 1)}, {"artistId", "ar-" + std::to_string(a % 3 + 1)},
                {"songCount", 50}, {"duration", 10000}, {"year", 2000 + a}, {"coverArt", "al-" + std::to_string(a)},
                {"genre", a % 2 ? "Rock" : "Jazz"}, {"created", "2025-01-0" + std::to_string(a) + "T00:00:00Z"}};
    }

    finstack::HttpResponse send(const finstack::HttpRequest& r) override {
        std::lock_guard<std::mutex> lock(mutex);
        finstack::HttpResponse out;
        out.status = 200;
        const auto reply = [&](const Json& j) {
            out.body = j.dump();
            return out;
        };
        if (!fstest::startsWith(r.url, base + "/rest/")) {
            out.status = 404;
            return out;
        }
        const size_t at = base.size() + 6;
        const std::string method = r.url.substr(at, r.url.find(".view", at) - at);
        methods.push_back(method);
        if (method == "ping" && q(r.url, "u").empty()) return reply(failed(10, "Required parameter is missing"));
        // Every other answer needs the right salted token.
        if (q(r.url, "u") != user || q(r.url, "t") != finstack::md5Hex(password + q(r.url, "s")))
            return reply(failed(40, "Wrong username or password"));
        if (q(r.url, "f") != "json") return reply(failed(0, "json only here"));
        if (method == "ping") return reply(ok(Json::object()));
        if (method == "getMusicFolders")
            return reply(ok({{"musicFolders", {{"musicFolder", Json::array({{{"id", 1}, {"name", "Music"}}})}}}}));
        if (method == "getArtists") {
            Json artists = Json::array();
            for (int a = 1; a <= 3; a++)
                artists.push_back({{"id", "ar-" + std::to_string(a)}, {"name", "Artist " + std::to_string(a)},
                                   {"albumCount", a == 1 ? 1 : 2}, {"coverArt", "ar-" + std::to_string(a)}});
            return reply(ok({{"artists", {{"index", Json::array({{{"name", "A"}, {"artist", artists}}})}}}}));
        }
        if (method == "getAlbumList2") {
            const int size = std::stoi(q(r.url, "size")), offset = std::stoi(q(r.url, "offset").empty() ? "0" : q(r.url, "offset"));
            Json albums = Json::array();
            for (int a = 1 + offset; a <= 5 && a <= offset + size; a++) albums.push_back(album(a));
            return reply(ok({{"albumList2", {{"album", albums}}}}));
        }
        if (method == "search3") {
            const int count = std::stoi(q(r.url, "songCount")), offset = std::stoi(q(r.url, "songOffset"));
            Json songs = Json::array();
            for (int i = offset; i < 250 && i < offset + count; i++) songs.push_back(song(i / 50 + 1, i % 50 + 1));
            return reply(ok({{"searchResult3", {{"song", songs}}}}));
        }
        if (method == "getSong") {
            const std::string id = q(r.url, "id");
            if (!fstest::startsWith(id, "s-")) return reply(failed(70, "Song not found"));
            const int a = std::stoi(id.substr(2, id.find('-', 2) - 2)), t = std::stoi(id.substr(id.find('-', 2) + 1));
            return reply(ok({{"song", song(a, t)}}));
        }
        if (method == "star" || method == "unstar") {
            if (method == "star") starred.insert(q(r.url, "id"));
            else starred.erase(q(r.url, "id"));
            return reply(ok(Json::object()));
        }
        if (method == "getPlaylists") {
            Json lists = Json::array();
            for (const auto& [id, songs] : playlists)
                lists.push_back({{"id", id}, {"name", id == "p1" ? "Favourites mix" : "Made " + id},
                                 {"songCount", songs.size()}, {"duration", 200 * songs.size()}});
            return reply(ok({{"playlists", {{"playlist", lists}}}}));
        }
        if (method == "getPlaylist") {
            Json entries = Json::array();
            for (const auto& id : playlists[q(r.url, "id")]) {
                const int a = std::stoi(id.substr(2, id.find('-', 2) - 2)), t = std::stoi(id.substr(id.find('-', 2) + 1));
                entries.push_back(song(a, t));
            }
            return reply(ok({{"playlist", {{"id", q(r.url, "id")}, {"entry", entries}}}}));
        }
        if (method == "createPlaylist") {
            const std::string id = "p" + std::to_string(playlists.size() + 1);
            playlists[id] = {q(r.url, "songId")};
            return reply(ok({{"playlist", {{"id", id}, {"name", q(r.url, "name")}}}}));
        }
        if (method == "updatePlaylist") {
            auto& list = playlists[q(r.url, "playlistId")];
            if (!q(r.url, "songIndexToRemove").empty()) list.erase(list.begin() + std::stoi(q(r.url, "songIndexToRemove")));
            if (!q(r.url, "songIdToAdd").empty()) list.push_back(q(r.url, "songIdToAdd"));
            return reply(ok(Json::object()));
        }
        if (method == "scrobble") return reply(ok(Json::object()));
        return reply(failed(0, "Unknown method " + method));
    }
};

struct NavidromeFixture {
    FakeNavidrome server;
    std::unique_ptr<finstack::Core> core;
    std::string accountId;

    NavidromeFixture() {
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
        Json found = ok("server.discover", {{"address", "192.168.1.30:4533"}});
        accountId = ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "s3cret"}})["id"];
    }
};

} // namespace

TEST_CASE("md5 gives the RFC 1321 answers") {
    CHECK(finstack::md5Hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(finstack::md5Hex("abc") == "900150983cd24fb0d6963f7d28e17f72");
    CHECK(finstack::md5Hex("The quick brown fox jumps over the lazy dog") == "9e107d9d372bb6826bd81d3542a419d6");
    CHECK(finstack::md5Hex(std::string(100, 'a')) == "36a92cc94a9e0fa21f625f8bfb007adf");
}

TEST_CASE("Navidrome: found, signed in with a salted token, and its music copied") {
    NavidromeFixture f;
    Json found = f.ok("server.discover", {{"address", "192.168.1.30:4533"}});
    CHECK(found["kind"] == "navidrome");
    CHECK(found["name"] == "Navidrome");
    CHECK(found["version"] == "0.54.0");
    CHECK(found["supported"] == true);
    CHECK(f.fail("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "nope"}})["code"] == "auth");
    f.signIn();

    Json libs = f.ok("libraries.list", {{"refresh", true}});
    REQUIRE(libs["libraries"].size() == 1);
    CHECK(libs["libraries"][0]["tab"] == "music");

    // 250 songs with no total from the server: pages until one comes back short.
    Json status = f.ok("music.sync", f.with({}));
    CHECK(status["songs"] == 250);
    CHECK(status["albums"] == 5);
    CHECK(status["artists"] == 3);
    CHECK(f.ok("music.songs", f.with({{"genre", "Rock"}}))["total"] == 150);
    Json album = f.ok("music.album", f.with({{"id", "al-2"}}));
    CHECK(album["songs"].size() == 50);
    const std::string cover = album["album"]["images"]["primary"];
    CHECK(cover.find("/rest/getCoverArt.view?") != std::string::npos);
    CHECK(cover.find("size=500") != std::string::npos);

    // Copied whole again each time (Subsonic can't say what changed), and the cover addresses stay the same.
    CHECK(f.ok("music.sync", f.with({}))["songs"] == 250);
    CHECK(f.ok("music.album", f.with({{"id", "al-2"}}))["album"]["images"]["primary"] == cover);

    // Home has nothing to say about Movies/TV for a music server, without an error.
    Json home = f.ok("home.rows");
    CHECK(home["errors"].empty());
}

TEST_CASE("Navidrome: favourites, playlists and streaming") {
    NavidromeFixture f;
    f.signIn();
    f.ok("libraries.list", {{"refresh", true}});
    f.ok("music.sync", f.with({}));

    CHECK(f.ok("music.setFavorite", f.with({{"id", "s-3-7"}, {"favorite", true}}))["userData"]["favorite"] == true);
    CHECK(f.server.starred.count("s-3-7") == 1);
    CHECK(f.ok("music.songs", f.with({{"list", "favorites"}}))["total"] == 1);

    Json lists = f.ok("music.playlists", f.with({}));
    REQUIRE(lists["total"] == 1);
    Json mix = f.ok("music.playlist", f.with({{"id", "p1"}}));
    REQUIRE(mix["songs"].size() == 2);
    CHECK(mix["songs"][1]["playlistItemId"] == "1");
    Json made = f.ok("music.playlist.create", f.with({{"name", "Drive"}, {"ids", {"s-4-4"}}}));
    CHECK(made["songs"].size() == 1);
    const std::string id = made["playlist"]["id"];
    CHECK(f.ok("music.playlist.add", f.with({{"id", id}, {"ids", {"s-5-5"}}}))["songs"].size() == 2);
    CHECK(f.ok("music.playlist.remove", f.with({{"id", "p1"}, {"entryIds", {"0"}}}))["songs"][0]["id"] == "s-2-2");

    // The stream address carries the sign-in itself, for a player that can't add headers.
    auto connector = finstack::makeSubsonicConnector(f.server, finstack::ClientIdentity{});
    finstack::ServerInfo server = connector->probe(f.server.base);
    finstack::Session session{server, "andy", "s3cret"};
    finstack::PlaybackRequest req;
    req.itemId = "s-1-3";
    req.video = false;
    finstack::PlaybackInfo info = connector->playbackInfo(session, req);
    CHECK(info.url.find("/rest/stream.view?") != std::string::npos);
    CHECK(info.url.find("id=s-1-3") != std::string::npos);
    CHECK(info.url.find("u=andy") != std::string::npos);
    CHECK(info.container == "flac");
    CHECK(info.runtimeMs == 200000);

    // A play counts past half the song; a skip doesn't.
    finstack::PlaybackReport stop;
    stop.event = finstack::PlaybackReport::Event::Stop;
    stop.itemId = "s-1-3";
    stop.positionMs = 20000;
    f.server.methods.clear();
    connector->report(session, stop);
    CHECK(std::count(f.server.methods.begin(), f.server.methods.end(), "scrobble") == 0);
    stop.positionMs = 150000;
    connector->report(session, stop);
    CHECK(std::count(f.server.methods.begin(), f.server.methods.end(), "scrobble") == 1);
}
