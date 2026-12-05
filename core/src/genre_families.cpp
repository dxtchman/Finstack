#include "genre_families.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <mutex>

namespace finstack::genres {

const std::vector<Family>& all() {
    static const std::vector<Family> list = {
        {"hiphop", "Hip-Hop & Rap", 0xFF232526, 0xFFE52D27, {"hip hop", "hip-hop", "hiphop", "rap", "trap", "drill", "grime", "boom bap", "dirty south", "crunk", "horrorcore"}},
        {"pop", "Pop", 0xFFFF5F6D, 0xFFFFC371, {"pop", "electropop", "synthpop", "synth-pop", "k-pop", "kpop", "j-pop", "europop", "country pop"}},
        {"rock", "Rock", 0xFF603813, 0xFFB29F94, {"rock", "grunge", "post-grunge", "shoegaze", "britpop", "rock and roll", "rock n roll", "blues rock", "rockabilly", "surf"}},
        {"alternative", "Alternative", 0xFF4B6CB7, 0xFF182848, {"alternative", "alternative rock", "alt rock", "alt-rock", "alternative metal", "grunge", "post-grunge", "nu metal", "rap rock"}},
        {"indie", "Indie", 0xFF56AB2F, 0xFFA8E063, {"indie", "indie rock", "indie pop", "indie folk", "indietronica", "indie electronic", "bedroom pop", "dream pop"}},
        {"metal", "Metal", 0xFF141414, 0xFF8E0E00, {"metal", "metalcore", "deathcore", "djent", "post-hardcore", "screamo", "grindcore", "nu metal", "alternative metal"}},
        {"punk", "Punk & Emo", 0xFFED213A, 0xFF93291E, {"punk", "pop punk", "punk rock", "emo", "skate punk", "post-punk", "pop-punk", "easycore"}},
        {"electronic", "Electronic & Dance", 0xFF8E2DE2, 0xFF4A00E0, {"electronic", "electronica", "edm", "electro", "dance", "idm", "big room", "electroclash", "breakbeat", "breaks", "uk garage", "garage", "glitch", "glitch hop", "complextro", "synthwave", "club"}},
        {"bass", "Dubstep & Bass", 0xFF00B09B, 0xFF96C93D, {"dubstep", "brostep", "riddim", "bass music", "future bass", "melodic bass", "tearout", "wonky", "midtempo bass", "melodic dubstep", "trap edm", "hybrid trap", "drumstep", "deathstep", "colour bass", "color bass"}},
        {"dnb", "Drum & Bass", 0xFFFC466B, 0xFF3F5EFB, {"drum and bass", "drum n bass", "drum'n'bass", "drumnbass", "dnb", "d and b", "liquid funk", "jungle", "neurofunk", "jump up"}},
        {"house", "House", 0xFFF953C6, 0xFFB91D73, {"house"}},
        {"trance", "Trance", 0xFF00C6FF, 0xFF0072FF, {"trance", "psytrance", "psy-trance", "goa"}},
        {"techno", "Techno", 0xFF2C3E50, 0xFF4CA1AF, {"techno", "minimal techno", "minimal"}},
        {"hardstyle", "Hardstyle", 0xFFCB2D3E, 0xFFEF473A, {"hardstyle", "rawstyle", "hard dance", "hardcore techno", "gabber", "frenchcore"}},
        {"rnb", "R&B", 0xFF6A3093, 0xFFA044FF, {"r and b", "r&b", "rnb", "rhythm and blues", "neo soul", "neo-soul", "contemporary r&b", "contemporary r and b", "alternative r and b", "hip hop soul", "trap soul", "new jack swing"}},
        {"soul", "Soul & Funk", 0xFFF7971E, 0xFFFFD200, {"soul", "funk", "disco", "motown", "boogie", "nu-disco", "nu disco"}},
        {"country", "Country", 0xFFB79891, 0xFF94716B, {"country", "americana", "bluegrass", "country pop", "country rock", "outlaw country", "honky tonk"}},
        {"folk", "Folk & Acoustic", 0xFF5A3F37, 0xFF2C7744, {"folk", "acoustic", "singer-songwriter", "singer songwriter", "folk rock", "indie folk"}},
        {"chill", "Chill & Lo-fi", 0xFF3A7BD5, 0xFF00D2FF, {"lo-fi", "lofi", "lo fi", "chillhop", "chillout", "chill", "downtempo", "trip hop", "trip-hop", "ambient", "chillwave", "chillstep"}},
        {"jazz", "Jazz", 0xFF3E5151, 0xFFDECBA4, {"jazz", "bebop", "swing", "big band", "jazz fusion", "acid jazz"}},
        {"blues", "Blues", 0xFF1E3C72, 0xFF2A5298, {"blues", "delta blues", "chicago blues", "electric blues"}},
        {"classical", "Classical", 0xFF614385, 0xFF516395, {"classical", "orchestral", "baroque", "opera", "symphony", "modern classical", "neoclassical", "contemporary classical"}},
        {"soundtrack", "Soundtracks", 0xFF16222A, 0xFF3A6073, {"soundtrack", "score", "film score", "video game music", "game", "anime", "musical", "show tunes"}},
        {"reggae", "Reggae", 0xFF11998E, 0xFF38EF7D, {"reggae", "ska", "dancehall", "roots reggae", "dub"}},
        {"latin", "Latin", 0xFFFF416C, 0xFFFF4B2B, {"latin", "reggaeton", "salsa", "bachata", "cumbia", "latin pop", "latin trap", "urbano latino", "regional mexican"}},
        {"christian", "Christian & Gospel", 0xFF8360C3, 0xFF2EBF91, {"christian", "gospel", "worship", "ccm", "christian rock", "christian rap"}},
    };
    return list;
}

const Family* family(const std::string& id) {
    for (const auto& f : all())
        if (f.id == id) return &f;
    return nullptr;
}

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

void replaceAll(std::string& s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) a++;
    while (b > a && isSpace(s[b - 1])) b--;
    return s.substr(a, b - a);
}

bool endsWith(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

const std::set<std::string>& broad() {
    static const std::set<std::string> s{"electronic", "electronica", "dance", "edm", "rock", "pop", "alternative", "indie", "club"};
    return s;
}
const std::set<std::string>& descriptive() {
    static const std::set<std::string> s{"singer-songwriter", "singer songwriter", "acoustic", "chill"};
    return s;
}

// How much one tag says about a song, out of the count tags it has.
double weight(const std::string& tag, size_t count) {
    const std::string t = normTag(tag);
    double w = descriptive().count(t) ? 0.5
               : broad().count(t)     ? 0.6
               : (t.find(' ') != std::string::npos || t.find('-') != std::string::npos) ? 1.25
                                                                                       : 1.0;
    return count > 6 ? w * 6.0 / static_cast<double>(count) : w;
}

// How strongly a song's own tags point at each family (adding up to 1), or empty when they don't.
std::map<std::string, double> ownScores(const std::string& field) {
    const auto tags = splitTags(field);
    std::map<std::string, double> out;
    for (const auto& tag : tags) {
        const auto fams = ofTag(tag);
        if (fams.empty()) continue;
        const double w = weight(tag, tags.size()) / static_cast<double>(fams.size());
        for (const auto& f : fams) out[f] += w;
    }
    double total = 0;
    for (const auto& [f, v] : out) total += v;
    if (total <= 0) return {};
    for (auto& [f, v] : out) v /= total;
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::string normTag(const std::string& tag) {
    std::string t = lower(tag);
    std::replace(t.begin(), t.end(), '_', ' ');
    replaceAll(t, " & ", " and ");
    replaceAll(t, " n' ", " n ");
    t = trim(t);
    std::string out;
    out.reserve(t.size());
    bool prev = false;
    for (char c : t) {
        if (isSpace(c)) {
            if (!prev) out += ' ';
            prev = true;
        } else {
            out += c;
            prev = false;
        }
    }
    return out;
}

std::vector<std::string> splitTags(const std::string& field) {
    std::vector<std::string> out;
    std::string cur;
    const auto flush = [&] {
        std::string t = trim(cur);
        if (!t.empty()) out.push_back(std::move(t));
        cur.clear();
    };
    for (char c : field) {
        if (c == '|' || c == ';' || c == '/' || c == ',') flush();
        else cur += c;
    }
    flush();
    return out;
}

std::set<std::string> ofTag(const std::string& tag) {
    const std::string t = normTag(tag);
    if (t.empty()) return {};
    static std::mutex lock;
    static std::unordered_map<std::string, std::set<std::string>> cache;
    {
        std::lock_guard<std::mutex> g(lock);
        if (auto it = cache.find(t); it != cache.end()) return it->second;
    }
    std::set<std::string> out;
    for (const auto& f : all())
        if (std::find(f.words.begin(), f.words.end(), t) != f.words.end()) out.insert(f.id);
    if (out.empty()) {
        size_t bestLen = 0;
        for (const auto& f : all())
            for (const auto& w : f.words) {
                if (!endsWith(t, " " + w) && !endsWith(t, "-" + w)) continue;
                if (w.size() > bestLen) bestLen = w.size(), out.clear(), out.insert(f.id);
                else if (w.size() == bestLen) out.insert(f.id);
            }
    }
    std::lock_guard<std::mutex> g(lock);
    if (cache.size() > 20000) cache.clear();
    cache[t] = out;
    return out;
}

std::map<std::string, double> sharesOf(const std::vector<std::pair<std::string, double>>& tags) {
    std::map<std::string, double> out;
    for (const auto& [tag, weight] : tags) {
        const auto fams = ofTag(tag);
        if (fams.empty() || weight <= 0) continue;
        for (const auto& f : fams) out[f] += weight / static_cast<double>(fams.size());
    }
    double total = 0;
    for (const auto& [f, v] : out) total += v;
    if (total <= 0) return {};
    for (auto& [f, v] : out) v /= total;
    return out;
}

std::unordered_map<std::string, std::vector<std::pair<std::string, double>>> classify(const std::vector<SongTags>& songs,
                                                                                      const Priors& priors) {
    std::unordered_map<std::string, const std::map<std::string, double>*> own;
    std::unordered_map<std::string, std::map<std::string, double>> byField, artist;
    own.reserve(songs.size());
    for (const auto& s : songs) {
        auto it = byField.find(s.field);
        if (it == byField.end()) it = byField.emplace(s.field, ownScores(s.field)).first;
        own[s.key] = &it->second;
        if (it->second.empty()) continue;
        auto& m = artist[lower(s.artist)];
        for (const auto& [f, v] : it->second) m[f] += v;
    }
    for (auto& [a, m] : artist) {
        double total = 0;
        for (const auto& [f, v] : m) total += v;
        for (auto& [f, v] : m) v /= total;
    }
    std::unordered_map<std::string, std::vector<std::pair<std::string, double>>> out;
    out.reserve(songs.size());
    for (const auto& s : songs) {
        std::map<std::string, double> score = *own[s.key];
        if (auto p = priors.find(lower(s.artist)); p != priors.end() && !p->second.empty()) {
            for (const auto& [f, v] : p->second) score[f] += v * 1.5;
        } else if (auto it = artist.find(lower(s.artist)); it != artist.end()) {
            for (const auto& [f, v] : it->second) score[f] += v * 0.8;
        }
        std::vector<std::pair<std::string, double>> ranked(score.begin(), score.end());
        std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        out[s.key] = std::move(ranked);
    }
    return out;
}

std::vector<std::string> familiesOf(const std::vector<std::pair<std::string, double>>& ranked) {
    std::vector<std::string> out;
    if (ranked.empty()) return out;
    const double top = ranked.front().second;
    for (size_t i = 0; i < ranked.size() && i < 3; i++)
        if (i == 0 || ranked[i].second >= top * 0.6) out.push_back(ranked[i].first);
    return out;
}

std::string colour(uint32_t argb) {
    char buf[12];
    std::snprintf(buf, sizeof buf, "#%08x", argb);
    return buf;
}

} // namespace finstack::genres
