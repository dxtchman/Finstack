// Music: the queue (shuffle, moving songs while shuffled, repeat), the library copy (sync, lists, details,
// search) and, on builds with the players, playing an album through the command bus with the plays reported to
// the server.
#include <map>
#include <set>
#include <doctest.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

#include "fake_server.hpp"
#include "firefin/core.hpp"
#include "firefin/music.hpp"

using namespace firefin;

namespace {


Json song(const std::string& id) { return Json{{"id", id}, {"name", id}, {"runtimeMs", 1000}}; }

std::vector<Json> songs(int n) {
    std::vector<Json> out;
    for (int i = 0; i < n; i++) out.push_back(song("s" + std::to_string(i)));
    return out;
}

std::vector<std::string> ids(const MusicQueue& q) {
    std::vector<std::string> out;
    for (const auto* e : q.order()) out.push_back(e->song["id"]);
    return out;
}

std::string currentSong(const MusicQueue& q) { return q.current() ? q.current()->song["id"].get<std::string>() : ""; }

} // namespace

TEST_CASE("the queue plays in order, with repeat") {
    MusicQueue q;
    q.set(songs(4), 1, false);
    CHECK(currentSong(q) == "s1");
    CHECK(q.currentIndex() == 1);
    CHECK(q.peekNext()->song["id"] == "s2");
    CHECK(q.advance());
    CHECK(q.advance());
    CHECK(currentSong(q) == "s3");
    CHECK_FALSE(q.advance());  // the end
    CHECK(q.peekNext() == nullptr);
    q.setRepeat(MusicQueue::Repeat::All);
    CHECK(q.peekNext()->song["id"] == "s0");
    q.setRepeat(MusicQueue::Repeat::One);
    CHECK(q.peekNext()->song["id"] == "s3");
    q.setRepeat(MusicQueue::Repeat::Off);
    CHECK(q.back());
    CHECK(currentSong(q) == "s2");
    q.jump(q.order()[0]->id);
    CHECK_FALSE(q.back());

    // The same song twice is two entries.
    q.add({song("s0")}, false);
    CHECK(q.size() == 5);
    CHECK(q.order()[0]->id != q.order()[4]->id);
}

TEST_CASE("shuffling keeps the song playing first, and turning it off goes back to the album order") {
    MusicQueue q;
    q.seed(42);
    q.set(songs(10), 3, true);
    auto order = ids(q);
    REQUIRE(order.size() == 10);
    CHECK(order[0] == "s3");
    CHECK(currentSong(q) == "s3");
    CHECK(q.currentIndex() == 0);
    auto sorted = order;
    std::sort(sorted.begin(), sorted.end());
    CHECK(sorted == ids([] { MusicQueue a; a.set(songs(10), 0, false); return a; }()));
    CHECK(order != ids([] { MusicQueue a; a.set(songs(10), 3, false); return a; }()));

    // Two songs on in the shuffle, then shuffle off: the album order from where it is.
    q.advance();
    q.advance();
    const std::string at = currentSong(q);
    q.setShuffle(false);
    CHECK(currentSong(q) == at);
    CHECK(ids(q) == std::vector<std::string>{"s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7", "s8", "s9"});
    CHECK(q.peekNext()->song["id"] == "s" + std::to_string(std::stoi(at.substr(1)) + 1 > 9 ? 9 : std::stoi(at.substr(1)) + 1));
}

TEST_CASE("songs move, come and go while shuffled") {
    MusicQueue q;
    q.seed(7);
    q.set(songs(6), 0, true);
    auto before = ids(q);
    // Move the last song to play next.
    REQUIRE(q.move(5, 1));
    auto after = ids(q);
    CHECK(after[1] == before[5]);
    CHECK(after[0] == "s0");
    CHECK(q.peekNext()->song["id"] == before[5]);
    CHECK_FALSE(q.move(0, 6));
    CHECK_FALSE(q.move(-1, 0));

    // Play next, then add to the end.
    q.add({song("n1"), song("n2")}, true);
    CHECK(ids(q)[1] == "n1");
    CHECK(ids(q)[2] == "n2");
    q.add({song("end")}, false);
    CHECK(ids(q).back() == "end");
    // The album order got them too: n1, n2 after the song playing, end last.
    q.setShuffle(false);
    CHECK(ids(q) == std::vector<std::string>{"s0", "n1", "n2", "s1", "s2", "s3", "s4", "s5", "end"});

    // Removing the song playing moves on to the next.
    REQUIRE(q.remove(q.current()->id));
    CHECK(currentSong(q) == "n1");
    CHECK_FALSE(q.remove("nope"));
    // The last one removed at the end steps back.
    q.jump(q.order().back()->id);
    q.remove(q.current()->id);
    CHECK(currentSong(q) == "s5");
}

TEST_CASE("Automix's song order: shuffles by tempo, keeping what's been played where it was") {
    MusicQueue q;
    q.seed(5);
    std::vector<Json> list;
    const std::vector<double> bpm = {120, 150, 124, 0, 128, 146, 61};  // s3 unmeasured; 61 counts as 122
    for (size_t i = 0; i < bpm.size(); i++) list.push_back(Json{{"id", "s" + std::to_string(i)}, {"bpm", bpm[i]}});
    q.set(list, 0, true);
    q.advance();
    if (currentSong(q) == "s3") q.advance();  // the song playing has a tempo
    const auto before = ids(q);
    const std::string playing = currentSong(q);
    const size_t at = static_cast<size_t>(q.currentIndex());
    q.arrange([](const Json& song) -> std::optional<double> {
        const double b = song["bpm"].get<double>();
        return b > 0 ? std::optional<double>(b) : std::nullopt;
    });
    const auto after = ids(q);
    REQUIRE(after.size() == before.size());
    for (size_t i = 0; i < at; i++) CHECK(after[i] == before[i]);  // played: where it was
    CHECK(after[at] == playing);                                    // then the song playing
    CHECK(static_cast<size_t>(q.currentIndex()) == at);
    if (std::find(before.begin() + static_cast<std::ptrdiff_t>(at), before.end(), "s3") != before.end())
        CHECK(after.back() == "s3");  // no tempo: last
    // Each song after the one playing is the closest tempo left (double and half time count the same).
    const auto tempo = [&](const std::string& id) {
        double b = bpm[static_cast<size_t>(std::stoi(id.substr(1)))];
        while (b > 0 && b < 85) b *= 2;
        return b;
    };
    for (size_t i = at + 1; i < after.size(); i++) {
        if (tempo(after[i]) <= 0) continue;
        for (size_t j = i + 1; j < after.size(); j++)
            if (tempo(after[j]) > 0)
                CHECK(std::fabs(std::log(tempo(after[i]) / tempo(after[i - 1]))) <=
                      std::fabs(std::log(tempo(after[j]) / tempo(after[i - 1]))) + 0.005);
    }
}

TEST_CASE("the queue is saved and loaded back") {
    MusicQueue q;
    q.seed(3);
    q.set(songs(5), 2, true);
    q.move(4, 1);
    q.setRepeat(MusicQueue::Repeat::All);
    MusicQueue back;
    back.load(q.save());
    CHECK(ids(back) == ids(q));
    CHECK(currentSong(back) == currentSong(q));
    CHECK(back.shuffle());
    CHECK(back.repeat() == MusicQueue::Repeat::All);
    back.add({song("x")}, false);
    for (const auto* e : q.order()) CHECK(back.order().back()->id != e->id);  // new ids don't clash
    back.load(Json("garbage"));
    CHECK(back.empty());
}

namespace {

struct MusicFixture {
    fftest::FakeJellyfin server;
    std::unique_ptr<Core> core;
    std::string accountId;
    std::mutex eventsMutex;
    std::vector<std::pair<std::string, Json>> events;

    // dataDir: a folder for what the core keeps on disk (the PC voice's lines need one).
    explicit MusicFixture(const std::string& dataDir = ":memory:") {
        CoreConfig c;
        c.dataDir = dataDir;
        c.platform = "test";
        c.deviceName = "Test phone";
        c.audioOutput = "null";
        c.retryDelayMs = 1;
        core = std::make_unique<Core>(c);
        core->setHttp(std::make_unique<fftest::Forward>(server));
        core->setEventSink([this](const std::string& type, const std::string& json) {
            std::lock_guard<std::mutex> g(eventsMutex);
            events.emplace_back(type, Json::parse(json));
        });
        Json found = ok("server.discover", {{"address", "192.168.1.20"}});
        accountId = ok("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["id"];
    }

    // The core goes first: its players' threads send events here until it's gone.
    ~MusicFixture() { core.reset(); }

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
    int eventCount(const std::string& type) {
        std::lock_guard<std::mutex> g(eventsMutex);
        int n = 0;
        for (const auto& e : events) n += e.first == type;
        return n;
    }
};

std::vector<std::string> itemIds(const Json& items) {
    std::vector<std::string> out;
    for (const auto& i : items) out.push_back(i["id"]);
    return out;
}

} // namespace

TEST_CASE("the music library is copied and browsed") {
    MusicFixture f;
    CHECK(f.ok("music.status", f.with({}))["songs"] == 0);
    // A slow server: the first page gets no answer in time, and is asked for again.
    f.server.dropNext = 1;
    Json status = f.ok("music.sync", f.with({}));
    CHECK(status["artists"] == 6);
    CHECK(status["albums"] == 30);
    CHECK(status["songs"] == 630);
    REQUIRE(status["libraries"].size() == 1);
    CHECK(status["libraries"][0]["libraryId"] == fftest::FakeJellyfin::kMusicLibrary);
    CHECK(status["libraries"][0]["syncedAt"].get<int64_t>() > 1700000000);
    // 630 songs came in four pages of 200, asking only for what the lists need, with a minute to answer each.
    CHECK(f.server.count("/Items?") >= 5);
    CHECK(f.eventCount("music.sync") == 4);
    firefin::HttpRequest songsPage;
    for (const auto& r : f.server.seen)
        if (r.url.find("includeItemTypes=Audio") != std::string::npos) songsPage = r;
    CHECK(songsPage.timeoutMs == 60000);
    CHECK(songsPage.url.find("limit=200") != std::string::npos);
    CHECK(songsPage.url.find("RecursiveItemCount") == std::string::npos);
    CHECK(f.server.last("/Artists/AlbumArtists").timeoutMs == 60000);

    // Albums: by name, a page at a time; by year, newest first; by artist.
    Json page = f.ok("music.albums", f.with({{"limit", 10}, {"start", 10}}));
    CHECK(page["total"] == 30);
    CHECK(page["start"] == 10);
    REQUIRE(page["items"].size() == 10);
    CHECK(page["items"][0]["id"] == "album-11");
    CHECK(page["items"][0]["accountId"] == f.accountId);
    CHECK(page["items"][0]["images"]["primary"].get<std::string>().find("tag11") != std::string::npos);
    CHECK(f.ok("music.albums", f.with({{"sortBy", "year"}, {"descending", true}, {"limit", 1}}))["items"][0]["id"] == "album-30");
    CHECK(itemIds(f.ok("music.albums", f.with({{"artistId", "artist-2"}}))["items"]) ==
          std::vector<std::string>{"album-02", "album-08", "album-14", "album-20", "album-26"});
    CHECK(f.ok("music.albums", f.with({{"favorite", true}}))["items"][0]["id"] == "album-03");
    CHECK(f.fail("music.albums", f.with({{"sortBy", "loudness"}}))["code"] == "invalid_argument");

    // Artists, with how many albums each has.
    Json artists = f.ok("music.artists", f.with({}));
    CHECK(artists["total"] == 6);
    CHECK(artists["items"][0]["name"] == "Artist 1");

    // An album: its songs by disc and track.
    Json album = f.ok("music.album", f.with({{"id", "album-04"}}));
    CHECK(album["album"]["name"] == "Album 04");
    REQUIRE(album["songs"].size() == 21);
    CHECK(album["songs"][0]["id"] == "song-0401");
    CHECK(album["songs"][11]["id"] == "song-0412");
    CHECK(album["songs"][11]["parentIndex"] == 2);
    CHECK(album["songs"][11]["index"] == 1);
    CHECK(album["songs"][0]["normalizationGain"] == -4.5);
    CHECK_FALSE(album["songs"][0].contains("overview"));
    CHECK(f.fail("music.album", f.with({{"id", "album-99"}}))["code"] == "not_found");

    // An artist: their albums, newest first, the albums they sing on, and the songs played most.
    Json artist = f.ok("music.artist", f.with({{"id", "artist-3"}}));
    CHECK(itemIds(artist["albums"]) == std::vector<std::string>{"album-27", "album-21", "album-15", "album-09", "album-03"});
    CHECK(itemIds(artist["appearsOn"]) == std::vector<std::string>{"album-26", "album-20", "album-14", "album-08", "album-02"});
    CHECK(artist["topSongs"].size() == 10);

    // Songs and search.
    CHECK(f.ok("music.songs", f.with({{"albumId", "album-01"}, {"sortBy", "album"}}))["total"] == 21);
    CHECK(f.ok("music.songs", f.with({{"favorite", true}}))["total"] == 30);
    CHECK(f.ok("music.songs", f.with({{"search", "Song 07-1"}}))["total"] == 10);
    Json found = f.ok("music.search", f.with({{"query", "12"}}));
    CHECK(found["albums"][0]["id"] == "album-12");
    CHECK(found["songs"].size() == 20);
    // The user's % is a percent sign, not "anything".
    CHECK(f.ok("music.songs", f.with({{"search", "%"}}))["total"] == 0);

    // A second sync replaces the copy rather than adding to it.
    CHECK(f.ok("music.sync", f.with({}))["songs"] == 630);
    CHECK(f.ok("music.songs", f.with({}))["total"] == 630);
    CHECK(f.fail("music.sync", f.with({{"libraryId", "nope"}}))["code"] == "not_found");

    // A short dropout (a phone changing networks) is waited out: five pages in a row with no answer.
    f.server.dropNext = 5;
    CHECK(f.ok("music.sync", f.with({}))["songs"] == 630);

    // A copy that can't finish says which library and why, and the old copy stays.
    f.server.dropNext = 6;
    Json failed = f.fail("music.sync", f.with({}));
    CHECK(failed["code"] == "network");
    CHECK(failed["message"].get<std::string>().rfind("Couldn't copy Music: No answer from the server", 0) == 0);
    CHECK(f.ok("music.status", f.with({}))["songs"] == 630);
}

TEST_CASE("copying the music library again asks only for what changed") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    const auto requests = [&] { return f.server.count("/Items?"); };

    // A song renamed on the server and another made a favourite: only those come back, in a few small asks.
    f.server.renamedSong = "song-0102";
    f.server.changed = {"song-0102"};
    f.server.userChanged = {"song-0201"};
    const size_t before = requests();
    Json status = f.ok("music.sync", f.with({}));
    CHECK(status["songs"] == 630);
    CHECK(status["albums"] == 30);
    CHECK(status["artists"] == 6);
    CHECK(requests() - before <= 7);  // and the playlists
    size_t askedForChanges = 0;
    for (const auto& r : f.server.seen)
        if (r.url.find("minDateLastSaved") != std::string::npos) askedForChanges++;
    CHECK(askedForChanges == 4);  // albums and songs, saved and user data
    CHECK(f.ok("music.songs", f.with({{"search", "(live)"}}))["total"] == 1);
    // The artists' album counts survive.
    CHECK(f.ok("music.artist", f.with({{"id", "artist-3"}}))["albums"].size() == 5);

    // A song deleted on the server: the counts no longer match, so the ids are compared and it goes, without
    // copying everything again.
    f.server.changed.clear();
    f.server.userChanged.clear();
    f.server.removed = {"song-0103"};
    size_t beforeDelete = requests();
    CHECK(f.ok("music.sync", f.with({}))["songs"] == 629);
    CHECK(f.ok("music.songs", f.with({{"albumId", "album-01"}, {"sortBy", "album"}}))["total"] == 20);
    CHECK(requests() - beforeDelete <= 8);

    // A song the copy missed (added while it ran) that doesn't look new: found by id and fetched.
    f.server.removed.clear();
    beforeDelete = requests();
    CHECK(f.ok("music.sync", f.with({}))["songs"] == 630);
    CHECK(f.ok("music.songs", f.with({{"albumId", "album-01"}, {"sortBy", "album"}}))["total"] == 21);
    CHECK(requests() - beforeDelete <= 9);

    // Asked for whole: everything is copied, whatever changed.
    const size_t beforeFull = requests();
    CHECK(f.ok("music.sync", f.with({{"full", true}}))["songs"] == 630);
    CHECK(requests() - beforeFull >= 5);
}

TEST_CASE("the library as Sonica has it: genres, smart lists, letters, folders and favourites") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);

    // The tags as they are, most songs first: 20 Jazz albums, 10 Rock and Indie.
    Json genres = f.ok("music.genres", f.with({{"tags", true}}))["genres"];
    REQUIRE(genres.size() == 3);
    CHECK(genres[0]["name"] == "Jazz");
    CHECK(genres[0]["songs"] == 420);
    CHECK(genres[0]["albums"] == 20);
    CHECK(genres[1]["songs"] == 210);
    CHECK(f.ok("music.genres", f.with({{"tags", true}, {"sortBy", "name"}}))["genres"][0]["name"] == "Indie");

    // Genre families: every song filed under one. "Rock" and "Indie" say as little as each other, so those albums
    // are Indie.
    Json families = f.ok("music.genres", f.with({}))["genres"];
    REQUIRE(families.size() == 2);
    CHECK(families[0]["id"] == "jazz");
    CHECK(families[0]["name"] == "Jazz");
    CHECK(families[0]["songs"] == 420);
    CHECK(families[0]["albums"] == 20);
    CHECK(families[0]["c1"] == "#ff3e5151");
    CHECK(families[1]["id"] == "indie");
    CHECK(f.ok("music.songs", f.with({{"family", "indie"}}))["total"] == 210);
    CHECK(f.ok("music.albums", f.with({{"family", "jazz"}}))["total"] == 20);
    Json jazzLetters = f.ok("music.letters", f.with({{"kind", "albums"}, {"family", "jazz"}}))["letters"];
    REQUIRE(jazzLetters.size() == 1);
    CHECK(jazzLetters[0]["letter"] == "A");
    CHECK(f.ok("music.songs", f.with({{"genre", "Rock"}}))["total"] == 210);
    CHECK(f.ok("music.albums", f.with({{"genre", "Indie"}}))["total"] == 10);
    CHECK(f.ok("music.songs", f.with({{"genre", "Roc"}}))["total"] == 0);  // whole names only

    // Smart lists.
    CHECK(f.ok("music.songs", f.with({{"list", "favorites"}}))["total"] == 30);
    Json recent = f.ok("music.songs", f.with({{"list", "recentlyPlayed"}, {"limit", 3}}));
    CHECK(recent["total"] == 30);  // track 2 of every album has been played
    CHECK(recent["items"][0]["userData"]["lastPlayed"].get<std::string>() >= recent["items"][1]["userData"]["lastPlayed"].get<std::string>());
    Json most = f.ok("music.songs", f.with({{"list", "mostPlayed"}, {"limit", 1}}));
    CHECK(most["items"][0]["userData"]["playCount"] == 4);
    CHECK(f.ok("music.songs", f.with({{"list", "recentlyAdded"}}))["total"] == 630);
    CHECK(f.fail("music.songs", f.with({{"list", "nope"}}))["code"] == "invalid_argument");

    // Letters: where each starts in the name order.
    Json letters = f.ok("music.letters", f.with({{"kind", "albums"}}))["letters"];
    REQUIRE(letters.size() == 1);
    CHECK(letters[0]["letter"] == "A");
    CHECK(letters[0]["start"] == 0);
    CHECK(f.fail("music.letters", f.with({{"kind", "cats"}}))["code"] == "invalid_argument");

    // Folders, browsed on the server.
    Json folders = f.ok("music.folders", f.with({}));
    CHECK(folders["items"].size() == 6);
    CHECK(folders["items"][0]["type"] == "folder");

    // A favourite set from the phone reaches the server and the copy.
    CHECK(f.ok("music.songs", f.with({{"favorite", true}, {"albumId", "album-04"}}))["total"] == 1);
    Json fav = f.ok("music.setFavorite", f.with({{"id", "song-0402"}, {"favorite", true}}));
    CHECK(fav["userData"]["favorite"] == true);
    CHECK(f.server.last("/UserFavoriteItems/song-0402").method == "POST");
    CHECK(f.ok("music.songs", f.with({{"favorite", true}, {"albumId", "album-04"}}))["total"] == 2);
    Json album = f.ok("music.album", f.with({{"id", "album-04"}}));
    CHECK(album["songs"][1]["userData"]["favorite"] == true);
}

TEST_CASE("playlists: copied with the library, made and changed on the server") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    Json lists = f.ok("music.playlists", f.with({}));
    REQUIRE(lists["total"] == 2);
    CHECK(lists["items"][0]["name"] == "Calm");
    CHECK(lists["items"][1]["name"] == "Road trip");
    CHECK(lists["items"][1]["childCount"] == 3);
    CHECK(lists["items"][1]["runtimeMs"] == 3 * 800);

    // The same song twice is two entries.
    Json road = f.ok("music.playlist", f.with({{"id", "pl-road"}}));
    REQUIRE(road["songs"].size() == 3);
    CHECK(road["songs"][0]["id"] == "song-0101");
    CHECK(road["songs"][2]["id"] == "song-0101");
    CHECK(road["songs"][0]["playlistItemId"] == "e1");
    CHECK(road["songs"][2]["playlistItemId"] == "e3");

    // Made, added to, taken from and deleted.
    Json made = f.ok("music.playlist.create", f.with({{"name", "Gym"}, {"ids", {"song-0505", "song-0606"}}}));
    const std::string id = made["playlist"]["id"];
    CHECK(made["playlist"]["name"] == "Gym");
    CHECK(made["songs"].size() == 2);
    Json added = f.ok("music.playlist.add", f.with({{"id", id}, {"ids", {"song-0707"}}}));
    CHECK(added["songs"].size() == 3);
    CHECK(added["songs"][2]["id"] == "song-0707");
    Json removed = f.ok("music.playlist.remove", f.with({{"id", "pl-road"}, {"entryIds", {"e3"}}}));
    CHECK(removed["songs"].size() == 2);
    CHECK(f.ok("music.playlists", f.with({}))["total"] == 3);
    f.ok("music.playlist.delete", f.with({{"id", id}}));
    CHECK(f.ok("music.playlists", f.with({}))["total"] == 2);
    CHECK(f.fail("music.playlist", f.with({{"id", id}}))["code"] == "not_found");
}

TEST_CASE("now playing: lyrics from the server or LRCLIB, the analyzer's waveforms") {
    MusicFixture f;
    f.server.analyzer = true;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);

    // The server's own lyrics, timed, with a word cue.
    Json server = f.ok("music.lyrics", f.with({{"id", "song-0101"}}));
    CHECK(server["source"] == "server");
    CHECK(server["timed"] == true);
    REQUIRE(server["lines"].size() == 2);
    CHECK(server["lines"][0]["timeMs"] == 1000);
    CHECK(server["lines"][1]["text"] == "General Kenobi");
    CHECK(server["lines"][1]["cues"][0]["pos"] == 8);

    // None on the server: LRCLIB's, kept so the next time doesn't ask again.
    Json lrclib = f.ok("music.lyrics", f.with({{"id", "song-0102"}}));
    CHECK(lrclib["source"] == "lrclib");
    CHECK(lrclib["lines"][0]["text"] == "From LRCLIB");
    const int asks = f.server.lrclibAsks;
    CHECK(f.ok("music.lyrics", f.with({{"id", "song-0102"}}))["lines"].size() == 2);
    CHECK(f.server.lrclibAsks == asks);

    // Nowhere: none, remembered for a week.
    Json none = f.ok("music.lyrics", f.with({{"id", "song-0103"}}));
    CHECK(none["lines"].empty());
    const int before = f.server.lrclibAsks;
    f.ok("music.lyrics", f.with({{"id", "song-0103"}}));
    CHECK(f.server.lrclibAsks == before);

    // The analyzer's waveform: the song's 140 bytes, asked for by range, then kept.
    Json wave = f.ok("music.waveform", f.with({{"id", "song-0102"}}));
    REQUIRE(wave["bars"].is_array());
    CHECK(wave["bars"].size() == 140);
    CHECK(wave["bars"][0] == 1.0);
    // And as the moving waveform draws it: scaled to the song, 14% to 60% of the height.
    REQUIRE(wave["shaped"].size() == 140);
    for (const auto& v : wave["shaped"]) {
        CHECK(v.get<double>() >= 0.14 - 1e-9);
        CHECK(v.get<double>() <= 0.60 + 1e-9);
    }
    CHECK(f.ok("music.waveform", f.with({{"id", "song-0201"}}))["bars"].is_null());  // not measured
    // A second copy of the library sends the ETag; the unchanged file isn't read again.
    f.ok("music.sync", f.with({}));
    CHECK(f.ok("music.waveform", f.with({{"id", "song-0102"}}))["bars"].size() == 140);
}

TEST_CASE("playback settings: speed, pitch, skip silence, stream quality, kept within limits") {
    MusicFixture f;
    Json s = f.ok("music.settings.set", {{"speed", 1.25}, {"pitch", 0.9}, {"skipSilence", true}, {"mobileKbps", 128},
                                         {"onlineLyrics", false}});
    CHECK(s["speed"] == doctest::Approx(1.25));
    CHECK(s["pitch"] == doctest::Approx(0.9));
    CHECK(s["skipSilence"] == true);
    CHECK(s["mobileKbps"] == 128);
    CHECK(s["streamKbps"] == 0);
    CHECK(s["onlineLyrics"] == false);
    // Out of range: kept at the nearest limit.
    Json limited = f.ok("music.settings.set", {{"speed", 9}, {"pitch", 0.1}});
    CHECK(limited["speed"] == doctest::Approx(3.0));
    CHECK(limited["pitch"] == doctest::Approx(0.5));
    CHECK(limited["mobileKbps"] == 128);  // what wasn't given stays
    CHECK(f.ok("music.settings.get")["skipSilence"] == true);
    CHECK(f.ok("music.network", {{"metered", true}})["metered"] == true);
    CHECK(f.ok("music.network", {})["metered"] == false);
}

TEST_CASE("lyrics stay on the server when online lyrics are off") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    f.ok("music.settings.set", {{"onlineLyrics", false}});
    const int before = f.server.lrclibAsks;
    CHECK(f.ok("music.lyrics", f.with({{"id", "song-0102"}}))["lines"].empty());
    CHECK(f.server.lrclibAsks == before);
    CHECK(f.ok("music.lyrics", f.with({{"id", "song-0101"}}))["source"] == "server");
}

TEST_CASE("sound: presets for 10, 15 and 31 bands, your own presets, the curve, AutoEQ") {
    MusicFixture f;
    Json presets = f.ok("music.eq.presets")["presets"];
    REQUIRE(presets.size() > 5);
    const std::string first = presets[0]["name"];
    for (int n : {10, 15, 31}) CHECK(f.ok("music.eq.preset", {{"name", first}, {"bands", n}})["bands"].size() == n);
    CHECK(f.fail("music.eq.preset", {{"name", first}, {"bands", 12}})["code"] == "invalid_argument");
    CHECK(f.fail("music.eq.preset", {{"name", "No such"}})["code"] == "not_found");

    Json layout = f.ok("music.eq.layout", {{"bands", 31}, {"from", std::vector<float>(10, 3.f)}});
    CHECK(layout["labels"].size() == 31);
    CHECK(layout["bands"][15].get<float>() == doctest::Approx(3.f));
    CHECK(f.ok("music.eq.layout", {{"bands", 15}})["bands"].size() == 15);

    // Your own, saved for 10 bands and read back for 31.
    std::vector<float> mine(10, 0.f);
    mine[0] = 6.f;
    f.ok("music.eq.savePreset", {{"name", "Mine"}, {"bands", mine}});
    Json listed = f.ok("music.eq.presets")["presets"];
    CHECK(listed.back()["name"] == "Mine");
    CHECK(listed.back()["own"] == true);
    Json wide = f.ok("music.eq.preset", {{"name", "Mine"}, {"bands", 31}})["bands"];
    REQUIRE(wide.size() == 31);
    CHECK(wide[0].get<float>() == doctest::Approx(6.f));
    f.ok("music.eq.deletePreset", {{"name", "Mine"}});
    CHECK(f.ok("music.eq.presets")["presets"].size() == presets.size());

    // The curve: a 6 dB boost at 1 kHz shows there, and Prevent clipping turns things down to make room.
    std::vector<float> bands(10, 0.f);
    bands[5] = 6.f;
    Json curve = f.ok("music.eq.curve", {{"sound", {{"eq", {{"on", true}, {"bands", bands}}}}}});
    REQUIRE(curve["hz"].size() == 96);
    float peak = -100;
    for (const auto& v : curve["db"]) peak = std::max(peak, v.get<float>());
    CHECK(peak == doctest::Approx(6.f).epsilon(0.1));
    CHECK(curve["guardDb"].get<float>() < -1.f);

    // AutoEQ: find the headphones, get their correction, and it joins the curve.
    Json found = f.ok("music.autoeq.search", {{"query", "hd600"}})["headphones"];
    REQUIRE(found.size() >= 1);
    CHECK(found[0]["name"] == "Sennheiser HD 600");
    Json correction = f.ok("music.autoeq.get", found[0]);
    CHECK(correction["filters"].size() == 3);
    CHECK(correction["on"] == true);
    Json withCorrection = f.ok("music.eq.curve", {{"sound", {{"correction", correction}}}});
    CHECK(withCorrection["db"][5].get<float>() > 3.f);  // the low shelf's lift near 30 Hz
    CHECK(f.fail("music.autoeq.get", {{"name", "x"}, {"path", "../../etc"}})["code"] == "invalid_argument");
}

TEST_CASE("For You: the mixes, song radio, the taste page and blocking") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    Json page = f.ok("music.forYou", f.with({}))["mixes"];
    std::map<std::string, Json> byId;
    for (const auto& m : page) byId[m["id"]] = m;
    REQUIRE(byId.count("daylist"));
    CHECK(byId["daylist"]["title"].get<std::string>().rfind("daylist • ", 0) == 0);
    CHECK(byId.count("daily1"));
    CHECK(byId.count("favorites"));
    CHECK(byId["favorites"]["count"] == 30);
    CHECK(byId.count("rediscover"));
    CHECK(byId.count("fresh"));
    // Moods by genre words (Jazz is late night). Decades need 20 songs after three per artist: this library's six
    // artists can't make one.
    CHECK(byId.count("mood_latenight"));
    CHECK_FALSE(byId.count("decade_2000"));
    CHECK(byId["daily1"]["covers"].size() >= 1);
    // Daily mixes are a genre's songs, three at most by one artist.
    Json daily = f.ok("music.mix", f.with({{"id", "daily1"}}))["songs"];
    CHECK(daily.size() >= 8);
    std::map<std::string, int> perArtist;
    for (const auto& s : daily) perArtist[s["albumArtist"]]++;
    for (const auto& [a, n] : perArtist) CHECK(n <= 3);
    // The same four hours: the same mix.
    CHECK(f.ok("music.forYou", f.with({}))["mixes"][0]["title"] == page[0]["title"]);
    CHECK(f.fail("music.mix", f.with({{"id", "nope"}}))["code"] == "not_found");

    // Song radio: the seed first, then songs like it, six at most by its artist.
    Json radio = f.ok("music.radio", f.with({{"id", "song-0101"}}))["songs"];
    REQUIRE(radio.size() > 10);
    CHECK(radio[0]["id"] == "song-0101");
    int same = 0;
    for (size_t i = 1; i < radio.size(); i++)
        if (radio[i]["albumArtist"] == radio[0]["albumArtist"]) same++;
    CHECK(same <= 6);

    // Blocked songs and artists are left out of the mixes and radio.
    f.ok("music.block", f.with({{"kind", "artist"}, {"id", "Artist 1"}, {"name", "Artist 1"}}));
    f.ok("music.block", f.with({{"kind", "song"}, {"id", "song-0202"}, {"name", "Song 02-02"}}));
    CHECK(f.ok("music.blocked", f.with({}))["blocked"].size() == 2);
    f.ok("music.forYou", f.with({}));
    const Json favs = f.ok("music.mix", f.with({{"id", "favorites"}}))["songs"];
    CHECK(favs.size() > 0);
    for (const auto& s : favs) CHECK(s["albumArtist"] != "Artist 1");
    const Json radioSongs = f.ok("music.radio", f.with({{"id", "song-0201"}}))["songs"];
    CHECK(radioSongs.size() > 0);
    for (const auto& s : radioSongs) CHECK(s["id"] != "song-0202");
    Json taste = f.ok("music.taste", f.with({}));
    CHECK(taste["leftOut"].size() == 1);
    CHECK(taste["artists"].size() >= 1);
    CHECK(taste["genres"].size() >= 1);
    f.ok("music.unblock", f.with({{"kind", "song"}, {"id", "song-0202"}}));
    CHECK(f.ok("music.blocked", f.with({}))["blocked"].size() == 1);
}

TEST_CASE("the first-run picker: genres, then artists, then mixes made from them") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    Json picks = f.ok("music.taste.picks", f.with({{"check", true}}));
    CHECK(picks["asked"] == false);
    CHECK(picks["describe"].get<std::string>().rfind("Not picked yet", 0) == 0);

    // Every artist here has five albums: well known without a fan count.
    Json picker = f.ok("music.taste.picker", f.with({}));
    REQUIRE(picker["genres"].size() >= 1);
    CHECK(picker["genres"][0]["id"] == "jazz");
    CHECK(picker["genres"][0]["artists"].size() >= 3);
    CHECK(picker["artists"].size() == 6);
    Json jazz = f.ok("music.taste.picker", f.with({{"genres", Json::array({"jazz"})}, {"withGenres", false}}));
    CHECK(jazz["genres"].empty());
    REQUIRE(jazz["artists"].size() >= 3);
    CHECK(f.ok("music.taste.picker", f.with({{"query", "artist 3"}}))["artists"][0]["name"] == "Artist 3");

    const std::string first = jazz["artists"][0]["name"], second = jazz["artists"][1]["name"];
    f.ok("music.taste.pick", f.with({{"genres", Json::array({"jazz", "nope"})}, {"artists", Json::array({first, second})}}));
    picks = f.ok("music.taste.picks", f.with({}));
    CHECK(picks["asked"] == true);
    REQUIRE(picks["genres"].size() == 1);  // unknown genres are dropped
    CHECK(picks["genres"][0]["name"] == "Jazz");
    CHECK(picks["describe"] == "Jazz • 2 artists");
    // Skipping later keeps the picks.
    f.ok("music.taste.pick", f.with({{"skip", true}}));
    CHECK(f.ok("music.taste.picks", f.with({}))["artists"].size() == 2);

    std::map<std::string, Json> byId;
    const Json page = f.ok("music.forYou", f.with({}))["mixes"];
    for (const auto& m : page) byId[m["id"]] = m;
    REQUIRE(byId.count("picks"));
    CHECK(byId["picks"]["title"] == "Your Top Artists");
    // Picked artists only, four songs at most each (as Sonica has it).
    const Json picked = f.ok("music.mix", f.with({{"id", "picks"}}))["songs"];
    for (const auto& s : picked) CHECK((s["albumArtist"] == first || s["albumArtist"] == second));
    REQUIRE(byId.count("genre_jazz"));
    CHECK(byId["genre_jazz"]["title"] == "Jazz Mix");
    CHECK(byId["genre_jazz"]["c1"] == "#ff3e5151");
}

TEST_CASE("the DJ's voices from the PC: the list, a sample, lines kept on the phone") {
    const std::string dir = (std::filesystem::temp_directory_path() / "firefin-djvoice").string();
    std::filesystem::remove_all(dir);
    {
        fftest::FakeJellyfin server;
        CoreConfig c;
        c.dataDir = dir;
        c.audioOutput = "null";
        Core core(c);
        core.setHttp(std::make_unique<fftest::Forward>(server));
        Json found = core.call("server.discover", {{"address", "192.168.1.20"}})["result"];
        const std::string accountId =
            core.call("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["result"]["id"];
        // No companion on the server: it says so.
        Json none = core.call("music.dj.voices", {{"accountId", accountId}});
        REQUIRE(none["ok"] == false);
        CHECK(none["error"]["message"].get<std::string>().find("doesn't have the PC voice") != std::string::npos);

        server.analyzer = true;
        Json voices = core.call("music.dj.voices", {{"accountId", accountId}});
        REQUIRE(voices["ok"] == true);
        REQUIRE(voices["result"]["voices"].size() == 1);
        CHECK(voices["result"]["voices"][0]["name"] == "Ava");
        CHECK(voices["result"]["chosen"] == "");
        Json sample = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}});
        REQUIRE(sample["ok"] == true);
        CHECK(std::filesystem::exists(sample["result"]["wav"].get<std::string>()));
        CHECK(server.spoken == 1);
        // The same line again comes from the phone.
        core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}});
        CHECK(server.spoken == 1);
        REQUIRE(core.call("music.settings.set", {{"djVoice", "ava"}})["ok"] == true);
        CHECK(core.call("music.settings.get", Json::object())["result"]["djVoice"] == "ava");
        // Moods: kept as a setting (an unknown one is normal), and the hello says it the mood's way.
        CHECK(core.call("music.settings.get", Json::object())["result"]["djMood"] == "normal");
        REQUIRE(core.call("music.settings.set", {{"djMood", "sassy"}})["ok"] == true);
        CHECK(core.call("music.settings.get", Json::object())["result"]["djMood"] == "sassy");
        REQUIRE(core.call("music.settings.set", {{"djMood", "furious"}})["ok"] == true);
        CHECK(core.call("music.settings.get", Json::object())["result"]["djMood"] == "normal");
        Json moods = core.call("music.dj.moods", Json::object())["result"];
        CHECK(moods["moods"].size() == 7);
        // The phone's own voice: just the words, nothing asked of the PC.
        Json phone = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", ""}, {"name", "Max"}, {"mood", "angry"}});
        REQUIRE(phone["ok"] == true);
        CHECK(phone["result"]["text"].get<std::string>().find("I'm Max") != std::string::npos);
        CHECK(phone["result"]["text"].get<std::string>().find("not happy") != std::string::npos);
        CHECK_FALSE(phone["result"].contains("wav"));
        CHECK(server.spoken == 1);
        // The same voice in another mood is another line.
        core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}, {"mood", "hype"}});
        CHECK(server.spoken == 2);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("the DJ voice picker with Sidecar: last time's list at once, Sidecar's own samples, its fallback not kept") {
    const std::string dir = (std::filesystem::temp_directory_path() / "firefin-djpicker").string();
    std::filesystem::remove_all(dir);
    {
        fftest::FakeJellyfin server;
        server.analyzer = true;
        server.sidecar = true;
        CoreConfig c;
        c.dataDir = dir;
        c.audioOutput = "null";
        Core core(c);
        core.setHttp(std::make_unique<fftest::Forward>(server));
        Json found = core.call("server.discover", {{"address", "192.168.1.20"}})["result"];
        const std::string accountId =
            core.call("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["result"]["id"];
        // Nothing kept yet: an empty list, without asking the PC.
        Json before = core.call("music.dj.voices", {{"accountId", accountId}, {"cached", true}});
        REQUIRE(before["ok"] == true);
        CHECK(before["result"]["voices"].empty());
        CHECK(before["result"]["cached"] == true);
        REQUIRE(core.call("music.dj.voices", {{"accountId", accountId}})["ok"] == true);
        Json kept = core.call("music.dj.voices", {{"accountId", accountId}, {"cached", true}})["result"];
        REQUIRE(kept["voices"].size() == 1);
        CHECK(kept["voices"][0]["id"] == "ava");
        // Opening the picker loads the PC's voice.
        CHECK(core.call("music.dj.warm", {{"accountId", accountId}})["result"]["ok"] == true);
        CHECK(server.warmed == 1);
        // A PC voice says Sidecar's line for the mood (made ahead there); the phone's voice keeps its own.
        Json sample = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}})["result"];
        CHECK(sample["text"] == "Hi there, Ava here. Ready when you are.");
        CHECK(server.lastSpoken == "Hi there, Ava here. Ready when you are.");
        Json mine = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", ""}, {"name", "Ava"}})["result"];
        CHECK(mine["text"].get<std::string>().find("Let's get into it") != std::string::npos);
        // A mood Sidecar has no line for falls back to the core's.
        Json sad = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}, {"mood", "sad"}})["result"];
        CHECK(sad["text"].get<std::string>().find("I hope they help") != std::string::npos);
        // Said by Sidecar's backup voice: another voice than the DJ would use, so the sample says why instead...
        server.voiceFallback = true;
        const int asked = server.spoken;
        Json refused = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}, {"mood", "hype"}});
        REQUIRE(refused["ok"] == false);
        CHECK(refused["error"]["message"].get<std::string>().find("isn't ready") != std::string::npos);
        // ...unless the DJ may use it too (djFallback): then it plays, and is asked for again next time.
        REQUIRE(core.call("music.settings.set", {{"djFallback", true}})["ok"] == true);
        Json fb = core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}, {"mood", "hype"}})["result"];
        CHECK(std::filesystem::exists(fb["wav"].get<std::string>()));
        CHECK(server.spoken == asked + 2);
        server.voiceFallback = false;
        core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}, {"mood", "hype"}});
        core.call("music.dj.sample", {{"accountId", accountId}, {"voice", "ava"}, {"name", "Ava"}, {"mood", "hype"}});
        CHECK(server.spoken == asked + 3);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("genres from MusicBrainz: an artist is listed only under what they really play") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    // Songs sort by their own name, not Jellyfin's disc-and-track sort name, so the letters work.
    Json first = f.ok("music.songs", f.with({{"limit", 2}}))["items"];
    CHECK(first[0]["id"] == "song-0101");
    CHECK(first[1]["id"] == "song-0102");
    Json letters = f.ok("music.letters", f.with({{"kind", "songs"}}))["letters"];
    REQUIRE(letters.size() == 1);
    CHECK(letters[0]["letter"] == "S");

    Json before = f.ok("music.taste.picker", f.with({{"query", "artist 3"}}))["artists"];
    REQUIRE(before.size() == 1);
    CHECK(before[0]["genre"] == "Indie");  // from its files' tags
    Json r = f.ok("music.artistGenres.fetch", f.with({{"limit", 3}}));
    CHECK(r["fetched"] == 3);
    CHECK(r["left"] == 3);
    CHECK(f.server.musicbrainzAsks == 3);
    // MusicBrainz says hip hop: listed there only, and its songs follow.
    Json after = f.ok("music.taste.picker", f.with({{"query", "artist 3"}}))["artists"];
    CHECK(after[0]["genre"] == "Hip-Hop & Rap");
    bool hiphop = false;
    const Json families = f.ok("music.genres", f.with({}))["genres"];
    for (const auto& g : families) hiphop = hiphop || g["id"] == "hiphop";
    CHECK(hiphop);
    // Looked-up artists aren't asked about again.
    f.ok("music.artistGenres.fetch", f.with({{"limit", 3}}));
    CHECK(f.server.musicbrainzAsks == 6);
    CHECK(f.ok("music.artistGenres.fetch", f.with({{"limit", 3}}))["left"] == 0);
    CHECK(f.server.musicbrainzAsks == 6);
}

TEST_CASE("internet radio: search, popular and favourites") {
    MusicFixture f;
    Json found = f.ok("radio.search", {{"query", "jazz"}})["stations"];
    REQUIRE(found.size() == 1);  // the HLS-only station is left out
    CHECK(found[0]["id"] == "radio:u1");
    CHECK(found[0]["name"] == "Jazz FM");
    CHECK(found[0]["streamUrl"] == "http://jazz/stream.mp3");
    CHECK(found[0]["albumArtist"] == "Norway · jazz,smooth");
    CHECK(found[0]["images"]["primary"] == "http://jazz/logo.png");
    CHECK(f.ok("radio.search", {})["stations"].size() == 1);
    CHECK(f.ok("radio.favorites")["stations"].empty());
    CHECK(f.ok("radio.favorite", {{"station", found[0]}})["stations"].size() == 1);
    CHECK(f.ok("radio.favorite", {{"station", found[0]}})["stations"].size() == 1);  // once only
    CHECK(f.ok("radio.favorite", {{"station", found[0]}, {"on", false}})["stations"].empty());
    CHECK(f.fail("radio.play", {{"station", {{"name", "x"}}}})["code"] == "invalid_argument");
}

#if defined(SONICA_HAS_FFMPEG) && defined(SONICA_HAS_OUTPUT)

namespace {

/** Serves the same short WAV for every song. */
struct WavStreams : StreamTransport {
    std::string wav, wav4;  // wav4: Sing mode's 4-channel stems
    std::atomic<int> opens{0}, stemOpens{0};

    static std::string make(double seconds, int channels) {
        std::string w;
        const int rate = 44100;
        const int frames = static_cast<int>(seconds * rate);
        auto put32 = [&](uint32_t v) { w.append(reinterpret_cast<const char*>(&v), 4); };
        auto put16 = [&](uint16_t v) { w.append(reinterpret_cast<const char*>(&v), 2); };
        w += "RIFF";
        put32(36 + frames * 2 * channels);
        w += "WAVEfmt ";
        put32(16);
        put16(1);
        put16(static_cast<uint16_t>(channels));
        put32(rate);
        put32(rate * 2 * channels);
        put16(static_cast<uint16_t>(2 * channels));
        put16(16);
        w += "data";
        put32(frames * 2 * channels);
        for (int i = 0; i < frames; i++) {
            const int16_t v = static_cast<int16_t>(8000 * std::sin(i * 0.05));
            for (int c = 0; c < channels; c++) put16(static_cast<uint16_t>(v));
        }
        return w;
    }

    explicit WavStreams(double seconds) : wav(make(seconds, 2)), wav4(make(seconds, 4)) {}

    struct Source : ByteSource {
        const std::string& data;
        size_t at;
        Source(const std::string& d, size_t a) : data(d), at(a) {}
        long long read(void* buf, size_t n) override {
            const size_t take = std::min(n, data.size() - at);
            std::memcpy(buf, data.data() + at, take);
            at += take;
            return static_cast<long long>(take);
        }
    };

    StreamOpen open(const std::string& url, const Headers& headers, long long offset, int) override {
        ++opens;
        StreamOpen o;
        bool auth = false;
        for (const auto& [k, v] : headers) auth = auth || (k == "Authorization" && v.find("Token=") != std::string::npos);
        const bool stems = url.find("/jellywave/voice/karaoke/file/") != std::string::npos;
        if ((url.find("/Audio/song-") == std::string::npos && !stems) || !auth) {
            o.status = 404;
            return o;
        }
        if (stems) ++stemOpens;
        const std::string& data = stems ? wav4 : wav;
        const long long size = static_cast<long long>(data.size());
        o.status = offset > 0 ? 206 : 200;
        if (offset > 0)
            o.headers = {{"Content-Range", "bytes " + std::to_string(offset) + "-" + std::to_string(size - 1) + "/" +
                                               std::to_string(size)}};
        else
            o.headers = {{"Content-Length", std::to_string(size)}};
        o.source = std::make_unique<Source>(data, static_cast<size_t>(offset));
        return o;
    }
};

template <class Fn>
bool waitFor(Fn&& fn, int ms) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        if (fn()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return fn();
}

int countPath(fftest::FakeJellyfin& s, const std::string& path, const std::string& bodyPart = "") {
    std::lock_guard<std::mutex> lock(s.mutex);
    int n = 0;
    for (const auto& r : s.seen) {
        const std::string p = r.url.substr(s.base.size());
        if (p == path && (bodyPart.empty() || r.body.find(bodyPart) != std::string::npos)) n++;
    }
    return n;
}

} // namespace

TEST_CASE("an album plays through the queue, and the server hears about it") {
    MusicFixture f;
    f.core->setStreams(std::make_unique<WavStreams>(0.8));
    f.ok("music.sync", f.with({}));

    Json state = f.ok("music.play", f.with({{"ids", {"song-0101", "song-0102", "song-0103"}}}));
    CHECK(state["entryId"].get<std::string>().size() > 0);
    CHECK(state["song"]["id"] == "song-0101");
    CHECK(state["count"] == 3);
    CHECK(state["index"] == 0);
    CHECK(state["hasNext"] == true);

    // Moving on by itself: the second song becomes current.
    REQUIRE(waitFor([&] { return f.ok("music.state")["song"]["id"] == "song-0102"; }, 4000));
    CHECK(f.ok("music.state")["index"] == 1);
    // To the end of the third.
    REQUIRE(waitFor([&] { Json s = f.ok("music.state"); return s["song"]["id"] == "song-0103" && s["playing"] == false; }, 6000));
    CHECK(f.eventCount("music.state") >= 3);

    // Every song was started and stopped on the server; the ones that played out with their whole length.
    REQUIRE(waitFor([&] { return countPath(f.server, "/Sessions/Playing/Stopped") == 3; }, 3000));
    CHECK(countPath(f.server, "/Sessions/Playing") == 3);
    CHECK(countPath(f.server, "/Sessions/Playing/Stopped", "\"PositionTicks\":8000000") == 3);
    // Songs start straight from the file (no PlaybackInfo first), with a play session of the phone's own.
    CHECK(countPath(f.server, "/Sessions/Playing", "\"ItemId\":\"song-0102\"") == 1);
    CHECK(countPath(f.server, "/Sessions/Playing", "\"PlaySessionId\":\"\"") == 0);
}

TEST_CASE("the DJ: Switch it up plays a different kind of set right away, and the DJ says so") {
    MusicFixture f;
    f.server.songTicks = 2400000000;  // four minutes: the DJ leaves out songs under 1:40
    f.core->setStreams(std::make_unique<WavStreams>(30.0));
    f.ok("music.sync", f.with({}));
    CHECK(f.fail("music.dj.switch")["code"] == "invalid_argument");  // the DJ isn't on

    Json on = f.ok("music.dj", f.with({{"on", true}}));
    CHECK(on["dj"] == true);
    REQUIRE(on["djSet"].is_string());
    CHECK(on["djSet"].get<std::string>().rfind("daylist", 0) == 0);
    std::vector<std::string> sets{on["djSet"]};
    std::set<std::string> heard{on["song"]["id"]};
    const int said = f.eventCount("music.dj.say");
    for (int i = 0; i < 3; i++) {
        // Time for the next switch to be got ready in the background (the first one goes before it is).
        if (i > 0) std::this_thread::sleep_for(std::chrono::milliseconds(500));
        Json s = f.ok("music.dj.switch");
        CHECK(s["dj"] == true);
        CHECK(s["playing"] == true);
        sets.push_back(s["djSet"]);
        CHECK(sets.back() != sets[sets.size() - 2]);
        // A song not played yet this session, the rest of the old set gone from the queue.
        CHECK(heard.insert(s["song"]["id"]).second);
        Json q = f.ok("music.queue");
        CHECK(q["entries"].size() >= static_cast<size_t>(q["index"].get<int>() + 4));
    }
    // Never back to the last two kinds it switched to.
    CHECK(sets[1] != sets[3]);
    CHECK(f.eventCount("music.dj.say") == said + 3);
    {
        std::lock_guard<std::mutex> g(f.eventsMutex);
        for (const auto& e : f.events)
            if (e.first == "music.dj.say") CHECK_FALSE(e.second["text"].get<std::string>().empty());
    }
    f.ok("music.dj", f.with({{"on", false}}));
    CHECK_FALSE(f.ok("music.state").contains("djSet"));
    CHECK(f.fail("music.dj.switch")["code"] == "invalid_argument");
    f.ok("music.stop");
}

TEST_CASE("the DJ talks in the PC voice chosen: every line asked for in it, said with its sound, never the phone's voice") {
    const std::string dir = (std::filesystem::temp_directory_path() / "firefin-djvoice-chosen").string();
    std::filesystem::remove_all(dir);
    {
        MusicFixture f(dir);
        f.server.songTicks = 2400000000;  // four minutes: the DJ leaves out songs under 1:40
        f.server.analyzer = true;
        f.core->setStreams(std::make_unique<WavStreams>(30.0));
        f.ok("music.sync", f.with({}));
        const auto asked = [&] {
            std::lock_guard<std::mutex> g(f.server.mutex);
            return std::make_pair(f.server.lastVoice, f.server.lastMood);
        };
        // What the DJ said, from the n-th music.dj.say on.
        const auto said = [&](size_t from) {
            std::vector<Json> out;
            std::lock_guard<std::mutex> g(f.eventsMutex);
            size_t n = 0;
            for (const auto& e : f.events)
                if (e.first == "music.dj.say" && n++ >= from) out.push_back(e.second);
            return out;
        };
        // The voice picked in the picker (and its mood) is the one every line is asked for.
        f.ok("music.settings.set", {{"djVoice", "ava"}, {"djMood", "sassy"}});
        f.ok("music.dj", f.with({{"on", true}}));
        // The hello as the first song starts: in the PC voice, with its sound, not as words for the phone's voice.
        REQUIRE(waitFor([&] { return f.eventCount("music.dj.say") >= 1; }, 8000));
        std::vector<Json> lines = said(0);
        REQUIRE(lines.size() == 1);
        CHECK(lines[0]["text"].get<std::string>().find("Here's a set for your") != std::string::npos);
        REQUIRE(lines[0].contains("wav"));
        CHECK(std::filesystem::exists(lines[0]["wav"].get<std::string>()));
        CHECK(lines[0]["mood"] == "sassy");
        CHECK(asked() == std::make_pair(std::string("ava"), std::string("sassy")));

        // Another voice picked mid-session: the next line is in it (the switch made ahead in the old one is made again).
        std::this_thread::sleep_for(std::chrono::milliseconds(300));  // the spare switch made ahead in "ava"
        f.ok("music.settings.set", {{"djVoice", "bea"}});
        f.ok("music.dj.switch");
        REQUIRE(waitFor([&] { return f.eventCount("music.dj.say") >= 2; }, 8000));
        lines = said(1);
        REQUIRE(lines.size() == 1);
        REQUIRE(lines[0].contains("wav"));
        CHECK(std::filesystem::exists(lines[0]["wav"].get<std::string>()));
        CHECK(asked().first == "bea");

        // The PC voice failing (and the voice changed, so nothing made ahead fits): the line is left out, not said
        // in the phone's voice.
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        {
            std::lock_guard<std::mutex> g(f.server.mutex);
            f.server.voiceDown = true;
        }
        f.ok("music.settings.set", {{"djVoice", "cat"}});
        f.ok("music.dj.switch");
        std::this_thread::sleep_for(std::chrono::milliseconds(2000));
        CHECK(f.eventCount("music.dj.say") == 2);

        // With djFallback on, the phone says such a line at once instead.
        f.ok("music.settings.set", {{"djFallback", true}});
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        f.ok("music.dj.switch");
        REQUIRE(waitFor([&] { return f.eventCount("music.dj.say") >= 3; }, 4000));
        lines = said(2);
        REQUIRE(lines.size() == 1);
        CHECK_FALSE(lines[0].contains("wav"));
        CHECK_FALSE(lines[0]["text"].get<std::string>().empty());
        f.ok("music.dj", f.with({{"on", false}}));
        f.ok("music.stop");
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("now playing's visualizer: the music as Sonicwave reads it, and the song's colours") {
    MusicFixture f;
    f.core->setStreams(std::make_unique<WavStreams>(20.0));
    f.ok("music.sync", f.with({}));
    Json still = f.ok("music.viz");
    REQUIRE(still["levels"].size() == 24);
    CHECK(still["playing"] == false);
    CHECK(still["still"] == true);
    f.ok("music.play", f.with({{"ids", {"song-0101"}}}));
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 5000));
    Json moving = f.ok("music.viz");
    CHECK(moving["playing"] == true);
    CHECK(moving["bass"].get<double>() >= 0);
    f.ok("music.stop");

    Json colors = f.ok("music.palette", {{"pixels", Json::array({0xffe02020u, 0xffe02020u, 0xff2040e0u})}});
    CHECK(colors["colors"].size() >= 2);
    CHECK(colors["song"].size() == 3);
    // Now playing's settings: on by default, kept.
    Json s = f.ok("music.settings.get");
    CHECK(s["keepScreenOn"] == true);
    CHECK(s["discArt"] == true);
    CHECK(s["vizPulse"] == true);
    f.ok("music.settings.set", {{"keepScreenOn", false}, {"discArt", false}});
    s = f.ok("music.settings.get");
    CHECK(s["keepScreenOn"] == false);
    CHECK(s["discArt"] == false);
    CHECK(s["vizPulse"] == true);
}

TEST_CASE("Sing mode: the PC's vocals swap in when ready, the on-phone filter until then") {
    MusicFixture f;
    auto* streams = new WavStreams(20.0);
    f.core->setStreams(std::unique_ptr<StreamTransport>(streams));
    f.ok("music.sync", f.with({}));
    f.server.analyzer = true;
    f.ok("music.play", f.with({{"ids", {"song-0101", "song-0102"}}}));
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 5000));
    Json sung = f.ok("music.sing", {{"on", true}, {"vocals", 0.2}});
    CHECK(sung["vocals"].get<double>() == doctest::Approx(0.2));
    // The PC works on it (the first answer), then it's ready and plays from the same spot.
    REQUIRE(waitFor([&] { return streams->stemOpens.load() >= 1; }, 15000));
    REQUIRE(waitFor([&] { return f.ok("music.state").value("singStatus", "") == "PC vocals ✓"; }, 5000));
    CHECK(f.ok("music.state")["song"]["id"] == "song-0101");
    CHECK(f.ok("music.state")["playing"] == true);
    CHECK(countPath(f.server, "/jellywave/voice/karaoke/stems", "song-0101") >= 2);
    // And the next song is asked for ahead of time.
    REQUIRE(waitFor([&] { return countPath(f.server, "/jellywave/voice/karaoke/stems", "song-0102") >= 1; }, 8000));
    // Sing mode off: the song itself again.
    const int before = streams->opens.load();
    f.ok("music.sing", {{"on", false}});
    REQUIRE(waitFor([&] { return streams->opens.load() > before; }, 5000));
    CHECK_FALSE(f.ok("music.state").contains("singStatus"));
    f.ok("music.stop");
}

TEST_CASE("the queue is changed through the command bus while playing") {
    MusicFixture f;
    f.core->setStreams(std::make_unique<WavStreams>(5.0));
    f.ok("music.sync", f.with({}));
    f.ok("music.play", f.with({{"albumId", "album-02"}, {"startId", "song-0203"}}));
    Json q = f.ok("music.queue");
    REQUIRE(q["entries"].size() == 21);
    CHECK(q["index"] == 2);
    CHECK(q["entries"][2]["song"]["id"] == "song-0203");

    // Play next, move, remove.
    q = f.ok("music.queue.add", f.with({{"ids", {"song-3001"}}, {"next", true}}));
    CHECK(q["entries"][3]["song"]["id"] == "song-3001");
    q = f.ok("music.queue.move", {{"from", 20}, {"to", 4}});
    CHECK(q["entries"][4]["song"]["id"] == "song-0220");
    q = f.ok("music.queue.remove", {{"entryId", q["entries"][0]["entryId"]}});
    CHECK(q["entries"].size() == 21);
    CHECK(f.fail("music.queue.move", {{"from", 0}, {"to", 99}})["code"] == "invalid_argument");

    // Shuffle keeps the song playing; repeat; next and previous.
    Json s = f.ok("music.setShuffle", {{"on", true}});
    CHECK(s["shuffle"] == true);
    CHECK(s["song"]["id"] == "song-0203");
    CHECK(s["index"] == 0);
    CHECK(f.ok("music.setRepeat", {{"mode", "all"}})["repeat"] == "all");
    CHECK(f.fail("music.setRepeat", {{"mode", "twice"}})["code"] == "invalid_argument");
    s = f.ok("music.next");
    CHECK(s["index"] == 1);
    s = f.ok("music.previous");
    CHECK(s["index"] == 0);
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 3000));
    s = f.ok("music.pause");
    CHECK(s["playing"] == false);
    s = f.ok("music.seek", {{"positionMs", 2000}});
    CHECK(s["positionMs"].get<int64_t>() >= 2000);
    f.ok("music.resume");
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 3000));
    f.ok("music.queue.clear");
    CHECK(f.ok("music.queue")["entries"].size() == 1);
    f.ok("music.stop");
    CHECK(f.ok("music.state")["playing"] == false);
}

TEST_CASE("the queue and the audio settings come back after a restart") {
    const std::string dir = (std::filesystem::temp_directory_path() / "firefin-music-restart").string();
    std::filesystem::remove_all(dir);
    std::string accountId;
    {
        fftest::FakeJellyfin server;
        CoreConfig c;
        c.dataDir = dir;
        c.audioOutput = "null";
        Core core(c);
        core.setHttp(std::make_unique<fftest::Forward>(server));
        core.setStreams(std::make_unique<WavStreams>(5.0));
        Json found = core.call("server.discover", {{"address", "192.168.1.20"}})["result"];
        accountId = core.call("auth.signIn", {{"server", found}, {"username", "andy"}, {"password", "hunter2"}})["result"]["id"];
        REQUIRE(core.call("music.sync", {{"accountId", accountId}})["ok"] == true);
        REQUIRE(core.call("music.settings.set", {{"crossfadeSec", 4}, {"volume", 0.5}})["ok"] == true);
        REQUIRE(core.call("music.play", {{"accountId", accountId}, {"albumId", "album-05"}, {"start", 4}})["ok"] == true);
        REQUIRE(core.call("music.seek", {{"positionMs", 1500}})["ok"] == true);
        REQUIRE(core.call("music.pause", Json::object())["ok"] == true);
    }
    {
        fftest::FakeJellyfin server;
        CoreConfig c;
        c.dataDir = dir;
        c.audioOutput = "null";
        Core core(c);
        core.setHttp(std::make_unique<fftest::Forward>(server));
        Json settings = core.call("music.settings.get", Json::object())["result"];
        CHECK(settings["crossfadeSec"] == 4);
        CHECK(settings["volume"] == 0.5);
        CHECK(settings["leveling"] == "track");
        Json s = core.call("music.state", Json::object())["result"];
        CHECK(s["song"]["id"] == "song-0505");
        CHECK(s["playing"] == false);
        CHECK(s["positionMs"].get<int64_t>() >= 1400);
        CHECK(s["count"] == 21);
    }
    std::filesystem::remove_all(dir);
}

TEST_CASE("songs saved on the phone play from their files") {
    MusicFixture f;
    f.fail("music.local.play", Json{{"songs", Json::array()}});
    f.fail("music.local.play", Json{{"songs", Json::array({Json{{"id", "1"}, {"title", "No file"}}})}});
    const Json state = f.ok("music.local.play", Json{{"songs", Json::array({
        Json{{"id", "7"}, {"title", "Song A"}, {"artist", "Band"}, {"album", "LP"}, {"durationMs", 1000}, {"path", "/sdcard/Music/a b#1.mp3"}},
        Json{{"id", "8"}, {"title", "Song B"}, {"artist", ""}, {"durationMs", 2000}, {"path", "/sdcard/Music/b.flac"}}})}});
    const Json queue = f.ok("music.queue", Json::object());
    INFO(queue.dump());
    REQUIRE(queue["entries"].size() == 2);
    CHECK(queue["entries"][0]["song"]["id"] == "local:7");
    CHECK(queue["entries"][0]["song"]["streamUrl"] == "file:///sdcard/Music/a%20b%231.mp3");
    CHECK(queue["entries"][0]["song"]["albumArtist"] == "Band");
}

TEST_CASE("Automix in a playlist: a song coming up soon that blends moves up to play next") {
    MusicFixture f;
    f.core->setStreams(std::make_unique<WavStreams>(5.0));
    f.server.songTicks = 1200000000;  // two-minute songs
    f.server.analyzer = true;
    // 120 BPM now; next 90 (too far to blend), then 150, then 123 (blends).
    f.server.analysisSongs = Json{{"song-0101", {120, 0.6, 500, 10, 0}}, {"song-0201", {90, 0.6, 666.7, 0, 1}},
                                  {"song-0301", {150, 0.6, 400, 0, 2}}, {"song-0401", {123, 0.6, 487.8, 0, 3}}};
    f.ok("music.sync", f.with({}));
    f.ok("music.play", f.with({{"ids", {"song-0101", "song-0201", "song-0301", "song-0401"}}}));
    const auto order = [&] {
        std::vector<std::string> out;
        const Json q = f.ok("music.queue");
        for (const auto& e : q["entries"]) out.push_back(e["song"]["id"]);
        return out;
    };
    REQUIRE(order().size() == 4);
    REQUIRE(waitFor([&] { return order()[1] == "song-0401"; }, 4000));
    CHECK(order() == std::vector<std::string>{"song-0101", "song-0401", "song-0201", "song-0301"});
    f.ok("music.stop");

    // Off: the playlist stays as it is.
    f.ok("music.settings.set", Json{{"automixOrder", false}});
    f.ok("music.play", f.with({{"ids", {"song-0101", "song-0201", "song-0301", "song-0401"}}}));
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 4000));
    std::this_thread::sleep_for(std::chrono::milliseconds(1200));
    CHECK(order() == std::vector<std::string>{"song-0101", "song-0201", "song-0301", "song-0401"});
    f.ok("music.stop");
}

TEST_CASE("an Automix blend shows in the state: the two songs, the style and what the player says") {
    MusicFixture f;
    // Two 6-second songs on the phone: Automix fits a 2-second blend from 4 s (no beats measured: not beat-matched).
    const auto dir = std::filesystem::temp_directory_path();
    std::vector<std::string> paths;
    for (const char* name : {"firefin_automix_a.wav", "firefin_automix_b.wav"}) {
        const std::string path = (dir / name).string();
        std::ofstream(path, std::ios::binary) << WavStreams::make(6.0, 2);
        paths.push_back(path);
    }
    f.ok("music.local.play", Json{{"songs", Json::array({Json{{"id", "a"}, {"title", "A"}, {"durationMs", 6000}, {"path", paths[0]}},
                                                         Json{{"id", "b"}, {"title", "B"}, {"durationMs", 6000}, {"path", paths[1]}}})}});
    Json blend;
    REQUIRE(waitFor([&] {
        blend = f.ok("music.state")["blend"];
        return blend.is_object();
    }, 8000));
    CHECK(blend["fromSongId"] == "local:a");
    CHECK(blend["toSongId"] == "local:b");
    CHECK(blend["automix"] == true);
    CHECK(blend["beatMatched"] == false);
    CHECK(blend["fadeMs"] == 2000);
    CHECK(blend["style"] == "echo");  // "mix", no energies known, beats not lined up: an echo out
    CHECK(blend["styleName"] == "Echo out");
    CHECK(blend["label"] == "Automix • Echo out");
    CHECK_FALSE(blend.contains("bpm"));
    // The player screen heard about it as it started.
    REQUIRE(waitFor([&] {
        std::lock_guard<std::mutex> g(f.eventsMutex);
        for (const auto& [type, data] : f.events)
            if (type == "music.state" && data["blend"].is_object()) return true;
        return false;
    }, 2000));
    REQUIRE(waitFor([&] { return f.ok("music.state")["blend"].is_null(); }, 4000));
    CHECK(f.ok("music.state")["song"]["id"] == "local:b");
    f.ok("music.stop");
    for (const auto& p : paths) std::filesystem::remove(p);
}

TEST_CASE("the DJ Deck: songs sent from their menu load onto the decks, a deck playing takes the music's output") {
    MusicFixture f;
    f.core->setStreams(std::make_unique<WavStreams>(25.0));
    f.ok("music.sync", f.with({}));
    // Music playing first: a deck starting pauses it and plays through the same output.
    f.ok("music.play", f.with({{"ids", {"song-0103"}}}));
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 5000));

    Json st = f.ok("dj.deck.open", f.with({}));
    CHECK(st["open"] == true);
    CHECK(st["playingHere"] == false);
    CHECK(st["decks"][0]["title"] == "Load a song");
    Json sent = f.ok("dj.deck.send", f.with({{"ids", {"song-0101", "song-0102"}}}));
    CHECK(sent["message"] == "2 songs on the DJ Deck's list");
    REQUIRE(waitFor([&] {
        Json s = f.ok("dj.deck.state");
        return s["decks"][0]["loading"] == false && s["decks"][1]["loading"] == false && s["decks"][1]["duration"].get<double>() > 24;
    }, 8000));
    st = f.ok("dj.deck.state");
    CHECK(st["decks"][0]["song"]["id"] == "song-0101");
    CHECK(st["decks"][1]["song"]["id"] == "song-0102");
    CHECK(st["decks"][0]["error"] == "");
    CHECK(st["browse"]["listCount"] == 2);
    CHECK(f.ok("music.state")["playing"] == true);  // loading alone doesn't stop the music

    // Its waveform, for the screens.
    Json w = f.ok("dj.deck.wave", {{"deck", "A"}});
    CHECK(w["steps"].get<int>() > 3000);
    CHECK(w["data"].get<std::string>().size() > 4000);
    Json more = f.ok("dj.deck.wave", {{"deck", "A"}, {"from", w["steps"].get<int>() - 10}});
    CHECK(more["from"] == w["steps"].get<int>() - 10);

    // Play: the music pauses and the deck plays through its output.
    f.ok("dj.deck.press", {{"control", "A.play"}, {"down", true}});
    f.ok("dj.deck.press", {{"control", "A.play"}, {"down", false}});
    st = f.ok("dj.deck.state");
    CHECK(st["playingHere"] == true);
    CHECK(st["decks"][0]["playing"] == true);
    CHECK(f.ok("music.state")["playing"] == false);
    REQUIRE(waitFor([&] { return f.ok("dj.deck.state")["decks"][0]["pos"].get<double>() > 0.3; }, 4000));

    // The keyboard: D is deck A's play.
    CHECK(f.ok("dj.deck.key", {{"key", "d"}, {"down", true}})["handled"] == true);
    f.ok("dj.deck.key", {{"key", "d"}, {"down", false}});
    CHECK(f.ok("dj.deck.state")["decks"][0]["playing"] == false);
    CHECK(f.ok("dj.deck.key", {{"key", "/"}, {"shift", true}})["help"] == true);
    CHECK(f.ok("dj.deck.key", {{"key", "b"}})["handled"] == false);

    // A hot cue is set where the deck is, and kept with the song.
    f.ok("dj.deck.press", {{"control", "A.hot1"}, {"down", true}});
    f.ok("dj.deck.press", {{"control", "A.hot1"}, {"down", false}});
    const double hot = f.ok("dj.deck.state")["decks"][0]["hot"][0].get<double>();
    CHECK(hot > 0.3);
    CHECK(f.ok("settings.get", {{"key", "dj.deck.cues." + f.accountId + ":song-0101"}})["hot"][0].get<double>() > 0);

    // Faders and knobs in their own units.
    f.ok("dj.deck.set", {{"control", "B.eqLo"}, {"value", -1}});
    f.ok("dj.deck.set", {{"control", "mix.xfader"}, {"value", 0.5}});
    f.ok("dj.deck.set", {{"control", "A.trim"}, {"value", 30}});
    st = f.ok("dj.deck.state");
    CHECK(st["decks"][1]["eqLo"] == -1.0);
    CHECK(st["crossfader"] == 0.5);
    CHECK(st["decks"][0]["trim"] == 12.0);
    // Sync without beats measured says why.
    f.ok("dj.deck.press", {{"control", "B.sync"}});
    st = f.ok("dj.deck.state");
    if (st["decks"][1]["sync"] == false) CHECK(st["message"].get<std::string>().find("Sync needs") == 0);

    // A Pioneer controller: its own mapping, its play button, and its lights.
    Json midi = f.ok("dj.deck.midi.devices", {{"names", {"DDJ-FLX4 MIDI 1"}}});
    CHECK(midi["mapping"] == "Pioneer DDJ-400 / DDJ-FLX4");
    REQUIRE(waitFor([&] { return f.eventCount("dj.deck.lights") > 0; }, 1000));
    f.ok("dj.deck.midi", {{"messages", {{0x90, 0x0B, 0x7F}, {0x80, 0x0B, 0x00}}}});
    CHECK(f.ok("dj.deck.state")["decks"][0]["playing"] == true);
    {
        // The play button lit.
        std::lock_guard<std::mutex> g(f.eventsMutex);
        bool lit = false;
        for (const auto& [type, data] : f.events)
            if (type == "dj.deck.lights")
                for (const auto& m : data["messages"]) lit = lit || (m[0] == 0x90 && m[1] == 0x0B && m[2] == 0x7F);
        CHECK(lit);
    }
    // The crossfader as 14 bits (coarse, then fine).
    f.ok("dj.deck.midi", {{"messages", {{0xB6, 0x1F, 0x7F}, {0xB6, 0x3F, 0x7F}}}});
    CHECK(f.ok("dj.deck.state")["crossfader"].get<double>() > 0.99);
    // Learn: pick a control on screen, then move one on the controller.
    f.ok("dj.deck.midi.learn", {{"target", "B.play"}});
    st = f.ok("dj.deck.state");
    CHECK(st["midi"]["learning"] == true);
    CHECK(st["midi"]["learnText"] == "Now move the control on your controller for: Deck B: Play / pause");
    f.ok("dj.deck.midi", {{"messages", {{0x92, 0x30, 0x7F}}}});
    st = f.ok("dj.deck.state");
    CHECK(st["midi"]["mapping"] == "Pioneer DDJ-400 / DDJ-FLX4 (edited)");
    CHECK(st["midi"]["monitor"].back() == "Note 30 ch 3 → Deck B: Play / pause (learned)");
    f.ok("dj.deck.midi.learn", {{"on", false}});
    f.ok("dj.deck.midi", {{"messages", {{0x92, 0x30, 0x7F}}}});
    CHECK(f.ok("dj.deck.state")["decks"][1]["playing"] == true);
    CHECK(f.ok("settings.get", {{"key", "dj.deck.midi"}})["name"] == "Pioneer DDJ-400 / DDJ-FLX4 (edited)");
    f.ok("dj.deck.midi.preset", {{"name", "clear"}});
    CHECK(f.ok("dj.deck.state")["midi"]["mapping"] == "Pioneer DDJ-400 / DDJ-FLX4");

    // The song list: the DJ list, all songs, and loading the chosen one with the keyboard.
    Json list = f.ok("dj.deck.browse", f.with({{"tab", "list"}}));
    CHECK(list["items"].size() == 2);
    CHECK(list["items"][0]["onDeck"] == 0);
    CHECK(list["tabs"][1]["title"] == "DJ list (2)");
    Json all = f.ok("dj.deck.browse", {{"tab", "all"}});
    CHECK(all["items"].size() > 2);
    Json sets = f.ok("dj.deck.browse", {{"tab", "sets"}});
    CHECK(sets["items"].empty());
    CHECK(sets["empty"].get<std::string>().find("No sets yet") == 0);
    f.ok("dj.deck.browse", {{"tab", "list"}, {"select", 1}});
    f.ok("dj.deck.press", {{"control", "A.play"}});  // stop A, so it can be loaded
    f.ok("dj.deck.key", {{"key", "left"}, {"shift", true}});
    f.ok("dj.deck.key", {{"key", "left"}, {"down", false}, {"shift", true}});
    CHECK(f.ok("dj.deck.state")["decks"][0]["song"]["id"] == "song-0102");
    // Back on deck A, the first song comes with its hot cue.
    f.ok("dj.deck.load", f.with({{"deck", "A"}, {"id", "song-0101"}}));
    REQUIRE(waitFor([&] { return f.ok("dj.deck.state")["decks"][0]["hot"][0].is_number(); }, 5000));
    CHECK(std::fabs(f.ok("dj.deck.state")["decks"][0]["hot"][0].get<double>() - hot) < 0.01);

    // Music started again takes its output back: the decks stop.
    f.ok("music.resume");
    st = f.ok("dj.deck.state");
    CHECK(st["playingHere"] == false);
    CHECK(st["decks"][1]["playing"] == false);
    REQUIRE(waitFor([&] { return f.ok("music.state")["playing"] == true; }, 4000));
    f.ok("dj.deck.close");
    CHECK(f.ok("dj.deck.state")["open"] == false);
    f.ok("music.stop");
}

#else

TEST_CASE("builds without the players say so") {
    MusicFixture f;
    CHECK(f.fail("music.state")["code"] == "unsupported");
}

#endif

TEST_CASE("Automix's settings: the tempo-matching limit, and the rows every app shows") {
    MusicFixture f;
    Json s = f.ok("music.settings.get", Json::object());
    CHECK(s["automixStretch"] == 8);
    CHECK(f.ok("music.settings.set", Json{{"automixStretch", 12}})["automixStretch"] == 12);
    CHECK(f.ok("music.settings.set", Json{{"automixStretch", 99}})["automixStretch"] == 16);
    f.ok("music.settings.set", Json{{"automixStretch", 4}, {"automixStyle", "bassswap"}});

    Json rows = f.ok("music.automix", Json::object())["rows"];
    std::vector<std::string> titles;
    for (const auto& r : rows) titles.push_back(r["title"]);
    CHECK(titles == std::vector<std::string>{"Automix", "Style", "Blend length", "Pick songs that mix", "Tempo matching",
                                             "Blend inside an album"});
    CHECK(rows[0]["setting"] == "automix");
    CHECK(rows[0]["kind"] == "switch");
    CHECK(rows[0]["value"] == true);
    CHECK(rows[1]["value"] == "bassswap");
    CHECK(rows[1]["options"].size() == 5);
    CHECK(rows[1]["options"][4]["title"] == "Mix it up (best for each change)");
    CHECK(rows[1]["note"].get<std::string>().find("basses swap on the beat") != std::string::npos);
    CHECK(rows[2]["options"][1]["title"] == "Medium (16 beats, about 8 seconds)");
    CHECK(rows[4]["setting"] == "automixStretch");
    CHECK(rows[4]["value"] == 4);
    CHECK(rows[4]["options"][0]["value"] == 4);
    CHECK(rows[5]["setting"] == "crossfadeSameAlbum");
    CHECK(rows[5]["value"] == true);  // albums blend unless switched off

    // Automix off: just its switch, and the crossfade's own album switch once there's a crossfade.
    f.ok("music.settings.set", Json{{"automix", false}});
    rows = f.ok("music.automix", Json::object())["rows"];
    REQUIRE(rows.size() == 1);
    CHECK(rows[0]["value"] == false);
    f.ok("music.settings.set", Json{{"crossfadeSec", 4}});
    rows = f.ok("music.automix", Json::object())["rows"];
    REQUIRE(rows.size() == 2);
    CHECK(rows[0]["title"] == "Crossfade inside an album");
    CHECK(rows[1]["setting"] == "automix");
}

TEST_CASE("radio modes, Automix on by default, Sonic radio without a map, and playlists from a sentence") {
    MusicFixture f;
    REQUIRE(f.ok("music.sync", f.with({}))["songs"] == 630);
    Json modes = f.ok("music.radioModes", Json::object());
    CHECK(modes["modes"].size() == 6);
    CHECK(modes["mode"] == "off");
    const Json s = f.ok("music.settings.get", Json::object());
    CHECK(s["automix"] == true);
    CHECK(s["automixOrder"] == true);
    CHECK(s["automixStyle"] == "mix");
    f.ok("music.settings.set", Json{{"radioMode", "similar"}});
    CHECK(f.ok("music.radioModes", Json::object())["mode"] == "similar");
    f.ok("music.settings.set", Json{{"radioMode", "nonsense"}});
    CHECK(f.ok("music.radioModes", Json::object())["mode"] == "off");
    // No sound map from the PC yet: Sonic radio is song radio, and says so.
    const Json radio = f.ok("music.sonicRadio", f.with({{"id", "song-0101"}}));
    CHECK(radio["sonic"] == false);
    CHECK(radio["songs"].size() > 1);
    CHECK(radio["songs"][0]["id"] == "song-0101");
    // A sentence makes a playlist, kept with the others the DJ made.
    const Json made = f.ok("music.prompt", f.with({{"text", "20 songs to dance to"}}));
    CHECK_FALSE(made["title"].get<std::string>().empty());
    CHECK(made["songs"].size() <= 20);
    const Json list = f.ok("music.prompts", f.with({}))["prompts"];
    REQUIRE(list.size() == 1);
    CHECK(list[0]["count"] == made["songs"].size());
    const Json again = f.ok("music.prompt.songs", f.with({{"id", list[0]["id"]}}));
    CHECK(again["songs"].size() == made["songs"].size());
    // They head the Playlists list too, with their covers, and the search finds them.
    Json playlists = f.ok("music.playlists", f.with({}));
    REQUIRE(playlists["dj"].size() == 1);
    CHECK(playlists["djTotal"] == 1);
    CHECK(playlists["total"] == 2);  // the server's own stay as they were
    const Json dj = playlists["dj"][0];
    CHECK(dj["id"] == list[0]["id"]);
    CHECK(dj["kind"] == "dj");
    CHECK(dj["name"] == made["title"]);
    CHECK(dj["childCount"] == made["songs"].size());
    CHECK(dj["runtimeMs"].get<int64_t>() > 0);
    CHECK(dj["covers"].size() >= 1);
    CHECK(dj["covers"].size() <= 4);
    CHECK(f.ok("music.playlists", f.with({{"search", "DANCE"}}))["dj"].size() == 1);
    CHECK(f.ok("music.playlists", f.with({{"search", "road"}}))["dj"].empty());
    CHECK(f.ok("music.playlists", f.with({{"search", "road"}}))["total"] == 1);
    CHECK_FALSE(f.ok("music.playlists", f.with({{"start", 1}})).contains("dj"));
    f.ok("music.prompt.delete", f.with({{"id", list[0]["id"]}}));
    CHECK(f.ok("music.prompts", f.with({}))["prompts"].empty());
    CHECK(f.ok("music.playlists", f.with({}))["dj"].empty());
    // Sonic Adventure needs the map.
    f.fail("music.adventure", f.with({{"from", "song-0101"}, {"to", "song-0102"}}));
}
