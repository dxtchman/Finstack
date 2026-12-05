// Lyrics: reading LRC (with word timings and [offset:]), and finding lyrics on LRCLIB when the server has none,
// the way the Sonica app does.
#include "lyrics.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <regex>

#include "finstack/error.hpp"
#include "finstack/log.hpp"
#include "finstack/url.hpp"

namespace finstack::lyrics {
namespace {

const std::regex& lineTag() {
    static const std::regex r(R"(\[(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?\])");
    return r;
}
const std::regex& wordTag() {
    static const std::regex r(R"(<(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?>)");
    return r;
}
const std::regex& metaLine() {
    static const std::regex r(R"(^\[[a-zA-Z]+:.*\]$)");
    return r;
}
const std::regex& offsetLine() {
    static const std::regex r(R"(^\[offset:\s*([+-]?\d+)\s*\]$)", std::regex::icase);
    return r;
}
// Credits lyric sites put among the words ("Lyrics by …", "作词 : …", "© 2014 …"): not sung, so left out.
const std::regex& creditLine() {
    static const std::regex r(
        "^\\s*(?:"
        "(?:lyrics|words|music|written|composed|produced|arranged|mixed|mastered|recorded|engineered|lyricist|"
        "composer|producer|arranger|songwriters?|writers?|vocals|publisher|label)"
        "(?:\\s+(?:and|&)\\s+\\w+)?(?:\\s+by)?\\s*(?::|：)"
        "|(?:lyrics|words|music|written|composed|produced|arranged|mixed|mastered)(?:\\s+(?:and|&)\\s+\\w+)?\\s+by\\s+\\S"
        "|(?:作词|作曲|编曲|作詞|編曲|制作人|製作人|监制|監製|词|曲|和声|混音|母带|录音|吉他|贝斯|鼓|键盘|出品|发行|OP|SP)\\s*(?::|：)"
        "|(?:lyrics (?:provided|licensed|powered) by|paroles de|letra de|songtexte? von)\\b"
        "|(?:©|℗|\\()\\s*(?:c\\)|p\\))?\\s*\\d{4}\\b"
        ")",
        std::regex::icase);
    return r;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) a++;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) b--;
    return s.substr(a, b - a);
}

int64_t stamp(const std::smatch& m) {
    const int64_t min = std::stoll(m[1].str()), sec = std::stoll(m[2].str());
    const std::string f = m[3].matched ? m[3].str() : "";
    int64_t frac = 0;
    if (f.size() == 1) frac = std::stoll(f) * 100;
    else if (f.size() == 2) frac = std::stoll(f) * 10;
    else if (f.size() >= 3) frac = std::stoll(f.substr(0, 3));
    return min * 60000 + sec * 1000 + frac;
}

// &quot; and friends back into the characters.
std::string unescape(const std::string& s) {
    if (s.find('&') == std::string::npos) return s;
    static const std::regex entity(R"(&(#x?[0-9a-fA-F]+|quot|amp|apos|lt|gt|nbsp);)");
    std::string out;
    auto it = std::sregex_iterator(s.begin(), s.end(), entity);
    size_t last = 0;
    for (; it != std::sregex_iterator(); ++it) {
        const auto& m = *it;
        out += s.substr(last, m.position() - last);
        const std::string e = m[1].str();
        if (e == "quot") out += '"';
        else if (e == "amp") out += '&';
        else if (e == "apos") out += '\'';
        else if (e == "lt") out += '<';
        else if (e == "gt") out += '>';
        else if (e == "nbsp") out += ' ';
        else {
            unsigned long code = 0;
            try {
                code = (e[1] == 'x' || e[1] == 'X') ? std::stoul(e.substr(2), nullptr, 16) : std::stoul(e.substr(1));
            } catch (...) {
            }
            // UTF-8 of the code point.
            if (code == 0 || code > 0x10FFFF) out += m.str();
            else if (code < 0x80) out += static_cast<char>(code);
            else if (code < 0x800) {
                out += static_cast<char>(0xC0 | (code >> 6));
                out += static_cast<char>(0x80 | (code & 0x3F));
            } else if (code < 0x10000) {
                out += static_cast<char>(0xE0 | (code >> 12));
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (code & 0x3F));
            } else {
                out += static_cast<char>(0xF0 | (code >> 18));
                out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (code & 0x3F));
            }
        }
        last = m.position() + m.length();
    }
    return out + s.substr(last);
}

// Takes the <mm:ss.xx> word timings out of a line: the clean text, and where each timed word starts (in bytes
// of the clean text, which the app turns into characters).
std::pair<std::string, std::vector<Cue>> wordCues(const std::string& raw) {
    if (raw.find('<') == std::string::npos) return {trim(raw), {}};
    std::string text;
    std::vector<Cue> cues;
    size_t last = 0;
    for (auto it = std::sregex_iterator(raw.begin(), raw.end(), wordTag()); it != std::sregex_iterator(); ++it) {
        text += raw.substr(last, it->position() - last);
        last = it->position() + it->length();
        cues.push_back(Cue{static_cast<int>(text.size()), stamp(*it)});
    }
    text += raw.substr(last);
    size_t lead = 0;
    while (lead < text.size() && std::isspace(static_cast<unsigned char>(text[lead]))) lead++;
    const std::string clean = trim(text);
    std::vector<Cue> fixed;
    for (auto c : cues) {
        c.pos = std::clamp(c.pos - static_cast<int>(lead), 0, static_cast<int>(clean.size()));
        if (fixed.empty() || fixed.back().pos != c.pos) fixed.push_back(c);
    }
    return {clean, fixed};
}

std::string removeAll(const std::string& s, const std::regex& r) { return std::regex_replace(s, r, ""); }

bool isCredit(const std::string& line) {
    const std::string l = trim(line);
    return l.size() >= 3 && l.size() <= 120 && std::regex_search(l, creditLine());
}

std::string lowerAlnum(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c >= 0x80) out += static_cast<char>(c);  // letters outside ASCII are kept as they are
        else if (std::isalnum(c)) out += static_cast<char>(std::tolower(c));
    }
    return out;
}

// "Song (feat. X)" and "Song - 2011 Remaster" as LRCLIB knows them: "Song".
std::string cleanTitle(const std::string& s) {
    static const std::regex feat(R"(\s*[(\[](feat|ft|with|prod)\.?\s[^)\]]*[)\]])", std::regex::icase);
    static const std::regex edition(R"(\s*-\s*(remaster(ed)?|\d{4} remaster(ed)?|radio edit|single version|explicit).*$)",
                                    std::regex::icase);
    return trim(std::regex_replace(std::regex_replace(s, feat, ""), edition, ""));
}

std::string firstArtist(const std::string& s) {
    std::string out = s;
    for (const char* sep : {", ", " & ", " feat. ", " ft. ", " x ", " X ", "; "}) {
        const size_t at = out.find(sep);
        if (at != std::string::npos) out = out.substr(0, at);
    }
    return trim(out);
}

bool sameSong(const Json& o, const std::string& title, const std::string& artist) {
    const std::string t = lowerAlnum(cleanTitle(o.value("trackName", std::string())));
    const std::string a = lowerAlnum(o.value("artistName", std::string()));
    const std::string wantT = lowerAlnum(title), wantA = lowerAlnum(artist);
    return !t.empty() && (t == wantT || t.rfind(wantT, 0) == 0 || wantT.rfind(t, 0) == 0) &&
           (a.find(wantA) != std::string::npos || wantA.find(a) != std::string::npos);
}

std::string str(const Json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : std::string();
}

} // namespace

bool isTimed(const std::string& text) {
    static const std::regex timed(R"((^|\n)\s*\[\d{1,3}:\d{1,2})");
    return std::regex_search(text, timed);
}

std::vector<Line> parse(const std::string& text) {
    std::vector<Line> synced, plain;
    int64_t offset = 0;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = trim(unescape(text.substr(start, end - start)));
        start = end + 1;
        std::smatch m;
        if (std::regex_match(line, m, offsetLine())) {
            // A positive offset makes the lyrics come sooner.
            try {
                offset = std::stoll(m[1].str());
            } catch (...) {
            }
            continue;
        }
        if (isCredit(removeAll(removeAll(line, lineTag()), wordTag()))) continue;
        std::vector<int64_t> stamps;
        for (auto it = std::sregex_iterator(line.begin(), line.end(), lineTag()); it != std::sregex_iterator(); ++it)
            stamps.push_back(stamp(*it));
        if (!stamps.empty()) {
            auto [words, cues] = wordCues(removeAll(line, lineTag()));
            for (int64_t t : stamps) synced.push_back(Line{t, words, cues});
        } else if (!std::regex_match(line, metaLine())) {
            plain.push_back(Line{-1, wordCues(line).first, {}});
        }
    }
    if (!synced.empty()) {
        std::stable_sort(synced.begin(), synced.end(), [](const Line& a, const Line& b) { return a.timeMs < b.timeMs; });
        if (offset != 0)
            for (auto& l : synced) {
                l.timeMs = std::max<int64_t>(0, l.timeMs - offset);
                for (auto& c : l.cues) c.timeMs = std::max<int64_t>(0, c.timeMs - offset);
            }
        return synced;
    }
    while (!plain.empty() && plain.front().text.empty()) plain.erase(plain.begin());
    while (!plain.empty() && plain.back().text.empty()) plain.pop_back();
    return plain;
}

Json toJson(const std::vector<Line>& lines) {
    Json out = Json::array();
    for (const auto& l : lines) {
        Json j{{"timeMs", l.timeMs}, {"text", l.text}};
        if (!l.cues.empty()) {
            Json cues = Json::array();
            for (const auto& c : l.cues) cues.push_back(Json{{"pos", c.pos}, {"timeMs", c.timeMs}});
            j["cues"] = cues;
        }
        out.push_back(std::move(j));
    }
    return out;
}

std::string fromJellyfin(const Json& j) {
    auto it = j.find("Lyrics");
    if (it == j.end() || !it->is_array() || it->empty()) return {};
    const auto ts = [](int64_t ticks) {
        const int64_t ms = ticks / 10000;
        char buf[32];
        std::snprintf(buf, sizeof buf, "%02lld:%02lld.%02lld", static_cast<long long>(ms / 60000),
                      static_cast<long long>(ms / 1000 % 60), static_cast<long long>(ms % 1000 / 10));
        return std::string(buf);
    };
    std::string out;
    for (const Json& l : *it) {
        std::string text = str(l, "Text");
        std::string line;
        if (l.contains("Start") && l["Start"].is_number()) line += "[" + ts(l["Start"].get<int64_t>()) + "]";
        // Word timings (Cues), as <mm:ss.xx> before each word.
        auto cues = l.find("Cues");
        if (cues != l.end() && cues->is_array() && !cues->empty()) {
            std::vector<std::pair<int, int64_t>> marks;
            for (const Json& c : *cues)
                if (c.contains("Start") && c["Start"].is_number())
                    marks.emplace_back(std::clamp(c.value("Position", 0), 0, static_cast<int>(text.size())),
                                       c["Start"].get<int64_t>());
            std::sort(marks.begin(), marks.end());
            std::string withCues;
            size_t last = 0;
            for (const auto& [pos, start] : marks) {
                withCues += text.substr(last, pos - last) + "<" + ts(start) + ">";
                last = pos;
            }
            text = withCues + text.substr(last);
        }
        out += line + text + "\n";
    }
    return out;
}

std::string fromLrclib(HttpTransport& http, const std::string& title, const std::string& artist,
                       const std::string& albumArtist, const std::string& album, int64_t durationMs) {
    const auto get = [&](const std::string& path) -> std::optional<Json> {
        HttpRequest req;
        req.url = "https://lrclib.net/api" + path;
        req.headers = {{"Accept", "application/json"}, {"User-Agent", "Finstack (https://github.com/dxtchman/finstack)"}};
        req.timeoutMs = 10000;
        HttpResponse r = http.send(req);
        if (r.status == 404) return std::nullopt;
        if (!r.answered()) throw Error(ErrorCode::Network, "No answer from LRCLIB (" + r.error + ")");
        if (!r.ok()) throw Error(ErrorCode::Http, "LRCLIB answered " + std::to_string(r.status), r.status);
        try {
            return Json::parse(r.body);
        } catch (const std::exception&) {
            return std::nullopt;
        }
    };
    const std::string t = cleanTitle(title);
    const double secs = durationMs / 1000.0;
    // Band names can have "&" in them, so the whole name is tried before the first of several artists.
    std::vector<std::string> names;
    for (const std::string& n : {albumArtist, trim(artist.substr(0, artist.find(", "))), firstArtist(artist)}) {
        std::string lower = lowerAlnum(n);
        if (n.empty() || lower == "variousartists") continue;
        if (std::none_of(names.begin(), names.end(), [&](const std::string& x) { return lowerAlnum(x) == lower; }))
            names.push_back(n);
    }
    std::string plain;
    for (const auto& a : names) {
        std::string path = "/get?track_name=" + urlEncode(t) + "&artist_name=" + urlEncode(a) + "&album_name=" + urlEncode(album);
        if (secs > 0) path += "&duration=" + std::to_string(static_cast<long long>(secs));
        auto exact = get(path);
        if (exact && exact->is_object()) {
            if (exact->value("instrumental", false)) return "[00:00.00]♪ Instrumental ♪";
            if (!str(*exact, "syncedLyrics").empty()) return str(*exact, "syncedLyrics");
        }
        // The exact match can be an untimed copy when timed ones exist: look through every copy of the song.
        std::vector<Json> results;
        const auto search = [&](const std::string& q) {
            if (auto r = get("/search?" + q); r && r->is_array())
                for (auto& o : *r) results.push_back(o);
        };
        search("track_name=" + urlEncode(t) + "&artist_name=" + urlEncode(a));
        if (std::none_of(results.begin(), results.end(), [](const Json& o) { return !str(o, "syncedLyrics").empty(); }))
            search("q=" + urlEncode(a + " " + t));
        const auto gap = [&](const Json& o) { return secs <= 0 ? 0.0 : std::fabs(o.value("duration", 0.0) - secs); };
        const Json* best = nullptr;
        for (const auto& o : results)
            if (!str(o, "syncedLyrics").empty() && gap(o) <= 5 && sameSong(o, t, a) && (!best || gap(o) < gap(*best))) best = &o;
        if (best) return str(*best, "syncedLyrics");
        if (plain.empty()) {
            if (exact && exact->is_object() && !str(*exact, "plainLyrics").empty()) plain = str(*exact, "plainLyrics");
            else
                for (const auto& o : results)
                    if (!str(o, "plainLyrics").empty() && sameSong(o, t, a)) {
                        plain = str(o, "plainLyrics");
                        break;
                    }
        }
    }
    return plain;
}

} // namespace finstack::lyrics
