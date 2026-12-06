// The taste model (listening time, likes, playlists, skips forgiven, lately, the time of day, artists you might like),
// the Stats page's numbers, the Genres page's artists changing every four hours, and the taste following you from
// one device to another through the server.
#include <doctest.h>

#include <algorithm>
#include <climits>
#include <ctime>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../core/src/listen_stats.hpp"
#include "../../core/src/mixes.hpp"
#include "fake_server.hpp"
#include "finstack/core.hpp"

using namespace finstack;

namespace {

constexpr long long kNow = 1765000000;  // 2025-12-06 05:46:40 UTC, a Saturday
constexpr long long kDay = 86400;

mixes::Song makeSong(const std::string& id, const std::string& artist, const std::string& family, int64_t minutes = 4) {
    mixes::Song s;
    s.id = id;
    s.name = "Song " + id;
    s.artist = artist;
    s.artistKey = mixes::artistKeyOf(artist);
    s.albumId = "album-" + artist;
    s.album = "Album of " + artist;
    s.families = {family};
    s.genre = family;
    s.durationMs = minutes * 60000;
    return s;
}

mixes::Listen heard(const std::string& id, long long at, int64_t minutes, bool skipped = false, int64_t of = 0) {
    return mixes::Listen{id, at, minutes * 60000, (of > 0 ? of : minutes) * 60000, skipped, ""};
}

// A small library: Alpha and Beta play jazz, Gamma rock, Delta jazz (never played), Echo rock, Foxtrot pop.
mixes::Inputs library() {
    mixes::Inputs in;
    for (int i = 0; i < 4; i++) in.songs.push_back(makeSong("a" + std::to_string(i), "Alpha", "jazz"));
    for (int i = 0; i < 4; i++) in.songs.push_back(makeSong("b" + std::to_string(i), "Beta", "jazz"));
    for (int i = 0; i < 4; i++) in.songs.push_back(makeSong("g" + std::to_string(i), "Gamma", "rock"));
    for (int i = 0; i < 4; i++) in.songs.push_back(makeSong("d" + std::to_string(i), "Delta", "jazz"));
    for (int i = 0; i < 4; i++) in.songs.push_back(makeSong("e" + std::to_string(i), "Echo", "rock"));
    for (int i = 0; i < 4; i++) in.songs.push_back(makeSong("f" + std::to_string(i), "Foxtrot", "pop"));
    in.songs[16].withArtists = {mixes::artistKeyOf("Alpha")};  // Echo featuring Alpha
    for (const auto* a : {"Alpha", "Beta", "Gamma", "Delta", "Echo", "Foxtrot"})
        in.artistIds[mixes::artistKeyOf(a)] = {std::string("artist-") + a, std::string("http://img/") + a};
    return in;
}

mixes::Clock clockAt(int year, int dayOfYear, int hour) {
    mixes::Clock c;
    c.year = year;
    c.dayOfYear = dayOfYear;
    c.hour = hour;
    c.nowSec = kNow;
    c.nextSlot = kNow + 3600;
    return c;
}

} // namespace

TEST_CASE("the taste model: listening time, likes, playlists, skips and blocks") {
    mixes::Inputs in = library();
    // The same share heard, but one song is longer: more minutes count for more.
    in.songs[0].durationMs = 10 * 60000;
    in.listens.push_back(heard("a0", kNow - kDay, 10));
    in.listens.push_back(heard("a1", kNow - kDay, 3));
    // Half of a song is a play, not a skip, and counts less than a whole one.
    in.listens.push_back(heard("a2", kNow - kDay, 2, false, 4));
    auto t = mixes::Taste::build(in, kNow);
    CHECK(t.song["a0"] > t.song["a1"]);
    CHECK(t.song["a1"] > t.song["a2"]);
    CHECK(t.song["a2"] > 0.4);
    CHECK(t.counts.plays == 3);
    CHECK(t.counts.fullPlays == 2);
    CHECK(t.counts.minutes == doctest::Approx(15));

    // A favourite song, a favourite album, a song in two playlists, a favourite artist.
    in.songs[4].favorite = true;
    in.songs[5].albumFavorite = true;
    in.songs[6].playlists = 2;
    in.favoriteArtists.insert(mixes::artistKeyOf("Gamma"));
    t = mixes::Taste::build(in, kNow);
    CHECK(t.song["b0"] == doctest::Approx(3));
    CHECK(t.song["b1"] == doctest::Approx(1));
    CHECK(t.song["b2"] == doctest::Approx(1.5));
    CHECK(t.artist[mixes::artistKeyOf("Gamma")] == doctest::Approx(4));
    CHECK(t.counts.favorites == 1);
    CHECK(t.counts.albumFavorites == 1);
    CHECK(t.counts.inPlaylists == 1);
    CHECK(t.counts.artistFavorites == 1);

    // Skipped twice in a month: left out, until let back in; skipped again after that, it's left out again.
    in.listens.push_back(heard("g1", kNow - 3 * kDay, 0, true, 4));
    in.listens.push_back(heard("g1", kNow - 2 * kDay, 0, true, 4));
    t = mixes::Taste::build(in, kNow);
    CHECK(t.avoid.count("g1"));
    CHECK(t.skippedOut.count("g1"));
    CHECK(t.song["g1"] < 0);
    in.forgiven["g1"] = kNow - kDay;
    t = mixes::Taste::build(in, kNow);
    CHECK_FALSE(t.avoid.count("g1"));
    in.listens.push_back(heard("g1", kNow - 100, 0, true, 4));
    in.listens.push_back(heard("g1", kNow - 50, 0, true, 4));
    t = mixes::Taste::build(in, kNow);
    CHECK(t.avoid.count("g1"));

    // Disliked: -6 and left out; a blocked artist's songs are left out.
    in.disliked.insert("f0");
    in.blockedArtists.insert(mixes::artistKeyOf("Foxtrot"));
    t = mixes::Taste::build(in, kNow);
    CHECK(t.song["f0"] == doctest::Approx(-6));
    CHECK(t.avoided(in.songs[20]));
    CHECK(t.avoided(in.songs[21]));
    CHECK(t.score(in.songs[21]) == -100);
    CHECK_FALSE(t.skippedOut.count("f0"));
}

TEST_CASE("the taste model: lately, the time of day and artists you might like") {
    mixes::Inputs in = library();
    // Alpha a lot, half a year ago; Beta lately.
    for (int i = 0; i < 30; i++) in.listens.push_back(heard("a" + std::to_string(i % 4), kNow - 180 * kDay + i * 600, 4));
    for (int i = 0; i < 6; i++) in.listens.push_back(heard("b" + std::to_string(i % 4), kNow - 2 * kDay + i * 600, 4));
    std::sort(in.listens.begin(), in.listens.end(), [](const auto& a, const auto& b) { return a.at < b.at; });
    auto t = mixes::Taste::build(in, kNow);
    const std::string alpha = mixes::artistKeyOf("Alpha"), beta = mixes::artistKeyOf("Beta");
    CHECK(t.latelyArtist[beta] > 3);
    CHECK(t.latelyArtist[alpha] < 0.01);
    // Lately counts a little extra.
    CHECK(t.score(in.songs[4]) > 0);

    // The time of day: Beta's listens all fell in one part of the day.
    const int part = mixes::dayPart(mixes::localHour(kNow - 2 * kDay));
    CHECK(t.partGenre[static_cast<size_t>(part)]["jazz"] > 0);
    CHECK(t.partArtist[static_cast<size_t>(part)][beta] > 0);
    CHECK(t.scoreAt(in.songs[4], mixes::localHour(kNow - 2 * kDay)) > t.score(in.songs[4]));
    CHECK(mixes::dayPart(0) == 0);
    CHECK(mixes::dayPart(6) == 1);
    CHECK(mixes::dayPart(9) == 2);
    CHECK(mixes::dayPart(13) == 3);
    CHECK(mixes::dayPart(18) == 4);
    CHECK(mixes::dayPart(22) == 5);

    // Might like: Delta plays the jazz you like; Gamma was played (a little) in a sitting with Alpha and Beta;
    // Foxtrot shares playlists with Alpha and Beta; Echo has a song with Alpha.
    in.listens.push_back(heard("a0", kNow - 2 * kDay + 3600, 4));
    in.listens.push_back(heard("g0", kNow - 2 * kDay + 3600 + 600, 1, false, 4));
    in.playlists.push_back({"a0", "f1"});
    in.playlists.push_back({"b1", "f2"});
    t = mixes::Taste::build(in, kNow);
    t.learnNeighbours(in, nullptr);
    const std::string delta = mixes::artistKeyOf("Delta"), gamma = mixes::artistKeyOf("Gamma"),
                      fox = mixes::artistKeyOf("Foxtrot"), echo = mixes::artistKeyOf("Echo");
    REQUIRE(t.mightLike.count(delta));
    CHECK(t.mightWhy[delta] == "More Jazz");
    REQUIRE(t.mightLike.count(gamma));
    CHECK(t.mightWhy[gamma].rfind("Played alongside", 0) == 0);
    REQUIRE(t.mightLike.count(fox));
    CHECK(t.mightWhy[fox] == "In playlists with Alpha");
    REQUIRE(t.mightLike.count(echo));
    CHECK(t.mightWhy[echo] == "Works with Alpha");
    CHECK_FALSE(t.mightLike.count(alpha));
    // An artist you might like ranks above one you know nothing about.
    CHECK(t.score(in.songs[12]) > 0);

    // The taste page.
    const Json page = t.summary(in, {});
    CHECK(page["plays"] == 38);
    CHECK(page["artists"][0]["name"] == "Alpha");
    CHECK(page["artists"][0]["id"] == "artist-Alpha");
    CHECK(page["artists"][0]["percent"].get<int>() > 0);
    CHECK(page["genres"][0]["name"] == "Jazz");
    CHECK(page["lately"]["artists"][0]["name"] == "Beta");
    CHECK(page["mightLike"].size() >= 4);
    CHECK(page["timeOfDay"].size() >= 1);
    CHECK(page["for"].size() >= 6);
    CHECK(page["against"].size() >= 3);
    CHECK(page["devices"][0]["name"] == "This device");
    CHECK(page["how"].size() >= 5);
}

TEST_CASE("the Genres page's artists change every four hours, on the clock") {
    mixes::Inputs in = library();
    // A bigger jazz scene, so there's a choice.
    for (int a = 0; a < 10; a++)
        for (int i = 0; i < 3; i++) in.songs.push_back(makeSong("j" + std::to_string(a) + std::to_string(i), "Jazz Artist " + std::to_string(a), "jazz"));
    for (int i = 0; i < 8; i++) in.listens.push_back(heard("a" + std::to_string(i % 4), kNow - kDay + i * 600, 4));
    auto t = mixes::Taste::build(in, kNow);
    t.learnNeighbours(in, nullptr);

    const Json first = mixes::genreArtists(in, t, clockAt(2026, 100, 13));
    REQUIRE(first["genres"].contains("jazz"));
    CHECK(first["genres"]["jazz"].size() == 3);
    CHECK(first["genres"]["rock"].size() >= 1);
    CHECK(first["artists"].size() >= 2);
    CHECK(first["nextHour"] == 16);
    CHECK(first["next"] == kNow + 3600);
    // Alpha (liked) and the jazz artists you might like are in the row; why says which.
    bool sawLiked = false;
    for (const auto& a : first["artists"]) {
        if (a["name"] == "Alpha") sawLiked = a["why"] == "You like them";
        CHECK_FALSE(a["why"].get<std::string>().empty());
    }
    CHECK(sawLiked);

    // The same four hours: the same artists. 12:00 to 15:59 is one slot; 16:00 starts the next.
    CHECK(mixes::genreArtists(in, t, clockAt(2026, 100, 12)) == first);
    CHECK(mixes::genreArtists(in, t, clockAt(2026, 100, 15)) == first);
    CHECK(clockAt(2026, 100, 15).slot() != clockAt(2026, 100, 16).slot());
    CHECK(clockAt(2026, 100, 0).slot() == clockAt(2026, 100, 3).slot());
    CHECK(clockAt(2026, 100, 3).slot() != clockAt(2026, 100, 4).slot());
    CHECK(clockAt(2026, 100, 23).slot() != clockAt(2026, 101, 0).slot());
    // Over a day's six slots the jazz card's face changes.
    std::set<std::string> faces;
    for (int day = 100; day < 102; day++)
        for (int h = 0; h < 24; h += 4) faces.insert(mixes::genreArtists(in, t, clockAt(2026, day, h))["genres"]["jazz"][0]["name"].get<std::string>());
    CHECK(faces.size() >= 3);

    // A blocked artist never shows.
    in.blockedArtists.insert(mixes::artistKeyOf("Alpha"));
    t = mixes::Taste::build(in, kNow);
    for (int h = 0; h < 24; h += 4) {
        const Json g = mixes::genreArtists(in, t, clockAt(2026, 100, h));
        for (const auto& a : g["artists"]) CHECK(a["name"] != "Alpha");
        for (const auto& a : g["genres"]["jazz"]) CHECK(a["name"] != "Alpha");
    }
}

TEST_CASE("stats: listening time, tops, when you listen, streaks and periods") {
    mixes::Inputs in = library();
    // In UTC: the last three days at 21:00 (Alpha twice a day, Gamma once), a skip, and one listen 20 days ago.
    const long long today = kNow / kDay * kDay;
    for (int d = 0; d < 3; d++) {
        in.listens.push_back(heard("a0", today - d * kDay - 3 * 3600, 4));  // 21:00 the day before
        in.listens.push_back(heard("a1", today - d * kDay - 3 * 3600 + 300, 4));
        in.listens.push_back(heard("g0", today - d * kDay - 3 * 3600 + 600, 4));
    }
    in.listens.push_back(heard("b0", today - 3 * 3600 + 900, 0, true, 4));
    in.listens.push_back(heard("e0", today - 20 * kDay, 4));
    in.listens.back().device = "desk";
    std::sort(in.listens.begin(), in.listens.end(), [](const auto& a, const auto& b) { return a.at < b.at; });

    Json week = stats::compute(in, "week", kNow, 0, {{"desk", "Desktop"}});
    CHECK(week["label"] == "Last 7 days");
    CHECK(week["plays"] == 9);
    CHECK(week["skips"] == 1);
    CHECK(week["minutes"] == 36);
    CHECK(week["artists"] == 2);
    CHECK(week["newArtists"] == 2);
    CHECK(week["topArtists"][0]["name"] == "Alpha");
    CHECK(week["topArtists"][0]["plays"] == 6);
    CHECK(week["topArtists"][0]["id"] == "artist-Alpha");
    CHECK(week["topSongs"][0]["plays"] == 3);
    CHECK(week["topAlbums"][0]["id"] == "album-Alpha");
    CHECK(week["topGenres"][0]["name"] == "Jazz");
    CHECK(week["topGenres"][0]["share"].get<double>() == doctest::Approx(24.0 / 36.0));
    CHECK(week["byHour"][21] == 36);
    CHECK(week["peakHour"] == 21);
    CHECK(week["timeline"].size() == 7);
    CHECK(week["timeline"][6]["label"] == "Sat");
    CHECK(week["timeline"][5]["minutes"] == 12);
    CHECK(week["streak"]["longest"] == 3);
    CHECK(week["streak"]["current"] == 3);  // nothing yet today: the run up to yesterday
    CHECK(week["busiestDay"]["minutes"] == 12);
    CHECK(week["personality"]["name"] == "Just getting started");  // fewer than 10 plays
    CHECK(week["devices"].size() == 1);
    CHECK(week["change"].is_null());  // nothing in the week before

    Json month = stats::compute(in, "month", kNow, 0, {{"desk", "Desktop"}});
    CHECK(month["plays"] == 10);
    CHECK(month["timeline"].size() == 30);
    CHECK(month["devices"].size() == 2);
    CHECK(month["devices"][1]["name"] == "Desktop");
    CHECK(month["personality"]["name"] == "The Loyalist");
    CHECK(month["personality"]["line"] == "Alpha can count on you");

    Json all = stats::compute(in, "all", kNow, 0, {});
    CHECK(all["label"] == "All time");
    CHECK(all["plays"] == 10);
    CHECK(all["timeline"].size() == 1);
    CHECK(all["timeline"][0]["label"] == "2025");
    Json year = stats::compute(in, "year", kNow, 0, {});
    CHECK(year["label"] == "2025");
    CHECK(year["timeline"].size() == 12);
    CHECK(year["timeline"][11]["minutes"].get<int>() > 0);
    CHECK(year["firstListen"]["id"] == "e0");

    // An hour east, the evening listens are an hour later.
    Json east = stats::compute(in, "week", kNow, 60, {});
    CHECK(east["peakHour"] == 22);
}

namespace {

// Two devices signed in to the same server.
struct TwoDevices {
    fstest::FakeJellyfin server;
    std::unique_ptr<Core> phone, desktop;
    std::string phoneAccount, desktopAccount;

    std::unique_ptr<Core> device(const std::string& name, const std::string& id, std::string& account) {
        CoreConfig c;
        c.dataDir = ":memory:";
        c.platform = "test";
        c.deviceName = name;
        c.deviceId = id;
        c.audioOutput = "null";
        c.retryDelayMs = 1;
        auto core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fstest::Forward>(server));
        Json found = ok(*core, "server.discover", {{"address", "192.168.1.20"}});
        account = ok(*core, "auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["id"];
        return core;
    }
    TwoDevices() {
        phone = device("Pixel", "phone-1", phoneAccount);
        desktop = device("Desk", "desk-1", desktopAccount);
    }
    ~TwoDevices() {
        phone.reset();
        desktop.reset();
    }
    static Json ok(Core& core, const std::string& method, const Json& params) {
        Json r = core.call(method, params);
        INFO(method << " -> " << r.dump().substr(0, 2000));
        REQUIRE(r["ok"] == true);
        return r["result"];
    }
    Json onPhone(const std::string& method, Json p = Json::object()) {
        p["accountId"] = phoneAccount;
        return ok(*phone, method, p);
    }
    Json onDesktop(const std::string& method, Json p = Json::object()) {
        p["accountId"] = desktopAccount;
        return ok(*desktop, method, p);
    }
};

} // namespace

TEST_CASE("the taste follows you from device to device through the server") {
    TwoDevices f;
    REQUIRE(f.onPhone("music.sync")["songs"] == 630);
    // Listening on another phone the server already knows about: 12 plays of song-0101 and two skips of song-0202
    // in the last days, and song-0303 disliked there.
    const long long now = std::time(nullptr);
    Json listens = Json::array();
    long long last = 0;
    for (int i = 0; i < 12; i++) {
        const long long at = now - 3 * 86400 + i * 600;
        listens.push_back(Json::array({0, at - last, 200, 240, 0}));
        last = at;
    }
    for (int i = 0; i < 2; i++) {
        const long long at = now - 86400 + i * 600;
        listens.push_back(Json::array({1, at - last, 5, 240, 1}));
        last = at;
    }
    const Json other{{"v", 1}, {"device", "Old phone"}, {"songs", Json::array({"song-0101", "song-0202"})}, {"listens", listens},
                     {"blocks", Json::array({Json::array({"song", "song-0303", "Song 03-03", now - 7200})})},
                     {"unblocks", Json::array()}};
    f.server.displayPrefs["CustomPrefs"]["taste.old-phone"] = other.dump();
    f.server.displayPrefs["CustomPrefs"]["sonicaTaste"] = R"({"genres":["jazz"],"artists":[]})";

    Json sync = f.onPhone("music.taste.sync");
    CHECK(sync["received"] == 14);
    CHECK(sync["devices"] == 1);
    CHECK(sync["sent"] == true);
    // Again: nothing new, and nothing to send.
    sync = f.onPhone("music.taste.sync");
    CHECK(sync["received"] == 0);
    CHECK(sync["sent"] == false);
    // The phone's own entry is there, and the other settings are kept.
    CHECK(f.server.displayPrefs["CustomPrefs"].contains("taste.phone-1"));
    CHECK(f.server.displayPrefs["CustomPrefs"].contains("sonicaTaste"));

    // The other phone's dislike and listening count here.
    CHECK(f.onPhone("music.blocked")["blocked"].size() == 1);
    Json stats = f.onPhone("music.stats", {{"period", "week"}});
    CHECK(stats["plays"] == 12);
    CHECK(stats["skips"] == 2);
    CHECK(stats["minutes"] == 40);
    CHECK(stats["topSongs"][0]["id"] == "song-0101");
    CHECK(stats["topSongs"][0]["image"].get<std::string>().find("http") == 0);
    CHECK(stats["topAlbums"][0]["image"].get<std::string>().find("http") == 0);
    CHECK(stats["topArtists"][0]["name"] == "Artist 1");
    CHECK(stats["topArtists"][0]["id"] == "artist-1");
    REQUIRE(stats["devices"].size() == 1);
    CHECK(stats["devices"][0]["name"] == "Old phone");
    CHECK(f.onPhone("music.stats", {{"period", "all"}})["plays"] == 12);
    Json taste = f.onPhone("music.taste");
    CHECK(taste["plays"] == 12);
    // Disliked on the other phone, and skipped twice there.
    REQUIRE(taste["leftOut"].size() == 2);
    std::map<std::string, std::string> why;
    for (const auto& l : taste["leftOut"]) why[l["id"]] = l["why"];
    CHECK(why["song-0303"] == "disliked");
    CHECK(why["song-0202"] == "skipped");
    CHECK(taste["devices"][0]["name"] == "Old phone");
    CHECK(taste["artists"][0]["name"] == "Artist 1");
    CHECK(taste["blockedArtists"].empty());

    // Letting the disliked song back in here sticks, though the old phone still lists it as blocked (earlier).
    f.onPhone("music.unblock", {{"kind", "song"}, {"id", "song-0303"}});
    f.onPhone("music.taste.sync");
    CHECK(f.onPhone("music.blocked")["blocked"].empty());
    // An artist blocked here goes to the server with the phone's taste.
    f.onPhone("music.block", {{"kind", "artist"}, {"id", "Artist 6"}, {"name", "Artist 6"}});
    CHECK(f.onPhone("music.taste.sync")["sent"] == true);

    // The desktop signs in: its first library copy brings everything from both phones.
    REQUIRE(f.onDesktop("music.sync")["songs"] == 630);
    CHECK(f.onDesktop("music.stats", {{"period", "week"}})["plays"] == 12);
    const Json blocked = f.onDesktop("music.blocked")["blocked"];
    REQUIRE(blocked.size() == 1);  // the artist; the song let back in on the phone stays let back in
    CHECK(blocked[0]["kind"] == "artist");
    CHECK(blocked[0]["name"] == "Artist 6");
    CHECK(f.onDesktop("music.taste")["blockedArtists"].size() == 1);

    // Unblocking on the desktop reaches the phone.
    f.onDesktop("music.unblock", {{"kind", "artist"}, {"id", "Artist 6"}});
    f.onDesktop("music.taste.sync");
    f.onPhone("music.taste.sync");
    CHECK(f.onPhone("music.blocked")["blocked"].empty());
}

TEST_CASE("Stats, the Genres page's artists and letting skipped songs back in, through the command bus") {
    TwoDevices f;
    REQUIRE(f.onPhone("music.sync")["songs"] == 630);
    CHECK(f.onPhone("music.stats")["plays"] == 0);
    CHECK(f.onPhone("music.stats")["label"] == "Last 30 days");
    CHECK(f.onPhone("music.stats")["personality"]["name"] == "Just getting started");
    const Json bad = f.phone->call("music.stats", {{"accountId", f.phoneAccount}, {"period", "decade"}});
    CHECK(bad["ok"] == false);

    // Two skips of one song from another device leave it out; letting it back in here brings it back.
    const long long now = std::time(nullptr);
    const Json other{{"v", 1}, {"device", "Old phone"}, {"songs", Json::array({"song-0404"})},
                     {"listens", Json::array({Json::array({0, now - 7200, 3, 240, 1}), Json::array({0, 600, 3, 240, 1})})},
                     {"blocks", Json::array()}, {"unblocks", Json::array()}};
    f.server.displayPrefs["CustomPrefs"]["taste.old-phone"] = other.dump();
    f.onPhone("music.taste.sync");
    Json taste = f.onPhone("music.taste");
    REQUIRE(taste["leftOut"].size() == 1);
    CHECK(taste["leftOut"][0]["why"] == "skipped");
    CHECK(taste["leftOut"][0]["kind"] == "skips");
    f.onPhone("music.unblock", {{"kind", "skips"}, {"id", "song-0404"}});
    CHECK(f.onPhone("music.taste")["leftOut"].empty());
    CHECK(f.phone->call("music.unblock", {{"accountId", f.phoneAccount}, {"kind", "nope"}, {"id", "x"}})["ok"] == false);

    // The Genres page's artists: a face for each genre, the same within four hours, another set four hours on.
    const Json g = f.onPhone("music.genreArtists");
    REQUIRE(g["genres"].contains("jazz"));
    CHECK(g["genres"]["jazz"].size() >= 1);
    CHECK(g["genres"]["jazz"][0]["id"].get<std::string>().rfind("artist-", 0) == 0);
    CHECK(g["next"].get<long long>() > now);
    CHECK(g["next"].get<long long>() <= now + 4 * 3600 + 5);
    CHECK(f.onPhone("music.genreArtists")["genres"] == g["genres"]);
    CHECK(f.onPhone("music.genreArtists", {{"hoursFromNow", 4}})["slot"] != g["slot"]);
}
