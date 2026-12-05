// Movies/TV through the command bus: home rows, browsing, details, shows, search and watched/favourite marks.
#include <doctest.h>

#include "fake_server.hpp"
#include "finstack/core.hpp"

using namespace finstack;

namespace {

constexpr const char* kMovies = fstest::FakeJellyfin::kMoviesLibrary;
constexpr const char* kShows = fstest::FakeJellyfin::kShowsLibrary;
constexpr const char* kAlien = "0a1b2c3d4e5f60718293a4b5c6d7e8f1";
constexpr const char* kBreakingBad = "5e000000000000000000000000000001";

struct Fixture {
    fstest::FakeJellyfin server;
    std::unique_ptr<Core> core;
    std::string accountId;

    explicit Fixture(bool signIn = true) {
        CoreConfig c;
        c.dataDir = ":memory:";
        c.platform = "test";
        c.deviceName = "Test phone";
        core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fstest::Forward>(server));
        if (signIn) {
            Json found = ok("server.discover", {{"address", "192.168.1.20"}});
            accountId = ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["id"];
        }
    }

    Json ok(const std::string& method, const Json& params = Json::object()) {
        Json r = core->call(method, params);
        INFO(method << " -> " << r.dump());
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
    std::string lastUrl(const std::string& prefix) { return server.last(prefix).url; }
};

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// Row ids without the ":<account>" ending.
std::vector<std::string> rowIds(const Json& rows) {
    std::vector<std::string> out;
    for (const Json& r : rows) {
        const std::string id = r["id"];
        out.push_back(id.substr(0, id.size() - r["accountId"].get<std::string>().size() - 1));
    }
    return out;
}

} // namespace

TEST_CASE("home rows: continue watching, next up, then the newest in each library") {
    Fixture f;
    Json home = f.ok("home.rows");
    CHECK(home["stale"] == false);
    CHECK(home["errors"].empty());
    // Each row by its kind ("resume:<account>" and so on).
    const auto row = [&](const std::string& kind) {
        for (const auto& r : home["rows"])
            if (r["id"].get<std::string>().rfind(kind + ":", 0) == 0) return r;
        for (const auto& r : home["rows"])
            if (r["title"] == kind) return r;
        FAIL("no row " << kind);
        return Json();
    };
    // The spotlight first: films and shows with wide art.
    REQUIRE(home["rows"].size() >= 5);
    CHECK(home["rows"][0]["style"] == "hero");
    REQUIRE(home["rows"][0]["items"].size() >= 1);
    for (const auto& i : home["rows"][0]["items"]) CHECK(i["images"].contains("backdrop"));
    CHECK(home["rows"][1]["id"] == "resume:" + f.accountId);

    const Json resume = row("resume");
    CHECK(resume["id"] == "resume:" + f.accountId);
    CHECK(resume["title"] == "Continue watching");
    CHECK(resume["style"] == "wide");
    const Json& ozy = resume["items"][0];
    CHECK(ozy["name"] == "Ozymandias");
    CHECK(ozy["type"] == "episode");
    CHECK(ozy["accountId"] == f.accountId);
    // An episode with no art of its own borrows the show's.
    CHECK(has(ozy["images"]["backdrop"], "/Images/Backdrop/0"));
    CHECK(has(ozy["images"]["seriesPrimary"], "maxWidth=500"));
    CHECK(has(ozy["images"]["logo"], "/Images/Logo"));
    CHECK(has(ozy["images"]["thumb"], "/Images/Thumb"));

    CHECK(row("next_up")["title"] == "Next up");
    CHECK(row("next_up")["items"][0]["name"] == "Granite State");
    CHECK(row("Latest in Movies")["style"] == "poster");
    CHECK(row("Latest in Movies")["items"][0]["name"] == "Dune: Part Two");
    CHECK(row("Latest in Shows")["items"][0]["userData"]["unplayedCount"] == 3);

    CHECK(has(f.lastUrl("/UserItems/Resume"), "mediaTypes=Video"));
    CHECK(has(f.lastUrl("/Items/Latest"), "groupItems=true"));

    // Nothing in progress: the row is left out rather than shown empty.
    f.server.nextUpEmpty = true;
    CHECK(rowIds(f.ok("home.rows")["rows"]) ==
          std::vector<std::string>{"spotlight", "resume", "picks", "favorites", "latest:" + std::string(kMovies),
                                   "latest:" + std::string(kShows)});

    // The music tab has only its libraries' newest.
    Json music = f.ok("home.rows", {{"tab", "music"}});
    CHECK(music["rows"].empty());
}

TEST_CASE("home rows from the phone: last time's rows at once, without asking the server") {
    Fixture f;
    // Nothing saved yet: no rows, no error.
    Json none = f.ok("home.rows", {{"cached", true}});
    CHECK(none["rows"].empty());
    CHECK(none["stale"] == true);

    Json fresh = f.ok("home.rows");
    f.server.offline = true;  // proves the saved copy doesn't touch the network
    Json saved = f.ok("home.rows", {{"cached", true}});
    CHECK(saved["rows"] == fresh["rows"]);
    CHECK(saved["errors"].empty());
}

TEST_CASE("home rows when the server is off: last time's rows, marked stale") {
    Fixture f;
    Json fresh = f.ok("home.rows");
    f.server.offline = true;
    Json offline = f.ok("home.rows");
    CHECK(offline["stale"] == true);
    CHECK(offline["rows"] == fresh["rows"]);
    REQUIRE(offline["errors"].size() == 1);
    CHECK(offline["errors"][0]["code"] == "network");
    CHECK(offline["errors"][0]["accountId"] == f.accountId);

    f.server.offline = false;
    f.server.tokenRevoked = true;
    Json revoked = f.ok("home.rows");
    CHECK(revoked["errors"][0]["code"] == "auth");
    CHECK(revoked["stale"] == true);
}

TEST_CASE("home rows with nobody signed in") {
    Fixture f(false);
    Json home = f.ok("home.rows");
    CHECK(home["rows"].empty());
    CHECK(home["errors"].empty());
}

TEST_CASE("a library page: what it holds, how it's sorted and filtered") {
    Fixture f;
    Json page = f.ok("items.list", f.with({{"parentId", kMovies}, {"start", 40}, {"limit", 2}}));
    CHECK(page["total"] == 212);
    CHECK(page["start"] == 40);
    REQUIRE(page["items"].size() == 2);

    const Json& alien = page["items"][0];
    CHECK(alien["id"] == kAlien);
    CHECK(alien["type"] == "movie");
    CHECK(alien["accountId"] == f.accountId);
    CHECK(alien["userData"]["played"] == true);
    CHECK(alien["userData"]["favorite"] == true);
    CHECK(has(alien["images"]["primary"], "/Items/" + std::string(kAlien) + "/Images/Primary?tag=p1"));
    CHECK(page["items"][1]["name"] == "Amélie 🎬");
    CHECK(page["items"][1]["userData"]["positionMs"] == 1800000);

    // A movie library lists movies, recursively, by name.
    std::string url = f.lastUrl("/Items");
    CHECK(has(url, "parentId=" + std::string(kMovies)));
    CHECK(has(url, "includeItemTypes=Movie"));
    CHECK(has(url, "recursive=true"));
    CHECK(has(url, "sortBy=SortName"));
    CHECK(has(url, "sortOrder=Ascending"));
    CHECK(has(url, "startIndex=40"));
    CHECK(has(url, "limit=2"));
    CHECK(has(url, "userId=" + std::string(fstest::FakeJellyfin::kUserId)));

    // A shows library lists shows.
    f.ok("items.list", f.with({{"parentId", kShows}}));
    CHECK(has(f.lastUrl("/Items"), "includeItemTypes=Series"));

    // Sorts, filters and the letter bar.
    f.ok("items.list", f.with({{"parentId", kMovies},
                               {"sortBy", "dateAdded"},
                               {"descending", true},
                               {"played", false},
                               {"favorite", true},
                               {"genres", {"Science Fiction", "Horror"}},
                               {"years", {1979, 1986}},
                               {"startsWith", "#"}}));
    url = f.lastUrl("/Items");
    CHECK(has(url, "sortBy=DateCreated%2CSortName"));
    CHECK(has(url, "sortOrder=Descending"));
    CHECK(has(url, "filters=IsUnplayed%2CIsFavorite"));
    CHECK(has(url, "genres=Science%20Fiction%7CHorror"));
    CHECK(has(url, "years=1979%2C1986"));
    CHECK(has(url, "nameLessThan=A"));
    CHECK(!has(url, "nameStartsWith"));

    f.ok("items.list", f.with({{"parentId", kMovies}, {"startsWith", "M"}, {"played", true}}));
    url = f.lastUrl("/Items");
    CHECK(has(url, "nameStartsWith=M"));
    CHECK(has(url, "filters=IsPlayed"));

    // A person's films.
    f.ok("items.list", f.with({{"personId", "f00d"}, {"types", {"movie", "series"}}}));
    url = f.lastUrl("/Items");
    CHECK(has(url, "personIds=f00d"));
    CHECK(has(url, "includeItemTypes=Movie%2CSeries"));

    // Limits are kept sensible; mistakes are named.
    f.ok("items.list", f.with({{"parentId", kMovies}, {"limit", 100000}}));
    CHECK(has(f.lastUrl("/Items"), "limit=500"));
    CHECK(f.fail("items.list", f.with({{"sortBy", "loudness"}}))["code"] == "invalid_argument");
    CHECK(f.fail("items.list", f.with({{"types", {"spaceship"}}}))["code"] == "invalid_argument");
    CHECK(f.fail("items.list", {{"parentId", kMovies}})["code"] == "invalid_argument");
    CHECK(f.fail("items.list", {{"accountId", "nobody"}})["code"] == "not_found");
}

TEST_CASE("people lists come from /Persons") {
    Fixture f;
    Json page = f.ok("items.list", f.with({{"types", {"person"}}, {"search", "weaver"}}));
    REQUIRE(page["items"].size() == 1);
    CHECK(page["items"][0]["type"] == "person");
    CHECK(page["items"][0]["name"] == "Sigourney Weaver");
    CHECK(has(f.lastUrl("/Persons"), "searchTerm=weaver"));
}

TEST_CASE("a movie's details: cast, versions, tracks and chapters") {
    Fixture f;
    Json m = f.ok("items.get", f.with({{"id", kAlien}}));
    CHECK(m["name"] == "Alien");
    CHECK(m["tagline"] == "In space no one can hear you scream.");
    CHECK(m["year"] == 1979);
    CHECK(m["runtimeMs"] == 7017600);
    CHECK(m["studios"][0] == "20th Century Fox");
    CHECK(m["trailerUrls"].size() == 1);
    CHECK(has(f.lastUrl("/Items/"), "fields="));
    CHECK(has(f.lastUrl("/Items/"), "MediaSources"));

    REQUIRE(m["people"].size() == 2);
    CHECK(m["people"][0]["name"] == "Sigourney Weaver");
    CHECK(m["people"][0]["role"] == "Ellen Ripley");
    CHECK(m["people"][0]["type"] == "Actor");
    CHECK(has(m["people"][0]["image"], "/Items/f00d/Images/Primary?tag=pw"));
    CHECK(!m["people"][1].contains("image"));

    REQUIRE(m["chapters"].size() == 2);
    CHECK(m["chapters"][1]["startMs"] > 0);

    REQUIRE(m["mediaSources"].size() == 1);
    const Json& src = m["mediaSources"][0];
    CHECK(src["container"] == "mkv");
    CHECK(src["defaultAudioIndex"] == 1);
    // The embedded cover picture is not a track anyone picks.
    REQUIRE(src["streams"].size() == 5);
    const Json& video = src["streams"][0];
    CHECK(video["kind"] == "video");
    CHECK(video["codec"] == "hevc");
    CHECK(video["videoRangeType"] == "HDR10");
    CHECK(src["streams"][1]["default"] == true);
    CHECK(src["streams"][1]["codec"] == "truehd");
    const Json& pgs = src["streams"][3];
    CHECK(pgs["kind"] == "subtitle");
    CHECK(pgs["forced"] == true);
    CHECK(pgs["codec"] == "pgssub");
    const Json& srt = src["streams"][4];
    CHECK(srt["external"] == true);
    CHECK(srt["deliveryUrl"] ==
          "http://192.168.1.20:8096/Videos/0a1b2c3d4e5f60718293a4b5c6d7e8f1/0a1b2c3d4e5f60718293a4b5c6d7e8f1/"
          "Subtitles/4/0/Stream.srt");

    Json more = f.ok("items.similar", f.with({{"id", kAlien}}));
    CHECK(more["items"].size() == 2);
    CHECK(has(f.lastUrl("/Items/" + std::string(kAlien) + "/Similar"), "limit=12"));

    CHECK(f.fail("items.get", f.with(Json::object()))["code"] == "invalid_argument");
}

TEST_CASE("genres for a library's filter") {
    Fixture f;
    Json g = f.ok("items.genres", f.with({{"parentId", kMovies}}));
    CHECK(g["genres"] == Json{"Comedy", "Horror"});
    CHECK(has(f.lastUrl("/Genres"), "includeItemTypes=Movie"));
}

TEST_CASE("shows: seasons, episodes and the episode Play starts") {
    Fixture f;
    Json seasons = f.ok("tv.seasons", f.with({{"seriesId", kBreakingBad}}));
    REQUIRE(seasons["items"].size() == 2);
    CHECK(seasons["items"][0]["name"] == "Specials");
    CHECK(seasons["items"][0]["index"] == 0);
    CHECK(seasons["items"][1]["type"] == "season");

    Json eps = f.ok("tv.episodes", f.with({{"seriesId", kBreakingBad}, {"seasonId", "5ea00000000000000000000000000001"}}));
    REQUIRE(eps["items"].size() == 3);
    CHECK(eps["items"][2]["indexEnd"] == 3);
    CHECK(has(f.lastUrl("/Shows/"), "seasonId=5ea00000000000000000000000000001"));

    // The server knows what's next.
    Json next = f.ok("tv.nextUp", f.with({{"seriesId", kBreakingBad}}));
    CHECK(next["item"]["name"] == "Granite State");
    CHECK(has(f.lastUrl("/Shows/NextUp"), "seriesId=" + std::string(kBreakingBad)));

    // It doesn't: the first episode not yet watched, leaving specials for last.
    f.server.nextUpEmpty = true;
    next = f.ok("tv.nextUp", f.with({{"seriesId", kBreakingBad}}));
    CHECK(next["item"]["id"] == "e00000000000000000000000000000a2");
    CHECK(next["item"]["accountId"] == f.accountId);
}

TEST_CASE("search across every server, grouped") {
    Fixture f;
    Json r = f.ok("search", {{"query", "alien"}});
    CHECK(r["errors"].empty());
    // The fake answers every /Items question with the same two films.
    CHECK(r["results"]["movies"].size() == 2);
    CHECK(r["results"]["people"].size() == 1);
    CHECK(r["results"]["movies"][0]["accountId"] == f.accountId);
    CHECK(has(f.lastUrl("/Items"), "searchTerm=alien"));
    CHECK(has(f.lastUrl("/Persons"), "searchTerm=alien"));

    Json empty = f.ok("search", {{"query", ""}});
    CHECK(empty["results"]["movies"].empty());

    f.server.offline = true;
    Json offline = f.ok("search", {{"query", "alien"}});
    CHECK(offline["results"]["movies"].empty());
    CHECK(offline["errors"][0]["code"] == "network");
}

TEST_CASE("watched and favourite marks") {
    Fixture f;
    Json played = f.ok("items.setPlayed", f.with({{"id", kAlien}, {"played", true}}));
    CHECK(played["userData"]["played"] == true);
    CHECK(f.server.last("/UserPlayedItems/").method == "POST");

    Json unplayed = f.ok("items.setPlayed", f.with({{"id", kAlien}, {"played", false}}));
    CHECK(unplayed["userData"]["played"] == false);
    CHECK(f.server.last("/UserPlayedItems/").method == "DELETE");

    Json fav = f.ok("items.setFavorite", f.with({{"id", kAlien}, {"favorite", true}}));
    CHECK(fav["userData"]["favorite"] == true);
    CHECK(f.server.favorite);
    f.ok("items.setFavorite", f.with({{"id", kAlien}, {"favorite", false}}));
    CHECK(!f.server.favorite);

    CHECK(f.fail("items.setPlayed", f.with({{"id", kAlien}}))["code"] == "invalid_argument");
    CHECK(f.fail("items.setPlayed", f.with({{"id", kAlien}, {"played", "yes"}}))["code"] == "invalid_argument");
}

TEST_CASE("a Jellyfin 10.8 server: the older addresses are used") {
    Fixture f;
    f.server.legacy = true;
    const std::string users = "/Users/" + std::string(fstest::FakeJellyfin::kUserId);

    Json home = f.ok("home.rows");
    CHECK(home["errors"].empty());
    CHECK(home["rows"].size() >= 4);
    CHECK(f.server.count(users + "/Items/Resume") == 1);
    CHECK(f.server.count(users + "/Items/Latest") == 2);

    Json m = f.ok("items.get", f.with({{"id", kAlien}}));
    CHECK(m["name"] == "Alien");
    CHECK(f.server.count(users + "/Items/" + kAlien) == 1);

    f.ok("items.setPlayed", f.with({{"id", kAlien}, {"played", true}}));
    CHECK(f.server.count(users + "/PlayedItems/") == 1);
    f.ok("items.setFavorite", f.with({{"id", kAlien}, {"favorite", true}}));
    CHECK(f.server.count(users + "/FavoriteItems/") == 1);

    f.ok("libraries.list", {{"refresh", true}});
    CHECK(f.server.count(users + "/Views") == 1);
}
