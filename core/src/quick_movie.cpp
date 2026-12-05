#include "quick_movie.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace finstack::quick_movie {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::vector<std::string> wordsOf(const std::string& text) {
    std::vector<std::string> out;
    std::string w;
    for (char c : lower(text)) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '\'' || c == '-') w += c;
        else if (!w.empty()) out.push_back(std::move(w)), w.clear();
    }
    if (!w.empty()) out.push_back(std::move(w));
    return out;
}

// Words people use for a genre, by the genre's usual name on Jellyfin and Emby (TMDb's).
const std::vector<std::pair<std::string, std::vector<std::string>>>& genreWords() {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> g = {
        {"Comedy", {"funny", "comedy", "comedies", "laugh", "laughs", "hilarious", "silly", "lighthearted"}},
        {"Horror", {"scary", "horror", "creepy", "spooky", "terrifying", "slasher", "haunted"}},
        {"Romance", {"romantic", "romance", "love", "romcom", "rom-com"}},
        {"Action", {"action", "explosions", "explosive", "fights", "fighting", "martial"}},
        {"Thriller", {"thriller", "thrillers", "tense", "suspense", "suspenseful", "edge"}},
        {"Animation", {"animated", "animation", "cartoon", "cartoons", "anime", "pixar"}},
        {"Family", {"family", "kids", "children", "kid-friendly"}},
        {"Science Fiction", {"sci-fi", "scifi", "science", "space", "alien", "aliens", "futuristic", "robots", "robot"}},
        {"Documentary", {"documentary", "documentaries", "doc"}},
        {"Drama", {"drama", "dramatic", "emotional", "sad", "cry", "tearjerker"}},
        {"Mystery", {"mystery", "mysteries", "whodunit", "detective"}},
        {"War", {"war"}},
        {"Western", {"western", "westerns", "cowboy", "cowboys"}},
        {"Music", {"musical", "musicals", "music"}},
        {"Fantasy", {"fantasy", "magic", "magical", "dragons", "wizards"}},
        {"Crime", {"crime", "heist", "gangster", "gangsters", "mafia", "mob"}},
        {"Adventure", {"adventure", "adventures", "quest", "treasure"}},
        {"History", {"history", "historical", "period"}},
    };
    return g;
}

const std::set<std::string>& fillers() {
    static const std::set<std::string> f = {
        "a", "an", "the", "some", "something", "movie", "movies", "film", "films", "one", "that", "is", "and", "or",
        "with", "for", "to", "of", "from", "in", "on", "me", "i", "im", "i'm", "want", "wanna", "watch", "watching",
        "like", "feel", "feeling", "mood", "kind", "kinda", "sort", "please", "give", "show", "pick", "find", "good",
        "great", "best", "short", "quick", "long", "epic", "new", "recent", "latest", "old", "classic", "classics",
        "tonight", "now", "night", "really", "very", "bit", "little", "any", "anything", "surprise", "random", "can",
        "you", "what", "should", "could", "would", "it", "this", "not", "too", "under", "over", "minutes", "hour",
        "hours", "rated", "highly", "acclaimed", "again", "rewatch", "seen", "watched", "favorite", "favourite", "my",
        "we", "us", "our", "all", "time", "decade", "year", "years", "era", "vibe", "vibes", "something's", "about",
        "before", "i've", "ive", "maybe", "where", "there", "which", "lets", "let's", "have", "haven't", "been", "just",
    };
    return f;
}

} // namespace

Ask parse(const std::string& text, const std::vector<std::string>& serverGenres, int thisYear) {
    Ask a;
    const auto words = wordsOf(text);
    std::map<std::string, std::string> server;  // lowercase → the server's spelling
    for (const auto& g : serverGenres) server[lower(g)] = g;
    std::set<std::string> used;
    const auto addGenre = [&](const std::string& name) {
        const auto it = server.find(lower(name));
        if (it == server.end()) return false;
        if (std::find(a.genres.begin(), a.genres.end(), it->second) == a.genres.end()) a.genres.push_back(it->second);
        return true;
    };
    for (size_t i = 0; i < words.size(); i++) {
        const std::string& w = words[i];
        bool genre = false;
        for (const auto& [name, list] : genreWords())
            if (std::find(list.begin(), list.end(), w) != list.end()) {
                // "sci fi": two words.
                genre = addGenre(name) || genre;
                if (name == "Family") a.kids = true;
                // Science Fiction is "Sci-Fi & Fantasy" on some servers.
                if (name == "Science Fiction" && !genre) genre = addGenre("Sci-Fi & Fantasy") || addGenre("Sci-Fi");
            }
        if (w == "sci" && i + 1 < words.size() && words[i + 1] == "fi") {
            genre = addGenre("Science Fiction") || addGenre("Sci-Fi & Fantasy") || addGenre("Sci-Fi");
            used.insert("fi");
        }
        // A genre named as the server names it ("Documentary", "Film-Noir").
        if (!genre && server.count(w)) genre = addGenre(w);
        if (genre) used.insert(w);
    }
    // Decades and years: "80s", "1990s", "90's", "eighties", "from 1999".
    static const std::map<std::string, int> spelled = {{"sixties", 1960}, {"seventies", 1970}, {"eighties", 1980},
                                                        {"nineties", 1990}};
    const auto decade = [&](int from) {
        for (int y = from; y < from + 10 && y <= thisYear; y++) a.years.push_back(y);
    };
    for (const auto& w : words) {
        std::string d = w;
        d.erase(std::remove(d.begin(), d.end(), '\''), d.end());
        if (const auto s = spelled.find(d); s != spelled.end()) decade(s->second), used.insert(w);
        else if (d.size() == 3 && d[2] == 's' && std::isdigit(static_cast<unsigned char>(d[0])) && d[1] == '0') {
            const int x = d[0] - '0';
            decade(x <= 2 ? 2000 + x * 10 : 1900 + x * 10);
            used.insert(w);
        } else if (d.size() == 5 && d[4] == 's' && d[3] == '0' && std::all_of(d.begin(), d.begin() + 4, ::isdigit)) {
            decade(std::stoi(d.substr(0, 4)));
            used.insert(w);
        } else if (d.size() == 4 && std::all_of(d.begin(), d.end(), ::isdigit)) {
            const int y = std::stoi(d);
            if (y >= 1900 && y <= thisYear) a.years.push_back(y), used.insert(w);
        }
    }
    const auto has = [&](std::initializer_list<const char*> list) {
        for (const char* x : list)
            if (std::find(words.begin(), words.end(), x) != words.end()) return true;
        return false;
    };
    if (a.years.empty()) {
        if (has({"new", "recent", "latest"}))
            for (int y = thisYear - 3; y <= thisYear; y++) a.years.push_back(y);
        else if (has({"old", "classic", "classics"}))
            for (int y = 1930; y < 1980; y++) a.years.push_back(y);
    }
    if (has({"short", "quick"})) a.maxMinutes = 100;
    if (has({"long", "epic"})) a.minMinutes = 140;
    // "under 90 minutes", "under 2 hours".
    for (size_t i = 0; i + 2 < words.size(); i++)
        if (words[i] == "under" && std::all_of(words[i + 1].begin(), words[i + 1].end(), ::isdigit) && !words[i + 1].empty()) {
            const int n = std::stoi(words[i + 1]);
            if (words[i + 2].rfind("min", 0) == 0) a.maxMinutes = n;
            else if (words[i + 2].rfind("hour", 0) == 0) a.maxMinutes = n * 60;
            used.insert(words[i + 1]);
        }
    if (has({"good", "great", "best", "acclaimed", "rated", "masterpiece"})) a.minRating = 7.0;
    if (has({"again", "rewatch", "seen", "watched", "favorite", "favourite"})) a.rewatch = true;
    for (const auto& w : words)
        if (!used.count(w) && !fillers().count(w) && w.size() >= 4 && !std::all_of(w.begin(), w.end(), ::isdigit))
            a.words.push_back(w);
    return a;
}

std::string Ask::summary() const {
    std::string s;
    if (maxMinutes > 0 && maxMinutes <= 100) s += "short ";
    if (minMinutes >= 140) s += "long ";
    if (minRating > 0) s += "well-rated ";
    if (genres.empty()) s += "film";
    else {
        for (size_t i = 0; i < genres.size(); i++) {
            if (i) s += i + 1 == genres.size() ? " or " : ", ";
            s += lower(genres[i]);
        }
    }
    if (!years.empty()) {
        const int lo = *std::min_element(years.begin(), years.end()), hi = *std::max_element(years.begin(), years.end());
        if (lo == hi) s += " from " + std::to_string(lo);
        else if (hi - lo == 9 && lo % 10 == 0) s += " from the " + (lo >= 2000 ? std::to_string(lo) : std::to_string(lo % 100)) + "s";
        else s += " from " + std::to_string(lo) + " to " + std::to_string(hi);
    }
    if (!words.empty()) {
        s += " about";
        for (const auto& w : words) s += " " + w;
    }
    return (s[0] == 'a' || s[0] == 'e' || s[0] == 'i' || s[0] == 'o' || s[0] == 'u' ? "an " : "a ") + s;
}

double score(const Ask& a, const MediaItem& m, const std::set<std::string>& liked, double jitter) {
    if (m.userData.played && !a.rewatch) return -1;
    const int minutes = static_cast<int>(m.runtimeMs / 60000);
    if (a.maxMinutes > 0 && minutes > 0 && minutes > a.maxMinutes) return -1;
    if (a.minMinutes > 0 && minutes > 0 && minutes < a.minMinutes) return -1;
    if (!a.years.empty() && std::find(a.years.begin(), a.years.end(), m.year) == a.years.end()) return -1;
    if (a.minRating > 0 && m.communityRating > 0 && m.communityRating < a.minRating) return -1;
    if (a.kids) {
        static const std::set<std::string> family = {"G", "PG", "TV-Y", "TV-Y7", "TV-G", "TV-PG", "U", "0", "6", "7"};
        if (!m.officialRating.empty() && !family.count(m.officialRating)) return -1;
    }
    double s = jitter * 2.0;
    int matched = 0;
    for (const auto& g : m.genres) {
        if (std::find(a.genres.begin(), a.genres.end(), g) != a.genres.end()) matched++;
        if (liked.count(lower(g))) s += 0.6;
    }
    if (!a.genres.empty()) {
        if (matched == 0) return -1;
        s += 3.0 * matched;
    }
    const std::string text = lower(m.name + " " + m.overview);
    for (const auto& w : a.words)
        if (text.find(w) != std::string::npos) s += 2.5;
    if (m.communityRating > 0) s += m.communityRating / 2.5;
    return s;
}

std::string franchise(const std::string& name) {
    std::string n = lower(name);
    if (n.rfind("the ", 0) == 0) n = n.substr(4);
    if (const size_t colon = n.find(':'); colon != std::string::npos) n = n.substr(0, colon);
    else if (const size_t dash = n.find(" - "); dash != std::string::npos) n = n.substr(0, dash);
    // A number or "Part Two" at the end: "Toy Story 3", "Shrek 2", "Rocky IV", "Kill Bill Vol. 2".
    static const char* kTails[] = {" part two", " part three", " part four", " part 2", " part 3", " part 4", " part ii",
                                   " part iii", " vol. 2", " vol. 3", " volume 2", " chapter 2", " chapter 3", " chapter 4",
                                   " ii", " iii", " iv", " vi", " 2", " 3", " 4", " 5", " 6", " 7", " 8", " 9"};
    for (bool again = true; again;) {
        again = false;
        for (const char* t : kTails) {
            const std::string tail = t;
            if (n.size() > tail.size() + 2 && n.compare(n.size() - tail.size(), tail.size(), tail) == 0) {
                n.erase(n.size() - tail.size());
                again = true;
            }
        }
    }
    while (!n.empty() && !std::isalnum(static_cast<unsigned char>(n.back()))) n.pop_back();
    return n.size() >= 3 ? n : std::string();
}

std::string reply(const Ask& a, const MediaItem& m) {
    std::string line = "How about " + m.name + (m.year > 0 ? " (" + std::to_string(m.year) + ")" : "") + "?";
    std::string what;
    const int minutes = static_cast<int>(m.runtimeMs / 60000);
    if (minutes > 0) what += std::to_string(minutes) + "-minute ";
    std::string genre;
    for (const auto& g : m.genres)
        if (std::find(a.genres.begin(), a.genres.end(), g) != a.genres.end()) {
            genre = g;
            break;
        }
    if (genre.empty() && !m.genres.empty()) genre = m.genres.front();
    what += genre.empty() ? "film" : lower(genre);
    line += std::string(" ") + (what[0] == '8' || what.rfind("11-", 0) == 0 || what.rfind("18-", 0) == 0 || what[0] == 'a' || what[0] == 'e' || what[0] == 'i' || what[0] == 'o' ? "An " : "A ") + what;
    line += m.userData.played ? " you've seen before" : " you haven't seen yet";
    if (m.communityRating > 0) {
        char buf[32];
        std::snprintf(buf, sizeof buf, ", rated %.1f", m.communityRating);
        line += buf;
    }
    return line + ".";
}

} // namespace finstack::quick_movie
