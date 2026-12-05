// The sound map (sonic) and playlists from a sentence (prompt_mix), with a small hand-made vectors.bin like the
// PC's and a small library, as the Sonica app's own tests do it.
#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../../core/src/prompt_mix.hpp"
#include "../../core/src/sonic.hpp"

using namespace finstack;
using sonic::SoundMap;

namespace {

using Points = std::vector<std::pair<std::string, std::vector<float>>>;

std::string idOf(int n) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%032x", n);
    return buf;
}

// 0..9 calm, 10..19 middle, 20..29 loud, 30..39 something else entirely.
int groupOf(const std::string& id) { return std::stoi(id.substr(24), nullptr, 16) / 10; }

// A point in 8 dimensions: three groups of songs along an arc (calm, middle, loud), a fourth group pointing somewhere
// else, and a little of each song's own character, so songs in a group are alike but not copies.
std::vector<float> point(double angle, int n, bool other) {
    std::vector<float> v(8, 0.f);
    if (other) {
        v[7] = 1.f;
    } else {
        v[0] = static_cast<float>(std::cos(angle));
        v[1] = static_cast<float>(std::sin(angle));
        v[2] = 0.3f;
    }
    sonic::Random r(static_cast<uint32_t>(n * 101 + 7));
    for (int k = 3; k <= 6; k++) v[static_cast<size_t>(k)] = (r.nextFloat() - 0.5f) * 0.7f;
    return SoundMap::normalize(v);
}

std::vector<float> arc(double angle) {
    return SoundMap::normalize({static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle)), 0.3f, 0, 0, 0, 0, 0});
}

// The bytes of a vectors.bin, as the PC's sound.py writes it.
std::string mapFile(const Points& songs, const Points& tags, int dim = 8) {
    std::string out = "JWS1";
    const auto i32 = [&](uint32_t v) {
        for (int k = 0; k < 4; k++) out += static_cast<char>((v >> (8 * k)) & 255);
    };
    const auto f32 = [&](float f) {
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        i32(bits);
    };
    i32(1);
    i32(static_cast<uint32_t>(songs.size()));
    i32(static_cast<uint32_t>(dim));
    i32(static_cast<uint32_t>(tags.size()));
    for (const auto& [name, v] : tags) {
        out += static_cast<char>(name.size() & 255);
        out += static_cast<char>(name.size() >> 8);
        out += name;
        for (float x : v) f32(x);
    }
    for (const auto& [id, v] : songs) {
        for (size_t k = 0; k < 16; k++) out += static_cast<char>(std::stoi(id.substr(k * 2, 2), nullptr, 16));
        float most = 0;
        for (float x : v) most = std::max(most, std::fabs(x));
        const float scale = most / 127.f;
        f32(scale);
        for (float x : v) out += static_cast<char>(static_cast<int8_t>(std::lround(x / scale)));
    }
    return out;
}

sonic::Song song(std::string id, std::string title, std::string artist) {
    sonic::Song s;
    s.id = std::move(id);
    s.title = std::move(title);
    s.artist = std::move(artist);
    s.album = "Album";
    return s;
}

struct World {
    SoundMap map;
    std::vector<sonic::Song> songs;
};

World makeWorld() {
    Points points;
    for (int n = 0; n < 40; n++) points.emplace_back(idOf(n), point((n / 10) * 0.8, n, n >= 30));
    const Points tags = {{"chill", arc(0)}, {"metal", arc(1.7)}};
    auto parsed = SoundMap::parse(mapFile(points, tags));
    std::vector<sonic::Song> songs;
    for (int n = 0; n < 40; n++) songs.push_back(song(idOf(n), "Song " + std::to_string(n), "Artist " + std::to_string(n % 7)));
    return World{std::move(*parsed), std::move(songs)};
}

const World& world() {
    static const World w = makeWorld();
    return w;
}

std::string artistIn(const std::vector<sonic::Song>& songs, const std::string& id) {
    for (const auto& s : songs)
        if (s.id == id) return s.artist;
    return {};
}

int countGroup(const std::vector<std::string>& ids, int g) {
    return static_cast<int>(std::count_if(ids.begin(), ids.end(), [&](const std::string& id) { return groupOf(id) == g; }));
}

// The Sonica app's test library: 5 artists, 10 songs each, across genres, decades, energies and tempos.
std::vector<sonic::Song> library() {
    std::vector<sonic::Song> lib;
    const auto add = [&](const std::string& artist, const std::string& genre, int year, float energy, int bpm) {
        for (int i = 0; i < 10; i++) {
            sonic::Song s;
            s.id = artist + ":" + std::to_string(i);
            s.title = artist + " song " + std::to_string(i);
            s.artist = artist;
            s.albumArtist = artist;
            s.album = artist + " album";
            s.genres = {genre};
            s.year = year + i % 3;
            s.durationMs = 210000;
            s.addedAt = 1700000000LL + i;
            s.bpm = bpm;
            s.energy = energy;
            lib.push_back(std::move(s));
        }
    };
    add("Nujabes", "Hip-Hop", 1995, 0.3f, 90);
    add("Daft Punk", "House", 2001, 0.7f, 123);
    add("Slayer", "Metal", 1986, 0.95f, 180);
    add("Bon Iver", "Indie Folk", 2008, 0.2f, 80);
    add("Justice", "Electronic", 2007, 0.75f, 120);
    return lib;
}

struct Names {
    std::vector<std::string> genres, artists;
};

Names namesOf(const std::vector<sonic::Song>& lib) {
    Names n;
    for (const auto& s : lib) {
        for (const auto& g : s.genres)
            if (std::find(n.genres.begin(), n.genres.end(), g) == n.genres.end()) n.genres.push_back(g);
        if (std::find(n.artists.begin(), n.artists.end(), s.artist) == n.artists.end()) n.artists.push_back(s.artist);
    }
    return n;
}

prompt_mix::Query parseIn(const std::vector<sonic::Song>& lib, const std::string& text) {
    const Names n = namesOf(lib);
    return prompt_mix::parse(text, n.genres, n.artists);
}

std::string artistOfKey(const std::string& id) { return id.substr(0, id.find(':')); }

std::set<std::string> artistsMade(const std::vector<sonic::Song>& lib, const std::string& text, uint32_t seed = 7) {
    std::set<std::string> out;
    for (const auto& id : prompt_mix::make(parseIn(lib, text), lib, 1800000000LL, seed).ids) out.insert(artistOfKey(id));
    return out;
}

using Strings = std::vector<std::string>;
using prompt_mix::Range;

} // namespace

// ---------------------------------------------------------------- the sound map

TEST_CASE("sonic: reads the PC's vectors.bin") {
    const SoundMap& map = world().map;
    CHECK(map.size() == 40);
    CHECK(map.dim() == 8);
    CHECK(map.tagNames() == Strings{"chill", "metal"});
    CHECK(map.tag("chill") != nullptr);
    CHECK(map.tag("sad") == nullptr);
    const int r3 = map.row(idOf(3));
    CHECK(r3 >= 0);
    CHECK(map.row("jf:" + idOf(3)) == r3);
    CHECK(map.row("00000000-0000-0000-0000-000000000003") == r3);
    CHECK(map.row("0000000000000000000000000000001A") == map.row(idOf(26)));
    CHECK(map.row("local:5") == -1);
    CHECK(map.row(idOf(99)) == -1);
    // Alike but not copies, as on real maps.
    const float same = map.sim(map.row(idOf(0)), map.row(idOf(1)));
    CHECK(same >= 0.75f);
    CHECK(same <= 0.97f);
    // Unit-length points come back close to unit length after the bytes.
    float len = 0;
    for (float x : map.vector(r3)) len += x * x;
    CHECK(len == doctest::Approx(1.0).epsilon(0.02));
}

TEST_CASE("sonic: files that aren't sound maps") {
    const Points one = {{idOf(1), arc(0)}};
    const std::string good = mapFile(one, {{"chill", arc(0)}});
    REQUIRE(SoundMap::parse(good));
    CHECK_FALSE(SoundMap::parse(""));
    CHECK_FALSE(SoundMap::parse("JWS1"));
    std::string bad = good;
    bad[3] = '2';
    CHECK_FALSE(SoundMap::parse(bad));  // magic
    bad = good;
    bad[4] = 2;
    CHECK_FALSE(SoundMap::parse(bad));  // version
    bad = good;
    bad[12] = 0;
    CHECK_FALSE(SoundMap::parse(bad));  // no dimensions
    bad = good;
    bad[12] = 0;
    bad[13] = 0x20;  // 8192 dimensions
    CHECK_FALSE(SoundMap::parse(bad));
    CHECK_FALSE(SoundMap::parse(good.substr(0, good.size() - 1)));  // the last song cut short
    CHECK_FALSE(SoundMap::parse(good.substr(0, 30)));                // a description cut short
    bad = good;
    bad[8] = static_cast<char>(0xFF);
    bad[9] = static_cast<char>(0xFF);
    bad[10] = static_cast<char>(0xFF);
    bad[11] = static_cast<char>(0xFF);
    CHECK_FALSE(SoundMap::parse(bad));  // a negative song count

    // An empty map is a map; an id twice keeps the later row.
    const auto empty = SoundMap::parse(mapFile({}, {}));
    REQUIRE(empty);
    CHECK(empty->size() == 0);
    CHECK(empty->zScores(arc(0)).empty());
    const auto twice = SoundMap::parse(mapFile({{idOf(1), arc(0)}, {idOf(1), arc(1)}}, {}));
    REQUIRE(twice);
    CHECK(twice->row(idOf(1)) == 1);
}

TEST_CASE("sonic: closeness, likeness and z-scores") {
    // Three songs in two dimensions: along x, along y, and halfway.
    std::string file = "JWS1";
    const auto i32 = [&](uint32_t v) {
        for (int k = 0; k < 4; k++) file += static_cast<char>((v >> (8 * k)) & 255);
    };
    const auto f32 = [&](float f) {
        uint32_t bits;
        std::memcpy(&bits, &f, 4);
        i32(bits);
    };
    for (uint32_t v : {1u, 3u, 2u, 0u}) i32(v);  // version, songs, dimensions, descriptions
    const int8_t q[3][2] = {{127, 0}, {0, 127}, {90, 90}};
    for (int r = 0; r < 3; r++) {
        file += std::string(15, '\0') + static_cast<char>('a' + r);
        f32(1.f / 127.f);
        file += static_cast<char>(q[r][0]);
        file += static_cast<char>(q[r][1]);
    }
    const auto map = SoundMap::parse(file);
    REQUIRE(map);
    const std::string a = std::string(30, '0') + "61", b = std::string(30, '0') + "62", c = std::string(30, '0') + "63";
    REQUIRE(map->row(a) == 0);
    CHECK(map->dot(0, {1.f, 0.f}) == doctest::Approx(1.0));
    CHECK(map->dot(1, {1.f, 0.f}) == doctest::Approx(0.0));
    CHECK(map->sim(0, 2) == doctest::Approx(90.0 / 127.0));
    CHECK(sonic::likeness(*map, a, a) == 100);
    CHECK(sonic::likeness(*map, a, b) == 0);
    CHECK(sonic::likeness(*map, a, c) == 71);
    CHECK_FALSE(sonic::likeness(*map, a, "local:1"));

    // Standard deviations from the library's average (population).
    const auto z = map->zScores({1.f, 0.f});
    REQUIRE(z.size() == 3);
    CHECK(z[0] == doctest::Approx(1.02504).epsilon(0.001));
    CHECK(z[1] == doctest::Approx(-1.35630).epsilon(0.001));
    CHECK(z[2] == doctest::Approx(0.33126).epsilon(0.001));
    // Every song as close as the others: no spread, no division by zero.
    const auto flat = map->zScores({0.f, 0.f});
    CHECK(std::all_of(flat.begin(), flat.end(), [](float x) { return x == 0.f; }));

    // Points and their averages.
    const auto n = SoundMap::normalize({3.f, 4.f});
    CHECK(n[0] == doctest::Approx(0.6));
    CHECK(n[1] == doctest::Approx(0.8));
    const auto avg = SoundMap::average({{1.f, 0.f}, {0.f, 1.f}});
    REQUIRE(avg);
    CHECK((*avg)[0] == doctest::Approx(std::sqrt(0.5)));
    const auto weighted = SoundMap::average({{1.f, 0.f}, {0.f, 1.f}}, {1.f, 3.f});
    CHECK((*weighted)[1] == doctest::Approx(3.0 / std::sqrt(10.0)));
    CHECK_FALSE(SoundMap::average({}));
}

TEST_CASE("sonic: description scores are worked out once") {
    const SoundMap& map = world().map;
    const auto* chill = map.tagScores("chill");
    REQUIRE(chill);
    CHECK(map.tagScores("chill") == chill);
    CHECK(map.tagScores("sad") == nullptr);
    CHECK(*chill == map.zScores(*map.tag("chill")));
    // The calm songs fit "chill" best.
    CHECK((*chill)[static_cast<size_t>(map.row(idOf(0)))] > 1.0f);
    CHECK((*chill)[static_cast<size_t>(map.row(idOf(25)))] < 0.f);
}

// ---------------------------------------------------------------- sonic radio, adventure, flow

TEST_CASE("sonic: radio stays close and varies") {
    const World& w = world();
    const auto r = sonic::radio(w.map, w.songs, {idOf(0)}, {}, 6, 1);
    REQUIRE(r.size() == 6);
    CHECK(countGroup(r, 0) == 6);
    CHECK(std::find(r.begin(), r.end(), idOf(0)) == r.end());
    for (size_t i = 1; i < r.size(); i++) CHECK(artistIn(w.songs, r[i]) != artistIn(w.songs, r[i - 1]));
    CHECK(sonic::radio(w.map, w.songs, {idOf(0)}, {}, 6, 1) == r);  // the same seed, the same songs

    // What to avoid, and other copies of the seed.
    auto songs = w.songs;
    songs[5].title = "Song 0 (Live)";
    songs[5].artist = "Artist 0";
    const auto avoided = sonic::radio(w.map, songs, {idOf(0)}, {idOf(1), idOf(2)}, 6, 1);
    for (const auto& id : {idOf(1), idOf(2), idOf(5)}) CHECK(std::find(avoided.begin(), avoided.end(), id) == avoided.end());

    // A long one: every artist at most three times in twenty, never twice in a row.
    const auto longer = sonic::radio(w.map, w.songs, {idOf(0)}, {}, 20, 3);
    REQUIRE(longer.size() == 20);
    std::map<std::string, int> per;
    for (const auto& id : longer) per[artistIn(w.songs, id)]++;
    for (const auto& [artist, count] : per) CHECK(count <= 3);
    for (size_t i = 1; i < longer.size(); i++) CHECK(artistIn(w.songs, longer[i]) != artistIn(w.songs, longer[i - 1]));
    // Talk tracks aren't songs.
    songs = w.songs;
    songs[1].title = "Song 1 (Interview)";
    const auto noTalk = sonic::radio(w.map, songs, {idOf(0)}, {}, 9, 1);
    CHECK(std::find(noTalk.begin(), noTalk.end(), idOf(1)) == noTalk.end());

    CHECK(sonic::radio(w.map, w.songs, {"local:1"}, {}, 6, 1).empty());
    CHECK(sonic::radio(w.map, w.songs, {idOf(0)}, {}, 0, 1).empty());
}

TEST_CASE("sonic: adventure walks from one song to the other") {
    const World& w = world();
    const auto path = sonic::adventure(w.map, w.songs, idOf(0), idOf(25), 6);
    REQUIRE(path.size() == 7);
    CHECK(path.front() == idOf(0));
    CHECK(path.back() == idOf(25));
    for (size_t i = 1; i < path.size(); i++) CHECK(groupOf(path[i]) >= groupOf(path[i - 1]));  // calm to loud, steadily
    CHECK(countGroup(path, 1) > 0);                                                              // through the middle
    CHECK(std::set<std::string>(path.begin(), path.end()).size() == path.size());

    // As many steps as the distance asks for: 6 to 24.
    const auto chosen = sonic::adventure(w.map, w.songs, idOf(0), idOf(25));
    CHECK(chosen.size() >= 7);
    CHECK(chosen.size() <= 25);
    CHECK(chosen.front() == idOf(0));
    CHECK(chosen.back() == idOf(25));

    // Around the songs to avoid; and it stops when it runs out of songs.
    std::set<std::string> middle;
    for (int n = 10; n < 20; n++) middle.insert(idOf(n));
    const auto around = sonic::adventure(w.map, w.songs, idOf(0), idOf(25), 6, middle);
    CHECK(countGroup(around, 1) == 0);
    CHECK(sonic::adventure(w.map, w.songs, idOf(0), idOf(25), 100).size() == 40);

    CHECK(sonic::adventure(w.map, w.songs, "local:1", idOf(25)).empty());
    CHECK(sonic::adventure(w.map, w.songs, idOf(3), idOf(3)).empty());
}

TEST_CASE("sonic: flow keeps alike songs together") {
    const World& w = world();
    std::vector<std::string> keys;
    for (int n : {0, 25, 1, 26, 2, 27}) keys.push_back(idOf(n));
    const auto ordered = sonic::flow(w.map, keys);
    REQUIRE(ordered.size() == 6);
    int changes = 0;
    for (size_t i = 1; i < ordered.size(); i++) changes += groupOf(ordered[i]) != groupOf(ordered[i - 1]);
    CHECK(changes == 1);
    CHECK(ordered.front() == idOf(0));  // starts with the first

    // Off the map: kept, in order, at the end. Fewer than three on it: nothing moves.
    const auto mixed = sonic::flow(w.map, {"x1", idOf(0), idOf(25), "x2", idOf(1), idOf(26)});
    CHECK(Strings(mixed.end() - 2, mixed.end()) == Strings{"x1", "x2"});
    const Strings few = {idOf(25), "x", idOf(0)};
    CHECK(sonic::flow(w.map, few) == few);

    // Starting near the song before (which isn't in the list itself).
    const auto after = sonic::flow(w.map, {idOf(0), idOf(1), idOf(25)}, idOf(26));
    REQUIRE(after.size() == 3);
    CHECK(after.front() == idOf(25));
}

TEST_CASE("sonic: separate keeps an artist from playing twice in a row") {
    const auto artist = [](const std::string& id) { return id.substr(0, 1); };
    CHECK(sonic::separate({"a1", "a2", "b1"}, artist) == Strings{"a1", "b1", "a2"});
    CHECK(sonic::separate({"a1", "a2", "a3"}, artist) == Strings{"a1", "a2", "a3"});
    CHECK(sonic::separate({"a1", "a2", "b1", "a3", "b2"}, artist) == Strings{"a1", "b1", "a2", "b2", "a3"});
    CHECK(sonic::separate({}, artist).empty());
}

TEST_CASE("sonic: song names and copies") {
    CHECK(sonic::norm("Sigur Rós — Post-Rock!") == "sigur rós post rock");
    CHECK(sonic::norm("BEYONCÉ") == "beyoncé");
    CHECK(sonic::norm("Don’t Stop") == "don't stop");
    CHECK(sonic::norm("  AC/DC  ") == "ac dc");
    CHECK(sonic::norm("R&B / Soul") == "r&b soul");
    CHECK(sonic::norm("Fire \U0001F525 Song") == "fire song");
    CHECK(sonic::norm("ΟΔΟΣ ΜΟΥ") == "οδος μου");
    CHECK(sonic::norm("ШАМАН") == "шаман");
    CHECK(sonic::norm("") == "");

    CHECK(sonic::containsWords("lo fi hip hop", "hip hop"));
    CHECK_FALSE(sonic::containsWords("trip hop", "hip hop"));
    CHECK_FALSE(sonic::containsWords("hip hopper", "hip hop"));

    CHECK(sonic::songIdentity("Pink Floyd", "Another Brick in the Wall, Pt. 2") ==
          sonic::songIdentity("Pink Floyd", "Another Brick in the Wall, Part II"));
    CHECK(sonic::songIdentity("Rise Against", "But Tonight We Dance") == sonic::songIdentity("Rise Against", "But Tonight We Dance (live)"));
    CHECK(sonic::songIdentity("Avicii", "Levels") == sonic::songIdentity("Avicii", "Levels - Radio Edit"));
    CHECK(sonic::songIdentity("Avicii, Aloe Blacc", "Wake Me Up (feat. Aloe Blacc)") == sonic::songIdentity("Avicii", "Wake Me Up"));
    CHECK(sonic::songIdentity("Avicii", "Levels") != sonic::songIdentity("Avicii", "Wake Me Up"));
    CHECK(sonic::songIdentity("Queen", "Song (Part 2)") != sonic::songIdentity("Queen", "Song"));

    auto s = song("1", "Intro (Skit)", "X");
    CHECK(sonic::isTalk(s));
    s.title = "Track by Track Commentary";
    CHECK(sonic::isTalk(s));
    s.title = "Sketch";
    CHECK_FALSE(sonic::isTalk(s));
    s.albumArtist = " ";
    CHECK(s.mainArtist() == "X");
    s.albumArtist = "Various";
    CHECK(s.mainArtist() == "Various");

    CHECK(sonic::u16len("abc") == 3);
    CHECK(sonic::u16len("rós") == 3);
    CHECK(sonic::u16len("\U0001F525") == 2);
}

TEST_CASE("sonic: random numbers are the same for the same seed") {
    sonic::Random a(42), b(42);
    for (int i = 0; i < 100; i++) {
        const double x = a.nextDouble();
        CHECK(x == b.nextDouble());
        CHECK(x >= 0.0);
        CHECK(x < 1.0);
        const int n = a.nextInt(7);
        CHECK(n == b.nextInt(7));
        CHECK(n >= 0);
        CHECK(n < 7);
    }
    std::vector<int> v{1, 2, 3, 4, 5, 6, 7, 8}, u = v;
    sonic::Random(5).shuffle(v);
    sonic::Random(5).shuffle(u);
    CHECK(v == u);
    std::sort(u.begin(), u.end());
    CHECK(u == std::vector<int>{1, 2, 3, 4, 5, 6, 7, 8});
}

// ---------------------------------------------------------------- radio modes

TEST_CASE("sonic: radio modes") {
    CHECK(sonic::radioModes().size() == 6);
    CHECK(sonic::radioModeTitle("sonic") == "Sonic");
    CHECK(sonic::radioModeTitle("album") == "Album mix");
    CHECK(sonic::radioModeTitle("") == "Off");

    sonic::RadioInputs in;
    in.original = {"q1", "q2", "q3", "q4", "q5"};
    in.current = "q3";
    in.inQueue = {"q1", "q2", "q3", "q4", "q5"};
    in.avoid = {"bad"};
    in.songRadio = [](const std::string& seed) {
        Strings out{seed, "q1", "bad"};
        for (int i = 1; i <= 25; i++) out.push_back(seed + "-s" + std::to_string(i));
        out.push_back(seed + "-s1");
        return out;
    };

    // Continuous: like the song playing, nothing queued or unwanted, no repeats, twenty.
    const auto cont = sonic::radioMore("continuous", in, 1);
    REQUIRE(cont.size() == 20);
    CHECK(cont.front() == "q3-s1");
    CHECK(cont.back() == "q3-s20");

    // Sonic: the sound map steered by the last three chosen and the one playing; without it, continuous.
    CHECK(sonic::radioMore("sonic", in, 1) == cont);
    Strings seeds;
    std::set<std::string> avoidSeen;
    in.sonicRadio = [&](const Strings& s, const std::set<std::string>& avoid, int size) {
        seeds = s;
        avoidSeen = avoid;
        CHECK(size == 20);
        return Strings{"x1", "bad", "x2"};
    };
    CHECK(sonic::radioMore("sonic", in, 1) == Strings{"x1", "x2"});
    CHECK(seeds == Strings{"q3", "q4", "q5"});
    CHECK(avoidSeen.count("q1"));
    CHECK(avoidSeen.count("bad"));

    // Similar: from four of the songs chosen, eight each, mixed.
    const auto similar = sonic::radioMore("similar", in, 4);
    CHECK(similar.size() == 20);
    CHECK(std::set<std::string>(similar.begin(), similar.end()).size() == similar.size());
    for (const auto& id : similar) {
        CHECK(id.find("-s") != std::string::npos);
        CHECK(std::stoi(id.substr(id.find("-s") + 2)) <= 8);
    }
    CHECK(sonic::radioMore("similar", in, 4) == similar);

    // Album mix: the next two albums like this one that aren't queued, whole.
    in.albumOf = [](const std::string& id) -> std::string {
        if (id.rfind("q", 0) == 0 && id.size() == 2) return "Q";
        const size_t at = id.find("-s");
        if (at == std::string::npos) return {};
        return "A" + std::to_string((std::stoi(id.substr(at + 2)) + 1) / 2);  // two songs an album
    };
    in.albumSongs = [](const std::string& album) { return Strings{album + "/1", album + "/2", "bad"}; };
    CHECK(sonic::radioMore("album", in, 1) == Strings{"A1/1", "A1/2", "A2/1", "A2/2"});
    in.inQueue.insert("q3-s2");  // album A1 is already queued
    CHECK(sonic::radioMore("album", in, 1) == Strings{"A2/1", "A2/2", "A3/1", "A3/2"});

    // Reshuffle: the chosen queue again, never starting with the song that just played.
    for (uint32_t seed = 0; seed < 30; seed++) {
        auto again = sonic::radioMore("reshuffle", in, seed);
        REQUIRE(again.size() == 5);
        CHECK(again.front() != "q3");
        std::sort(again.begin(), again.end());
        CHECK(again == in.original);
    }

    // Random: twenty from the chosen queue, never the same song twice in a row.
    const auto random = sonic::radioMore("random", in, 9);
    REQUIRE(random.size() == 20);
    CHECK(random.front() != "q3");
    for (size_t i = 1; i < random.size(); i++) CHECK(random[i] != random[i - 1]);
    sonic::RadioInputs alone;
    alone.current = "only";
    CHECK(sonic::radioMore("random", alone, 1) == Strings(20, "only"));
    CHECK(sonic::radioMore("reshuffle", alone, 1) == Strings{"only"});

    CHECK(sonic::radioMore("nonsense", in, 1).empty());
    CHECK(sonic::radioMore("continuous", sonic::RadioInputs{}, 1).empty());
}

TEST_CASE("sonic: sonic radio mode from the sound map") {
    const World& w = world();
    sonic::RadioInputs in;
    in.original = {idOf(0), idOf(1)};
    in.current = idOf(2);
    in.inQueue = {idOf(0), idOf(1), idOf(2)};
    in.sonicRadio = [&](const Strings& seeds, const std::set<std::string>& avoid, int size) {
        return sonic::radio(w.map, w.songs, seeds, avoid, size, 11);
    };
    const auto more = sonic::radioMore("sonic", in, 1);
    REQUIRE(more.size() == 20);
    for (const auto& id : more) CHECK(!in.inQueue.count(id));
    // The best fits are the rest of the calm songs.
    CHECK(countGroup(more, 0) == 7);
}

// ---------------------------------------------------------------- reading a sentence

TEST_CASE("prompt_mix: moods, genres, decades and lengths") {
    const auto lib = library();
    auto q = parseIn(lib, "chill 90s hip hop for studying");
    CHECK(std::set<std::string>(q.moods.begin(), q.moods.end()) == std::set<std::string>{"chill", "focus"});
    CHECK(q.genres == Strings{"hip hop"});
    CHECK(q.years == Range{1990, 1999});
    CHECK(q.keywords.empty());
    CHECK(q.text == "chill 90s hip hop for studying");

    q = parseIn(lib, "an hour of upbeat songs, no metal");
    CHECK(q.minutes == 60);
    CHECK(q.exclude == Strings{"metal"});
    CHECK(q.moods == Strings{"feelgood"});
    CHECK(q.genres.empty());

    q = parseIn(lib, "half an hour of jazz");
    CHECK(q.minutes == 30);
    CHECK(q.genres == Strings{"jazz"});
    q = parseIn(lib, "45 minutes of rock");
    CHECK(q.minutes == 45);
    CHECK(q.genres == Strings{"rock"});
    q = parseIn(lib, "two hours of house");
    CHECK(q.minutes == 120);
    CHECK(q.genres == Strings{"house"});
    CHECK(q.keywords.empty());  // "two" isn't a word to look for
    q = parseIn(lib, "20 songs for the gym");
    CHECK(q.songs == 20);
    CHECK(q.moods == Strings{"workout"});
    CHECK(parseIn(lib, "1000 songs").songs == 500);

    CHECK(parseIn(lib, "2000s bangers").years == Range{2000, 2009});
    CHECK(parseIn(lib, "2000s bangers").moods == Strings{"hype"});
    CHECK(parseIn(lib, "songs from 2005 to 2010").years == Range{2005, 2010});
    CHECK(parseIn(lib, "eighties").years == Range{1980, 1989});
    CHECK(parseIn(lib, "70s soul").years == Range{1970, 1979});
    CHECK(parseIn(lib, "00s pop").years == Range{2000, 2009});
    CHECK(parseIn(lib, "90's rock").years == Range{1990, 1999});
    CHECK(parseIn(lib, "best of 1999").years == Range{1999, 1999});
    CHECK(parseIn(lib, "oldies").years == Range{1950, 1989});

    CHECK(parseIn(lib, "workout 140 bpm").bpm == Range{134, 146});
    CHECK(parseIn(lib, "120-130 bpm").bpm == Range{120, 130});
    CHECK(parseIn(lib, "fast songs").bpm == Range{125, 300});
    CHECK(parseIn(lib, "something slow").bpm == Range{0, 95});
}

TEST_CASE("prompt_mix: artists, exclusions, history and keywords") {
    const auto lib = library();
    CHECK(parseIn(lib, "songs like Daft Punk").likeArtists == Strings{"Daft Punk"});
    CHECK(parseIn(lib, "only Slayer").onlyArtists == Strings{"Slayer"});
    CHECK(parseIn(lib, "by slayer").onlyArtists == Strings{"Slayer"});
    CHECK(parseIn(lib, "daft punk and justice").likeArtists == Strings{"Daft Punk", "Justice"});
    // Short names need a cue.
    auto q = prompt_mix::parse("abba songs", {}, {"ABBA"});
    CHECK(q.likeArtists.empty());
    CHECK(q.keywords == Strings{"abba"});
    CHECK(prompt_mix::parse("like abba", {}, {"ABBA"}).likeArtists == Strings{"ABBA"});
    q = prompt_mix::parse("songs like Avicii but heavier", {}, {"Avicii"});
    CHECK(q.likeArtists == Strings{"Avicii"});
    q = prompt_mix::parse("songs by Beyoncé from the 2010s", {"R&B"}, {"Beyoncé", "Sigur Rós"});
    CHECK(q.onlyArtists == Strings{"Beyoncé"});
    CHECK(q.years == Range{2010, 2019});

    q = parseIn(lib, "rock but no ballads and without drake");
    CHECK(q.exclude == Strings{"ballads", "drake"});
    CHECK(q.genres == Strings{"rock"});
    q = parseIn(lib, "chill songs, not too fast");
    CHECK(q.exclude.empty());
    CHECK_FALSE(q.bpm);
    CHECK(parseIn(lib, "no slayer").exclude == Strings{"slayer"});
    CHECK(parseIn(lib, "no slayer").onlyArtists.empty());

    CHECK(parseIn(lib, "my favorites").favorites);
    q = parseIn(lib, "stuff I haven't heard in a while");
    CHECK(q.forgotten);
    CHECK_FALSE(q.unplayed);
    CHECK(parseIn(lib, "songs I've never played").unplayed);
    CHECK(parseIn(lib, "recently added").recentlyAdded);
    CHECK(parseIn(lib, "my most played").mostPlayed);

    CHECK(parseIn(lib, "something to fall asleep to").moods == Strings{"sleep"});
    CHECK(parseIn(lib, "late night drive").moods == Strings{"night"});
    q = parseIn(lib, "album songs");
    CHECK(q.keywords == Strings{"album"});
    q = parseIn(lib, "lo-fi beats");
    CHECK(q.genres == Strings{"lo fi"});
    CHECK(q.keywords == Strings{"beats"});
    q = prompt_mix::parse("sad ballads", {"Ballad"}, {});
    CHECK(q.genres == Strings{"ballad"});
    CHECK(q.moods == Strings{"sad"});
    CHECK(parseIn(lib, "polka").keywords == Strings{"polka"});
    CHECK(parseIn(lib, "christmas music").genres == Strings{"christmas"});
    CHECK(parseIn(lib, "indie folk please").genres == Strings{"indie folk"});
    CHECK(parseIn(lib, "").keywords.empty());
}

TEST_CASE("prompt_mix: describe, captions, title and summary") {
    CHECK(prompt_mix::describe("Make me an hour of chill 90s hip hop for studying, no Drake") == "chill 90s hip hop for studying");
    CHECK(prompt_mix::describe("dark rainy night drive") == "dark rainy night drive");
    CHECK(prompt_mix::describe("sad songs I haven't heard in a while") == "sad");
    CHECK(prompt_mix::describe("my favorites") == "");
    CHECK(prompt_mix::describe("something to fall asleep to") == "fall asleep");
    CHECK(prompt_mix::describe("120 bpm techno") == "techno");

    auto c = prompt_mix::captions("upbeat songs, no metal", prompt_mix::parse("upbeat songs, no metal", {}, {}));
    CHECK(c.main == Strings{"Music that is upbeat.", "A upbeat song."});
    CHECK(c.excludes == Strings{"A metal song."});
    c = prompt_mix::captions("songs for the gym", prompt_mix::parse("songs for the gym", {}, {}));
    CHECK(c.main.size() == 3);
    const auto avicii = prompt_mix::parse("songs like Avicii but heavier", {}, {"Avicii"});
    CHECK(prompt_mix::captions("songs like Avicii but heavier", avicii).main.front() == "Music that is heavier.");
    CHECK(prompt_mix::captions("my favorites", prompt_mix::parse("my favorites", {}, {})).main.empty());

    // The PC's answer: main captions averaged into the sentence, then the "no ..." parts.
    c = prompt_mix::Captions{{"Music that is dark.", "A dark song."}, {"A metal song."}};
    auto h = prompt_mix::heard(c, {{1.f, 0.f}, {0.f, 1.f}, {0.f, -1.f}});
    REQUIRE(h.text);
    CHECK((*h.text)[0] == doctest::Approx(std::sqrt(0.5)));
    CHECK(h.excludes == std::vector<std::vector<float>>{{0.f, -1.f}});
    h = prompt_mix::heard(c, {});
    CHECK_FALSE(h.text);
    CHECK(h.excludes.empty());

    CHECK(prompt_mix::title("chill 90s hip hop for studying.") == "Chill 90s hip hop for studying");
    CHECK(prompt_mix::title("  sad   songs\tplease!? ") == "Sad songs please");
    CHECK(prompt_mix::title("   ") == "My mix");
    CHECK(prompt_mix::title("...") == "My mix");
    CHECK(prompt_mix::title("élan vital") == "Élan vital");
    CHECK(prompt_mix::title("ßeats") == "SSeats");
    const auto longTitle = prompt_mix::title(std::string(40, 'a') + " bbbbbbbbbbbbbbbbbbbb");
    CHECK(longTitle == "A" + std::string(39, 'a') + " bbbbb…");

    const auto lib = library();
    CHECK(parseIn(lib, "chill 90s hip hop").summary().find("1990s") != std::string::npos);
    CHECK(parseIn(lib, "an hour of upbeat songs like Daft Punk, no metal").summary() ==
          "feel-good • like Daft Punk • no metal • about 60 min");
    auto q = parseIn(lib, "20 songs from 2005 to 2010 at 140 bpm about polka");
    CHECK(q.summary() == "2005–2010 • 134–146 bpm • “polka” • 20 songs");
    // Tempo and history words also stay as words to look for, as in the app.
    q = parseIn(lib, "fast stuff by slayer");
    q.closest = true;
    q.heard = true;
    CHECK(q.summary() ==
          "nothing fit exactly, so these are the closest • matched by sound • by Slayer • fast • “"
          "fast”");
    CHECK(parseIn(lib, "slow songs I haven't heard in a while").summary() ==
          "slow • not heard lately • “slow” • “haven't” • “heard”");
    CHECK(parseIn(lib, "late night 1999").summary() == "late-night • 1999");

    CHECK(prompt_mix::familiesOf("edm").size() == 7);
    CHECK(prompt_mix::familiesOf("hiphop") == Strings{"hiphop"});
    CHECK(prompt_mix::familiesOf("polka").empty());
}

// ---------------------------------------------------------------- making the playlist

TEST_CASE("prompt_mix: make picks what was asked for") {
    const auto lib = library();
    CHECK(artistsMade(lib, "chill 90s hip hop for studying") == std::set<std::string>{"Nujabes"});

    const auto hour = prompt_mix::make(parseIn(lib, "an hour of upbeat songs, no metal"), lib, 1800000000LL, 7).ids;
    CHECK(hour.size() >= 15);  // 3.5-minute songs: about an hour
    CHECK(hour.size() <= 20);
    for (const auto& id : hour) CHECK(artistOfKey(id) != "Slayer");

    const auto like = artistsMade(lib, "songs like Daft Punk");
    CHECK(like.count("Daft Punk"));
    CHECK(like.count("Justice"));  // similar energy and tempo
    CHECK_FALSE(like.count("Bon Iver"));
    CHECK(artistsMade(lib, "only Slayer") == std::set<std::string>{"Slayer"});
    CHECK(artistsMade(lib, "fast workout songs 180 bpm") == std::set<std::string>{"Slayer"});
    CHECK_FALSE(artistsMade(lib, "no daft punk").count("Daft Punk"));

    // Years.
    for (const auto& id : prompt_mix::make(parseIn(lib, "songs from 2005 to 2010"), lib, 0, 1).ids) {
        const auto it = std::find_if(lib.begin(), lib.end(), [&](const sonic::Song& s) { return s.id == id; });
        REQUIRE(it != lib.end());
        CHECK(it->year >= 2005);
        CHECK(it->year <= 2010);
    }

    // Nothing fits: the closest instead of nothing.
    const auto polka = prompt_mix::make(parseIn(lib, "polka"), lib, 0, 1);
    CHECK_FALSE(polka.exact);
    CHECK_FALSE(polka.ids.empty());
    CHECK(prompt_mix::make(parseIn(lib, "90s hip hop"), lib, 0, 1).exact);

    // Counts, and the same seed giving the same playlist.
    const auto twenty = prompt_mix::make(parseIn(lib, "20 songs"), lib, 0, 1);
    CHECK(twenty.ids.size() == 20);
    CHECK_FALSE(twenty.heard);
    CHECK(prompt_mix::make(parseIn(lib, "20 songs"), lib, 0, 1).ids == twenty.ids);
    CHECK(prompt_mix::make(parseIn(lib, "20 songs"), lib, 0, 2).ids != twenty.ids);
    CHECK(prompt_mix::make(parseIn(lib, "anything"), lib, 0, 1).ids.size() == 50);
    // Three by each artist first; only then more by the same ones (a small library).
    std::map<std::string, int> per;
    for (size_t i = 0; i < 15; i++) per[artistOfKey(twenty.ids[i])]++;
    CHECK(per.size() == 5);
    for (const auto& [artist, n] : per) CHECK(n == 3);
}

TEST_CASE("prompt_mix: make with history, favourites, taste and talk") {
    auto lib = library();
    const long long now = 1800000000LL;
    lib[0].favorite = lib[11].favorite = lib[22].favorite = true;
    lib[11].plays = 5;
    lib[11].lastPlayedAt = now - 100 * 86400LL;  // a while ago
    lib[22].plays = 2;
    lib[22].lastPlayedAt = now - 86400;          // yesterday
    lib[33].plays = 1;
    lib[33].lastPlayedAt = now - 200 * 86400LL;
    lib[44].taste = -100;                        // "don't play this"
    lib[5].title = "Interview with Nujabes";

    auto ids = prompt_mix::make(parseIn(lib, "my favorites"), lib, now, 1).ids;
    std::sort(ids.begin(), ids.end());
    CHECK(ids == Strings{"Daft Punk:1", "Nujabes:0", "Slayer:2"});

    ids = prompt_mix::make(parseIn(lib, "songs I haven't heard in a while"), lib, now, 1).ids;
    std::sort(ids.begin(), ids.end());
    CHECK(ids == Strings{"Bon Iver:3", "Daft Punk:1", "Nujabes:0"});  // Nujabes:0 is a favourite never played

    ids = prompt_mix::make(parseIn(lib, "songs I've never played"), lib, now, 1).ids;
    for (const auto& id : {"Daft Punk:1", "Slayer:2", "Bon Iver:3"}) CHECK(std::find(ids.begin(), ids.end(), id) == ids.end());

    ids = prompt_mix::make(parseIn(lib, "anything"), lib, now, 1).ids;
    CHECK(std::find(ids.begin(), ids.end(), "Justice:4") == ids.end());
    CHECK(std::find(ids.begin(), ids.end(), "Nujabes:5") == ids.end());
    ids = prompt_mix::make(parseIn(lib, "interview"), lib, now, 1).ids;
    CHECK(std::find(ids.begin(), ids.end(), "Nujabes:5") != ids.end());

    // Most played: in order of plays.
    ids = prompt_mix::make(parseIn(lib, "my most played"), lib, now, 1).ids;
    REQUIRE(ids.size() >= 3);
    CHECK(ids[0] == "Daft Punk:1");
}

TEST_CASE("prompt_mix: make with the sound map") {
    const World& w = world();
    // The PC heard "something heavy and loud" as a point near the loud songs.
    const auto loud = arc(1.6);
    const auto q = prompt_mix::parse("something heavy and loud", {}, {});
    const auto r = prompt_mix::make(q, w.songs, 0, 1, &w.map, &loud);
    CHECK(r.heard);
    REQUIRE_FALSE(r.ids.empty());
    CHECK(countGroup(r.ids, 2) == 10);  // every loud song
    CHECK(countGroup(r.ids, 2) * 10 >= static_cast<int>(r.ids.size()) * 7);
    CHECK(countGroup(r.ids, 0) == 0);
    CHECK(countGroup(r.ids, 3) == 0);
    CHECK(prompt_mix::make(q, w.songs, 0, 1, &w.map, &loud).ids == r.ids);

    // Moods work from the map's own descriptions, without the PC.
    const auto chill = prompt_mix::make(prompt_mix::parse("chill songs", {}, {}), w.songs, 0, 2, &w.map);
    CHECK_FALSE(chill.heard);
    CHECK(countGroup(chill.ids, 0) == 10);
    CHECK(countGroup(chill.ids, 0) * 10 >= static_cast<int>(chill.ids.size()) * 7);
    CHECK(countGroup(chill.ids, 2) + countGroup(chill.ids, 3) == 0);

    // "No metal" leaves out what sounds like metal, by the map's description.
    const auto noMetal = prompt_mix::make(prompt_mix::parse("anything, no metal", {}, {}), w.songs, 0, 3, &w.map);
    CHECK(countGroup(noMetal.ids, 2) == 0);
    CHECK_FALSE(noMetal.ids.empty());

    // A point with the wrong number of dimensions is left out rather than misread.
    const std::vector<float> wrong(5, 0.5f);
    CHECK_FALSE(prompt_mix::make(q, w.songs, 0, 1, &w.map, &wrong).heard);

    // Songs off the map (another server's) still come through, scored by their tags.
    auto songs = w.songs;
    songs.push_back(song("plex:1", "Loud Song", "Elsewhere"));
    songs.back().genres = {"Metal"};
    const auto both = prompt_mix::make(prompt_mix::parse("metal", {"Metal"}, {}), songs, 0, 4, &w.map);
    CHECK(std::find(both.ids.begin(), both.ids.end(), "plex:1") != both.ids.end());
}
