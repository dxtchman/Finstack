#include <doctest.h>

#include "fake_server.hpp"
#include "finstack/connector.hpp"
#include "finstack/database.hpp"
#include "finstack/error.hpp"
#include "finstack/theme.hpp"
#include "finstack/url.hpp"
#include "../../core/src/lyrics.hpp"
#include "../../core/src/palette.hpp"
#include "../../core/src/viz.hpp"
#include "../../core/src/dj.hpp"
#include "../../core/src/mixes.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <unordered_map>
#include "../../core/src/autoeq.hpp"
#include "../../core/src/genre_families.hpp"
#include "../../core/src/taste_picker.hpp"
#include "../../core/src/room_tune.hpp"
#include "../../core/src/base64.hpp"
#include "../../core/src/quick_movie.hpp"
#include "sonica/dsp/biquad.hpp"
#include <random>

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
    CHECK(db.schemaVersion() == 9);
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

TEST_CASE("the song's colours: a sweep from the cover's most vivid colour, chrome for black and white") {
    using finstack::palette::song;
    const auto hue = [](const std::string& hex) {
        const auto v = [&](int at) { return std::stoi(hex.substr(static_cast<size_t>(at), 2), nullptr, 16) / 255.0; };
        const double r = v(1), g = v(3), b = v(5), mx = std::max({r, g, b}), d = mx - std::min({r, g, b});
        if (d <= 0) return -1.0;
        const double h = mx == r ? 60 * std::fmod((g - b) / d, 6.0) : mx == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
        return std::fmod(h + 360, 360.0);
    };
    // Red and orange-yellow: from the red, through a shade between, to the yellow.
    std::vector<uint32_t> cover(1000, 0xff101010u);
    for (int i = 0; i < 400; i++) cover[i] = 0xffe02020u;
    for (int i = 400; i < 700; i++) cover[i] = 0xffe0b020u;
    auto c = song(cover);
    REQUIRE(c.size() == 3);
    CHECK(hue(c[0]) < 10);
    CHECK(hue(c[1]) > hue(c[0]));
    CHECK(hue(c[2]) > hue(c[1]));
    CHECK(hue(c[2]) == doctest::Approx(43).epsilon(0.1));
    // One colour: on to its neighbours round the wheel (25° and 50° along).
    auto one = song(std::vector<uint32_t>(100, 0xff2060e0u));
    REQUIRE(one.size() == 3);
    CHECK(hue(one[1]) == doctest::Approx(hue(one[0]) + 25).epsilon(0.05));
    // Black and white, or nothing to go on: cool steel to pearl to champagne.
    const auto chrome = song(std::vector<uint32_t>(100, 0xff808080u));
    CHECK(chrome == song({}));
    CHECK(chrome.size() == 3);
    CHECK(hue(chrome[0]) == doctest::Approx(212).epsilon(0.02));
}

TEST_CASE("the visualizer: levels lean on what changes, waveforms scaled to the song") {
    finstack::viz::Live live;
    const std::vector<float> loud(36, 0.9f), quiet(36, 0.f);
    live.update(loud, true, 33);
    const float first = live.levels()[0];
    CHECK(first > 0.5f);                 // a hit jumps
    for (int i = 0; i < 300; i++) live.update(loud, true, 33);
    CHECK(live.levels()[0] < first);     // the same loudness for long stops punching
    CHECK(live.levels()[0] > 0.3f);
    // Read less often, it moves the same: one 66 ms step is about two 33 ms ones.
    finstack::viz::Live a, b;
    a.update(loud, true, 66);
    b.update(loud, true, 33);
    b.update(loud, true, 33);
    CHECK(a.levels()[5] == doctest::Approx(b.levels()[5]).epsilon(0.08));
    // Paused: everything settles back to rest.
    for (int i = 0; i < 200; i++) live.update(quiet, false, 33);
    CHECK(live.still());
    CHECK(live.bass() == doctest::Approx(0).epsilon(0.01));

    std::vector<double> wave(140);
    for (size_t i = 0; i < wave.size(); i++) wave[i] = 0.5 + 0.5 * std::sin(i * 0.1);
    const auto shaped = finstack::viz::shape(wave);
    REQUIRE(shaped.size() == 140);
    CHECK(*std::min_element(shaped.begin(), shaped.end()) == doctest::Approx(0.14));
    CHECK(*std::max_element(shaped.begin(), shaped.end()) == doctest::Approx(0.60));
    CHECK(finstack::viz::shape({}).empty());
}

TEST_CASE("the DJ's sets: Switch it up goes somewhere new every time") {
    using namespace finstack;
    // Twelve artists, five songs each, in mixes of every kind of the plan.
    std::vector<mixes::Song> songs;
    for (int a = 0; a < 12; a++)
        for (int i = 0; i < 5; i++) {
            mixes::Song s;
            s.id = "a" + std::to_string(a) + "s" + std::to_string(i);
            s.name = "Song " + s.id;
            s.artist = "Artist " + std::to_string(a);
            s.artistKey = mixes::artistKeyOf(s.artist);
            songs.push_back(s);
        }
    std::unordered_map<std::string, const mixes::Song*> byId;
    for (const auto& s : songs) byId[s.id] = &s;
    std::vector<mixes::Mix> all;
    int n = 0;
    for (const std::string kind : {"daylist", "onrepeat", "picks", "daily", "mood", "genre", "rediscover", "fresh", "favorites", "decade"}) {
        mixes::Mix m{kind, kind, "The " + kind + " mix", "", {}, {}, {}};
        for (int k = 0; k < 20; k++) m.songIds.push_back(songs[static_cast<size_t>((n * 7 + k * 5) % 60)].id);
        n++;
        all.push_back(m);
    }
    const mixes::Taste taste;
    const auto ok = [](const std::string&) { return true; };
    std::mt19937 rng(7);
    dj::Session s;
    dj::Set daylist{"daylist", "daylist • mellow", "", all[0].songIds, 6, {}};
    dj::commit(s, daylist, false, 0);
    std::vector<std::string> kinds;
    for (int i = 0; i < 6; i++) {
        int step = 0;
        const auto set = dj::next(s, all, byId, taste, ok, true, "", {}, rng, &step);
        REQUIRE(set);
        CHECK(set->kind != s.kind);                                   // never the kind playing
        for (const auto& k : s.switchKinds) CHECK(set->kind != k);    // nor the last two it switched to
        CHECK(set->picked >= 4);
        CHECK(set->picked <= 6);
        std::map<std::string, int> per;
        for (size_t k = 0; k < set->picked; k++) {
            CHECK_FALSE(s.used.count(set->songIds[k]));               // nothing again this session
            per[byId.at(set->songIds[k])->artistKey]++;
        }
        for (const auto& [artist, count] : per) CHECK(count <= 2);   // two at most by one artist
        CHECK(set->songIds.size() > set->picked);                     // then the rest of its mix
        dj::commit(s, *set, true, step);
        kinds.push_back(set->kind);
    }
    CHECK(s.switchKinds.size() == 2);
    CHECK(s.recentArtists.size() == 3);

    const auto line = dj::switchLine(dj::Set{"onrepeat", "On Repeat", "", {}, 0, {}}, "Hey Jude", "The Beatles", rng);
    CHECK(line.size() <= 160);
    CHECK((line.find("Hey Jude") != std::string::npos || line.find("The Beatles") != std::string::npos));

    CHECK(dj::playable("Hey Jude", 431000));
    CHECK_FALSE(dj::playable("Hey Jude", 60000));                     // under 1:40
    CHECK_FALSE(dj::playable("Interlude (Skit)", 200000));
    CHECK(dj::playable("Introduction to the Blues", 0));             // "intro" only as a word
}

TEST_CASE("the DJ's sets in an order that mixes: the opening song first, then nearest tempo") {
    using namespace finstack;
    // The set (the first five) and the rest of its mix, with their tempos.
    const std::vector<std::string> ids{"open", "a", "b", "c", "d", "m1", "m2", "m3", "x"};
    const std::map<std::string, double> bpm{{"open", 120}, {"a", 140}, {"b", 122}, {"c", 131}, {"d", 100},
                                            {"m1", 99}, {"m2", 150}, {"m3", 104}};  // x: not measured
    const auto tempo = [&](const std::string& id) -> std::optional<double> {
        const auto it = bpm.find(id);
        return it == bpm.end() ? std::nullopt : std::optional<double>(it->second);
    };
    std::mt19937 rng(3);
    const auto out = dj::tempoOrder(ids, 5, tempo, rng);
    REQUIRE(out.size() == ids.size());
    CHECK(out[0] == "open");
    CHECK(out[1] == "b");                                  // 122 is nearest 120
    CHECK(std::set<std::string>(out.begin(), out.begin() + 5) == std::set<std::string>(ids.begin(), ids.begin() + 5));
    CHECK(out.back() == "x");                              // unmeasured songs go last
    CHECK(std::set<std::string>(out.begin(), out.end()) == std::set<std::string>(ids.begin(), ids.end()));
    // Fewer than three tempos: as it was.
    const auto two = [](const std::string& id) -> std::optional<double> { return id == "a" || id == "b" ? std::optional<double>(120) : std::nullopt; };
    CHECK(dj::tempoOrder(ids, 5, two, rng) == ids);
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

TEST_CASE("genre families: messy tags sorted into familiar genres") {
    using namespace finstack::genres;
    CHECK(ofTag("West Coast Hip Hop") == std::set<std::string>{"hiphop"});
    CHECK(ofTag("Dance-Pop") == std::set<std::string>{"pop"});
    CHECK(ofTag("Pop Rap") == std::set<std::string>{"hiphop"});
    CHECK(ofTag("Blues Rock") == std::set<std::string>{"rock"});
    CHECK(ofTag("Rhythm & Blues") == std::set<std::string>{"rnb"});
    CHECK(ofTag("Drum & Bass") == std::set<std::string>{"dnb"});
    CHECK(ofTag("nu metal") == std::set<std::string>{"alternative", "metal"});
    CHECK(ofTag("Polka").empty());
    CHECK(splitTags("Dubstep;Electronic| Bass Music /x") == std::vector<std::string>{"Dubstep", "Electronic", "Bass Music", "x"});

    // One odd tag on one album doesn't move an artist: their other songs steady it.
    std::vector<SongTags> songs;
    for (int i = 0; i < 10; i++) songs.push_back({"r" + std::to_string(i), "Rapper", "Hip-Hop|East Coast Hip Hop"});
    songs.push_back({"odd", "Rapper", "Blues|Hip-Hop"});
    songs.push_back({"edm", "Producer", "Dubstep;Electronic"});
    const auto ranked = classify(songs);
    CHECK(familiesOf(ranked.at("r0")).front() == "hiphop");
    CHECK(familiesOf(ranked.at("odd")).front() == "hiphop");
    CHECK(familiesOf(ranked.at("edm")).front() == "bass");  // "Electronic" is broad, "Dubstep" says more
}

TEST_CASE("the first-run picker: well-known artists by genre") {
    using namespace finstack::taste_picker;
    CHECK(normName("The Weeknd") == "weeknd");
    CHECK(normName("Beyoncé") == "beyonce");
    CHECK(normName("Ke$ha") == "kesha");
    CHECK(normName("Simon & Garfunkel") == "simonandgarfunkel");
    CHECK(normName("Theory of a Deadman") == "theoryofadeadman");
    CHECK(artistOf("", "Drake, Future") == "Drake");
    CHECK(artistOf("Various Artists", "Someone").empty());

    std::vector<Song> songs;
    const auto add = [&](const std::string& artist, int n, int albums, const std::string& family) {
        for (int i = 0; i < n; i++) songs.push_back({artist, artist + std::to_string(i % albums), {family}});
    };
    add("Big Rapper", 12, 2, "hiphop");
    add("Small Rapper", 4, 1, "hiphop");       // no fan count and only one album: not well known
    add("Famous Rapper", 3, 1, "hiphop");      // few songs but lots of fans
    add("Third Rapper", 20, 3, "hiphop");
    add("Popstar", 30, 3, "pop");
    add("Unknown Popstar", 30, 3, "pop");      // Deezer has only a few fans for them
    const std::unordered_map<std::string, int> fans{{"famousrapper", 900000}, {"unknownpopstar", 40}, {"popstar", 5000}};
    const auto all = artists(songs, fans);
    const auto choices = genreChoices(all);
    REQUIRE(choices.size() == 1);  // pop has only one well-known artist
    CHECK(choices[0].family == "hiphop");
    REQUIRE(choices[0].artists.size() == 3);
    CHECK(choices[0].artists[0]->name == "Famous Rapper");  // the most fans first

    const auto picks = artistChoices(all, {"hiphop", "pop"});
    REQUIRE(picks.size() == 4);
    CHECK(picks[0]->name == "Famous Rapper");
    CHECK(picks[1]->name == "Popstar");  // pop's first takes its turn before hip-hop's second
    const auto found = searchArtists(all, "rap");
    REQUIRE(found.size() == 3);
    REQUIRE(searchArtists(all, "the popstar").size() == 1);  // "the" is ignored; Unknown Popstar isn't well known
    CHECK(searchArtists(all, "the popstar")[0]->name == "Popstar");
    CHECK(searchArtists(all, "pop")[0]->name == "Popstar");
}

namespace {
std::vector<double> biquadFilter(const std::vector<double>& x, const sonica::BiquadCoef& k) {
    double s1 = 0, s2 = 0;
    std::vector<double> y(x.size());
    for (size_t i = 0; i < x.size(); i++) {
        const double v = x[i];
        y[i] = k[0] * v + s1;
        s1 = k[1] * v - k[3] * y[i] + s2;
        s2 = k[2] * v - k[4] * y[i];
    }
    return y;
}
} // namespace

TEST_CASE("Room Tune: finds a room's bump and dip and evens them out") {
    using namespace finstack::room_tune;
    const auto sw = sweep();
    REQUIRE(sw.size() == static_cast<size_t>(kSweepSamples));
    std::vector<double> played(kPre + sw.size() + kRate, 0.0);
    for (size_t i = 0; i < sw.size(); i++) played[kPre + i] = sw[i];
    // A "room": +6 dB of boom at 100 Hz and a 5 dB dip at 3 kHz, heard through a little background noise.
    sonica::BiquadCoef boom{}, dip{};
    sonica::Biquad::peaking(boom, 100.0, 2.0, 6.0, kRate);
    sonica::Biquad::peaking(dip, 3000.0, 2.0, -5.0, kRate);
    std::mt19937 rng(1);
    std::uniform_real_distribution<double> u(-0.5, 0.5);
    auto heard = biquadFilter(biquadFilter(played, boom), dip);
    for (auto& v : heard) v = v * 0.5 + u(rng) * 0.0005;
    const auto res = analyze(heard, played, "Test speaker");
    const auto& g = grid();
    size_t at100 = 0, at3k = 0;
    for (size_t k = 0; k < g.size(); k++) {
        if (std::fabs(g[k] - 100.f) < std::fabs(g[at100] - 100.f)) at100 = k;
        if (std::fabs(g[k] - 3000.f) < std::fabs(g[at3k] - 3000.f)) at3k = k;
    }
    CHECK(res.measured[at100] > 4.f);
    CHECK(res.measured[at3k] < -2.5f);
    CHECK(std::fabs(res.corrected[at100]) < 2.f);
    CHECK(res.corrected[at3k] > res.measured[at3k] + 2.f);
    CHECK(res.profile.filters.size() >= 1);
    CHECK(res.profile.filters.size() <= 12);
    CHECK(res.profile.name == "Room tuning: Test speaker");
    CHECK(res.profile.preamp <= 0.f);
    CHECK(res.summary.rfind("Found a ", 0) == 0);

    // Silence (just noise) is too quiet.
    std::vector<double> noise(played.size());
    for (auto& v : noise) v = u(rng) * 0.01;
    CHECK_THROWS_AS(analyze(noise, played, "x"), TooQuiet);

    CHECK(finstack::base64::encode("Ma") == "TWE=");
    CHECK(finstack::base64::decode("TWFu\nTWE=") == "ManMa");
}

TEST_CASE("quick movie: reading what someone wants to watch") {
    using namespace finstack::quick_movie;
    const std::vector<std::string> genres = {"Action", "Comedy", "Horror", "Science Fiction", "Family", "Drama"};
    Ask a = parse("Something short and funny from the 90s", genres, 2026);
    CHECK(a.genres == std::vector<std::string>{"Comedy"});
    REQUIRE(a.years.size() == 10);
    CHECK(a.years.front() == 1990);
    CHECK(a.maxMinutes == 100);
    CHECK(a.words.empty());
    CHECK(a.summary() == "a short comedy from the 90s");

    a = parse("a scary sci fi movie about zombies", genres, 2026);
    CHECK(a.genres == std::vector<std::string>{"Horror", "Science Fiction"});
    CHECK(a.words == std::vector<std::string>{"zombies"});

    a = parse("great 2000s action I've seen before", genres, 2026);
    CHECK(a.minRating == 7.0);
    CHECK(a.rewatch);
    CHECK(a.years.front() == 2000);
    // Genres the server doesn't have aren't asked for.
    CHECK(parse("a western", genres, 2026).genres.empty());

    finstack::MediaItem m;
    m.name = "The Mask";
    m.year = 1994;
    m.runtimeMs = 101 * 60000;
    m.genres = {"Comedy", "Fantasy"};
    m.communityRating = 6.9;
    const Ask funny = parse("short funny 90s", genres, 2026);
    CHECK(score(funny, m, {}, 0.0) < 0);  // 101 minutes isn't short
    const Ask comedy = parse("funny 90s", genres, 2026);
    CHECK(score(comedy, m, {}, 0.0) > 0);
    m.userData.played = true;
    CHECK(score(comedy, m, {}, 0.0) < 0);  // seen, and not asked to rewatch
    m.userData.played = false;
    CHECK(reply(comedy, m) == "How about The Mask (1994)? A 101-minute comedy you haven't seen yet, rated 6.9.");
    // Series: later parts are spotted by name.
    CHECK(franchise("Dune: Part Two") == "dune");
    CHECK(franchise("Dune") == "dune");
    CHECK(franchise("The Avengers") == "avengers");
    CHECK(franchise("Avengers: Endgame") == "avengers");
    CHECK(franchise("Toy Story 3") == "toy story");
    CHECK(franchise("Rocky IV") == "rocky");
    CHECK(franchise("Spider-Man: Across the Spider-Verse") == "spider-man");
    CHECK(franchise("Up").empty());
}
