// Ready-made sets for the DJ Deck, one per style, from your own library: songs whose tempo has been measured, within
// the style's tempo range (half and double time counted), no more than two per artist, favourites and songs you play
// a lot more likely, in an order that builds: a warm-up, a build, the peak and a closer. Translated from Sonicwave's
// DjSets.kt.
#include <algorithm>
#include <cmath>
#include <map>
#include <random>
#include <set>

#include "deck.hpp"

namespace firefin::deck_sets {

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool matches(const Style& s, const mixes::Song& t) {
    std::string g;
    for (const auto& x : t.genres) g += lower(x) + "|";
    if (g.empty()) g = lower(t.genre);
    if (g.empty()) return false;
    const auto has = [&](const std::string& w) { return g.find(w) != std::string::npos; };
    return std::any_of(s.words.begin(), s.words.end(), has) && std::none_of(s.notWords.begin(), s.notWords.end(), has);
}

/** The tempo folded into the style's range by halving or doubling, or nothing when it doesn't fit. */
std::optional<double> fold(const Style& s, double bpm) {
    for (double b : {bpm, bpm * 2, bpm / 2})
        if (b >= s.lo && b <= s.hi) return b;
    return std::nullopt;
}

/** "Artist feat. X, Y" → "artist". */
std::string artistKey(const std::string& artist) {
    std::string a = lower(artist);
    for (const char* cut : {" feat", ","})
        if (const size_t at = a.find(cut); at != std::string::npos) a = a.substr(0, at);
    while (!a.empty() && a.back() == ' ') a.pop_back();
    while (!a.empty() && a.front() == ' ') a.erase(0, 1);
    return a;
}

std::string titleKey(const std::string& title) {
    std::string t = lower(title);
    for (const char* cut : {" (", " ["})
        if (const size_t at = t.find(cut); at != std::string::npos) t = t.substr(0, at);
    while (!t.empty() && t.back() == ' ') t.pop_back();
    return t;
}

} // namespace

const std::vector<Style>& styles() {
    static const std::vector<Style> s = {
        {"house", "House", {"house"}, {}, 118, 130,
         "Long blends: start the next track 16–32 beats before a phrase ends, swap the basses with the LOW knobs halfway, smooth crossfader.", false, 16},
        {"techno", "Techno", {"techno"}, {}, 124, 140,
         "Layer for 32 beats or more; loop an intro to stretch the blend; keep only one track's LOW in at a time.", false, 32},
        {"trance", "Trance", {"trance"}, {}, 128, 142,
         "Long 32–64 beat blends across breakdowns; ride the HI and the filter into the drop.", false, 32},
        {"dubstep", "Dubstep", {"dubstep", "riddim", "brostep"}, {}, 135, 152,
         "Line drops up: start the next track 16 or 32 beats before your drop so both drop together, or cut on the 1 with a sharp crossfader. Keep the incoming LOW off until its drop.", true, 8},
        {"dnb", "Drum & Bass", {"drum & bass", "drum and bass", "drum n bass", "drum'n'bass", "dnb", "jungle", "liquid funk"}, {}, 160, 180,
         "Quick 16-beat blends or double drops; use the filter to make room; beat jump straight to a drop.", false, 16},
        {"bass", "Bass & Electro", {"electro", "future bass", "bass house", "big room", "edm", "moombahton"}, {"drum", "jungle", "electronica"}, 118, 152,
         "Short blends on phrase changes (8–16 beats); echo out with a short loop; sharp cuts into drops.", true, 8},
        {"hiphop", "Hip-Hop", {"hip hop", "hip-hop", "rap", "r&b", "rnb"}, {}, 80, 106,
         "Cut on the 1: drop the next track on a downbeat with a sharp crossfader; put hot cues on the hooks and verses.", true, 4},
        {"pop", "Pop & Dance", {"pop", "dance", "disco"}, {"k-pop", "j-pop"}, 100, 130,
         "Keep it short and clean: 8-beat blends at the end of a chorus, or cut on the 1.", false, 8},
    };
    return s;
}

const Style* style(const std::string& id) {
    for (const auto& s : styles())
        if (s.id == id) return &s;
    return nullptr;
}

std::vector<Pick> candidates(const Style& s, const std::vector<mixes::Song>& songs) {
    std::vector<Pick> out;
    for (const auto& t : songs) {
        if (t.durationMs < 120000 || t.durationMs > 600000 || !matches(s, t)) continue;
        if (t.bpm <= 0) continue;
        const auto b = fold(s, t.bpm);
        if (!b) continue;
        out.push_back(Pick{t.id, *b, t.energy < 0 ? 0.5 : t.energy});
    }
    return out;
}

std::vector<Pick> build(const Style& s, const std::vector<mixes::Song>& songs, int seed, int size) {
    const std::vector<Pick> all = candidates(s, songs);
    if (all.empty()) return {};
    std::map<std::string, const mixes::Song*> byId;
    for (const auto& t : songs) byId[t.id] = &t;
    std::mt19937 rnd(static_cast<uint32_t>(seed) * 7919u + static_cast<uint32_t>(std::hash<std::string>{}(s.id)));
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    // The tempo most of these songs share (a 6 BPM window), so the set doesn't swing in tempo.
    double center = s.lo;
    int bestCount = -1;
    for (int c = static_cast<int>(s.lo); c <= static_cast<int>(s.hi); c++) {
        const int n = static_cast<int>(std::count_if(all.begin(), all.end(), [&](const Pick& p) { return std::fabs(p.bpm - c) <= 3; }));
        if (n > bestCount) bestCount = n, center = c;
    }
    std::vector<Pick> near;
    for (const auto& p : all)
        if (std::fabs(p.bpm - center) <= 5) near.push_back(p);
    if (near.empty()) near = all;
    std::vector<std::pair<Pick, double>> scored;
    for (const auto& p : near) {
        const mixes::Song& t = *byId[p.id];
        const double fav = t.favorite ? 0.6 : 0.0;
        const double plays = std::log(1.0 + std::max(t.plays, 0)) * 0.15;
        scored.emplace_back(p, unit(rnd) + fav + plays);
    }
    std::stable_sort(scored.begin(), scored.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    std::map<std::string, int> perArtist;
    std::set<std::string> seen;
    std::vector<Pick> chosen;
    for (const auto& [p, score] : scored) {
        const mixes::Song& t = *byId[p.id];
        const std::string a = artistKey(t.artist);
        if (perArtist[a] >= 2) continue;
        // The same song from another album or single only once.
        if (!seen.insert(a + "|" + titleKey(t.name)).second) continue;
        perArtist[a]++;
        chosen.push_back(p);
        if (static_cast<int>(chosen.size()) >= size) break;
    }
    // Warm-up, build, peak, then a closer: by energy, with the tempo creeping up within each part.
    std::vector<Pick> byEnergy = chosen;
    std::stable_sort(byEnergy.begin(), byEnergy.end(), [](const Pick& a, const Pick& b) { return a.energy < b.energy; });
    const size_t n = byEnergy.size();
    const auto byBpm = [](const Pick& a, const Pick& b) { return a.bpm < b.bpm; };
    const size_t warmN = static_cast<size_t>(static_cast<double>(n) * 0.3);
    const size_t buildN = std::min(n - warmN, static_cast<size_t>(static_cast<double>(n) * 0.45));
    std::vector<Pick> warm(byEnergy.begin(), byEnergy.begin() + static_cast<long>(warmN));
    std::vector<Pick> rise(byEnergy.begin() + static_cast<long>(warmN), byEnergy.begin() + static_cast<long>(warmN + buildN));
    std::vector<Pick> peak(byEnergy.begin() + static_cast<long>(warmN + buildN), byEnergy.end());
    std::stable_sort(warm.begin(), warm.end(), byBpm);
    std::stable_sort(rise.begin(), rise.end(), byBpm);
    std::stable_sort(peak.begin(), peak.end(), [](const Pick& a, const Pick& b) { return a.energy < b.energy; });
    std::optional<Pick> closer;
    for (const auto& p : rise)
        if (!closer || p.energy > closer->energy) closer = p;
    std::vector<Pick> order = warm;
    for (const auto& p : rise)
        if (!closer || p.id != closer->id) order.push_back(p);
    order.insert(order.end(), peak.begin(), peak.end());
    if (closer) order.push_back(*closer);
    return order;
}

} // namespace firefin::deck_sets
