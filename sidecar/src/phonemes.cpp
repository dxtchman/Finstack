#include "phonemes.hpp"

#include <cctype>
#include <fstream>
#include <sstream>

namespace sidecar {
namespace {

const char* kOnes[] = {"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten", "eleven",
                       "twelve", "thirteen", "fourteen", "fifteen", "sixteen", "seventeen", "eighteen", "nineteen"};
const char* kTens[] = {"", "", "twenty", "thirty", "forty", "fifty", "sixty", "seventy", "eighty", "ninety"};

void number(long long n, std::vector<std::string>& out) {
    if (n < 0) {
        out.push_back("minus");
        n = -n;
    }
    if (n < 20) {
        out.push_back(kOnes[n]);
        return;
    }
    if (n < 100) {
        out.push_back(kTens[n / 10]);
        if (n % 10) out.push_back(kOnes[n % 10]);
        return;
    }
    if (n < 1000) {
        out.push_back(kOnes[n / 100]);
        out.push_back("hundred");
        if (n % 100) number(n % 100, out);
        return;
    }
    const struct { long long size; const char* name; } scales[] = {{1000000000LL, "billion"}, {1000000LL, "million"}, {1000LL, "thousand"}};
    for (const auto& s : scales) {
        if (n >= s.size) {
            number(n / s.size, out);
            out.push_back(s.name);
            if (n % s.size) number(n % s.size, out);
            return;
        }
    }
}

// "1999" → "nineteen ninety nine", "2005" → "two thousand five", "2010" → "twenty ten".
void year(int y, std::vector<std::string>& out) {
    if (y >= 2000 && y < 2010) {
        number(y, out);
        return;
    }
    number(y / 100, out);
    if (y % 100 == 0) out.push_back("hundred");
    else if (y % 100 < 10) {
        out.push_back("oh");
        number(y % 100, out);
    } else {
        number(y % 100, out);
    }
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

const std::unordered_map<std::string, std::string>& abbreviations() {
    static const std::unordered_map<std::string, std::string> m = {
        {"dr", "doctor"}, {"mr", "mister"}, {"mrs", "missus"}, {"ms", "miz"}, {"st", "saint"}, {"feat", "featuring"},
        {"ft", "featuring"}, {"vs", "versus"}, {"vol", "volume"}, {"pt", "part"}, {"no", "number"}, {"jr", "junior"},
        {"sr", "senior"}, {"dj", "d j"}, {"mc", "m c"}, {"tv", "t v"}, {"uk", "u k"}, {"usa", "u s a"}, {"ep", "e p"},
        {"lp", "l p"}, {"bpm", "b p m"}, {"&", "and"}, {"+", "plus"}, {"%", "percent"}, {"@", "at"}, {"#", "number"},
    };
    return m;
}

} // namespace

bool Phonemizer::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) return false;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream ss(line);
        std::string word, sound;
        if (!(ss >> word)) continue;
        std::vector<std::string> sounds;
        while (ss >> sound) sounds.push_back(sound);
        if (!sounds.empty()) words_.emplace(lower(word), std::move(sounds));
    }
    return !words_.empty();
}

std::vector<std::string> Phonemizer::words(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    const auto flush = [&] {
        if (cur.empty()) return;
        std::string w = cur;
        cur.clear();
        // Numbers: years read as years, others as numbers; "3rd" and friends as ordinals.
        bool digits = true;
        for (char c : w) digits = digits && std::isdigit(static_cast<unsigned char>(c));
        if (digits) {
            const long long n = w.size() > 15 ? 0 : std::stoll(w);
            if (w.size() == 4 && n >= 1100 && n <= 2099) year(static_cast<int>(n), out);
            else number(n, out);
            return;
        }
        std::string l = lower(w);
        if (l.size() > 2 && std::isdigit(static_cast<unsigned char>(l[0]))) {
            const std::string tail = l.substr(l.size() - 2);
            if (tail == "st" || tail == "nd" || tail == "rd" || tail == "th") {
                std::vector<std::string> n;
                number(std::stoll(l.substr(0, l.size() - 2)), n);
                // "two" → "second" and so on for the last word.
                static const std::unordered_map<std::string, std::string> ord = {
                    {"one", "first"}, {"two", "second"}, {"three", "third"}, {"five", "fifth"}, {"eight", "eighth"},
                    {"nine", "ninth"}, {"twelve", "twelfth"}};
                std::string& last = n.back();
                if (auto it = ord.find(last); it != ord.end()) last = it->second;
                else if (last.back() == 'y') last = last.substr(0, last.size() - 1) + "ieth";
                else last += "th";
                out.insert(out.end(), n.begin(), n.end());
                return;
            }
        }
        if (auto it = abbreviations().find(l); it != abbreviations().end()) {
            std::istringstream ss(it->second);
            std::string part;
            while (ss >> part) out.push_back(part);
            return;
        }
        out.push_back(l);
    };
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u) || c == '\'' || (u >= 0x80)) {
            // A digit next to a letter starts a new word ("2Pac" stays together; "AC/DC" splits at the slash).
            cur += c;
        } else if (c == '.' && !cur.empty() && i + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1])) &&
                   std::isdigit(static_cast<unsigned char>(cur.back()))) {
            flush();
            out.push_back("point");
        } else {
            flush();
            if (c == '&' || c == '+' || c == '%' || c == '@' || c == '#') {
                auto it = abbreviations().find(std::string(1, c));
                std::istringstream ss(it->second);
                std::string part;
                while (ss >> part) out.push_back(part);
            } else if (c == '.' || c == ',' || c == '!' || c == '?' || c == ';' || c == ':' || c == '-') {
                // Punctuation stays: it's where the voice breathes.
                if (c == '-' && (out.empty() || out.back() == "-")) continue;
                out.push_back(c == ';' || c == ':' || c == '-' ? "," : std::string(1, c));
            }
        }
    }
    flush();
    return out;
}

void Phonemizer::say(const std::string& word, std::vector<std::string>& out) const {
    if (auto it = words_.find(word); it != words_.end()) {
        out.insert(out.end(), it->second.begin(), it->second.end());
        return;
    }
    // "artist's" → "artist" + 's'; "rock-n-roll" in parts.
    if (word.size() > 2 && word.compare(word.size() - 2, 2, "'s") == 0) {
        if (auto it = words_.find(word.substr(0, word.size() - 2)); it != words_.end()) {
            out.insert(out.end(), it->second.begin(), it->second.end());
            out.push_back("z");
            return;
        }
    }
    // Not in the dictionary: spelled out a letter at a time (the dictionary has the letters' names).
    for (char c : word) {
        const std::string letter(1, c);
        if (auto it = words_.find(letter); it != words_.end()) out.insert(out.end(), it->second.begin(), it->second.end());
    }
}

std::vector<std::vector<std::string>> Phonemizer::sentences(const std::string& text) const {
    std::vector<std::vector<std::string>> out(1);
    for (const std::string& w : words(text)) {
        if (w == "." || w == "!" || w == "?") {
            out.back().push_back(w);
            out.emplace_back();
        } else if (w == ",") {
            if (!out.back().empty()) out.back().push_back(",");
        } else {
            if (!out.back().empty() && out.back().back() != ",") out.back().push_back(" ");
            say(w, out.back());
        }
    }
    while (!out.empty() && out.back().empty()) out.pop_back();
    return out;
}

} // namespace sidecar
