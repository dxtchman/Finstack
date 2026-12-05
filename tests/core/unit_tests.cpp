#include <doctest.h>

#include "fake_server.hpp"
#include "finstack/connector.hpp"
#include "finstack/database.hpp"
#include "finstack/error.hpp"
#include "finstack/theme.hpp"
#include "finstack/url.hpp"
#include "../../core/src/lyrics.hpp"
#include "../../core/src/palette.hpp"
#include "../../core/src/autoeq.hpp"

using namespace finstack;

TEST_CASE("Url::parse") {
    auto u = Url::parse("HTTPS://user:pw@Media.Example.com:8920/jellyfin?x=1");
    REQUIRE(u);
    CHECK(u->scheme == "https");
    CHECK(u->host == "Media.Example.com");
    CHECK(u->port == 8920);
    CHECK(u->path == "/jellyfin?x=1");
    CHECK(u->origin() == "https://Media.Example.com:8920");

    auto d = Url::parse("http://nas:80");
    REQUIRE(d);
    CHECK(d->port == 0);
    CHECK(d->str() == "http://nas/");

    auto v6 = Url::parse("http://[fd00::12]:8096/");
    REQUIRE(v6);
    CHECK(v6->host == "fd00::12");
    CHECK(v6->origin() == "http://[fd00::12]:8096");

    CHECK_FALSE(Url::parse("ftp://x"));
    CHECK_FALSE(Url::parse("nas:8096"));
    CHECK_FALSE(Url::parse("http://host:99999"));
    CHECK_FALSE(Url::parse("http://"));
}

TEST_CASE("candidateServerUrls") {
    using V = std::vector<std::string>;
    CHECK(candidateServerUrls("  https://media.example.com/  ") == V{"https://media.example.com"});
    CHECK(candidateServerUrls("media.example.com") ==
          V{"https://media.example.com", "http://media.example.com", "http://media.example.com:8096"});
    CHECK(candidateServerUrls("192.168.1.20") ==
          V{"http://192.168.1.20:8096", "http://192.168.1.20", "https://192.168.1.20"});
    CHECK(candidateServerUrls("192.168.1.20:8096") == V{"http://192.168.1.20:8096", "https://192.168.1.20:8096"});
    CHECK(candidateServerUrls("nas.local/jellyfin") ==
          V{"http://nas.local:8096/jellyfin", "http://nas.local/jellyfin", "https://nas.local/jellyfin"});
    CHECK(candidateServerUrls("").empty());
}

TEST_CASE("joinUrl and urlEncode") {
    CHECK(joinUrl("http://a:8096/", "/System/Info") == "http://a:8096/System/Info");
    CHECK(joinUrl("http://a/jf", "Items") == "http://a/jf/Items");
    CHECK(urlEncode("Andy's S25 Ultra, \"phone\"") == "Andy%27s%20S25%20Ultra%2C%20%22phone%22");
}

TEST_CASE("header lines round-trip") {
    Headers h{{"Authorization", "MediaBrowser Token=\"x\""}, {"Accept", "application/json"}};
    CHECK(splitHeaderLines(joinHeaderLines(h)) == h);
    CHECK(splitHeaderLines("A: 1\r\nB:2\n\nbroken\n") == Headers{{"A", "1"}, {"B", "2"}});
}

TEST_CASE("built-in themes are valid") {
    const auto& themes = builtinThemes();
    REQUIRE(themes.size() == 3);
    for (const Json& t : themes) {
        INFO(t.value("id", "?"));
        CHECK(validateTheme(t).empty());
    }
    CHECK(builtinTheme("wave")["gradients"]["accent"]["colors"][1] == "#00A4DC");
    CHECK_THROWS_AS(builtinTheme("nope"), Error);
}

TEST_CASE("validateTheme reports problems") {
    Json t = builtinTheme("glass");
    t["id"] = "Bad Id";
    t["colors"]["accent"] = "red";
    t["layout"]["hero"] = "spinning";
    t["effects"]["hoverScale"] = 3;
    auto problems = validateTheme(t);
    CHECK(problems.size() == 4);
    CHECK(validateTheme(Json::array()).size() == 1);
}

TEST_CASE("tabForCollection") {
    CHECK(tabForCollection("movies", "Films") == Tab::MoviesTv);
    CHECK(tabForCollection("tvshows", "Shows") == Tab::MoviesTv);
    CHECK(tabForCollection("music", "Music") == Tab::Music);
    CHECK(tabForCollection("books", "Audiobooks") == Tab::Books);
    CHECK(tabForCollection("homevideos", "Family") == Tab::Photos);
    CHECK(tabForCollection("photos", "Pictures") == Tab::Photos);
    CHECK(tabForCollection("", "Retro Games") == Tab::Games);
    CHECK(tabForCollection("folders", "ROMs") == Tab::Games);
    CHECK(tabForCollection("", "Emulation") == Tab::Games);
    CHECK(tabForCollection("", "Anime") == Tab::MoviesTv);
}

TEST_CASE("Database migrations and queries") {
    Database db(":memory:");
    CHECK(db.schemaVersion() == 4);
    db.run("INSERT INTO settings(key, value) VALUES(?, ?)", {"a", "1"});
    auto rows = db.query("SELECT value FROM settings WHERE key = ?", {"a"});
    REQUIRE(rows.size() == 1);
    CHECK(*rows[0][0] == "1");

    CHECK_THROWS_AS(db.transaction([&] {
        db.run("INSERT INTO settings(key, value) VALUES('b', '2')");
        throw Error(ErrorCode::Internal, "stop");
    }),
                    Error);
    CHECK(db.query("SELECT * FROM settings WHERE key = 'b'").empty());
    CHECK_THROWS_AS(db.query("SELECT nothing FROM nowhere"), Error);
}

TEST_CASE("Jellyfin connector") {
    fstest::FakeJellyfin server;
    ClientIdentity id{"Finstack", "0.1.0", "Andy's S25", "dev123"};
    auto jf = makeJellyfinConnector(server, id);

    ServerInfo s = jf->probe(server.base + "/");
    CHECK(s.kind == ServerKind::Jellyfin);
    CHECK(s.name == "Andy's Server");
    CHECK(s.version == "10.11.3");
    CHECK(s.url == server.base);

    SUBCASE("sign-in, libraries, images") {
        CHECK_THROWS_AS(jf->signIn(s, "andy", "wrong"), Error);
        auto r = jf->signIn(s, "andy", "hunter2");
        CHECK(r.userId == "0f1e2d3c4b5a69788796a5b4c3d2e1f0");
        CHECK(r.userName == "andy");
        CHECK(r.token == "6c2f1d7e9b8a4c3d2e1f0a9b8c7d6e5f");

        const auto& signInReq = server.seen.back();
        const std::string auth = fstest::FakeJellyfin::authorization(signInReq);
        CHECK(auth.find("Client=\"Finstack\"") != std::string::npos);
        CHECK(auth.find("Device=\"Andy%27s%20S25\"") != std::string::npos);
        CHECK(auth.find("DeviceId=\"dev123\"") != std::string::npos);
        CHECK(auth.find("Token=") == std::string::npos);

        Session session{r.server, r.userId, r.token};
        auto libs = jf->libraries(session);
        REQUIRE(libs.size() == 4);  // playlists left out
        CHECK(libs[0].name == "Movies");
        CHECK(libs[0].tab == Tab::MoviesTv);
        CHECK(libs[2].tab == Tab::Music);
        CHECK(libs[3].name == "Retro Games");
        CHECK(libs[3].tab == Tab::Games);
        CHECK(libs[3].sortIndex == 3);

        CHECK(jf->libraryImageUrl(session, libs[0], 300) ==
              server.base + "/Items/f137a2dd21bbc1b99aa5c0f6bf02a805/Images/Primary?tag=e3b0c44298fc1c14"
                            "&quality=90&fillWidth=300");
        CHECK(jf->libraryImageUrl(session, libs[1], 300).empty());

        server.tokenRevoked = true;
        try {
            jf->libraries(session);
            FAIL("expected an error");
        } catch (const Error& e) {
            CHECK(e.code() == ErrorCode::Auth);
        }
    }

    SUBCASE("Emby and Silo are told apart") {
        server.productName = "Emby Server";
        CHECK(jf->probe(server.base).kind == ServerKind::Emby);
        server.productName = "Silo";
        CHECK(jf->probe(server.base).kind == ServerKind::Silo);
    }
}

TEST_CASE("discoverServer tries the likely addresses") {
    fstest::FakeJellyfin server;
    ClientIdentity id{"Finstack", "0.1.0", "Test", "dev"};
    ServerInfo s = discoverServer(server, id, "192.168.1.20");
    CHECK(s.url == "http://192.168.1.20:8096");

    try {
        discoverServer(server, id, "10.0.0.99");
        FAIL("expected an error");
    } catch (const Error& e) {
        CHECK(e.code() == ErrorCode::Network);
    }
    CHECK_THROWS_AS(discoverServer(server, id, "   "), Error);
}

TEST_CASE("LRC: timings, word cues, offsets, credits and plain words") {
    using finstack::lyrics::parse;
    auto lines = parse("[ti:Song]\n[offset:+500]\n[00:12.34]First <00:13.00>line\n[00:05.1][00:20.00]Twice\n"
                       "Lyrics by: Someone\n[00:30.000]&quot;Quoted&quot; &amp; done");
    REQUIRE(lines.size() == 4);
    CHECK(lines[0].timeMs == 4600);  // 5.1 s, 500 ms sooner
    CHECK(lines[0].text == "Twice");
    CHECK(lines[1].timeMs == 11840);
    CHECK(lines[1].text == "First line");
    REQUIRE(lines[1].cues.size() == 1);
    CHECK(lines[1].cues[0].pos == 6);
    CHECK(lines[1].cues[0].timeMs == 12500);
    CHECK(lines[2].timeMs == 19500);
    CHECK(lines[3].text == "\"Quoted\" & done");
    CHECK(finstack::lyrics::isTimed("[01:02.03]x"));
    CHECK_FALSE(finstack::lyrics::isTimed("just words"));
    auto plain = parse("\nJust the words\n\nSecond verse\n\n");
    REQUIRE(plain.size() == 3);
    CHECK(plain[0].timeMs == -1);
    CHECK(plain[2].text == "Second verse");
}

TEST_CASE("colours from a cover: the vivid one first, lifted when dark, never all alike") {
    using finstack::palette::pick;
    std::vector<uint32_t> cover(1000, 0xff202020u);              // mostly dark grey
    for (int i = 0; i < 300; i++) cover[i] = 0xffe02020u;        // a red patch
    for (int i = 300; i < 450; i++) cover[i] = 0xff2040e0u;      // and a blue one
    auto colors = pick(cover);
    REQUIRE(colors.size() == 2);
    CHECK(colors[0] == "#ee8484");  // the red, lifted: it is dark by luminance
    CHECK(colors[1] != colors[0]);
    auto one = pick(std::vector<uint32_t>(100, 0xff10a010u));    // one green: its neighbours join it
    CHECK(one.size() == 3);
    CHECK(pick({}).empty());
    CHECK(pick(std::vector<uint32_t>(10, 0x00ffffffu)).empty()); // all see-through
}

TEST_CASE("AutoEQ: the index, a correction file, and a search") {
    using namespace finstack::autoeq;
    auto all = parseIndex("# x\n- [Sennheiser HD 600](./oratory1990/over-ear/Sennheiser%20HD%20600) by oratory1990 on over-ear\n"
                          "- [Sennheiser HD 600 (sample 2)](./rtings/over-ear/Sennheiser%20HD%20600%20(sample%202)) by rtings on over-ear\n"
                          "- [Samsung Galaxy Buds3 Pro](./crinacle/in-ear/Samsung%20Galaxy%20Buds3%20Pro) by crinacle on in-ear\n");
    REQUIRE(all.size() == 3);
    CHECK(all[0].source == "oratory1990 on over-ear");
    CHECK(parametricPath(all[0]) == "oratory1990/over-ear/Sennheiser%20HD%20600/Sennheiser%20HD%20600%20ParametricEQ.txt");
    auto found = matches(all, "galaxy buds3 pro");
    REQUIRE(found.size() == 1);
    CHECK(found[0].name == "Samsung Galaxy Buds3 Pro");
    CHECK(matches(all, "hd 600").front().name == "Sennheiser HD 600");  // the plain model before its samples
    auto p = parseParametric("HD 600", "oratory1990", "Preamp: -6.2 dB\nFilter 1: ON LS Fc 105 Hz Gain 5.6 dB Q 0.70\n"
                                                      "Filter 2: ON PK Fc 2100 Hz Gain -3.1 dB Q 1.40\nFilter 3: OFF PK Fc 1 Hz Gain 0 dB\n");
    REQUIRE(p);
    CHECK(p->preamp == doctest::Approx(-6.2));
    REQUIRE(p->filters.size() == 2);
    CHECK(p->filters[0].type == "LSC");
    CHECK(p->filters[1].fc == doctest::Approx(2100));
    CHECK_FALSE(parseParametric("x", "y", "nothing useful"));
    auto back = profileFrom(toJson(*p));
    REQUIRE(back);
    CHECK(back->filters.size() == 2);
}
