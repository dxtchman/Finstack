// For You, as the Sonica app makes it without the PC: the taste model learned from the listening log, and the
// mixes (daylist, On Repeat, Daily Mixes, Rediscover, Fresh Finds, Liked, moods, decades) and song radio.
// Each mix is shuffled with a seed that changes every four hours, so the page stays the same within that time.
#include "mixes.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <ctime>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <tuple>
#include <unordered_map>

#include "finstack/error.hpp"
#include "genre_families.hpp"
#include "sonic.hpp"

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

std::tm localTm(long long at) {
    const std::time_t t = static_cast<std::time_t>(at);
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &t);
#else
    localtime_r(&t, &tm);
#endif
    return tm;
}

// Compilations and unknowns aren't anyone you like.
bool notAnArtist(const std::string& key) {
    return key.empty() || key == "variousartists" || key == "various" || key == "va" || key == "unknownartist" ||
           key == "unknown";
}

// Biggest first, at most n.
std::vector<std::pair<double, std::string>> topOf(const std::unordered_map<std::string, double>& m, size_t n,
                                                 double above = 0) {
    std::vector<std::pair<double, std::string>> v;
    for (const auto& [k, x] : m)
        if (x > above) v.emplace_back(x, k);
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
    if (v.size() > n) v.resize(n);
    return v;
}

// Each value as a share of the positive total × 10.
void toShares(std::unordered_map<std::string, double>& m) {
    double positive = 0;
    for (const auto& [k, v] : m)
        if (v > 0) positive += v;
    for (auto& [k, v] : m) v = v / std::max(1.0, positive) * 10;
}

} // namespace

int dayPart(int hour) {
    const auto& p = dayParts();
    for (size_t i = 0; i < p.size(); i++)
        if (hour >= p[i].from && hour < p[i].to) return static_cast<int>(i);
    return 0;
}

int localHour(long long at) { return localTm(at).tm_hour; }

Clock Clock::now() {
    const std::time_t t = std::time(nullptr);
    std::tm tm = localTm(static_cast<long long>(t));
    Clock c;
    c.nowSec = static_cast<long long>(t);
    c.hour = tm.tm_hour;
    c.dow = tm.tm_wday == 0 ? 7 : tm.tm_wday;
    c.dayOfYear = tm.tm_yday;
    c.year = tm.tm_year + 1900;
    // The start of the next four hours (mktime carries hour 24 into the next day).
    std::tm next = tm;
    next.tm_hour = (tm.tm_hour / 4 + 1) * 4;
    next.tm_min = next.tm_sec = 0;
    next.tm_isdst = -1;
    c.nextSlot = static_cast<long long>(std::mktime(&next));
    return c;
}

// ---------------------------------------------------------------- the taste model

Taste Taste::build(const Inputs& in, long long nowSec) {
    Taste t;
    const auto decay = [&](long long at, double halfLifeDays) {
        return std::exp(-std::log(2.0) * static_cast<double>(std::max(0LL, nowSec - at)) / 86400.0 / halfLifeDays);
    };
    std::unordered_map<std::string, const Song*> byId;
    for (const auto& s : in.songs) byId[s.id] = &s;
    std::map<std::string, int> recentSkips;
    std::unordered_map<std::string, double> songLately;
    for (const auto& l : in.listens) {
        t.listens++;
        const double ratio = l.durationMs > 0 ? std::min(1.0, static_cast<double>(l.playedMs) / l.durationMs) : 1.0;
        const double minutes = static_cast<double>(std::max<int64_t>(0, l.playedMs)) / 60000.0;
        t.counts.minutes += minutes;
        const double old = decay(l.at, 90), lately = decay(l.at, 14);
        if (!l.skipped) {
            // How much of it, and how long: a whole long song counts for more than a whole short one.
            const double w = 0.4 + 0.6 * std::min(1.0, ratio / 0.8) + std::min(0.6, 0.1 * minutes);
            t.song[l.songId] += w * old;
            songLately[l.songId] += w * lately;
            if (ratio >= 0.5) recentSkips.erase(l.songId);  // forgiven
            t.counts.plays++;
            if (ratio >= 0.8) t.counts.fullPlays++;
            if (auto it = byId.find(l.songId); it != byId.end()) {
                const int part = dayPart(localHour(l.at));
                for (const auto& g : it->second->families) t.partGenre[part][g] += w * old;
                t.partArtist[part][it->second->artistKey] += w * old;
            }
        } else {
            t.song[l.songId] -= old;
            songLately[l.songId] -= lately;
            t.counts.skips++;
            // Skips from before it was let back in don't leave it out again.
            const auto f = in.forgiven.find(l.songId);
            if (nowSec - l.at < 30 * 86400 && (f == in.forgiven.end() || l.at > f->second)) recentSkips[l.songId]++;
        }
    }
    for (const auto& id : in.disliked) t.song[id] -= 6;
    t.counts.disliked = static_cast<int>(in.disliked.size());
    std::set<std::string> favoriteAlbums;
    for (const auto& s : in.songs) {
        if (s.favorite) t.song[s.id] += 3, t.counts.favorites++;
        if (s.albumFavorite) t.song[s.id] += 1, favoriteAlbums.insert(s.albumId);
        if (s.playlists > 0) t.song[s.id] += s.playlists >= 2 ? 1.5 : 1.0, t.counts.inPlaylists++;
        // Plays the server counted (from other apps, before this log): a little, less for each one more.
        if (s.plays > 0) t.song[s.id] += 0.35 * std::log1p(s.plays), t.counts.serverPlays += s.plays;
    }
    t.counts.albumFavorites = static_cast<int>(favoriteAlbums.size());
    t.avoid = in.disliked;
    for (const auto& [id, n] : recentSkips)
        if (n >= 2 && !in.disliked.count(id)) t.avoid.insert(id), t.skippedOut.insert(id);
    t.blockedArtists = in.blockedArtists;
    const auto addUp = [&](const std::unordered_map<std::string, double>& songs, std::unordered_map<std::string, double>& artists,
                           std::unordered_map<std::string, double>& genres) {
        for (const auto& [id, v] : songs) {
            auto it = byId.find(id);
            if (it == byId.end()) continue;
            artists[it->second->artistKey] += v;
            for (const auto& g : it->second->families) genres[g] += v;
        }
    };
    addUp(t.song, t.artist, t.genre);
    addUp(songLately, t.latelyArtist, t.latelyGenre);
    for (const auto& a : in.favoriteArtists) t.artist[a] += 4;
    t.counts.artistFavorites = static_cast<int>(in.favoriteArtists.size());
    toShares(t.genre);
    toShares(t.latelyGenre);
    for (auto& p : t.partGenre) toShares(p);
    return t;
}

void Taste::learnNeighbours(const Inputs& in, const sonic::SoundMap* map) {
    mightLike.clear();
    mightWhy.clear();
    // The artists you clearly like, best first.
    std::vector<std::pair<double, std::string>> liked;
    for (const auto& [a, v] : artist)
        if (v > 1 && !blockedArtists.count(a) && !notAnArtist(a)) liked.emplace_back(v, a);
    std::sort(liked.begin(), liked.end(), [](const auto& x, const auto& y) { return x.first != y.first ? x.first > y.first : x.second < y.second; });
    if (liked.size() > 15) liked.resize(15);
    if (liked.empty()) return;
    std::set<std::string> likedSet;
    for (const auto& [v, a] : liked) likedSet.insert(a);

    struct Who {
        std::string name;
        int songs = 0;
        std::map<std::string, int> families;
        std::vector<const Song*> list;
    };
    std::unordered_map<std::string, Who> who;
    for (const auto& s : in.songs) {
        if (notAnArtist(s.artistKey)) continue;
        Who& w = who[s.artistKey];
        w.name = s.artist;
        w.songs++;
        if (!s.families.empty()) w.families[s.families.front()]++;
        w.list.push_back(&s);
    }
    // Someone you play little or not at all.
    const auto candidate = [&](const std::string& key) {
        if (likedSet.count(key) || blockedArtists.count(key) || notAnArtist(key)) return false;
        const auto it = artist.find(key);
        return it == artist.end() || it->second < 1.5;
    };
    std::unordered_map<std::string, double> sum;
    std::unordered_map<std::string, std::pair<double, std::string>> best;
    const auto note = [&](const std::string& key, double v, const std::string& why) {
        if (v <= 0) return;
        sum[key] += v;
        if (v > best[key].first) best[key] = {v, why};
    };
    const auto nameOf = [&](const std::string& key) {
        const auto it = who.find(key);
        return it != who.end() ? it->second.name : key;
    };

    // Your genres: how much of their songs are in the families you like.
    for (const auto& [key, w] : who) {
        if (!candidate(key) || w.songs < 2) continue;
        double g = 0;
        std::string top;
        int topN = 0;
        for (const auto& [f, n] : w.families) {
            const auto it = genre.find(f);
            if (it != genre.end() && it->second > 0) g += static_cast<double>(n) / w.songs * it->second / 10;
            if (n > topN) top = f, topN = n;
        }
        const auto* fam = finstack::genres::family(top);
        // Among the many in your genres: the ones with more songs here, and the ones you've started on, first.
        const double size = std::min(1.0, std::log1p(w.songs) / std::log(50.0));
        const auto own = artist.find(key);
        const double started = own != artist.end() && own->second > 0 ? std::min(1.5, own->second) : 0.0;
        if (g > 0.05)
            note(key, 0.6 * std::min(1.0, g * 2) * (0.6 + 0.4 * size) + 0.15 * started,
                 "More " + (fam ? fam->name : std::string("of your genres")));
    }

    // How they sound (the PC's sound map): each artist's songs averaged, compared with the ones you like.
    if (map) {
        const auto centre = [&](const Who& w, size_t most) -> std::optional<std::vector<float>> {
            std::vector<std::vector<float>> vs;
            for (const Song* s : w.list) {
                if (vs.size() >= most) break;
                const int row = map->row(s->id);
                if (row >= 0) vs.push_back(map->vector(row));
            }
            if (vs.size() < 2) return std::nullopt;
            return sonic::SoundMap::average(vs);
        };
        std::vector<std::pair<std::string, std::vector<float>>> likedCentres;
        for (const auto& [v, a] : liked)
            if (auto it = who.find(a); it != who.end())
                if (auto c = centre(it->second, 40)) likedCentres.emplace_back(a, std::move(*c));
        if (!likedCentres.empty()) {
            // The candidates with the most songs (the sound map is big work for thousands of artists).
            std::vector<std::pair<int, std::string>> cands;
            for (const auto& [key, w] : who)
                if (candidate(key) && w.songs >= 2) cands.emplace_back(w.songs, key);
            std::sort(cands.begin(), cands.end(), [](const auto& x, const auto& y) { return x.first != y.first ? x.first > y.first : x.second < y.second; });
            if (cands.size() > 1500) cands.resize(1500);
            std::vector<std::tuple<std::string, double, std::string>> sims;
            for (const auto& [n, key] : cands) {
                const auto c = centre(who[key], 25);
                if (!c) continue;
                double top = -2;
                std::string like;
                for (const auto& [a, lc] : likedCentres) {
                    double d = 0;
                    for (size_t i = 0; i < lc.size() && i < c->size(); i++) d += lc[i] * (*c)[i];
                    if (d > top) top = d, like = a;
                }
                sims.emplace_back(key, top, like);
            }
            if (sims.size() >= 3) {
                double mean = 0, sq = 0;
                for (const auto& s : sims) mean += std::get<1>(s);
                mean /= static_cast<double>(sims.size());
                for (const auto& s : sims) sq += (std::get<1>(s) - mean) * (std::get<1>(s) - mean);
                const double sd = std::sqrt(sq / static_cast<double>(sims.size())) + 1e-6;
                for (const auto& [key, sim, like] : sims) {
                    const double z = (sim - mean) / sd;
                    if (z > 0.5) note(key, 0.25 * std::min(3.0, z), "Sounds like " + nameOf(like));
                }
            }
        }
    }

    // Played in the same sittings (no gap of half an hour) as an artist you like.
    {
        std::unordered_map<std::string, const Song*> byId;
        for (const auto& s : in.songs) byId[s.id] = &s;
        std::unordered_map<std::string, std::map<std::string, int>> together;
        std::set<std::string> sitting;
        long long last = 0;
        const auto close = [&] {
            std::vector<std::string> likes, others;
            for (const auto& a : sitting) (likedSet.count(a) ? likes : others).push_back(a);
            for (const auto& o : others)
                if (candidate(o))
                    for (const auto& l : likes) together[o][l]++;
            sitting.clear();
        };
        for (const auto& l : in.listens) {
            if (l.at - last > 30 * 60) close();
            last = l.at;
            if (l.skipped) continue;
            if (auto it = byId.find(l.songId); it != byId.end()) sitting.insert(it->second->artistKey);
        }
        close();
        for (const auto& [o, withs] : together) {
            int n = 0, topN = 0;
            std::string top;
            for (const auto& [l, c] : withs) {
                n += c;
                if (c > topN) top = l, topN = c;
            }
            note(o, 0.15 * std::min(4, n), "Played alongside " + nameOf(top));
        }
    }

    // In your playlists with an artist you like.
    {
        std::unordered_map<std::string, const Song*> byId;
        for (const auto& s : in.songs) byId[s.id] = &s;
        std::unordered_map<std::string, std::map<std::string, int>> shared;
        for (const auto& pl : in.playlists) {
            std::set<std::string> artists;
            for (const auto& id : pl)
                if (auto it = byId.find(id); it != byId.end()) artists.insert(it->second->artistKey);
            for (const auto& o : artists)
                if (candidate(o))
                    for (const auto& l : artists)
                        if (likedSet.count(l)) shared[o][l]++;
        }
        for (const auto& [o, withs] : shared) {
            int n = 0, topN = 0;
            std::string top;
            for (const auto& [l, c] : withs) {
                n += c;
                if (c > topN) top = l, topN = c;
            }
            note(o, 0.2 * std::min(3, n), "In playlists with " + nameOf(top));
        }
    }

    // On songs with an artist you like (features, collaborations).
    {
        std::unordered_map<std::string, std::map<std::string, int>> with;
        for (const auto& s : in.songs)
            for (const auto& other : s.withArtists) {
                if (likedSet.count(s.artistKey) && candidate(other)) with[other][s.artistKey]++;
                if (likedSet.count(other) && candidate(s.artistKey)) with[s.artistKey][other]++;
            }
        for (const auto& [o, withs] : with) {
            int n = 0, topN = 0;
            std::string top;
            for (const auto& [l, c] : withs) {
                n += c;
                if (c > topN) top = l, topN = c;
            }
            note(o, 0.25 * std::min(2, n), "Works with " + nameOf(top));
        }
    }

    for (const auto& [v, key] : topOf(sum, 80, 0.2)) {
        mightLike[key] = v;
        mightWhy[key] = best[key].second;
    }
}

bool Taste::avoided(const Song& s) const { return avoid.count(s.id) || blockedArtists.count(s.artistKey); }

double Taste::score(const Song& s) const {
    if (avoided(s)) return -100;
    double x = 0;
    if (auto it = song.find(s.id); it != song.end()) x += squash(it->second) * 1.2;
    double artistScore = 0;
    if (auto it = artist.find(s.artistKey); it != artist.end()) artistScore = it->second, x += squash(it->second) * 0.8;
    double best = 0;
    for (const auto& g : s.families)
        if (auto it = genre.find(g); it != genre.end()) best = std::max(best, it->second);
    if (pickedArtists.count(s.pickKey)) x += 0.6;
    // Lately counts a little extra; artists close to the ones you like count when you hardly know them.
    if (auto it = latelyArtist.find(s.artistKey); it != latelyArtist.end() && it->second > 0) x += squash(it->second) * 0.3;
    if (auto it = mightLike.find(s.artistKey); it != mightLike.end() && artistScore < 1) x += it->second * 0.6;
    return x + squash(best) * 0.5;
}

double Taste::scoreAt(const Song& s, int hour) const {
    const double x = score(s);
    if (x <= -100) return x;
    const auto& part = partGenre[static_cast<size_t>(dayPart(hour))];
    double best = 0;
    for (const auto& g : s.families)
        if (auto it = part.find(g); it != part.end()) best = std::max(best, it->second);
    return x + squash(best) * 0.3;
}

Json Taste::summary(const Inputs& in, const std::unordered_map<std::string, std::string>& deviceNames) const {
    std::unordered_map<std::string, std::string> names, songNames;
    for (const auto& s : in.songs) {
        names.emplace(s.artistKey, s.artist);
        if (avoid.count(s.id)) songNames[s.id] = s.name + " · " + s.artist;
    }
    const auto artistJson = [&](const std::string& key) {
        Json j{{"name", names.count(key) ? names[key] : key}, {"key", key}, {"id", ""}, {"image", ""}};
        if (auto it = in.artistIds.find(key); it != in.artistIds.end()) j["id"] = it->second.first, j["image"] = it->second.second;
        return j;
    };
    const auto genreJson = [&](const std::string& id) {
        const auto* f = finstack::genres::family(id);
        Json j{{"id", id}, {"name", f ? f->name : id}};
        if (f) j["c1"] = finstack::genres::colour(f->c1), j["c2"] = finstack::genres::colour(f->c2);
        return j;
    };
    std::unordered_map<std::string, double> likedArtists;
    for (const auto& [a, v] : artist)
        if (v > 0 && !blockedArtists.count(a) && !notAnArtist(a)) likedArtists[a] = v;
    double artistTotal = 0, genreTotal = 0;
    for (const auto& [a, v] : likedArtists) artistTotal += v;
    for (const auto& [g, v] : genre)
        if (v > 0) genreTotal += v;

    Json artists = Json::array(), genres = Json::array();
    const auto topArtists = topOf(likedArtists, 12);
    for (const auto& [v, a] : topArtists) {
        Json j = artistJson(a);
        j["share"] = v / topArtists[0].first;
        j["percent"] = static_cast<int>(std::lround(v / std::max(1e-9, artistTotal) * 100));
        artists.push_back(std::move(j));
    }
    const auto topGenres = topOf(genre, 8);
    for (const auto& [v, g] : topGenres) {
        Json j = genreJson(g);
        j["share"] = v / topGenres[0].first;
        j["percent"] = static_cast<int>(std::lround(v / std::max(1e-9, genreTotal) * 100));
        genres.push_back(std::move(j));
    }

    Json latelyArtists = Json::array(), latelyGenres = Json::array();
    std::unordered_map<std::string, double> lateLiked;
    for (const auto& [a, v] : latelyArtist)
        if (!blockedArtists.count(a) && !notAnArtist(a)) lateLiked[a] = v;
    const auto lateA = topOf(lateLiked, 6, 0.3);
    for (const auto& [v, a] : lateA) {
        Json j = artistJson(a);
        j["share"] = v / lateA[0].first;
        latelyArtists.push_back(std::move(j));
    }
    const auto lateG = topOf(latelyGenre, 5, 0.1);
    for (const auto& [v, g] : lateG) {
        Json j = genreJson(g);
        j["share"] = v / lateG[0].first;
        latelyGenres.push_back(std::move(j));
    }

    Json might = Json::array();
    for (const auto& [v, a] : topOf(mightLike, 12)) {
        Json j = artistJson(a);
        j["why"] = mightWhy.count(a) ? mightWhy.at(a) : "";
        might.push_back(std::move(j));
    }

    static const char* kPartIds[] = {"latenight", "earlymorning", "morning", "afternoon", "evening", "night"};
    static const char* kPartLabels[] = {"Late at night", "Early mornings", "Mornings", "Afternoons", "Evenings", "Nights"};
    static const char* kPartHours[] = {"midnight–5 AM", "5–8 AM", "8 AM–noon", "noon–5 PM", "5–9 PM", "9 PM–midnight"};
    Json parts = Json::array();
    for (size_t p = 0; p < partGenre.size(); p++) {
        if (partGenre[p].empty() && partArtist[p].empty()) continue;
        Json g = Json::array(), a = Json::array();
        for (const auto& [v, id] : topOf(partGenre[p], 3)) g.push_back(genreJson(id)["name"]);
        std::unordered_map<std::string, double> pa;
        for (const auto& [k, v] : partArtist[p])
            if (!blockedArtists.count(k) && !notAnArtist(k)) pa[k] = v;
        for (const auto& [v, k] : topOf(pa, 3)) a.push_back(names.count(k) ? names[k] : k);
        if (g.empty() && a.empty()) continue;
        parts.push_back(Json{{"id", kPartIds[p]}, {"label", kPartLabels[p]}, {"hours", kPartHours[p]}, {"genres", g}, {"artists", a}});
    }

    Json forYou = Json::array(), against = Json::array();
    const auto line = [](Json& to, const std::string& label, int64_t count, const std::string& weight) {
        to.push_back(Json{{"label", label}, {"count", count}, {"weight", weight}});
    };
    line(forYou, "Plays heard through", counts.fullPlays, "+1 each, and +0.1 a minute heard (up to +0.6)");
    line(forYou, "Shorter plays", counts.plays - counts.fullPlays, "+0.4 to +1, by how much you heard");
    line(forYou, "Favorite songs", counts.favorites, "+3 each");
    line(forYou, "Favorite albums", counts.albumFavorites, "+1 for each of their songs");
    line(forYou, "Favorite artists", counts.artistFavorites, "+4 each");
    line(forYou, "Songs in your playlists", counts.inPlaylists, "+1 each (+1.5 in two or more)");
    line(forYou, "Plays your server counted", counts.serverPlays, "a little each, less the more there are");
    line(forYou, "Your picks", static_cast<int64_t>(pickedGenres.size() + pickedArtists.size()), "your genres and artists go first in the mixes");
    line(against, "Skips", counts.skips, "−1 each (left within 30 seconds and before 40%)");
    line(against, "Disliked songs", counts.disliked, "−6 each, and never played");
    line(against, "Skipped twice in 30 days", static_cast<int64_t>(skippedOut.size()), "left out until you let them back in");
    line(against, "Blocked artists", static_cast<int64_t>(blockedArtists.size()), "never played");

    Json leftOut = Json::array();
    for (const auto& id : avoid) {
        const bool skipped = skippedOut.count(id) > 0;
        auto it = songNames.find(id);
        leftOut.push_back(Json{{"id", id}, {"name", it != songNames.end() ? it->second : id},
                               {"why", skipped ? "skipped" : "disliked"}, {"kind", skipped ? "skips" : "song"}});
    }

    std::map<std::string, std::pair<int, long long>> byDevice;
    for (const auto& l : in.listens) {
        auto& d = byDevice[l.device];
        d.first++;
        d.second = std::max(d.second, l.at);
    }
    Json devices = Json::array();
    for (const auto& [id, d] : byDevice) {
        const auto it = deviceNames.find(id);
        devices.push_back(Json{{"name", id.empty() ? "This device" : it != deviceNames.end() ? it->second : "Another device"},
                               {"listens", d.first}, {"at", d.second}, {"here", id.empty()}});
    }

    int liked = 0;
    for (const auto& [id, v] : song)
        if (v > 0.8) liked++;
    Json how = Json::array({
        "Every song you play counts for it: more the more of it you hear and the longer you listen. Skipping it in the "
        "first 30 seconds counts against it.",
        "Old listening fades: it counts half as much after 90 days. What you played in the last two weeks also counts "
        "as Lately.",
        "Hearts count most: favorite songs, albums and artists, and songs you put in playlists. Plays your server "
        "counted (from your other apps) count a little.",
        "Disliked songs and blocked artists are never played. A song skipped twice in a month is left out until you "
        "let it back in.",
        "Artists and genres add up their songs. Artists you might like are close to the ones you like: the same "
        "genres, the same sound, played in the same sittings or playlists, or on songs together.",
        "What you play at each time of day leans the daylist and the DJ that way.",
        "Your listening, dislikes and blocks are kept on your server too, so every device you sign in on learns from "
        "all of them.",
    });
    return Json{{"listens", listens},
                {"plays", counts.plays},
                {"skips", counts.skips},
                {"minutes", static_cast<int64_t>(std::lround(counts.minutes))},
                {"liked", liked},
                {"artists", artists},
                {"genres", genres},
                {"lately", Json{{"artists", latelyArtists}, {"genres", latelyGenres}}},
                {"mightLike", might},
                {"timeOfDay", parts},
                {"for", forYou},
                {"against", against},
                {"leftOut", leftOut},
                {"devices", devices},
                {"how", how}};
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

// ---------------------------------------------------------------- the Genres page's artists

Json genreArtists(const Inputs& in, const Taste& taste, const Clock& clock, size_t rowSize, size_t perGenre) {
    struct Who {
        std::string name;
        int songs = 0;
        std::map<std::string, int> families;
    };
    std::unordered_map<std::string, Who> who;
    for (const auto& s : in.songs) {
        if (notAnArtist(s.artistKey) || taste.blockedArtists.count(s.artistKey)) continue;
        Who& w = who[s.artistKey];
        if (w.name.empty()) w.name = s.artist;
        w.songs++;
        if (!s.families.empty()) w.families[s.families.front()]++;
    }
    const auto mainFamily = [](const Who& w) {
        std::string top;
        int n = 0;
        for (const auto& [f, c] : w.families)
            if (c > n) top = f, n = c;
        return top;
    };
    const auto entry = [&](const std::string& key, const std::string& why) {
        Json j{{"name", who[key].name}, {"id", ""}, {"image", ""}, {"why", why}};
        if (auto it = in.artistIds.find(key); it != in.artistIds.end()) j["id"] = it->second.first, j["image"] = it->second.second;
        return j;
    };
    const auto whyOf = [&](const std::string& key, const std::string& kind) -> std::string {
        if (kind == "liked") return "You like them";
        if (kind == "might") return taste.mightWhy.count(key) ? taste.mightWhy.at(key) : "You might like them";
        return "In your library";
    };
    const auto likedScore = [&](const std::string& key) {
        const auto it = taste.artist.find(key);
        return it == taste.artist.end() ? 0.0 : it->second;
    };
    const auto mightScore = [&](const std::string& key) {
        const auto it = taste.mightLike.find(key);
        return it == taste.mightLike.end() ? 0.0 : it->second;
    };
    const auto seed = [&](const std::string& name) { return seedFor(clock, "artists_" + name); };

    // Each genre: who you like in it and who you might, the biggest in your library when that's too few; a
    // different few every four hours.
    std::map<std::string, std::vector<std::string>> inFamily;
    for (const auto& [key, w] : who)
        for (const auto& [f, c] : w.families)
            if (f == mainFamily(w) || (c >= 2 && c * 10 >= w.songs * 3)) inFamily[f].push_back(key);
    Json genresOut = Json::object();
    for (auto& [f, keys] : inFamily) {
        std::sort(keys.begin(), keys.end());
        std::vector<std::pair<double, std::string>> liked, might, big;
        for (const auto& k : keys) {
            if (likedScore(k) > 0.5) liked.emplace_back(likedScore(k), k);
            else if (mightScore(k) > 0) might.emplace_back(mightScore(k), k);
            else big.emplace_back(who[k].songs, k);
        }
        const auto byScore = [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; };
        std::sort(liked.begin(), liked.end(), byScore);
        std::sort(might.begin(), might.end(), byScore);
        std::sort(big.begin(), big.end(), byScore);
        std::vector<std::pair<std::string, std::string>> pool;  // key, kind
        for (size_t i = 0; i < 6 && (i < liked.size() || i < might.size()); i++) {
            if (i < liked.size()) pool.emplace_back(liked[i].second, "liked");
            if (i < might.size()) pool.emplace_back(might[i].second, "might");
        }
        for (size_t i = 0; i < big.size() && (pool.size() < 4 || (liked.empty() && might.empty() && i < 6)); i++)
            pool.emplace_back(big[i].second, "library");
        shuffle(pool, seed(f));
        Json list = Json::array();
        for (size_t i = 0; i < pool.size() && i < perGenre; i++) list.push_back(entry(pool[i].first, whyOf(pool[i].first, pool[i].second)));
        if (!list.empty()) genresOut[f] = list;
    }

    // The row: artists you like and might like, taking turns.
    std::vector<std::pair<double, std::string>> liked, might;
    for (const auto& [key, w] : who) {
        if (likedScore(key) > 0.5) liked.emplace_back(likedScore(key), key);
        else if (mightScore(key) > 0) might.emplace_back(mightScore(key), key);
    }
    const auto byScore = [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; };
    std::sort(liked.begin(), liked.end(), byScore);
    std::sort(might.begin(), might.end(), byScore);
    if (liked.size() > 30) liked.resize(30);
    if (might.size() > 30) might.resize(30);
    shuffle(liked, seed("row_liked"));
    shuffle(might, seed("row_might"));
    Json row = Json::array();
    for (size_t i = 0; row.size() < rowSize && (i < liked.size() || i < might.size()); i++) {
        for (const auto* list : {&liked, &might}) {
            if (i >= list->size() || row.size() >= rowSize) continue;
            const std::string& key = (*list)[i].second;
            Json j = entry(key, whyOf(key, list == &liked ? "liked" : "might"));
            const auto* fam = finstack::genres::family(mainFamily(who[key]));
            j["genre"] = fam ? fam->name : "";
            row.push_back(std::move(j));
        }
    }
    return Json{{"slot", clock.slot()}, {"next", clock.nextSlot}, {"nextHour", (clock.hour / 4 + 1) * 4 % 24},
                {"artists", row}, {"genres", genresOut}};
}

std::string artistKeyOf(const std::string& name) { return normArtist(name); }
std::vector<std::string> genresOf(const std::string& list) { return splitGenres(list); }

} // namespace finstack::mixes
