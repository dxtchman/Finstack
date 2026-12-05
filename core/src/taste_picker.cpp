#include "taste_picker.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

#include "genre_families.hpp"

namespace finstack::taste_picker {
namespace {

// Latin-1 Supplement and Latin Extended-A letters without their accents (U+00C0 to U+017F). Letters with no
// accent to take off (Æ, Ø, ß, Ł…) are dropped ('_'), as Unicode's NFKD and an ASCII encode do in the analyzer.
const char* kFold =
    "AAAAAA_CEEEEIIII" "_NOOOOO__UUUUY__"   // C0-DF (D7 ×, DE Þ, DF ß)
    "aaaaaa_ceeeeiiii" "_nooooo__uuuuy_y"   // E0-FF (F7 ÷, FE þ)
    "AaAaAaCcCcCcCcDd" "__EeEeEeEeEeGgGg"   // 100-11F
    "GgGgHh__IiIiIiIi" "I_JjJjKk_LlLlLlL"   // 120-13F
    "l__NnNnNnn__OoOo" "Oo__RrRrRrSsSsSs"   // 140-15F
    "SsTtTt__UuUuUuUu" "UuUuWwYyYZzZzZzs";  // 160-17F

std::string fold(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out += static_cast<char>(c);
            i++;
            continue;
        }
        int len = (c & 0xE0) == 0xC0 ? 2 : (c & 0xF0) == 0xE0 ? 3 : (c & 0xF8) == 0xF0 ? 4 : 1;
        if (i + len > s.size()) len = 1;
        if (len == 2) {
            const unsigned cp = ((c & 0x1Fu) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
            if (cp >= 0xC0 && cp <= 0x17F) {
                if (const char f = kFold[cp - 0xC0]; f != '_') out += f;
            }
        }
        i += len;
    }
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::string foldAccents(const std::string& s) { return fold(s); }

std::string normName(const std::string& name) {
    std::string s = lower(fold(name));
    std::string t;
    for (char c : s) {
        if (c == '&') t += " and ";
        else if (c == '$') t += 's';
        else t += c;
    }
    size_t a = 0;
    while (a < t.size() && std::isspace(static_cast<unsigned char>(t[a]))) a++;
    t = t.substr(a);
    if (t.rfind("the", 0) == 0 && t.size() > 3 && std::isspace(static_cast<unsigned char>(t[3]))) t = t.substr(4);
    std::string out;
    for (char c : t)
        if (std::isalnum(static_cast<unsigned char>(c))) out += c;
    return out;
}

std::string artistOf(const std::string& albumArtist, const std::string& artists) {
    static const std::set<std::string> various{"various artists", "various", "va", "unknown artist", "unknown", "soundtrack"};
    std::string name = albumArtist;
    if (name.find_first_not_of(" \t") == std::string::npos) name = artists.substr(0, artists.find(", "));
    const size_t a = name.find_first_not_of(" \t"), b = name.find_last_not_of(" \t");
    name = a == std::string::npos ? "" : name.substr(a, b - a + 1);
    if (name.empty() || various.count(lower(name))) return {};
    return name;
}

bool Artist::known() const { return fans && *fans > 0 ? *fans >= kMinFans : albums >= 2 && songs >= 10; }

long long Artist::weight() const { return fans && *fans > 0 ? *fans : songs * 1500LL; }

bool Artist::plays(const std::string& family) const {
    if (!families.empty()) return std::find(families.begin(), families.end(), family) != families.end();
    auto it = familySongs.find(family);
    const int n = it == familySongs.end() ? 0 : it->second;
    return n >= 3 && n >= songs * kMinShare;
}

std::string Artist::mainFamily() const {
    if (!families.empty()) return families.front();
    std::string best;
    int n = 0;
    for (const auto& [f, c] : familySongs)
        if (c > n || (c == n && f < best)) best = f, n = c;
    return best;
}

std::vector<Artist> artists(const std::vector<Song>& songs, const std::unordered_map<std::string, int>& fans,
                            const std::unordered_map<std::string, std::map<std::string, double>>& priors) {
    struct Acc {
        std::string name;
        int songs = 0;
        std::map<std::string, int> albums, families;
    };
    std::map<std::string, Acc> acc;
    for (const auto& s : songs) {
        if (s.artist.empty()) continue;
        std::string key = normName(s.artist);
        if (key.empty()) key = lower(s.artist);
        Acc& a = acc[key];
        if (a.name.empty()) a.name = s.artist;
        a.songs++;
        a.albums[s.albumId]++;
        for (const auto& f : s.families) a.families[f]++;
    }
    std::vector<Artist> out;
    out.reserve(acc.size());
    for (auto& [key, a] : acc) {
        Artist r;
        r.name = a.name;
        r.key = key;
        r.songs = a.songs;
        r.albums = static_cast<int>(a.albums.size());
        if (auto it = fans.find(key); it != fans.end()) r.fans = it->second;
        for (const auto& [f, n] : a.families) r.familySongs[f] = n;
        int most = 0;
        for (const auto& [id, n] : a.albums)
            if (n > most) most = n, r.albumId = id;
        // Their main family, and another only when it's nearly as strong (80%).
        if (auto p = priors.find(key); p != priors.end() && !p->second.empty()) {
            std::vector<std::pair<std::string, double>> ranked(p->second.begin(), p->second.end());
            std::stable_sort(ranked.begin(), ranked.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
            for (const auto& [f, v] : ranked)
                if (r.families.empty() || v >= ranked.front().second * 0.8) r.families.push_back(f);
        }
        out.push_back(std::move(r));
    }
    return out;
}

namespace {
std::vector<const Artist*> knownIn(const std::vector<Artist>& artists, const std::string& family) {
    std::vector<const Artist*> v;
    for (const auto& a : artists)
        if (a.known() && a.plays(family)) v.push_back(&a);
    std::stable_sort(v.begin(), v.end(), [](const Artist* x, const Artist* y) { return x->weight() > y->weight(); });
    return v;
}
} // namespace

std::vector<GenreChoice> genreChoices(const std::vector<Artist>& artists, size_t minArtists) {
    std::vector<GenreChoice> out;
    for (const auto& f : genres::all()) {
        auto inIt = knownIn(artists, f.id);
        if (inIt.size() < minArtists) continue;
        GenreChoice c{f.id, 0, std::move(inIt)};
        for (const auto& a : artists)
            if (auto it = a.familySongs.find(f.id); it != a.familySongs.end()) c.songs += it->second;
        out.push_back(std::move(c));
    }
    std::stable_sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.songs > b.songs; });
    return out;
}

std::vector<const Artist*> artistChoices(const std::vector<Artist>& artists, const std::vector<std::string>& genres,
                                         size_t limit) {
    std::vector<std::vector<const Artist*>> lists;
    for (const auto& g : genres) lists.push_back(knownIn(artists, g));
    std::vector<const Artist*> out;
    std::set<std::string> seen;
    for (size_t i = 0; out.size() < limit; i++) {
        std::vector<const Artist*> round;
        for (const auto& l : lists)
            if (i < l.size()) round.push_back(l[i]);
        if (round.empty()) break;
        std::stable_sort(round.begin(), round.end(), [](const Artist* x, const Artist* y) { return x->weight() > y->weight(); });
        for (const Artist* a : round)
            if (out.size() < limit && seen.insert(a->key).second) out.push_back(a);
    }
    return out;
}

std::vector<const Artist*> searchArtists(const std::vector<Artist>& artists, const std::string& query, size_t limit) {
    const std::string q = normName(query);
    std::vector<const Artist*> out;
    if (q.empty()) return out;
    for (const auto& a : artists)
        if (a.known() && a.key.find(q) != std::string::npos) out.push_back(&a);
    std::stable_sort(out.begin(), out.end(), [&](const Artist* x, const Artist* y) {
        const bool xs = x->key.rfind(q, 0) == 0, ys = y->key.rfind(q, 0) == 0;
        if (xs != ys) return xs;
        return x->weight() > y->weight();
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

std::vector<const Artist*> topArtists(const std::vector<Artist>& artists, size_t limit) {
    std::vector<const Artist*> out;
    for (const auto& a : artists)
        if (a.known()) out.push_back(&a);
    std::stable_sort(out.begin(), out.end(), [](const Artist* x, const Artist* y) { return x->weight() > y->weight(); });
    if (out.size() > limit) out.resize(limit);
    return out;
}

} // namespace finstack::taste_picker
