// The sound map and what's made from it (sonic radio, Sonic Adventure, smooth ordering, likeness), and the radio
// modes, as the Sonica app has them (its shared Sonic.kt and Radio.kt). The sums are done in the same order and
// with the same float/double types as the app, so scores match it.
#include "sonic.hpp"

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_set>

namespace finstack::sonic {
namespace {

// ---------------------------------------------------------------- text

// One code point from UTF-8 at s[i], moving i past it; broken bytes come out as U+FFFD one at a time.
char32_t decodeAt(std::string_view s, size_t& i) {
    const auto b0 = static_cast<unsigned char>(s[i]);
    if (b0 < 0x80) {
        i++;
        return b0;
    }
    size_t len = 0;
    if (b0 >= 0xC2 && b0 <= 0xDF) len = 2;
    else if (b0 >= 0xE0 && b0 <= 0xEF) len = 3;
    else if (b0 >= 0xF0 && b0 <= 0xF4) len = 4;
    if (len == 0 || i + len > s.size()) {
        i++;
        return 0xFFFD;
    }
    char32_t c = b0 & (len == 2 ? 0x1F : len == 3 ? 0x0F : 0x07);
    for (size_t k = 1; k < len; k++) {
        const auto b = static_cast<unsigned char>(s[i + k]);
        if ((b & 0xC0) != 0x80) {
            i++;
            return 0xFFFD;
        }
        c = (c << 6) | (b & 0x3F);
    }
    if ((len == 3 && c < 0x800) || (len == 4 && (c < 0x10000 || c > 0x10FFFF))) {
        i++;
        return 0xFFFD;
    }
    i += len;
    return c;
}

void encode(std::string& out, char32_t c) {
    if (c < 0x80) {
        out += static_cast<char>(c);
    } else if (c < 0x800) {
        out += static_cast<char>(0xC0 | (c >> 6));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += static_cast<char>(0xE0 | (c >> 12));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (c >> 18));
        out += static_cast<char>(0x80 | ((c >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((c >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (c & 0x3F));
    }
}

// Code points below U+10000 that aren't letters or digits (punctuation, symbols, combining marks, spaces), for the
// scripts music libraries mostly have. Everything else there counts as a letter. The app tests UTF-16 units, so
// nothing above U+FFFF is a letter to it (emoji become spaces); that is copied too.
constexpr std::pair<char32_t, char32_t> kNotLetters[] = {
    {0x02C2, 0x02C5}, {0x02D2, 0x02DF}, {0x02E5, 0x02EB}, {0x02ED, 0x02ED}, {0x02EF, 0x036F}, {0x0375, 0x0375},
    {0x037E, 0x037E}, {0x0384, 0x0385}, {0x0387, 0x0387}, {0x03F6, 0x03F6}, {0x0482, 0x0489}, {0x055A, 0x055F},
    {0x0589, 0x058F}, {0x0591, 0x05C7}, {0x05F3, 0x05F4}, {0x0600, 0x061F}, {0x064B, 0x065F}, {0x066A, 0x066D},
    {0x0670, 0x0670}, {0x06D4, 0x06D4}, {0x06D6, 0x06E4}, {0x06E7, 0x06ED}, {0x06FD, 0x06FE}, {0x0700, 0x070F},
    {0x0730, 0x074A}, {0x0900, 0x0903}, {0x093A, 0x093C}, {0x093E, 0x094F}, {0x0951, 0x0957}, {0x0962, 0x0965},
    {0x0970, 0x0970}, {0x0E31, 0x0E31}, {0x0E34, 0x0E3A}, {0x0E3F, 0x0E3F}, {0x0E47, 0x0E4F}, {0x0E5A, 0x0E5B},
    {0x1AB0, 0x1AFF}, {0x1DC0, 0x1DFF}, {0x1FBD, 0x1FBD}, {0x1FBF, 0x1FC1}, {0x1FCD, 0x1FCF}, {0x1FDD, 0x1FDF},
    {0x1FED, 0x1FEF}, {0x1FFD, 0x1FFE}, {0x2000, 0x2070}, {0x2072, 0x207E}, {0x2080, 0x208F}, {0x20A0, 0x20FF},
    {0x2100, 0x2101}, {0x2103, 0x2106}, {0x2108, 0x2109}, {0x2114, 0x2114}, {0x2116, 0x2118}, {0x211E, 0x2123},
    {0x2125, 0x2125}, {0x2127, 0x2127}, {0x2129, 0x2129}, {0x212E, 0x212E}, {0x213A, 0x213B}, {0x2140, 0x2144},
    {0x214A, 0x214D}, {0x214F, 0x2182}, {0x2185, 0x2BFF}, {0x2E00, 0x2FFF}, {0x3000, 0x3004}, {0x3007, 0x3030},
    {0x3036, 0x303A}, {0x303D, 0x303F}, {0x3099, 0x309C}, {0x30A0, 0x30A0}, {0x30FB, 0x30FB}, {0x3190, 0x319F},
    {0x31C0, 0x31EF}, {0x3200, 0x33FF}, {0x4DC0, 0x4DFF}, {0xA490, 0xA4C6}, {0xD800, 0xF8FF}, {0xFB29, 0xFB29},
    {0xFD3E, 0xFD3F}, {0xFDFC, 0xFDFD}, {0xFE00, 0xFE6F}, {0xFEFF, 0xFEFF}, {0xFF01, 0xFF0F}, {0xFF1A, 0xFF20},
    {0xFF3B, 0xFF40}, {0xFF5B, 0xFF65}, {0xFFE0, 0xFFEE}, {0xFFF0, 0xFFFF},
};

bool isLetterOrDigit(char32_t c) {
    if (c < 0x80) return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (c >= 0x10000) return false;
    if (c < 0xC0) return c == 0xAA || c == 0xB5 || c == 0xBA;
    if (c == 0xD7 || c == 0xF7) return false;
    const auto* end = std::end(kNotLetters);
    const auto* it = std::upper_bound(std::begin(kNotLetters), end, c,
                                      [](char32_t x, const std::pair<char32_t, char32_t>& r) { return x < r.first; });
    if (it == std::begin(kNotLetters)) return true;
    --it;
    return c > it->second;
}

bool isLetter(char32_t c) { return isLetterOrDigit(c) && !(c >= '0' && c <= '9'); }

// Lowercase for Latin, Greek, Cyrillic, Armenian and full-width letters, the scripts with case that libraries
// mostly have. (İ and Σ need their neighbours and are done in norm().)
char32_t lowerChar(char32_t c) {
    if (c < 0x80) return c >= 'A' && c <= 'Z' ? c + 32 : c;
    if (c < 0x100) return c >= 0xC0 && c <= 0xDE && c != 0xD7 ? c + 0x20 : c;
    if (c < 0x180) {
        if (c == 0x178) return 0xFF;
        if ((c <= 0x12F) || (c >= 0x132 && c <= 0x137) || (c >= 0x14A && c <= 0x177)) return c % 2 == 0 ? c + 1 : c;
        if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E)) return c % 2 == 1 ? c + 1 : c;
        return c;
    }
    if (c >= 0x1CD && c <= 0x1DC) return c % 2 == 1 ? c + 1 : c;
    if ((c >= 0x1DE && c <= 0x1EF) || (c >= 0x1F8 && c <= 0x21F) || (c >= 0x222 && c <= 0x233)) return c % 2 == 0 ? c + 1 : c;
    if (c == 0x386) return 0x3AC;
    if (c >= 0x388 && c <= 0x38A) return c + 0x25;
    if (c == 0x38C) return 0x3CC;
    if (c >= 0x38E && c <= 0x38F) return c + 0x3F;
    if (c >= 0x391 && c <= 0x3AB && c != 0x3A2) return c + 0x20;
    if (c >= 0x400 && c <= 0x40F) return c + 0x50;
    if (c >= 0x410 && c <= 0x42F) return c + 0x20;
    if ((c >= 0x460 && c <= 0x481) || (c >= 0x48A && c <= 0x4BF) || (c >= 0x4D0 && c <= 0x52F)) return c % 2 == 0 ? c + 1 : c;
    if (c == 0x4C0) return 0x4CF;
    if (c >= 0x4C1 && c <= 0x4CE) return c % 2 == 1 ? c + 1 : c;
    if (c >= 0x531 && c <= 0x556) return c + 0x30;
    if ((c >= 0x1E00 && c <= 0x1E95) || (c >= 0x1EA0 && c <= 0x1EFF)) return c % 2 == 0 ? c + 1 : c;
    if (c == 0x1E9E) return 0xDF;
    if (c >= 0xFF21 && c <= 0xFF3A) return c + 0x20;
    return c;
}

void replaceAll(std::string& s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

std::string trimSpaces(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) a++;
    while (b > a && isSpace(s[b - 1])) b--;
    return std::string(s.substr(a, b - a));
}

bool startsWith(std::string_view s, std::string_view prefix) { return s.substr(0, prefix.size()) == prefix; }

std::string_view before(std::string_view s, std::string_view sep) {
    const size_t at = s.find(sep);
    return at == std::string_view::npos ? s : s.substr(0, at);
}

// A song on the map, as radio and adventure go through them.
struct OnMap {
    const Song* song;
    int row;
    float score;
};

const Song* findSong(const std::vector<Song>& songs, const std::string& id) {
    for (const auto& s : songs)
        if (s.id == id) return &s;
    return nullptr;
}

// Varied picks from scored candidates: each next song is the best fit that doesn't sound too much like the ones
// already picked (so ten remixes of one song don't all come up), with no artist twice in a row (unless they're
// all that's left) and at most two per artist, plus one more for every ten picked.
std::vector<OnMap> pickVaried(const SoundMap& map, std::vector<OnMap> left, int size) {
    std::vector<OnMap> out;
    std::vector<std::string> artistOf;  // norm(mainArtist) of each candidate, worked out once
    artistOf.reserve(left.size());
    for (const auto& c : left) artistOf.push_back(norm(c.song->mainArtist()));
    std::unordered_map<std::string, int> perArtist;
    std::string lastArtist;
    bool haveLast = false;
    while (static_cast<int>(out.size()) < size && !left.empty()) {
        int best = -1;
        float bestScore = -1e9f;
        const int cap = 2 + static_cast<int>(out.size()) / 10;
        for (size_t i = 0; i < left.size(); i++) {
            const std::string& a = artistOf[i];
            if (haveLast && a == lastArtist && left.size() > 1) continue;
            if (auto it = perArtist.find(a); it != perArtist.end() && it->second >= cap) continue;
            float near = 0;
            for (size_t k = out.size() > 12 ? out.size() - 12 : 0; k < out.size(); k++)
                near = std::max(near, map.sim(left[i].row, out[k].row));
            // Near-copies (the same song again, a live take, a radio edit) are pushed well down. Songs from one
            // album are usually 90-95% alike, so only closer than that counts.
            const float s = left[i].score - 2.f * std::max(near - 0.97f, 0.f) * 10.f - 0.05f * near;
            if (s > bestScore) {
                bestScore = s;
                best = static_cast<int>(i);
            }
        }
        if (best < 0) break;
        out.push_back(left[static_cast<size_t>(best)]);
        lastArtist = artistOf[static_cast<size_t>(best)];
        haveLast = true;
        perArtist[lastArtist]++;
        left.erase(left.begin() + best);
        artistOf.erase(artistOf.begin() + best);
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------- songs

const std::string& Song::mainArtist() const {
    return std::all_of(albumArtist.begin(), albumArtist.end(), isSpace) ? artist : albumArtist;
}

std::string norm(std::string_view s) {
    std::string out;
    out.reserve(s.size());
    bool space = true;  // nothing written yet, so no leading space
    const auto put = [&](char32_t c) {
        if (c == 0x2019) c = '\'';
        if (c == '&' || c == '\'' || isLetterOrDigit(c)) {
            encode(out, c);
            space = false;
        } else if (!space) {
            out += ' ';
            space = true;
        }
    };
    if (std::all_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; })) {
        for (char c : s) put(lowerChar(static_cast<unsigned char>(c)));
    } else {
        std::vector<char32_t> cps;
        cps.reserve(s.size());
        for (size_t i = 0; i < s.size();) cps.push_back(decodeAt(s, i));
        for (size_t i = 0; i < cps.size(); i++) {
            const char32_t c = cps[i];
            if (c == 0x130) {  // İ lowercases to i and a combining dot, which isn't a letter
                put('i');
                put(0x307);
            } else if (c == 0x3A3) {  // Σ is ς at the end of a word, σ elsewhere
                const bool after = i > 0 && isLetter(cps[i - 1]);
                const bool more = i + 1 < cps.size() && isLetter(cps[i + 1]);
                put(after && !more ? 0x3C2 : 0x3C3);
            } else {
                put(lowerChar(c));
            }
        }
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

bool containsWords(std::string_view text, std::string_view phrase) {
    if (phrase.empty()) return false;
    for (size_t i = text.find(phrase); i != std::string_view::npos; i = text.find(phrase, i + 1)) {
        const bool startOk = i == 0 || text[i - 1] == ' ';
        const size_t end = i + phrase.size();
        const bool endOk = end == text.size() || text[end] == ' ';
        if (startOk && endOk) return true;
    }
    return false;
}

std::string songIdentity(std::string_view artist, std::string_view title) {
    std::string t(title);
    while (true) {
        const size_t s = t.find_first_of("([");
        if (s == std::string::npos) break;
        const size_t e = t.find_first_of(")]", s);
        // "(Part II)" is part of the name; "(live)", "(2011 remaster)", "(feat. ...)" aren't.
        const std::string inside = e == std::string::npos ? std::string() : norm(std::string_view(t).substr(s + 1, e - s - 1));
        const std::string keep = startsWith(inside, "part ") || startsWith(inside, "pt ") ? " " + inside + " " : " ";
        t = e == std::string::npos ? t.substr(0, s) : t.substr(0, s) + keep + t.substr(e + 1);
    }
    std::string_view cut = t;
    cut = before(before(before(cut, " - "), " feat"), " ft.");
    std::string n = " " + norm(cut) + " ";
    replaceAll(n, " part ", " pt ");
    replaceAll(n, " pt ii ", " pt 2 ");
    replaceAll(n, " pt iii ", " pt 3 ");
    replaceAll(n, " pt i ", " pt 1 ");
    replaceAll(n, " ii ", " 2 ");
    replaceAll(n, " iii ", " 3 ");
    // The first of several credited artists: up to the first ", ", " & " or " feat".
    size_t end = artist.size();
    for (std::string_view sep : {", ", " & ", " feat"}) end = std::min(end, artist.find(sep));
    return norm(artist.substr(0, end)) + "|" + trimSpaces(n);
}

std::string identity(const Song& s) { return songIdentity(s.mainArtist(), s.title); }

const std::vector<std::string>& talkWords() {
    static const std::vector<std::string> w = {"skit", "track by track", "commentary", "voice memo", "interview",
                                               "acappella", "a cappella", "acapella", "spoken word", "speech"};
    return w;
}

bool isTalk(const Song& s) {
    const std::string t = norm(s.title);
    return std::any_of(talkWords().begin(), talkWords().end(), [&](const std::string& w) { return containsWords(t, w); });
}

std::vector<const Song*> distinctSongs(const std::vector<const Song*>& list) {
    std::unordered_set<std::string> seen;
    std::vector<const Song*> out;
    for (const Song* s : list)
        if (seen.insert(identity(*s)).second) out.push_back(s);
    return out;
}

size_t u16len(std::string_view s) {
    size_t n = 0;
    for (size_t i = 0; i < s.size();) n += decodeAt(s, i) >= 0x10000 ? 2 : 1;
    return n;
}

// ---------------------------------------------------------------- random numbers

double Random::nextDouble() {
    const uint32_t a = static_cast<uint32_t>(gen_()) >> 5;
    const uint32_t b = static_cast<uint32_t>(gen_()) >> 6;
    return (a * 67108864.0 + b) / 9007199254740992.0;
}

float Random::nextFloat() { return static_cast<float>(static_cast<uint32_t>(gen_()) >> 8) / 16777216.0f; }

int Random::nextInt(int bound) {
    if (bound <= 1) return 0;
    const auto n = static_cast<uint32_t>(bound);
    const uint32_t limit = UINT32_MAX - UINT32_MAX % n;  // so every value is equally likely
    uint32_t x;
    do x = static_cast<uint32_t>(gen_());
    while (x >= limit);
    return static_cast<int>(x % n);
}

// ---------------------------------------------------------------- the sound map

struct SoundMap::Cache {
    std::mutex mutex;
    std::unordered_map<std::string, std::vector<float>> tagZ;
};

SoundMap::SoundMap() : cache_(std::make_unique<Cache>()) {}
SoundMap::SoundMap(SoundMap&&) noexcept = default;
SoundMap& SoundMap::operator=(SoundMap&&) noexcept = default;
SoundMap::~SoundMap() = default;

std::optional<SoundMap> SoundMap::parse(std::string_view b) {
    if (b.size() < 20 || b.substr(0, 4) != "JWS1") return std::nullopt;
    size_t p = 4;
    const auto u8at = [&](size_t at) { return static_cast<uint32_t>(static_cast<unsigned char>(b[at])); };
    const auto i32 = [&] {
        const uint32_t v = u8at(p) | u8at(p + 1) << 8 | u8at(p + 2) << 16 | u8at(p + 3) << 24;
        p += 4;
        return static_cast<int32_t>(v);
    };
    const auto f32 = [&] {
        const auto bits = static_cast<uint32_t>(i32());
        float f;
        std::memcpy(&f, &bits, sizeof f);
        return f;
    };
    const int32_t version = i32();
    const int32_t count = i32();
    const int32_t dim = i32();
    const int32_t tagCount = i32();
    if (version != 1 || count < 0 || dim < 1 || dim > 4096) return std::nullopt;

    SoundMap m;
    m.dim_ = dim;
    const auto d = static_cast<size_t>(dim);
    for (int32_t t = 0; t < tagCount; t++) {
        if (p + 2 > b.size()) return std::nullopt;
        const size_t n = u8at(p) | u8at(p + 1) << 8;
        p += 2;
        if (p + n + d * 4 > b.size()) return std::nullopt;
        std::string name(b.substr(p, n));
        p += n;
        std::vector<float> v(d);
        for (auto& x : v) x = f32();
        // A name twice: the later point, in the first one's place (as the app's map keeps it).
        const auto it = std::find(m.tagNames_.begin(), m.tagNames_.end(), name);
        if (it != m.tagNames_.end()) {
            m.tagPoints_[static_cast<size_t>(it - m.tagNames_.begin())] = std::move(v);
        } else {
            m.tagNames_.push_back(std::move(name));
            m.tagPoints_.push_back(std::move(v));
        }
    }
    const auto rows = static_cast<size_t>(count);
    if (static_cast<uint64_t>(b.size()) < p + static_cast<uint64_t>(rows) * (20 + d)) return std::nullopt;

    static constexpr char kHex[] = "0123456789abcdef";
    m.rows_.reserve(rows);
    m.q_.resize(rows * d);
    m.scales_.resize(rows);
    std::string id(32, '0');
    for (size_t r = 0; r < rows; r++) {
        for (size_t k = 0; k < 16; k++) {
            const uint32_t x = u8at(p + k);
            id[k * 2] = kHex[x >> 4];
            id[k * 2 + 1] = kHex[x & 15];
        }
        p += 16;
        m.rows_[id] = static_cast<int>(r);  // an id twice: the later row
        m.scales_[r] = f32();
        std::memcpy(m.q_.data() + r * d, b.data() + p, d);
        p += d;
    }
    return m;
}

int SoundMap::row(std::string_view id) const {
    if (auto it = rows_.find(std::string(id)); it != rows_.end()) return it->second;
    if (startsWith(id, "jf:")) id.remove_prefix(3);
    std::string k;
    k.reserve(32);
    for (char c : id) {
        if (c == '-') continue;
        k += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
    }
    if (k.size() != 32) return -1;
    auto it = rows_.find(k);
    return it == rows_.end() ? -1 : it->second;
}

float SoundMap::dot(int r, const std::vector<float>& v) const {
    float s = 0;
    const size_t o = static_cast<size_t>(r) * static_cast<size_t>(dim_);
    const size_t n = std::min(static_cast<size_t>(dim_), v.size());
    for (size_t i = 0; i < n; i++) s += static_cast<float>(q_[o + i]) * v[i];
    return s * scales_[static_cast<size_t>(r)];
}

float SoundMap::sim(int a, int b) const {
    int s = 0;
    const size_t d = static_cast<size_t>(dim_);
    const int8_t* qa = q_.data() + static_cast<size_t>(a) * d;
    const int8_t* qb = q_.data() + static_cast<size_t>(b) * d;
    for (size_t i = 0; i < d; i++) s += qa[i] * qb[i];
    return static_cast<float>(s) * scales_[static_cast<size_t>(a)] * scales_[static_cast<size_t>(b)];
}

std::vector<float> SoundMap::vector(int r) const {
    const size_t d = static_cast<size_t>(dim_);
    const size_t o = static_cast<size_t>(r) * d;
    const float sc = scales_[static_cast<size_t>(r)];
    std::vector<float> out(d);
    for (size_t i = 0; i < d; i++) out[i] = static_cast<float>(q_[o + i]) * sc;
    return out;
}

std::vector<float> SoundMap::zScores(const std::vector<float>& v) const {
    const int n = size();
    std::vector<float> out(static_cast<size_t>(n));
    double sum = 0;
    for (int r = 0; r < n; r++) {
        const float d = dot(r, v);
        out[static_cast<size_t>(r)] = d;
        sum += d;
    }
    const double mean = sum / std::max(n, 1);
    double sq = 0;
    for (float x : out) {
        const double d = x - mean;
        sq += d * d;
    }
    const double sd = std::max(std::sqrt(sq / std::max(n, 1)), 1e-6);
    for (auto& x : out) x = static_cast<float>((x - mean) / sd);
    return out;
}

const std::vector<float>* SoundMap::tag(const std::string& name) const {
    const auto it = std::find(tagNames_.begin(), tagNames_.end(), name);
    return it == tagNames_.end() ? nullptr : &tagPoints_[static_cast<size_t>(it - tagNames_.begin())];
}

const std::vector<float>* SoundMap::tagScores(const std::string& name) const {
    const std::vector<float>* point = tag(name);
    if (!point) return nullptr;
    {
        std::lock_guard lock(cache_->mutex);
        if (auto it = cache_->tagZ.find(name); it != cache_->tagZ.end()) return &it->second;
    }
    std::vector<float> z = zScores(*point);  // outside the lock: it takes a moment on a big library
    std::lock_guard lock(cache_->mutex);
    return &cache_->tagZ.try_emplace(name, std::move(z)).first->second;
}

std::vector<float> SoundMap::normalize(const std::vector<float>& v) {
    float s = 0;
    for (float x : v) s += x * x;
    const float n = std::max(std::sqrt(s), 1e-9f);
    std::vector<float> out(v.size());
    for (size_t i = 0; i < v.size(); i++) out[i] = v[i] / n;
    return out;
}

std::optional<std::vector<float>> SoundMap::average(const std::vector<std::vector<float>>& vs, const std::vector<float>& weights) {
    if (vs.empty()) return std::nullopt;
    std::vector<float> out(vs[0].size(), 0.f);
    for (size_t i = 0; i < vs.size(); i++) {
        const float w = i < weights.size() ? weights[i] : 1.f;
        const size_t n = std::min(out.size(), vs[i].size());
        for (size_t k = 0; k < n; k++) out[k] += vs[i][k] * w;
    }
    return normalize(out);
}

// ---------------------------------------------------------------- Sonic

std::vector<std::string> radio(const SoundMap& map, const std::vector<Song>& songs, const std::vector<std::string>& seeds,
                               const std::set<std::string>& avoid, int size, uint32_t seed) {
    if (size <= 0) return {};
    std::vector<int> seedRows;
    for (const auto& k : seeds)
        if (const int r = map.row(k); r >= 0) seedRows.push_back(r);
    if (seedRows.empty()) return {};
    // The later seeds count more: weights from 1 up to nearly 2.
    std::vector<std::vector<float>> points;
    std::vector<float> weights;
    for (size_t i = 0; i < seedRows.size(); i++) {
        points.push_back(map.vector(seedRows[i]));
        weights.push_back(1.f + static_cast<float>(i) / static_cast<float>(seedRows.size()));
    }
    const auto center = SoundMap::average(points, weights);
    if (!center) return {};

    const std::set<std::string> seedSet(seeds.begin(), seeds.end());
    std::unordered_set<std::string> seedIdentities;
    for (const auto& s : songs)
        if (seedSet.count(s.id)) seedIdentities.insert(identity(s));
    Random r(seed);
    // Other copies of the seeds (live versions, the compilation copy) don't count as "songs like it".
    std::vector<const Song*> pool;
    for (const auto& s : songs)
        if (!avoid.count(s.id) && !seedSet.count(s.id) && !seedIdentities.count(identity(s)) && !isTalk(s)) pool.push_back(&s);
    std::vector<OnMap> cands;
    for (const Song* s : distinctSongs(pool)) {
        const int row = map.row(s->id);
        if (row >= 0) cands.push_back({s, row, map.dot(row, *center) + r.nextFloat() * 0.015f});
    }
    std::stable_sort(cands.begin(), cands.end(), [](const OnMap& a, const OnMap& b) { return a.score > b.score; });
    if (cands.size() > static_cast<size_t>(size) * 5) cands.resize(static_cast<size_t>(size) * 5);

    const std::vector<OnMap> picked = pickVaried(map, std::move(cands), size);
    std::unordered_map<std::string, std::string> artist;
    std::vector<std::string> ids;
    for (const auto& c : picked) {
        ids.push_back(c.song->id);
        artist.emplace(c.song->id, norm(c.song->mainArtist()));
    }
    return separate(flow(map, ids, seeds.back()), [&](const std::string& id) {
        const auto it = artist.find(id);
        return it == artist.end() ? id : it->second;
    });
}

std::vector<std::string> separate(std::vector<std::string> out, const std::function<std::string(const std::string&)>& artistOf) {
    for (size_t i = 1; i < out.size(); i++) {
        const std::string prev = artistOf(out[i - 1]);
        if (artistOf(out[i]) != prev) continue;
        size_t j = i + 1;
        while (j < out.size() && artistOf(out[j]) == prev) j++;
        if (j >= out.size()) continue;
        std::string moved = std::move(out[j]);
        out.erase(out.begin() + static_cast<std::ptrdiff_t>(j));
        out.insert(out.begin() + static_cast<std::ptrdiff_t>(i), std::move(moved));
    }
    return out;
}

std::vector<std::string> adventure(const SoundMap& map, const std::vector<Song>& songs, const std::string& from,
                                   const std::string& to, int steps, const std::set<std::string>& avoid) {
    const int ra = map.row(from);
    const int rb = map.row(to);
    if (ra < 0 || rb < 0 || from == to) return {};
    const std::vector<float> a = map.vector(ra);
    const std::vector<float> b = map.vector(rb);
    const float gap = 1.f - map.sim(ra, rb);
    const int n = steps > 0 ? steps : std::clamp(static_cast<int>(std::floor(gap * 40.f + 0.5f)), 6, 24);

    // No other copies of the first and last song on the way, and no song twice.
    std::unordered_set<std::string> ends;
    for (const auto& s : songs)
        if (s.id == from || s.id == to) ends.insert(identity(s));
    std::vector<const Song*> candidates;
    for (const auto& s : songs)
        if (s.id != from && s.id != to && !avoid.count(s.id) && !ends.count(identity(s)) && !isTalk(s)) candidates.push_back(&s);
    std::vector<OnMap> pool;
    std::vector<std::string> poolArtist;
    for (const Song* s : distinctSongs(candidates)) {
        if (const int row = map.row(s->id); row >= 0) {
            pool.push_back({s, row, 0.f});
            poolArtist.push_back(norm(s->mainArtist()));
        }
    }

    std::vector<bool> used(pool.size(), false);
    std::vector<std::string> out{from};
    int prevRow = ra;
    const Song* first = findSong(songs, from);
    const Song* last = findSong(songs, to);
    std::string prevArtist = norm(first ? first->mainArtist() : std::string());
    const std::string endArtist = norm(last ? last->mainArtist() : std::string());
    for (int i = 1; i < n; i++) {
        const float t = static_cast<float>(i) / static_cast<float>(n);
        std::vector<float> mix(a.size());
        for (size_t k = 0; k < a.size(); k++) mix[k] = a[k] * (1 - t) + b[k] * t;
        const std::vector<float> target = SoundMap::normalize(mix);
        int best = -1;
        float bestScore = -1e9f;
        for (size_t c = 0; c < pool.size(); c++) {
            if (used[c]) continue;
            float s = 0.75f * map.dot(pool[c].row, target) + 0.25f * map.sim(pool[c].row, prevRow);
            if (poolArtist[c] == prevArtist) s -= 0.06f;
            if (poolArtist[c] == endArtist && i < n - 1) s -= 0.03f;
            if (s > bestScore) {
                bestScore = s;
                best = static_cast<int>(c);
            }
        }
        if (best < 0) break;
        const auto pick = static_cast<size_t>(best);
        used[pick] = true;
        out.push_back(pool[pick].song->id);
        prevRow = pool[pick].row;
        prevArtist = poolArtist[pick];
    }
    out.push_back(to);
    return out;
}

std::vector<std::string> flow(const SoundMap& map, const std::vector<std::string>& ids, const std::string& after) {
    std::vector<std::pair<std::string, int>> on;
    std::vector<std::string> off;
    for (const auto& k : ids) {
        if (const int r = map.row(k); r >= 0) on.emplace_back(k, r);
        else off.push_back(k);
    }
    if (on.size() < 3) return ids;
    std::vector<std::string> out;
    int cur = after.empty() ? -1 : map.row(after);
    if (cur < 0) {
        out.push_back(on.front().first);
        cur = on.front().second;
        on.erase(on.begin());
    }
    while (!on.empty()) {
        size_t best = 0;
        float bestSim = map.sim(cur, on[0].second);
        for (size_t i = 1; i < on.size(); i++) {
            const float s = map.sim(cur, on[i].second);
            if (s > bestSim) {  // the first of equals, as the app's maxBy
                bestSim = s;
                best = i;
            }
        }
        out.push_back(on[best].first);
        cur = on[best].second;
        on.erase(on.begin() + static_cast<std::ptrdiff_t>(best));
    }
    out.insert(out.end(), off.begin(), off.end());
    return out;
}

std::optional<int> likeness(const SoundMap& map, const std::string& a, const std::string& b) {
    const int ra = map.row(a);
    const int rb = map.row(b);
    if (ra < 0 || rb < 0) return std::nullopt;
    return static_cast<int>(std::floor(std::clamp(map.sim(ra, rb), 0.f, 1.f) * 100 + 0.5f));
}

// ---------------------------------------------------------------- radio modes

const std::vector<RadioMode>& radioModes() {
    static const std::vector<RadioMode> modes = {
        {"sonic", "Sonic", "Adds songs that sound like the ones playing, from your PC's sound map"},
        {"similar", "Similar", "Adds songs like the ones you queued up"},
        {"continuous", "Continuous", "Adds songs like the one playing now"},
        {"album", "Album mix", "Adds whole albums similar to this one"},
        {"reshuffle", "Reshuffle", "Plays your queue again in a new order"},
        {"random", "Random", "Adds random songs from your queue"},
    };
    return modes;
}

std::string radioModeTitle(const std::string& id) {
    for (const auto& m : radioModes())
        if (m.id == id) return m.title;
    return "Off";
}

std::vector<std::string> radioMore(const std::string& mode, const RadioInputs& in, uint32_t seed) {
    if (in.original.empty() && in.current.empty()) return {};
    // Songs already queued and songs the listener doesn't want are both left out.
    std::set<std::string> skip = in.inQueue;
    skip.insert(in.avoid.begin(), in.avoid.end());
    Random r(seed);
    const auto fresh = [&](const std::vector<std::string>& list, size_t limit) {
        std::vector<std::string> out;
        std::set<std::string> seen;
        for (const auto& id : list) {
            if (out.size() >= limit) break;
            if (!skip.count(id) && seen.insert(id).second) out.push_back(id);
        }
        return out;
    };
    const auto songRadio = [&](const std::string& id) {
        std::vector<std::string> list = in.songRadio ? in.songRadio(id) : std::vector<std::string>{};
        if (!list.empty()) list.erase(list.begin());  // the seed itself
        return list;
    };
    const std::vector<std::string> chosen = in.original.empty() ? std::vector<std::string>{in.current} : in.original;

    std::vector<std::string> out;
    if (mode == "sonic") {
        // The sound map, steered by the last few songs; without it, like "continuous".
        std::vector<std::string> seeds;
        for (size_t i = in.original.size() > 3 ? in.original.size() - 3 : 0; i < in.original.size(); i++) seeds.push_back(in.original[i]);
        seeds.push_back(in.current);
        std::vector<std::string> distinct;
        for (const auto& s : seeds)
            if (std::find(distinct.begin(), distinct.end(), s) == distinct.end()) distinct.push_back(s);
        if (in.sonicRadio) out = in.sonicRadio(distinct, skip, 20);
        if (out.empty()) out = fresh(songRadio(in.current), 20);
    } else if (mode == "similar") {
        std::vector<std::string> seeds = chosen;
        r.shuffle(seeds);
        if (seeds.size() > 4) seeds.resize(4);
        std::vector<std::string> all;
        for (const auto& s : seeds) {
            const std::vector<std::string> like = songRadio(s);
            all.insert(all.end(), like.begin(), like.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(8, like.size())));
        }
        out = fresh(all, SIZE_MAX);
        r.shuffle(out);
        if (out.size() > 20) out.resize(20);
    } else if (mode == "continuous") {
        out = fresh(songRadio(in.current), 20);
    } else if (mode == "album") {
        std::set<std::string> have;
        if (in.albumOf) {
            for (const auto& id : skip)
                if (std::string a = in.albumOf(id); !a.empty()) have.insert(std::move(a));
            have.insert(in.albumOf(in.current));
        }
        std::vector<std::string> albums;
        for (const auto& id : songRadio(in.current)) {
            if (albums.size() >= 2 || !in.albumOf) break;
            const std::string a = in.albumOf(id);
            if (!a.empty() && !have.count(a) && std::find(albums.begin(), albums.end(), a) == albums.end()) albums.push_back(a);
        }
        for (const auto& a : albums) {
            const std::vector<std::string> list = in.albumSongs ? in.albumSongs(a) : std::vector<std::string>{};
            out.insert(out.end(), list.begin(), list.end());
        }
    } else if (mode == "reshuffle") {
        // The whole queue again in a new order, not starting with the song that just played.
        out = chosen;
        r.shuffle(out);
        if (out.size() > 1 && out.front() == in.current) std::rotate(out.begin(), out.begin() + 1, out.end());
    } else if (mode == "random") {
        std::string last = in.current;
        for (int i = 0; i < 20; i++) {
            std::string pick = chosen.front();
            if (chosen.size() > 1) {
                std::vector<std::string> others;
                for (const auto& id : chosen)
                    if (id != last) others.push_back(id);
                if (others.empty()) others = chosen;  // every entry is the same song
                pick = others[static_cast<size_t>(r.nextInt(static_cast<int>(others.size())))];
            }
            out.push_back(pick);
            last = pick;
        }
    }
    std::erase_if(out, [&](const std::string& id) { return in.avoid.count(id) > 0; });
    return out;
}

} // namespace finstack::sonic
