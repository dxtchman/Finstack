// For You, as the Sonica app makes it without the PC: the taste model learned from the listening log, and the
// mixes (daylist, On Repeat, Daily Mixes, Rediscover, Fresh Finds, Liked, moods, decades) and song radio.
// Each mix is shuffled with a seed that changes every four hours, so the page stays the same within that time.
#include "mixes.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <map>
#include <random>
#include <set>
#include <unordered_map>

#include "finstack/error.hpp"
#include "genre_families.hpp"

namespace finstack::mixes {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// The artist name as taste counts it: lowercase letters and digits, "and" for &, no leading "the".
std::string normArtist(const std::string& s) {
    std::string l = lower(s);
    for (size_t at; (at = l.find('&')) != std::string::npos;) l.replace(at, 1, " and ");
    if (l.rfind("the ", 0) == 0) l = l.substr(4);
    std::string out;
    for (unsigned char c : l)
        if (std::isalnum(c) || c >= 0x80) out += static_cast<char>(c);
    return out;
}

double squash(double x) { return x >= 0 ? std::log1p(x) : -std::log1p(-x); }

std::vector<std::string> splitGenres(const std::string& list) {
    std::vector<std::string> out;
    size_t start = 1;
    while (start < list.size()) {
        const size_t end = list.find('|', start);
        if (end == std::string::npos) break;
        if (end > start) out.push_back(lower(list.substr(start, end - start)));
        start = end + 1;
    }
    return out;
}

// The seed for this four-hour slot and this mix's name.
uint32_t seedFor(const Clock& c, const std::string& id) {
    uint32_t h = 2166136261u;
    for (unsigned char ch : id) h = (h ^ ch) * 16777619u;
    const uint32_t slot = static_cast<uint32_t>((c.year * 1000 + c.dayOfYear) * 10 + c.hour / 4);
    return slot * 31u + h;
}

template <class T>
void shuffle(std::vector<T>& v, uint32_t seed) {
    std::mt19937 rng(seed);
    std::shuffle(v.begin(), v.end(), rng);
}

// Keeps a song only while its artist has fewer than perArtist, up to limit.
std::vector<const Song*> spread(const std::vector<const Song*>& list, int perArtist, size_t limit) {
    std::map<std::string, int> per;
    std::vector<const Song*> out;
    for (const Song* s : list) {
        if (out.size() >= limit) break;
        if (per[s->artistKey]++ < perArtist) out.push_back(s);
    }
    return out;
}

// Known songs (played or favourites) first, two to every unknown one.
std::vector<const Song*> knownFirst(std::vector<const Song*> pool, uint32_t seed) {
    std::vector<const Song*> known, unknown;
    for (const Song* s : pool) (s->plays > 0 || s->favorite ? known : unknown).push_back(s);
    shuffle(known, seed);
    shuffle(unknown, seed + 1);
    std::vector<const Song*> out;
    size_t k = 0, u = 0;
    while (k < known.size() || u < unknown.size()) {
        for (int i = 0; i < 2 && k < known.size(); i++) out.push_back(known[k++]);
        if (u < unknown.size()) out.push_back(unknown[u++]);
    }
    return out;
}

struct Mood {
    std::string id, title, subtitle;
    std::vector<std::string> words;  // genre words that match without features
    bool featuresOnly;
    double eMin, eMax;
    int bMin, bMax;
};

const std::vector<Mood>& moods() {
    static const std::vector<Mood> m = {
        {"chill", "Chill", "Easy, laid-back songs", {"chill", "lo-fi", "lofi", "ambient", "downtempo", "acoustic"}, false, -1, 0.36, 0, 999},
        {"hype", "Hype", "Loud and fast", {"metal", "punk", "hardcore", "drum and bass", "dubstep"}, false, 0.74, 2, 0, 999},
        {"party", "Party", "Dance all night", {"dance", "house", "disco", "edm", "party"}, false, 0.56, 2, 114, 136},
        {"focus", "Focus", "Calm songs to concentrate", {"classical", "ambient", "piano", "instrumental", "post-rock"}, false, -1, 0.28, 0, 999},
        {"latenight", "Late Night", "After dark", {"trip hop", "r&b", "soul", "jazz", "synthwave"}, false, 0.30, 0.55, 0, 112},
        {"feelgood", "Feel Good", "Songs that lift you up", {"funk", "soul", "motown", "pop", "reggae"}, false, 0.50, 0.74, 95, 126},
        {"rap", "Rap Caviar", "Hip hop and rap", {"hip hop", "hip-hop", "rap", "trap", "grime"}, false, 2, -1, 0, 0},
        {"rock", "Rock Out", "Guitars up", {"rock", "grunge", "alternative", "hard rock", "garage"}, false, 2, -1, 0, 0},
        {"workout", "Workout", "Fast and strong, for moving", {}, true, 0.66, 2, 120, 180},
        {"winddown", "Wind Down", "Quiet songs for the end of the day", {}, true, -1, 0.24, 0, 999},
    };
    return m;
}

bool matchesMood(const Mood& m, const Song& s) {
    if (!m.featuresOnly && !s.genre.empty()) {
        for (const auto& w : m.words)
            if (s.genre == w || s.genre.find(w) != std::string::npos) return true;
        return false;
    }
    if (s.energy < 0 || m.eMin > 1.5) return false;
    return s.energy > m.eMin && s.energy < m.eMax && s.bpm >= m.bMin && s.bpm <= m.bMax;
}

struct DayPart {
    const char* label;
    int from, to;
    double energy;
    std::vector<std::string> words;
};

const std::vector<DayPart>& dayParts() {
    static const std::vector<DayPart> p = {
        {"late night", 0, 5, 0.30, {"ambient", "lo fi", "lofi", "chill", "jazz", "downtempo", "synthwave"}},
        {"early morning", 5, 8, 0.32, {"acoustic", "folk", "classical", "ambient", "piano", "jazz", "indie folk"}},
        {"morning", 8, 12, 0.50, {"indie", "pop", "soul", "acoustic", "funk", "jazz", "folk"}},
        {"afternoon", 12, 17, 0.62, {"pop", "rock", "indie", "hip hop", "dance", "funk", "alternative"}},
        {"evening", 17, 21, 0.58, {"r&b", "house", "hip hop", "pop", "electronic", "soul", "rock"}},
        {"night", 21, 24, 0.45, {"deep house", "synthwave", "r&b", "lo fi", "electronic", "trip hop", "chill"}},
    };
    return p;
}

const char* kWeekdays[] = {"", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};

} // namespace

Clock Clock::now() {
    const std::time_t t = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    Clock c;
    c.nowSec = static_cast<long long>(t);
    c.hour = tm.tm_hour;
    c.dow = tm.tm_wday == 0 ? 7 : tm.tm_wday;
    c.dayOfYear = tm.tm_yday;
    c.year = tm.tm_year + 1900;
    return c;
}

// ---------------------------------------------------------------- the taste model

Taste Taste::build(const std::vector<Song>& songs, const std::vector<Listen>& listens, const std::set<std::string>& disliked,
                   const std::set<std::string>& blockedArtists, long long nowSec) {
    Taste t;
    const auto decay = [&](long long at) {
        return std::exp(-std::log(2.0) * std::max(0LL, nowSec - at) / 86400.0 / 90.0);  // halved every 90 days
    };
    std::map<std::string, int> recentSkips;
    for (const auto& l : listens) {
        const double ratio = l.durationMs > 0 ? static_cast<double>(l.playedMs) / l.durationMs : 1.0;
        if (!l.skipped) {
            t.song[l.songId] += (ratio >= 0.8 ? 1.0 : 0.4) * decay(l.at);
            if (ratio >= 0.5) recentSkips.erase(l.songId);  // forgiven
            t.listens++;
        } else {
            t.song[l.songId] += -1.0 * decay(l.at);
            if (nowSec - l.at < 30 * 86400) recentSkips[l.songId]++;
            t.listens++;
        }
    }
    for (const auto& id : disliked) t.song[id] -= 6;
    std::unordered_map<std::string, const Song*> byId;
    for (const auto& s : songs) {
        byId[s.id] = &s;
        if (s.favorite) t.song[s.id] += 3;
        if (s.plays > 0) t.song[s.id] += 0.35 * std::log1p(s.plays);
    }
    t.avoid = disliked;
    for (const auto& [id, n] : recentSkips)
        if (n >= 2) t.avoid.insert(id);
    t.blockedArtists = blockedArtists;
    double positive = 0;
    for (const auto& [id, v] : t.song) {
        auto it = byId.find(id);
        if (it == byId.end()) continue;
        t.artist[it->second->artistKey] += v;
        for (const auto& g : it->second->families) t.genre[g] += v;
    }
    for (const auto& [g, v] : t.genre)
        if (v > 0) positive += v;
    for (auto& [g, v] : t.genre) v = v / std::max(1.0, positive) * 10;
    return t;
}

bool Taste::avoided(const Song& s) const { return avoid.count(s.id) || blockedArtists.count(s.artistKey); }

double Taste::score(const Song& s) const {
    if (avoided(s)) return -100;
    double x = 0;
    if (auto it = song.find(s.id); it != song.end()) x += squash(it->second) * 1.2;
    if (auto it = artist.find(s.artistKey); it != artist.end()) x += squash(it->second) * 0.8;
    double best = 0;
    for (const auto& g : s.families)
        if (auto it = genre.find(g); it != genre.end()) best = std::max(best, it->second);
    if (pickedArtists.count(s.pickKey)) x += 0.6;
    return x + squash(best) * 0.5;
}

Json Taste::summary(const std::unordered_map<std::string, std::string>& artistNames,
                    const std::unordered_map<std::string, std::string>& songNames) const {
    std::vector<std::pair<double, std::string>> artists, genres;
    for (const auto& [a, v] : artist)
        if (v > 0) artists.emplace_back(v, a);
    for (const auto& [g, v] : genre)
        if (v > 0) genres.emplace_back(v, g);
    std::sort(artists.rbegin(), artists.rend());
    std::sort(genres.rbegin(), genres.rend());
    Json a = Json::array(), g = Json::array(), out = Json::array();
    for (size_t i = 0; i < artists.size() && i < 12; i++) {
        auto it = artistNames.find(artists[i].second);
        a.push_back(Json{{"name", it != artistNames.end() ? it->second : artists[i].second},
                         {"share", artists[i].first / artists[0].first}});
    }
    for (size_t i = 0; i < genres.size() && i < 8; i++) {
        const auto* f = finstack::genres::family(genres[i].second);
        g.push_back(Json{{"name", f ? f->name : genres[i].second}, {"share", genres[i].first / genres[0].first}});
    }
    for (const auto& id : avoid) {
        auto it = songNames.find(id);
        out.push_back(Json{{"id", id}, {"name", it != songNames.end() ? it->second : id}});
    }
    int liked = 0;
    for (const auto& [id, v] : song)
        if (v > 0.8) liked++;
    return Json{{"listens", listens}, {"liked", liked}, {"leftOut", out}, {"artists", a}, {"genres", g}};
}

// ---------------------------------------------------------------- the mixes

std::vector<Mix> forYou(const std::vector<Song>& all, const Taste& taste, const std::vector<Listen>& listens,
                        const std::vector<std::string>& recentIds, const Clock& clock) {
    std::vector<const Song*> songs;
    std::unordered_map<std::string, const Song*> byId;
    for (const auto& s : all) {
        byId[s.id] = &s;
        if (!taste.avoided(s)) songs.push_back(&s);
    }
    std::vector<Mix> out;
    const auto add = [&](std::string id, std::string kind, std::string title, std::string subtitle,
                         const std::vector<const Song*>& list, size_t need) {
        if (list.size() < need) return;
        Mix m{std::move(id), std::move(kind), std::move(title), std::move(subtitle), {}, {}, {}};
        for (const Song* s : list) m.songIds.push_back(s->id);
        out.push_back(std::move(m));
    };

    // The daylist: what you play at this time of day, at this time of day's energy.
    {
        const DayPart* part = &dayParts().front();
        for (const auto& p : dayParts())
            if (clock.hour >= p.from && clock.hour < p.to) part = &p;
        std::map<std::string, double> songW, artistW, genreW;
        double eSum = 0, aTotal = 0, gTotal = 0;
        int measured = 0;
        for (const auto& l : listens) {
            if (l.skipped) continue;
            const std::time_t at = static_cast<std::time_t>(l.at);
            std::tm tm{};
#if defined(_WIN32)
            localtime_s(&tm, &at);
#else
            localtime_r(&at, &tm);
#endif
            if (tm.tm_hour < part->from || tm.tm_hour >= part->to) continue;
            auto it = byId.find(l.songId);
            if (it == byId.end()) continue;
            songW[l.songId]++;
            artistW[it->second->artistKey]++, aTotal++;
            for (const auto& g : it->second->families) genreW[g]++, gTotal++;
            if (it->second->energy >= 0) eSum += it->second->energy, measured++;
        }
        double target = part->energy;
        if ((clock.dow == 5 || clock.dow == 6) && (part->from >= 17)) target += 0.12;
        if (clock.dow == 7 && part->from < 17) target -= 0.08;
        if (measured >= 5) target = (target + eSum / measured) / 2;
        std::mt19937 rng(static_cast<uint32_t>((clock.year * 1000 + clock.dayOfYear) * 31 + (part - &dayParts()[0])));
        std::uniform_real_distribution<double> u(0, 1);
        std::vector<std::pair<double, const Song*>> scored;
        for (const Song* s : songs) {
            double g = 0;
            bool word = false;
            for (const auto& x : s->families)
                if (auto it = genreW.find(x); it != genreW.end()) g += it->second;
            for (const auto& x : s->genres)
                for (const auto& w : part->words)
                    if (x == w || x.find(w) != std::string::npos) word = true;
            double sc = u(rng) * 1.2 + (gTotal > 0 ? 6 * g / gTotal : 0) +
                        (aTotal > 0 && artistW.count(s->artistKey) ? 4 * artistW[s->artistKey] / aTotal : 0) +
                        (word ? 1.5 : 0) + (s->energy >= 0 ? 2 - 6 * std::fabs(s->energy - target) : 0) +
                        (s->favorite ? 0.8 : 0) + (s->plays > 0 ? 0.4 : 0) +
                        0.5 * std::min(3.0, songW.count(s->id) ? songW[s->id] : 0.0);
            scored.emplace_back(sc, s);
        }
        std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        std::vector<const Song*> ranked;
        for (const auto& [sc, s] : scored) ranked.push_back(s);
        auto list = spread(ranked, 3, 50);
        // Named for how it feels and what it is: "mellow indie Tuesday evening".
        double e = 0;
        int n = 0;
        std::map<std::string, int> genreCount;
        for (const Song* s : list) {
            if (s->energy >= 0) e += s->energy, n++;
            if (!s->genre.empty()) genreCount[s->genre]++;
        }
        const double feel = n >= 5 ? e / n : target;
        const char* feelWord = feel < 0.3 ? "calm" : feel < 0.45 ? "mellow" : feel < 0.58 ? "easygoing" : feel < 0.72 ? "upbeat" : "high-energy";
        std::string top;
        int topN = 0;
        for (const auto& [g, c] : genreCount)
            if (c > topN) top = g, topN = c;
        const std::string title = "daylist • " + std::string(feelWord) + (top.empty() ? "" : " " + top) + " " +
                                  kWeekdays[clock.dow] + " " + part->label;
        char next[48];
        std::snprintf(next, sizeof next, "Changes through the day • next at %02d:00", part->to % 24);
        add("daylist", "daylist", title, next, list, 3);
    }

    // On Repeat: what you've played most lately.
    {
        std::vector<const Song*> list;
        std::set<std::string> seen;
        for (size_t i = 0; i < recentIds.size() && i < 150; i++) {
            auto it = byId.find(recentIds[i]);
            if (it == byId.end() || taste.avoided(*it->second) || !seen.insert(recentIds[i]).second) continue;
            list.push_back(it->second);
        }
        std::stable_sort(list.begin(), list.end(), [](const Song* a, const Song* b) { return a->plays > b->plays; });
        if (list.size() > 50) list.resize(50);
        add("onrepeat", "onrepeat", "On Repeat", "Songs you can't stop playing", list, 5);
    }

    // Your Top Artists: the artists you picked when you started.
    if (!taste.pickedArtists.empty()) {
        std::vector<const Song*> pool;
        for (const Song* s : songs)
            if (taste.pickedArtists.count(s->pickKey)) pool.push_back(s);
        auto list = spread(knownFirst(pool, seedFor(clock, "picks")), 4, 50);
        std::string sub;
        std::set<std::string> names;
        for (const Song* s : list) {
            if (names.size() == 3) break;
            if (names.insert(s->artist).second) sub += (sub.empty() ? "" : ", ") + s->artist;
        }
        add("picks", "picks", "Your Top Artists", sub, list, 8);
    }

    // Daily Mixes: your four biggest genre families (the ones you picked first), the songs you know with some you
    // don't.
    {
        std::map<std::string, double> genreScore;
        for (const Song* s : songs)
            if (!s->families.empty()) genreScore[s->families.front()] += 1 + 5.0 * s->plays;
        for (const auto& g : taste.pickedGenres)
            if (auto it = genreScore.find(g); it != genreScore.end()) it->second = it->second * 3 + 100;
        std::vector<std::pair<double, std::string>> top;
        for (const auto& [g, v] : genreScore) top.emplace_back(v, g);
        std::sort(top.rbegin(), top.rend());
        int made = 0;
        for (size_t i = 0; i < top.size() && made < 4; i++) {
            std::vector<const Song*> pool;
            for (const Song* s : songs)
                if (!s->families.empty() && s->families.front() == top[i].second) pool.push_back(s);
            if (pool.size() < 8) continue;
            auto list = spread(knownFirst(pool, seedFor(clock, "daily" + std::to_string(made))), 3, 40);
            std::string sub;
            std::set<std::string> names;
            for (const Song* s : list) {
                if (names.size() == 3) break;
                if (names.insert(s->artist).second) sub += (sub.empty() ? "" : ", ") + s->artist;
            }
            const size_t before = out.size();
            add("daily" + std::to_string(made + 1), "daily", "Daily Mix " + std::to_string(made + 1), sub, list, 8);
            if (out.size() > before) made++;
        }
    }

    // A mix for each genre you picked (up to four): your picked artists' songs, then the ones you know.
    {
        int made = 0;
        for (const auto& g : taste.pickedGenres) {
            if (made == 4) break;
            const auto* f = finstack::genres::family(g);
            if (!f) continue;
            std::vector<const Song*> picked, rest, favs;
            for (const Song* s : songs) {
                if (std::find(s->families.begin(), s->families.end(), g) == s->families.end()) continue;
                (taste.pickedArtists.count(s->pickKey) ? picked : s->favorite ? favs : rest).push_back(s);
            }
            if (picked.size() + rest.size() + favs.size() < 15) continue;
            const uint32_t seed = seedFor(clock, "genre_" + g);
            shuffle(picked, seed);
            shuffle(favs, seed + 2);
            std::vector<const Song*> others = knownFirst(rest, seed + 1);
            // Taking turns: one of your picked artists', a favourite, then two of the rest.
            std::vector<const Song*> list;
            size_t pi = 0, fi = 0, oi = 0;
            while (list.size() < 120 && (pi < picked.size() || fi < favs.size() || oi < others.size())) {
                if (pi < picked.size()) list.push_back(picked[pi++]);
                if (fi < favs.size()) list.push_back(favs[fi++]);
                for (int k = 0; k < 2 && oi < others.size(); k++) list.push_back(others[oi++]);
            }
            auto spreadList = spread(list, 3, 50);
            const size_t before = out.size();
            add("genre_" + g, "genre", f->name + " Mix", "From the genres you picked", spreadList, 10);
            if (out.size() > before) {
                out.back().c1 = finstack::genres::colour(f->c1);
                out.back().c2 = finstack::genres::colour(f->c2);
                made++;
            }
        }
    }

    // Rediscover: old favourites you haven't played lately.
    {
        std::set<std::string> recent(recentIds.begin(), recentIds.begin() + std::min<size_t>(60, recentIds.size()));
        std::vector<const Song*> pool;
        for (const Song* s : songs)
            if ((s->plays >= 1 || s->favorite) && !recent.count(s->id)) pool.push_back(s);
        shuffle(pool, seedFor(clock, "rediscover"));
        add("rediscover", "rediscover", "Rediscover", "Old favorites worth another spin", spread(pool, 2, 40), 8);
    }

    // Fresh Finds: new in your library, never played.
    {
        std::vector<const Song*> pool;
        for (const Song* s : songs)
            if (s->plays == 0) pool.push_back(s);
        std::sort(pool.begin(), pool.end(), [](const Song* a, const Song* b) { return a->added > b->added; });
        if (pool.size() > 150) pool.resize(150);
        shuffle(pool, seedFor(clock, "fresh"));
        add("fresh", "fresh", "Fresh Finds", "New in your library", spread(pool, 3, 40), 8);
    }

    // Liked Mix: your favourites, shuffled.
    {
        std::vector<const Song*> pool;
        for (const Song* s : songs)
            if (s->favorite) pool.push_back(s);
        shuffle(pool, seedFor(clock, "favorites"));
        if (pool.size() > 60) pool.resize(60);
        add("favorites", "favorites", "Liked Mix", "Your hearted songs, shuffled", pool, 8);
    }

    // Moods: by genre words, or by the analyzer's tempo and energy.
    for (const auto& m : moods()) {
        std::vector<const Song*> pool;
        for (const Song* s : songs)
            if (matchesMood(m, *s)) pool.push_back(s);
        shuffle(pool, seedFor(clock, "mood_" + m.id));
        add("mood_" + m.id, "mood", m.title, m.subtitle, spread(pool, 3, 50), 8);
    }

    // Decades, newest first.
    {
        std::map<int, std::vector<const Song*>, std::greater<int>> byDecade;
        for (const Song* s : songs)
            if (s->year >= 1950 && s->year <= 2100) byDecade[s->year / 10 * 10].push_back(s);
        for (auto& [d, pool] : byDecade) {
            if (pool.size() < 20) continue;
            shuffle(pool, seedFor(clock, "dec" + std::to_string(d)));
            const std::string name = d < 2000 ? std::to_string(d % 100) + "s" : std::to_string(d) + "s";
            add("decade_" + std::to_string(d), "decade", name + " Mix", "Throwbacks from the " + name, spread(pool, 3, 50), 20);
        }
    }
    return out;
}

std::vector<std::string> radio(const std::vector<Song>& all, const Taste& taste, const std::string& seedId,
                               uint32_t randomSeed) {
    const Song* seed = nullptr;
    for (const auto& s : all)
        if (s.id == seedId) seed = &s;
    if (!seed) throw Error(ErrorCode::NotFound, "That song isn't in the music library");
    std::mt19937 rng(randomSeed);
    std::uniform_real_distribution<double> u(0, 1.5);
    std::vector<std::pair<double, const Song*>> scored;
    for (const auto& s : all) {
        if (&s == seed || taste.avoided(s)) continue;
        double sc = u(rng);
        if (s.artistKey == seed->artistKey) sc += 3;
        if (!seed->families.empty() && !s.families.empty() && s.families.front() == seed->families.front()) sc += 3;
        else if (!seed->genre.empty() && s.genre == seed->genre) sc += 2;
        if (taste.pickedArtists.count(s.pickKey)) sc += 0.5;
        if (!seed->albumId.empty() && s.albumId == seed->albumId) sc += 0.5;
        if (s.year > 0 && seed->year > 0 && std::abs(s.year - seed->year) <= 5) sc += 1;
        if (s.energy >= 0 && seed->energy >= 0) {
            if (std::fabs(s.bpm - seed->bpm) <= 8) sc += 2;
            if (std::fabs(s.energy - seed->energy) <= 0.15) sc += 2;
        }
        if (s.favorite) sc += 0.5;
        if (sc >= 3) scored.emplace_back(sc, &s);
    }
    std::sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<std::string> out{seed->id};
    std::map<std::string, int> per;
    for (const auto& [sc, s] : scored) {
        if (out.size() >= 50) break;
        const int cap = s->artistKey == seed->artistKey ? 6 : 3;
        if (per[s->artistKey]++ < cap) out.push_back(s->id);
    }
    return out;
}

std::string artistKeyOf(const std::string& name) { return normArtist(name); }
std::vector<std::string> genresOf(const std::string& list) { return splitGenres(list); }

} // namespace finstack::mixes
