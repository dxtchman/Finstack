// Playlist from a sentence, as the Sonica app makes it (its shared SmartMix.kt, PromptMix): reading the sentence,
// what to ask the PC to hear, and picking the songs. The regular expressions are the app's, run on text that
// norm() has already reduced to lowercase letters, digits, "&", "'" and single spaces.
#include "prompt_mix.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <map>
#include <regex>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace finstack::prompt_mix {
namespace {

using sonic::containsWords;
using sonic::norm;
using sonic::u16len;

// std::regex backtracks by recursion, so very long text could run out of stack; no sentence comes near this.
constexpr size_t kMaxText = 2000;

const char* const kDash = "–";  // the en dash the app's patterns allow between numbers

// ---------------------------------------------------------------- small helpers

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r'; }

std::string trim(std::string_view s) {
    size_t a = 0, b = s.size();
    while (a < b && isSpace(s[a])) a++;
    while (b > a && isSpace(s[b - 1])) b--;
    return std::string(s.substr(a, b - a));
}

bool isBlank(std::string_view s) { return std::all_of(s.begin(), s.end(), isSpace); }

bool has(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

template <class C>
bool listed(const C& list, const std::string& v) {
    return std::find(list.begin(), list.end(), v) != list.end();
}

void replaceAll(std::string& s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size()) s.replace(at, from.size(), to);
}

std::string removeSuffix(std::string s, std::string_view suffix) {
    if (s.size() >= suffix.size() && std::string_view(s).substr(s.size() - suffix.size()) == suffix) s.resize(s.size() - suffix.size());
    return s;
}

// Runs of spaces (or of any whitespace, for titles) as one space.
std::string collapse(std::string_view s, bool anyWhitespace) {
    std::string out;
    out.reserve(s.size());
    bool inRun = false;
    for (char c : s) {
        if (anyWhitespace ? isSpace(c) : c == ' ') {
            if (!inRun) out += ' ';
            inRun = true;
        } else {
            out += c;
            inRun = false;
        }
    }
    return out;
}

std::string join(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (size_t i = 0; i < parts.size(); i++) out += (i ? sep : "") + parts[i];
    return out;
}

// The start of text at most maxBytes long, not cutting a character in two.
std::string clip(const std::string& text, size_t maxBytes) {
    if (text.size() <= maxBytes) return text;
    size_t n = maxBytes;
    while (n > 0 && (static_cast<unsigned char>(text[n]) & 0xC0) == 0x80) n--;
    return text.substr(0, n);
}

// A number as the app reads one (toIntOrNull): nothing when it isn't one or doesn't fit.
std::optional<int> toInt(std::string_view s) {
    int v = 0;
    const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || ec != std::errc() || end != s.data() + s.size()) return std::nullopt;
    return v;
}

// A double turned into an int as the app does it: towards zero, held to the int range.
int toIntClamped(double x) {
    if (std::isnan(x)) return 0;
    if (x >= static_cast<double>(INT_MAX)) return INT_MAX;
    if (x <= static_cast<double>(INT_MIN)) return INT_MIN;
    return static_cast<int>(x);
}

// The first code points of text that fit in maxUnits UTF-16 units (as the app's take()).
std::string takeU16(const std::string& text, size_t maxUnits) {
    size_t units = 0, i = 0;
    while (i < text.size()) {
        const auto b = static_cast<unsigned char>(text[i]);
        const size_t len = b < 0x80 ? 1 : b < 0xE0 ? 2 : b < 0xF0 ? 3 : 4;
        const size_t u = len == 4 ? 2 : 1;
        if (units + u > maxUnits) break;
        units += u;
        i = std::min(text.size(), i + len);
    }
    return text.substr(0, i);
}

// Uppercase for the first letter of a title: Latin, Greek, Cyrillic, Armenian and full-width letters.
char32_t upperChar(char32_t c) {
    if (c >= 'a' && c <= 'z') return c - 32;
    if (c < 0x80) return c;
    if (c >= 0xE0 && c <= 0xFE && c != 0xF7) return c - 0x20;
    if (c == 0xFF) return 0x178;
    if (c == 0xB5) return 0x39C;
    if (c == 0x131) return 'I';
    if (c == 0x17F) return 'S';
    if ((c >= 0x101 && c <= 0x12F) || (c >= 0x133 && c <= 0x137) || (c >= 0x14B && c <= 0x177)) return c % 2 == 1 ? c - 1 : c;
    if ((c >= 0x13A && c <= 0x148) || (c >= 0x17A && c <= 0x17E)) return c % 2 == 0 ? c - 1 : c;
    if (c >= 0x1CE && c <= 0x1DC) return c % 2 == 0 ? c - 1 : c;
    if ((c >= 0x1DF && c <= 0x1EF) || (c >= 0x1F9 && c <= 0x21F) || (c >= 0x223 && c <= 0x233)) return c % 2 == 1 ? c - 1 : c;
    if (c == 0x3AC) return 0x386;
    if (c >= 0x3AD && c <= 0x3AF) return c - 0x25;
    if (c == 0x3CC) return 0x38C;
    if (c >= 0x3CD && c <= 0x3CE) return c - 0x3F;
    if (c == 0x3C2) return 0x3A3;
    if (c >= 0x3B1 && c <= 0x3CB) return c - 0x20;
    if (c >= 0x430 && c <= 0x44F) return c - 0x20;
    if (c >= 0x450 && c <= 0x45F) return c - 0x50;
    if ((c >= 0x461 && c <= 0x481) || (c >= 0x48B && c <= 0x4BF) || (c >= 0x4D1 && c <= 0x52F)) return c % 2 == 1 ? c - 1 : c;
    if (c == 0x4CF) return 0x4C0;
    if (c >= 0x4C2 && c <= 0x4CE) return c % 2 == 0 ? c - 1 : c;
    if (c >= 0x561 && c <= 0x586) return c - 0x30;
    if ((c >= 0x1E01 && c <= 0x1E95) || (c >= 0x1EA1 && c <= 0x1EFF)) return c % 2 == 1 ? c - 1 : c;
    if (c >= 0xFF41 && c <= 0xFF5A) return c - 0x20;
    return c;
}

// The text with its first character uppercased ("ß" becomes "SS", as the app's uppercase() does).
std::string upperFirst(const std::string& s) {
    if (s.empty()) return s;
    const auto b0 = static_cast<unsigned char>(s[0]);
    size_t len = b0 < 0x80 ? 1 : (b0 >= 0xC2 && b0 <= 0xDF) ? 2 : (b0 >= 0xE0 && b0 <= 0xEF) ? 3 : 0;
    if (len == 0 || len > s.size()) return s;
    char32_t c = len == 1 ? b0 : b0 & (len == 2 ? 0x1F : 0x0F);
    for (size_t k = 1; k < len; k++) {
        const auto b = static_cast<unsigned char>(s[k]);
        if ((b & 0xC0) != 0x80) return s;
        c = (c << 6) | (b & 0x3F);
    }
    if (c == 0xDF) return "SS" + s.substr(len);
    const char32_t u = upperChar(c);
    if (u == c) return s;
    std::string out;
    if (u < 0x80) {
        out += static_cast<char>(u);
    } else if (u < 0x800) {
        out += static_cast<char>(0xC0 | (u >> 6));
        out += static_cast<char>(0x80 | (u & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (u >> 12));
        out += static_cast<char>(0x80 | ((u >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (u & 0x3F));
    }
    return out + s.substr(len);
}

// ---------------------------------------------------------------- the words it knows

// Moods: genre words, plus what the measurements say for songs with no genre tag.
struct Mood {
    std::string id, label;
    std::vector<std::string> words;
    std::optional<std::pair<float, float>> energy;
    std::optional<Range> bpm;
};

const std::vector<Mood>& moods() {
    using E = std::pair<float, float>;
    static const std::vector<Mood> list = {
        {"chill", "chill", {"chill", "lo fi", "lofi", "ambient", "downtempo", "trip hop", "acoustic", "jazz", "bossa", "chillhop", "chillwave", "soul"}, E{0.f, 0.38f}, {}},
        {"hype", "high-energy", {"dubstep", "riddim", "drum and bass", "drum & bass", "dnb", "hardstyle", "trap", "bass music", "metal", "hardcore", "punk", "neurofunk", "jungle"}, E{0.72f, 1.f}, {}},
        {"party", "party", {"house", "dance", "edm", "electro", "disco", "techno", "club", "future bass", "reggaeton", "trance", "electronic"}, E{0.55f, 1.f}, Range{114, 136}},
        {"focus", "focus", {"classical", "instrumental", "ambient", "soundtrack", "score", "piano", "post rock", "minimal", "lo fi", "lofi", "new age"}, E{0.f, 0.32f}, {}},
        {"night", "late-night", {"r&b", "rnb", "synthwave", "darkwave", "deep house", "neo soul", "phonk", "vaporwave", "lo fi"}, E{0.3f, 0.55f}, Range{60, 112}},
        {"feelgood", "feel-good", {"funk", "pop", "reggae", "motown", "ska", "country", "afrobeat", "k pop", "kpop", "disco", "soul"}, E{0.5f, 0.75f}, Range{95, 128}},
        {"sad", "sad", {"sad", "emo", "blues", "singer songwriter", "slowcore", "indie folk", "ballad", "acoustic"}, E{0.f, 0.4f}, {}},
        {"romantic", "romantic", {"r&b", "rnb", "soul", "neo soul", "ballad", "love"}, E{0.2f, 0.55f}, {}},
        {"workout", "workout", {}, E{0.66f, 1.f}, Range{120, 180}},
        {"sleep", "sleepy", {"ambient", "new age", "classical", "piano", "drone"}, E{0.f, 0.22f}, {}},
        {"rock", "rock", {"rock", "alternative", "grunge", "indie rock", "metalcore", "pop punk"}, {}, {}},
        {"rap", "hip hop", {"hip hop", "rap", "drill", "grime", "trap"}, {}, {}},
    };
    return list;
}

const Mood* moodOf(const std::string& id) {
    for (const auto& m : moods())
        if (m.id == id) return &m;
    return nullptr;
}

// Phrases that name a mood, longest first so "late night" wins over "night drive"'s parts.
const std::vector<std::pair<std::string, std::string>>& moodWords() {
    static const auto list = [] {
        std::vector<std::pair<std::string, std::string>> w = {
            {"late night", "night"}, {"night drive", "night"}, {"midnight", "night"}, {"after hours", "night"},
            {"wind down", "sleep"}, {"bedtime", "sleep"}, {"sleep", "sleep"}, {"sleepy", "sleep"}, {"falling asleep", "sleep"},
            {"fall asleep", "sleep"}, {"asleep", "sleep"}, {"sleeping", "sleep"}, {"lullaby", "sleep"},
            {"chill", "chill"}, {"chilled", "chill"}, {"relax", "chill"}, {"relaxing", "chill"}, {"calm", "chill"}, {"mellow", "chill"},
            {"laid back", "chill"}, {"lazy", "chill"}, {"cozy", "chill"}, {"easy", "chill"}, {"sunday morning", "chill"},
            {"focus", "focus"}, {"study", "focus"}, {"studying", "focus"}, {"concentrate", "focus"}, {"reading", "focus"},
            {"coding", "focus"}, {"working", "focus"}, {"deep work", "focus"},
            {"hype", "hype"}, {"intense", "hype"}, {"heavy", "hype"}, {"aggressive", "hype"}, {"angry", "hype"}, {"rage", "hype"}, {"bangers", "hype"}, {"banger", "hype"},
            {"party", "party"}, {"dance", "party"}, {"dancing", "party"}, {"club", "party"}, {"pregame", "party"},
            {"workout", "workout"}, {"gym", "workout"}, {"run", "workout"}, {"running", "workout"}, {"training", "workout"}, {"cardio", "workout"}, {"lifting", "workout"},
            {"happy", "feelgood"}, {"upbeat", "feelgood"}, {"feel good", "feelgood"}, {"good vibes", "feelgood"}, {"sunny", "feelgood"},
            {"summer", "feelgood"}, {"cheerful", "feelgood"}, {"fun", "feelgood"}, {"road trip", "feelgood"},
            {"sad", "sad"}, {"melancholy", "sad"}, {"melancholic", "sad"}, {"heartbreak", "sad"}, {"heartbroken", "sad"}, {"crying", "sad"}, {"breakup", "sad"}, {"emotional", "sad"},
            {"romantic", "romantic"}, {"love songs", "romantic"}, {"date night", "romantic"},
        };
        std::stable_sort(w.begin(), w.end(), [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
        return w;
    }();
    return list;
}

const std::map<std::string, int>& numberWords() {
    static const std::map<std::string, int> w = {{"a", 1}, {"an", 1}, {"one", 1}, {"two", 2}, {"three", 3},
                                                 {"four", 4}, {"five", 5}, {"couple", 2}, {"few", 3}};
    return w;
}

const std::vector<std::pair<std::string, int>>& decadeWords() {
    static const std::vector<std::pair<std::string, int>> w = {{"fifties", 1950}, {"sixties", 1960}, {"seventies", 1970},
                                                               {"eighties", 1980}, {"nineties", 1990}, {"noughties", 2000}};
    return w;
}

const std::unordered_set<std::string>& stopWords() {
    static const std::unordered_set<std::string> w = {
        "a", "an", "the", "and", "or", "of", "for", "to", "with", "in", "on", "at", "me", "my", "i", "some", "songs", "song", "music",
        "tracks", "track", "playlist", "mix", "make", "give", "play", "want", "that", "this", "is", "are", "be", "while", "from", "by",
        "like", "about", "around", "please", "just", "only", "stuff", "vibes", "vibe", "mood", "feel", "kind", "type", "sound", "sounds",
        "good", "best", "great", "nice", "really", "very", "more", "less", "something", "anything", "time", "when", "im", "i'm", "it",
        "minutes", "minute", "mins", "min", "hours", "hour", "hrs", "hr", "bpm", "s", "new", "old", "all", "every", "any", "your", "you",
    };
    return w;
}

// Well-known genre words, recognized even when the library spells them differently ("hip hop" vs "Hip-Hop/Rap").
const std::vector<std::string>& knownGenres() {
    static const std::vector<std::string> w = {
        "hip hop", "rap", "rock", "metal", "jazz", "pop", "house", "techno", "country", "classical", "punk", "folk", "blues",
        "soul", "funk", "reggae", "edm", "indie", "r&b", "rnb", "dubstep", "trance", "ambient", "lo fi", "lofi",
        "drum and bass", "dnb", "trap", "disco", "electronic", "k pop", "latin", "gospel", "christmas",
    };
    return w;
}

// Things people do to music: "music for studying" reads right for these, "music that is studying" doesn't.
const std::vector<std::string>& activities() {
    static const std::vector<std::string> w = {
        "study", "studying", "sleep", "asleep", "sleeping", "drive", "driving", "road trip", "run", "running", "gym", "workout", "working out",
        "work", "working", "cry", "crying", "dance", "dancing", "party", "reading", "relax", "relaxing", "cooking", "cleaning", "gaming",
        "coding", "focus", "meditation", "yoga", "walk", "walking", "shower", "wake up", "waking up", "chilling", "hanging out",
    };
    return w;
}

// Library genre words and moods that the sound map's descriptions cover.
const std::map<std::string, std::string>& tagOfWord() {
    static const std::map<std::string, std::string> w = {
        {"hip hop", "rap"}, {"rap", "rap"}, {"trap", "rap"}, {"rock", "rock"}, {"metal", "metal"}, {"jazz", "jazz"}, {"pop", "pop"},
        {"house", "house"}, {"techno", "house"}, {"country", "country"}, {"classical", "classical"}, {"punk", "punk"},
        {"edm", "edm"}, {"electronic", "edm"}, {"dance", "party"}, {"dubstep", "dubstep"}, {"trance", "trance"},
        {"drum and bass", "dnb"}, {"dnb", "dnb"}, {"lo fi", "lofi"}, {"lofi", "lofi"}, {"r&b", "rnb"}, {"rnb", "rnb"},
        {"emo", "emo"}, {"acoustic", "acoustic"}, {"instrumental", "instrumental"}, {"live", "live"},
    };
    return w;
}

// "heavier", "softer", "faster"...: a nudge toward a description.
const std::vector<std::pair<std::string, std::string>>& modifiers() {
    static const std::vector<std::pair<std::string, std::string>> w = {
        {"heavier", "aggressive"}, {"harder", "aggressive"}, {"more intense", "energetic"}, {"louder", "energetic"}, {"darker", "dark"},
        {"softer", "chill"}, {"lighter", "chill"}, {"calmer", "chill"}, {"chiller", "chill"}, {"mellower", "chill"},
        {"faster", "fast"}, {"slower", "slow"}, {"happier", "happy"}, {"sadder", "sad"}, {"dreamier", "dreamy"}, {"more acoustic", "acoustic"},
    };
    return w;
}

// The sound map's descriptions for each mood.
const std::vector<std::string>& tagsOfMood(const std::string& mood) {
    static const std::map<std::string, std::vector<std::string>> w = {
        {"chill", {"chill"}}, {"hype", {"energetic", "aggressive"}}, {"party", {"party"}},
        {"focus", {"focus", "instrumental"}}, {"night", {"dark", "dreamy"}}, {"feelgood", {"happy"}},
        {"sad", {"sad"}}, {"romantic", {"romantic"}}, {"workout", {"workout", "energetic"}},
        {"sleep", {"sleep"}}, {"rock", {"rock"}}, {"rap", {"rap"}},
    };
    static const std::vector<std::string> none;
    const auto it = w.find(mood);
    return it == w.end() ? none : it->second;
}

// Genre families (genre_families ids, which the library adds to each song's genres) that a genre word asks for.
const std::map<std::string, std::vector<std::string>>& familyOfWord() {
    static const std::map<std::string, std::vector<std::string>> w = {
        {"edm", {"electronic", "house", "trance", "bass", "dnb", "techno", "hardstyle"}},
        {"electronic", {"electronic", "house", "trance", "bass", "dnb", "techno", "hardstyle"}},
        {"dance", {"electronic", "house", "trance"}}, {"house", {"house"}}, {"trance", {"trance"}},
        {"techno", {"techno"}}, {"dubstep", {"bass"}}, {"drum and bass", {"dnb"}}, {"dnb", {"dnb"}},
        {"hip hop", {"hiphop"}}, {"rap", {"hiphop"}}, {"trap", {"hiphop"}},
        {"rock", {"rock", "alternative"}}, {"metal", {"metal"}}, {"punk", {"punk"}}, {"emo", {"punk"}},
        {"pop", {"pop"}}, {"indie", {"indie"}}, {"r&b", {"rnb"}}, {"rnb", {"rnb"}}, {"soul", {"soul"}},
        {"funk", {"soul"}}, {"disco", {"soul"}}, {"country", {"country"}}, {"folk", {"folk"}}, {"jazz", {"jazz"}},
        {"blues", {"blues"}}, {"classical", {"classical"}}, {"reggae", {"reggae"}}, {"latin", {"latin"}},
        {"lo fi", {"chill"}}, {"lofi", {"chill"}}, {"ambient", {"chill"}}, {"gospel", {"christian"}},
    };
    return w;
}

const std::set<std::string>& familyIds() {
    static const std::set<std::string> ids = [] {
        std::set<std::string> s;
        for (const auto& [word, fams] : familyOfWord()) s.insert(fams.begin(), fams.end());
        return s;
    }();
    return ids;
}

// The families a song's own tag belongs to (a family id itself, or a known genre word), for spotting clashes.
std::vector<std::string> familiesOfTag(const std::string& tag) {
    if (familyIds().count(tag)) return {tag};
    const auto it = familyOfWord().find(tag);
    return it == familyOfWord().end() ? std::vector<std::string>{} : it->second;
}

// ---------------------------------------------------------------- the patterns

struct Patterns {
    // Things to leave out: "no metal", "without drake", "except country", up to the next joining word.
    std::regex no{R"( (?:no|without|except|minus|not|but no|nothing) (.+?)(?= and | or | but | with | from | for |$))"};
    std::regex hours{R"( (\d+(?:\.\d+)?|an|a|one|two|three|four|five|couple|few)(?: of)? (hours?|hrs?|h) )"};
    std::regex halfHour{R"( half an hour )"};
    std::regex minutes{R"( (\d+) (minutes?|mins?|m) )"};
    std::regex songs{R"( (\d+) (songs?|tracks?) )"};
    std::regex lengths{R"( (\d+(?:\.\d+)?|an|a|one|two|three|four|five|six|couple|few|half an?)(?: of)? (hours?|hrs?|h|minutes?|mins?|m|songs?|tracks?) )"};
    std::regex lengthWords{R"( (hours?|minutes?|long|length) )"};
    std::regex bpm{std::string(R"( (\d{2,3}) ?(?:to|-|)") + kDash + R"()? ?(\d{2,3})? ?bpm )"};
    std::regex fast{R"( (fast|faster|uptempo|up tempo) )"};
    std::regex slow{R"( (slow|slower) )"};
    std::regex yearRange{std::string(R"( ((?:19|20)\d\d) ?(?:to|-|)") + kDash + R"(|and|through) ?((?:19|20)\d\d) )"};
    std::regex decade{R"( ((?:19|20)?\d)0 ?'?s )"};
    std::regex year{R"( ((?:19|20)\d\d) )"};
    std::regex oldies{R"( (oldies|old school|classics) )"};
    std::regex favorites{R"( (my )?(favorites|favourites|favorite songs|liked|hearted|loved) )"};
    std::regex forgotten{R"( (haven't (heard|played|listened)|havent (heard|played|listened)|forgot|forgotten|rediscover|in a while|long time|haven't heard in) )"};
    std::regex unplayed{R"( (never played|unplayed|never heard|new to me|not played|discover|unheard) )"};
    std::regex mostPlayed{R"( (most played|top songs|on repeat|my top|played the most) )"};
    std::regex recentlyAdded{R"( (recently added|newly added|just added|new additions|fresh|new in my library|new stuff|latest) )"};
    // describe()'s: lengths (without "six" and "m"), tempo, history and filler words.
    std::regex describeLengths{R"( (\d+(?:\.\d+)?|an|a|one|two|three|four|five|couple|few|half an?)(?: of)? (hours?|hrs?|h|minutes?|mins?|songs?|tracks?) )"};
    std::regex bpmOnly{R"( (\d{2,3}) ?bpm )"};
    std::regex history{
        R"( (that )?(i )?(haven't|havent|have not|never) (heard|played|listened to)( in a while| lately| in ages)?|)"
        R"( (in a while|lately|recently added|newly added|just added|most played|on repeat|my favorites|my favourites|)"
        R"(favorites|favourites|liked songs|liked|hearted|loved songs|forgotten|rediscover|discover|unplayed|new to me) )"};
    std::regex filler{
        R"( (make|give|play|create|build|want|need|find|get|put|me|us|a|an|the|some|playlist|mix|songs?|tracks?|music|)"
        R"(please|of|with|that|which|i|i'm|im|for my|my|something|anything|stuff|to|but|kind of|sort of|vibes?|while) )"};
    // captions()'s: words that only say how an artist is meant.
    std::regex cueWords{R"( (like|similar to|sounds like|in the style of|style of|by|from|only|just)(?= ))"};
};

const Patterns& patterns() {
    static const Patterns p;
    return p;
}

// ---------------------------------------------------------------- make()'s pieces

// What make() works out once per song.
struct Info {
    std::vector<std::string> tags;  // norm() of each genre
    std::string genreWords;         // the tags joined by spaces
    bool hasGenreText = false;      // false when there are no tags (or one empty one)
    int row = -1;                   // on the sound map
};

// How well a song fits a mood: 2 by its genre, 1.8 by its measured energy and tempo, 0 not at all.
double fit(const Song& s, const Info& in, const Mood& m) {
    if (in.hasGenreText)
        for (const auto& w : m.words)
            if (containsWords(in.genreWords, w) || listed(in.tags, w)) return 2.0;
    if (s.energy < 0 || !m.energy) return 0.0;
    const bool okE = s.energy >= m.energy->first && s.energy <= m.energy->second;
    const bool okB = !m.bpm || s.bpm == 0 || m.bpm->contains(s.bpm);
    return okE && okB ? 1.8 : 0.0;
}

// Keeps any one artist from taking over: at most perArtist songs each (caps can allow some artists more). If that
// leaves fewer than limit songs (a small library), the rest are filled in, in order.
std::vector<const Song*> spreadArtists(const std::vector<const Song*>& list, int perArtist, size_t limit,
                                       const std::map<std::string, int>& caps) {
    std::unordered_map<std::string, int> seen;
    std::vector<const Song*> out, skipped;
    for (const Song* s : list) {
        if (out.size() >= limit) break;
        const std::string a = norm(s->mainArtist());
        int& n = seen[a];
        const auto cap = caps.find(a);
        if (n >= (cap == caps.end() ? perArtist : cap->second)) {
            skipped.push_back(s);
            continue;
        }
        n++;
        out.push_back(s);
    }
    for (const Song* s : skipped) {
        if (out.size() >= limit) break;
        out.push_back(s);
    }
    return out;
}

} // namespace

// ---------------------------------------------------------------- reading the sentence

std::string Query::summary() const {
    std::vector<std::string> parts;
    if (closest) parts.push_back("nothing fit exactly, so these are the closest");
    if (heard) parts.push_back("matched by sound");
    for (const auto& m : moods) {
        const Mood* mood = moodOf(m);
        parts.push_back(mood ? mood->label : m);
    }
    for (const auto& g : genres) parts.push_back(g);
    if (!likeArtists.empty()) parts.push_back("like " + join(likeArtists, ", "));
    if (!onlyArtists.empty()) parts.push_back("by " + join(onlyArtists, ", "));
    if (years) {
        if (years->last - years->first == 9 && years->first % 10 == 0) parts.push_back(std::to_string(years->first) + "s");
        else if (years->first == years->last) parts.push_back(std::to_string(years->first));
        else parts.push_back(std::to_string(years->first) + kDash + std::to_string(years->last));
    }
    if (bpm) {
        if (bpm->last >= 300) parts.push_back("fast");
        else if (bpm->first <= 0) parts.push_back("slow");
        else parts.push_back(std::to_string(bpm->first) + kDash + std::to_string(bpm->last) + " bpm");
    }
    if (favorites) parts.push_back("your favorites");
    if (unplayed) parts.push_back("never played");
    if (forgotten) parts.push_back("not heard lately");
    if (mostPlayed) parts.push_back("most played");
    if (recentlyAdded) parts.push_back("recently added");
    for (const auto& e : exclude) parts.push_back("no " + e);
    for (const auto& k : keywords) parts.push_back("“" + k + "”");
    if (minutes) parts.push_back("about " + std::to_string(*minutes) + " min");
    if (songs) parts.push_back(std::to_string(*songs) + " songs");
    return join(parts, " • ");
}

Query parse(const std::string& text, const std::vector<std::string>& genres, const std::vector<std::string>& artists) {
    const Patterns& re = patterns();
    std::string t = " " + norm(clip(text, kMaxText)) + " ";
    std::smatch m;
    Query q;
    q.text = trim(text);

    // Things to leave out: "no metal", "without drake", "except country"; "not too fast" is ignored.
    static const std::set<std::string> notThings{"too fast", "too slow", "too loud", "too", "repeats", "repeat"};
    for (std::sregex_iterator it(t.begin(), t.end(), re.no), end; it != end; ++it) {
        const std::string w = trim(removeSuffix(removeSuffix(trim((*it)[1].str()), " songs"), " music"));
        if (!w.empty() && !notThings.count(w)) q.exclude.push_back(w);
    }
    t = std::regex_replace(t, re.no, " ");

    // Length.
    if (std::regex_search(t, m, re.hours)) {
        const std::string n = m[1].str();
        double count = 1.0;
        if (std::isdigit(static_cast<unsigned char>(n[0]))) count = std::strtod(n.c_str(), nullptr);
        else if (const auto w = numberWords().find(n); w != numberWords().end()) count = w->second;
        q.minutes = toIntClamped(count * 60);
    }
    if (std::regex_search(t, re.halfHour)) q.minutes = 30;
    if (std::regex_search(t, m, re.minutes))
        if (const auto v = toInt(m[1].str())) q.minutes = *v;
    if (std::regex_search(t, m, re.songs)) q.songs = std::clamp(toInt(m[1].str()).value_or(500), 1, 500);
    // Lengths said, they aren't words to look for ("two hours" made "two" a keyword).
    t = std::regex_replace(t, re.lengths, " ");
    t = std::regex_replace(t, re.lengthWords, " ");

    // Tempo.
    if (std::regex_search(t, m, re.bpm)) {
        const int a = toInt(m[1].str()).value_or(0);
        if (m[2].matched && m[2].length() > 0) {
            const int b = toInt(m[2].str()).value_or(a);
            q.bpm = Range{std::min(a, b), std::max(a, b)};
        } else {
            q.bpm = Range{a - 6, a + 6};
        }
    }
    if (!q.bpm && std::regex_search(t, re.fast)) q.bpm = Range{125, 300};
    if (!q.bpm && std::regex_search(t, re.slow)) q.bpm = Range{0, 95};

    // Years and decades.
    if (std::regex_search(t, m, re.yearRange)) {
        const int a = toInt(m[1].str()).value_or(0), b = toInt(m[2].str()).value_or(0);
        q.years = Range{std::min(a, b), std::max(a, b)};
    }
    if (!q.years && std::regex_search(t, m, re.decade)) {
        const std::string d = m[1].str();
        const int v = toInt(d).value_or(0);
        const int start = d.size() == 1 ? (v <= 3 ? 2000 : 1900) + v * 10 : v * 10;
        q.years = Range{start, start + 9};
    }
    if (!q.years)
        for (const auto& [w, y] : decadeWords())
            if (has(t, " " + w + " ")) {
                q.years = Range{y, y + 9};
                break;
            }
    if (!q.years && std::regex_search(t, m, re.year)) {
        const int y = toInt(m[1].str()).value_or(0);
        q.years = Range{y, y};
    }
    if (!q.years && std::regex_search(t, re.oldies)) q.years = Range{1950, 1989};

    // History and favourites.
    q.favorites = std::regex_search(t, re.favorites);
    q.forgotten = std::regex_search(t, re.forgotten);
    q.unplayed = !q.forgotten && std::regex_search(t, re.unplayed);
    q.mostPlayed = std::regex_search(t, re.mostPlayed);
    q.recentlyAdded = std::regex_search(t, re.recentlyAdded);

    // Artists: names from the library, longest first. Short names need a cue ("like ABBA", "by Muse"). The same
    // name spelled two ways keeps its first place and its last spelling.
    struct Name {
        std::string norm, name;
        size_t len;
    };
    std::vector<Name> names;
    {
        std::unordered_map<std::string, size_t> at;
        for (const auto& a : artists) {
            if (isBlank(a)) continue;
            std::string n = norm(a);
            if (const auto it = at.find(n); it != at.end()) {
                names[it->second].name = a;
            } else {
                at.emplace(n, names.size());
                const size_t len = u16len(n);
                names.push_back({std::move(n), a, len});
            }
        }
    }
    std::erase_if(names, [](const Name& n) { return n.len < 2; });
    std::stable_sort(names.begin(), names.end(), [](const Name& a, const Name& b) { return a.len > b.len; });
    static const std::vector<std::string> onlyCues{"by", "from", "only", "just", "all"};
    static const std::vector<std::string> likeCues{"like", "similar to", "sounds like", "in the style of", "style of",
                                                   "vibes of", "fans of", "inspired by"};
    for (const auto& n : names) {
        if (!containsWords(t, n.norm)) continue;
        const auto cued = [&](const std::vector<std::string>& cues) {
            return std::any_of(cues.begin(), cues.end(), [&](const std::string& c) { return has(t, " " + c + " " + n.norm + " "); });
        };
        const bool cueOnly = cued(onlyCues);
        const bool cueLike = cued(likeCues);
        if (n.len < 5 && n.norm.find(' ') == std::string::npos && !cueOnly && !cueLike) continue;
        if (listed(q.exclude, n.norm)) continue;
        (cueOnly ? q.onlyArtists : q.likeArtists).push_back(n.name);
        replaceAll(t, " " + n.norm + " ", "  ");
    }

    // Moods, then genres from the library.
    for (const auto& [w, id] : moodWords()) {
        const std::string padded = " " + w + " ";
        if (!has(t, padded)) continue;
        if (!listed(q.moods, id)) q.moods.push_back(id);
        replaceAll(t, padded, "  ");
    }
    std::vector<std::string> found;
    {
        std::vector<std::pair<std::string, size_t>> genreNames;
        std::unordered_set<std::string> seen;
        for (const auto& g : genres) {
            std::string n = norm(g);
            const size_t len = u16len(n);
            if (len >= 2 && seen.insert(n).second) genreNames.emplace_back(std::move(n), len);
        }
        std::stable_sort(genreNames.begin(), genreNames.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        for (const auto& [g, len] : genreNames) {
            const bool singular = g.back() == 's' && has(t, " " + g.substr(0, g.size() - 1) + " ");
            if (has(t, " " + g + " ") || singular || has(t, " " + g + "s ")) {
                found.push_back(g);
                replaceAll(t, " " + g + " ", "  ");
                replaceAll(t, " " + g + "s ", "  ");
            }
        }
    }
    for (const auto& w : knownGenres()) {
        if (!has(t, " " + w + " ")) continue;
        found.push_back(w);
        replaceAll(t, " " + w + " ", "  ");
    }
    for (auto& g : found)
        if (!listed(q.genres, g)) q.genres.push_back(std::move(g));

    // Whatever is left is looked for in titles, albums and genres.
    size_t start = 0;
    while (start <= t.size()) {
        const size_t end = std::min(t.find(' ', start), t.size());
        std::string w = t.substr(start, end - start);
        start = end + 1;
        const size_t a = w.find_first_not_of('\''), b = w.find_last_not_of('\'');
        w = a == std::string::npos ? std::string() : w.substr(a, b - a + 1);
        if (u16len(w) < 3 || stopWords().count(w) || toInt(w)) continue;
        if (q.years && w.back() == 's' && toInt(std::string_view(w).substr(0, w.size() - 1))) continue;
        if (!listed(q.keywords, w)) q.keywords.push_back(std::move(w));
    }
    return q;
}

std::string describe(const std::string& text) {
    const Patterns& re = patterns();
    std::string t = " " + norm(clip(text, kMaxText)) + " ";
    t = std::regex_replace(t, re.no, " ");
    t = std::regex_replace(t, re.describeLengths, " ");
    t = std::regex_replace(t, re.bpmOnly, " ");
    // Again, because neighbouring phrases share the space between them.
    for (int i = 0; i < 2; i++) t = std::regex_replace(t, re.history, " ");
    for (int i = 0; i < 3; i++) t = std::regex_replace(t, re.filler, " ");
    return trim(collapse(t, false));
}

Captions captions(const std::string& text, const Query& q) {
    // Artist names say nothing about the sound to the PC: "like Avicii" is handled from Avicii's own songs.
    std::string d = " " + describe(text) + " ";
    for (const auto* list : {&q.likeArtists, &q.onlyArtists})
        for (const auto& a : *list) replaceAll(d, " " + norm(a) + " ", " ");
    d = std::regex_replace(d, patterns().cueWords, "");
    d = trim(collapse(d, false));
    // Descriptions come as looks ("dark and dreamy": "music that is ...") or as uses ("fall asleep", "the gym":
    // "music for ..."); the second wording only reads right for uses.
    const bool use = std::any_of(activities().begin(), activities().end(), [&](const std::string& w) { return containsWords(d, w); });
    Captions c;
    if (!d.empty()) {
        c.main.push_back("Music that is " + d + ".");
        if (use) c.main.push_back("Music for " + d + ".");
        c.main.push_back("A " + d + " song.");
    }
    for (const auto& e : q.exclude) c.excludes.push_back("A " + e + " song.");
    return c;
}

Heard heard(const Captions& c, const std::vector<std::vector<float>>& vectors) {
    Heard h;
    const size_t n = std::min(c.main.size(), vectors.size());
    h.text = sonic::SoundMap::average(std::vector<std::vector<float>>(vectors.begin(), vectors.begin() + static_cast<std::ptrdiff_t>(n)));
    h.excludes.assign(vectors.begin() + static_cast<std::ptrdiff_t>(n), vectors.end());
    return h;
}

std::vector<std::string> familiesOf(const std::string& word) {
    if (const auto it = familyOfWord().find(word); it != familyOfWord().end()) return it->second;
    if (familyIds().count(word)) return {word};
    return {};
}

// ---------------------------------------------------------------- picking the songs

Result make(const Query& q, const std::vector<Song>& songs, long long nowSec, uint32_t seed, const sonic::SoundMap* map,
            const std::vector<float>* text, const std::vector<std::vector<float>>& excludes) {
    sonic::Random r(seed);
    const std::string qText = norm(q.text);
    const auto fits = [&](const std::vector<float>& v) { return map && static_cast<int>(v.size()) == map->dim(); };
    const auto distinctNames = [](std::vector<std::string> v) {
        std::vector<std::string> out;
        for (auto& s : v)
            if (!listed(out, s)) out.push_back(std::move(s));
        return out;
    };

    // How well each song fits, by sound, in standard deviations (see SoundMap::zScores). The sentence, with the full
    // descriptions of any moods it names blended in ("sad" alone is a vague caption; "a sad, melancholic song with
    // emotional vocals" is not).
    std::deque<std::vector<float>> owned;  // z-scores worked out here; the map keeps the descriptions' own
    const std::vector<float>* textZ = nullptr;
    const std::vector<float>* likeZ = nullptr;
    std::vector<const std::vector<float>*> moodZ, genreZ, nudges, excludeZ;
    if (map) {
        std::vector<std::string> moodTags;
        for (const auto& m : q.moods)
            for (const auto& t : tagsOfMood(m)) moodTags.push_back(t);
        moodTags = distinctNames(std::move(moodTags));
        if (text && fits(*text)) {
            std::vector<std::vector<float>> blend{*text};
            for (const auto& name : moodTags)
                if (const auto* p = map->tag(name)) blend.push_back(*p);
            owned.push_back(map->zScores(blend.size() == 1 ? *text : *sonic::SoundMap::average(blend, std::vector<float>(blend.size(), 1.f))));
            textZ = &owned.back();
        }
        for (const auto& name : moodTags)
            if (const auto* z = map->tagScores(name)) moodZ.push_back(z);
        std::vector<std::string> genreTags;
        for (const auto& g : q.genres)
            if (const auto it = tagOfWord().find(g); it != tagOfWord().end()) genreTags.push_back(it->second);
        for (const auto& name : distinctNames(std::move(genreTags)))
            if (const auto* z = map->tagScores(name)) genreZ.push_back(z);
        std::vector<std::string> nudgeTags;
        for (const auto& [w, tag] : modifiers())
            if (containsWords(qText, w)) nudgeTags.push_back(tag);
        for (const auto& name : distinctNames(std::move(nudgeTags)))
            if (const auto* z = map->tagScores(name)) nudges.push_back(z);
        for (const auto& v : excludes)
            if (fits(v)) {
                owned.push_back(map->zScores(v));
                excludeZ.push_back(&owned.back());
            }
        std::vector<std::string> excludeTags;
        for (const auto& e : q.exclude)
            if (const auto it = tagOfWord().find(e); it != tagOfWord().end()) excludeTags.push_back(it->second);
        for (const auto& name : distinctNames(std::move(excludeTags)))
            if (const auto* z = map->tagScores(name)) excludeZ.push_back(z);
    }

    std::vector<Info> info(songs.size());
    for (size_t i = 0; i < songs.size(); i++) {
        Info& in = info[i];
        for (const auto& g : songs[i].genres) in.tags.push_back(norm(g));
        in.genreWords = join(in.tags, " ");
        in.hasGenreText = !(in.tags.empty() || (in.tags.size() == 1 && in.tags[0].empty()));
        in.row = map ? map->row(songs[i].id) : -1;
    }

    std::unordered_set<std::string> newest;
    if (q.recentlyAdded) {
        std::vector<const Song*> byAdded;
        for (const auto& s : songs) byAdded.push_back(&s);
        std::stable_sort(byAdded.begin(), byAdded.end(), [](const Song* a, const Song* b) { return a->addedAt > b->addedAt; });
        for (size_t i = 0; i < byAdded.size() && i < 300; i++) newest.insert(byAdded[i]->id);
    }
    std::set<std::string> onlyN, likeN;
    for (const auto& a : q.onlyArtists) onlyN.insert(norm(a));
    for (const auto& a : q.likeArtists) likeN.insert(norm(a));
    const auto byArtist = [&](const Song& s, const std::set<std::string>& names) {
        if (names.count(norm(s.mainArtist()))) return true;
        const std::string all = norm(s.artist);
        return std::any_of(names.begin(), names.end(), [&](const std::string& a) { return containsWords(all, a); });
    };

    // "Like Daft Punk": what their songs sound like on average, their genres, energy and tempo.
    std::vector<size_t> likeSongs;
    if (!likeN.empty())
        for (size_t i = 0; i < songs.size(); i++)
            if (byArtist(songs[i], likeN)) likeSongs.push_back(i);
    if (map) {
        std::vector<std::vector<float>> points;
        for (size_t i : likeSongs)
            if (info[i].row >= 0) points.push_back(map->vector(info[i].row));
        if (const auto center = sonic::SoundMap::average(points)) {
            owned.push_back(map->zScores(*center));
            likeZ = &owned.back();
        }
    }
    std::unordered_map<std::string, int> likeGenres;
    std::optional<double> likeEnergy, likeBpm;
    {
        double eSum = 0, bSum = 0;
        int eN = 0, bN = 0;
        for (size_t i : likeSongs) {
            for (const auto& tag : info[i].tags) likeGenres[tag]++;
            if (songs[i].energy >= 0) {
                eSum += songs[i].energy;
                eN++;
            }
            if (songs[i].bpm > 0) {
                bSum += songs[i].bpm;
                bN++;
            }
        }
        if (eN >= 3) likeEnergy = eSum / eN;
        if (bN >= 3) likeBpm = bSum / bN;
    }

    const auto excluded = [&](size_t i) {
        if (q.exclude.empty()) return false;
        const Song& s = songs[i];
        const int row = info[i].row;
        if (row >= 0 && std::any_of(excludeZ.begin(), excludeZ.end(), [&](const auto* z) { return (*z)[static_cast<size_t>(row)] > 1.0f; }))
            return true;
        const std::string hay = " " + norm(s.mainArtist()) + " " + norm(s.artist) + " " + info[i].genreWords + " " + norm(s.title) + " ";
        return std::any_of(q.exclude.begin(), q.exclude.end(), [&](const std::string& e) {
            return has(hay, " " + e + " ") || (!e.empty() && e.back() == 's' && has(hay, " " + e.substr(0, e.size() - 1) + " "));
        });
    };

    // Named genres are a requirement, not a hint: "melodic edm" is EDM that sounds melodic, never melodic rap. A
    // song is in the genre when one of its tags (or the family the library filed it under) is, or, for songs
    // without useful tags, when the sound map clearly hears it.
    std::set<std::string> wantFamilies;
    for (const auto& g : q.genres)
        for (const auto& f : familiesOf(g)) wantFamilies.insert(f);
    const auto inGenre = [&](size_t i) {
        if (q.genres.empty()) return true;
        const auto& tags = info[i].tags;
        for (const auto& tag : tags) {
            if (wantFamilies.count(tag)) return true;
            for (const auto& w : q.genres)
                if (tag == w || containsWords(tag, w)) return true;
        }
        const int row = info[i].row;
        if (row < 0 || std::none_of(genreZ.begin(), genreZ.end(), [&](const auto* z) { return (*z)[static_cast<size_t>(row)] > 1.6f; }))
            return false;
        return std::none_of(tags.begin(), tags.end(), [&](const std::string& tag) {
            const auto fams = familiesOfTag(tag);
            return !fams.empty() && std::none_of(fams.begin(), fams.end(), [&](const std::string& f) { return wantFamilies.count(f) > 0; });
        });
    };

    // Skits and commentary tracks aren't songs, unless they were asked for.
    const bool wantTalk = std::any_of(sonic::talkWords().begin(), sonic::talkWords().end(),
                                      [&](const std::string& w) { return containsWords(qText, w); });
    std::vector<size_t> all;
    for (size_t i = 0; i < songs.size(); i++) {
        const Song& s = songs[i];
        if (!(s.taste > -50.f)) continue;
        if (q.years && !q.years->contains(s.year)) continue;
        if (q.favorites && !s.favorite) continue;
        if (q.unplayed && s.plays != 0) continue;
        if (q.forgotten && !((s.plays > 0 || s.favorite) && nowSec - s.lastPlayedAt > 60LL * 86400)) continue;
        if (q.recentlyAdded && !newest.count(s.id)) continue;
        if (q.bpm && s.bpm != 0 && !q.bpm->contains(s.bpm)) continue;
        if (!onlyN.empty() && !byArtist(s, onlyN)) continue;
        if (!wantTalk && sonic::isTalk(s)) continue;
        if (excluded(i)) continue;
        all.push_back(i);
    }
    // Keep only the genre when the library has enough of it; otherwise fall back to scoring.
    const int target = q.songs ? *q.songs : q.minutes ? toIntClamped(*q.minutes / 3.5) + 3 : 50;
    std::vector<size_t> pool = all;
    if (!q.genres.empty() && onlyN.empty()) {
        std::vector<size_t> strict;
        for (size_t i : all)
            if (inGenre(i)) strict.push_back(i);
        if (strict.size() >= std::min<size_t>(12, all.size()) || static_cast<int>(strict.size()) >= target / 2) pool = std::move(strict);
    }

    const bool soft = !q.moods.empty() || !q.genres.empty() || !likeN.empty() || !q.keywords.empty() || textZ;
    std::vector<std::pair<size_t, double>> scored;
    scored.reserve(pool.size());
    for (size_t i : pool) {
        const Song& s = songs[i];
        const Info& in = info[i];
        double score = r.nextDouble();
        const std::string& g = in.genreWords;
        if (in.row >= 0) {
            // By sound. The sentence counts most; moods and genres the PC didn't hear still count from the map's
            // descriptions. Genre tags are often whole-album lists ("Techno" on Pink Floyd), so they count less
            // for songs on the map.
            const auto at = static_cast<size_t>(in.row);
            if (textZ) score += static_cast<double>(std::clamp((*textZ)[at], -3.f, 4.f)) * 2.6;
            const double mw = textZ ? 0.7 : 1.5;
            for (const auto* z : moodZ) score += static_cast<double>(std::clamp((*z)[at], -3.f, 3.f)) * mw;
            for (const auto* z : genreZ) score += static_cast<double>(std::clamp((*z)[at], -3.f, 3.f)) * mw;
            if (likeZ) score += static_cast<double>(std::clamp((*likeZ)[at], -3.f, 4.f)) * 2.2;
            for (const auto* z : nudges) score += static_cast<double>(std::clamp((*z)[at], -3.f, 3.f)) * 1.2;
        }
        const double tagWeight = in.row >= 0 ? 0.4 : 1.0;
        for (const auto& m : q.moods)
            if (const Mood* mood = moodOf(m)) score += fit(s, in, *mood) * 1.6 * tagWeight;
        for (const auto& w : q.genres)
            if (containsWords(g, w) || listed(in.tags, w)) score += 3.5 * tagWeight;
        if (!likeN.empty()) {
            if (likeN.count(norm(s.mainArtist()))) score += 4.0;
            double shared = 0;
            for (const auto& tag : in.tags)
                if (const auto it = likeGenres.find(tag); it != likeGenres.end()) shared += it->second;
            shared /= static_cast<double>(std::max<size_t>(likeSongs.size(), 1));
            score += std::min(shared * 3, 3.0) * tagWeight;
            if (likeEnergy && s.energy >= 0) score += 2.0 - std::abs(static_cast<double>(s.energy) - *likeEnergy) * 5;
            if (likeBpm && s.bpm > 0 && std::abs(s.bpm - *likeBpm) <= 8) score += 1.2;
        }
        if (!q.keywords.empty()) {
            const std::string hay = " " + norm(s.title) + " " + norm(s.album) + " " + g + " ";
            score += static_cast<double>(std::count_if(q.keywords.begin(), q.keywords.end(), [&](const std::string& k) { return has(hay, k); })) * 3.0;
        }
        if (q.bpm && s.bpm != 0) score += 1.0;
        if (q.mostPlayed) score += std::log(1.0 + s.plays) * 2;
        if (s.favorite) score += 0.6;
        if (s.plays > 0) score += 0.3;
        // What the listener likes, learned from their listening, tips close calls (it never outweighs what was
        // asked for).
        score += static_cast<double>(std::clamp(s.taste, -3.f, 4.f)) * 0.35;
        scored.emplace_back(i, score);
    }

    // By sound, the bar is "clearly fits" (about the top quarter of the library for the sentence).
    const double bar = textZ ? 2.4 : (!moodZ.empty() || !genreZ.empty()) ? 1.6 : 2.5;
    std::vector<std::pair<size_t, double>> kept;
    if (soft) {
        for (const auto& e : scored)
            if (e.second >= bar) kept.push_back(e);
    } else {
        kept = scored;
    }
    // Nothing (or almost nothing) fits the moods and words: offer the closest songs instead of an empty page.
    const bool exact = !soft || kept.size() >= std::min<size_t>(5, scored.size());
    if (!exact) kept = scored;
    std::stable_sort(kept.begin(), kept.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
    const auto topCount = static_cast<size_t>(std::max(toIntClamped(target * 2.5), target + 10));
    std::vector<const Song*> top;
    for (size_t k = 0; k < kept.size() && k < topCount; k++) top.push_back(&songs[kept[k].first]);

    std::vector<const Song*> mixed;
    if (q.mostPlayed) {
        mixed = top;
    } else if (textZ) {
        // By sound: the best fits first, lightly shuffled so "make again" gives a different playlist. (Each song's
        // nudge is picked once: a random number inside a sort comparison breaks the sort.)
        std::vector<std::pair<const Song*, double>> nudged;
        for (size_t i = 0; i < top.size(); i++)
            nudged.emplace_back(top[i], static_cast<double>(i) + r.nextDouble() * static_cast<double>(top.size()) * 0.35);
        std::stable_sort(nudged.begin(), nudged.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
        for (const auto& [s, key] : nudged) mixed.push_back(s);
    } else {
        mixed = top;
        r.shuffle(mixed);
    }
    std::map<std::string, int> caps;
    for (const auto& a : likeN) caps[a] = 8;
    const auto spread = spreadArtists(sonic::distinctSongs(mixed), onlyN.empty() ? 3 : INT_MAX, SIZE_MAX, caps);

    Result res;
    res.exact = exact;
    res.heard = textZ != nullptr;
    int64_t ms = 0;
    std::unordered_map<std::string, std::string> artistOf;
    for (const Song* s : spread) {
        if (q.songs && static_cast<int>(res.ids.size()) >= *q.songs) break;
        if (q.minutes && ms >= static_cast<int64_t>(*q.minutes) * 60000) break;
        if (!q.songs && !q.minutes && res.ids.size() >= 50) break;
        res.ids.push_back(s->id);
        artistOf[s->id] = norm(s->mainArtist());
        ms += s->durationMs;
    }
    // Ordered so each song flows into the next (by sound), unless it's a "most played" list.
    if (map && !q.mostPlayed)
        res.ids = sonic::separate(sonic::flow(*map, res.ids), [&](const std::string& id) {
            const auto it = artistOf.find(id);
            return it == artistOf.end() ? id : it->second;
        });
    return res;
}

std::string title(const std::string& text) {
    std::string t = trim(text);
    while (!t.empty() && (t.back() == '.' || t.back() == '!' || t.back() == '?')) t.pop_back();
    t = collapse(t, true);
    if (u16len(t) > 48) {
        t = takeU16(t, 46);
        while (!t.empty() && isSpace(t.back())) t.pop_back();
        t += "…";
    }
    t = upperFirst(t);
    return isBlank(t) ? "My mix" : t;
}

} // namespace finstack::prompt_mix
