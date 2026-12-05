#include "tokenizer.hpp"

#include <climits>
#include <fstream>

namespace sidecar {
namespace {

std::string base64Decode(const std::string& in) {
    static int table[256];
    static bool ready = false;
    if (!ready) {
        for (int& t : table) t = -1;
        const char* chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; i++) table[static_cast<unsigned char>(chars[i])] = i;
        ready = true;
    }
    std::string out;
    int val = 0, bits = -8;
    for (unsigned char c : in) {
        if (table[c] < 0) continue;
        val = (val << 6) + table[c];
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<char>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

// One code point from UTF-8 at i (advancing i); bad bytes come back as themselves.
uint32_t nextCodePoint(const std::string& s, size_t& i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (i + static_cast<size_t>(n) > s.size()) n = 1;
    uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k < n; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[i + static_cast<size_t>(k)]) & 0x3F);
    i += static_cast<size_t>(n);
    return cp;
}

bool isSpace(uint32_t c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f' || c == 0x85 || c == 0xA0 ||
           (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
bool isDigit(uint32_t c) { return (c >= '0' && c <= '9') || (c >= 0x660 && c <= 0x669) || (c >= 0xFF10 && c <= 0xFF19); }
// Letters: ASCII ones, and the letter blocks above (punctuation and symbol blocks left out).
bool isLetter(uint32_t c) {
    if (c < 0x80) return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    if (c < 0xC0) return c == 0xAA || c == 0xB5 || c == 0xBA;
    if (c == 0xD7 || c == 0xF7) return false;
    if (c >= 0x2000 && c <= 0x2BFF) return false;  // punctuation, symbols, arrows, shapes
    if (c >= 0x3000 && c <= 0x303F) return false;
    if (c >= 0xFF00 && c <= 0xFF20) return false;
    if (c >= 0x1F000) return false;               // emoji
    return !isSpace(c) && !isDigit(c);
}

} // namespace

bool BpeTokenizer::load(const std::string& path) {
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        const auto sp = line.find(' ');
        if (sp == std::string::npos) continue;
        ranks_[base64Decode(line.substr(0, sp))] = std::stoll(line.substr(sp + 1));
    }
    return !ranks_.empty();
}

void BpeTokenizer::bytePairs(const std::string& piece, std::vector<int64_t>& out) const {
    if (const auto it = ranks_.find(piece); it != ranks_.end()) {
        out.push_back(it->second);
        return;
    }
    std::vector<std::string> parts;
    for (char c : piece) parts.emplace_back(1, c);
    while (parts.size() > 1) {
        int64_t best = LLONG_MAX;
        size_t at = 0;
        for (size_t i = 0; i + 1 < parts.size(); i++) {
            const auto it = ranks_.find(parts[i] + parts[i + 1]);
            if (it != ranks_.end() && it->second < best) best = it->second, at = i;
        }
        if (best == LLONG_MAX) break;
        parts[at] += parts[at + 1];
        parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(at) + 1);
    }
    for (const auto& p : parts)
        if (const auto it = ranks_.find(p); it != ranks_.end()) out.push_back(it->second);
}

std::vector<int64_t> BpeTokenizer::encode(const std::string& text) const {
    // GPT-2's split: 's 't 're 've 'm 'll 'd | ?letters | ?digits | ?other | spaces not before a non-space | spaces
    std::vector<int64_t> out;
    std::vector<std::pair<uint32_t, std::string>> cps;  // code point and its bytes
    for (size_t i = 0; i < text.size();) {
        const size_t start = i;
        const uint32_t cp = nextCodePoint(text, i);
        cps.emplace_back(cp, text.substr(start, i - start));
    }
    const size_t n = cps.size();
    size_t i = 0;
    const auto lower = [](uint32_t c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; };
    while (i < n) {
        std::string piece;
        const uint32_t c = cps[i].first;
        // Contractions (tiktoken's r50k pattern is case-sensitive: lowercase only).
        if (c == '\'' && i + 1 < n) {
            const uint32_t a = cps[i + 1].first, b = i + 2 < n ? cps[i + 2].first : 0;
            int len = 0;
            if (a == 's' || a == 't' || a == 'm' || a == 'd') len = 2;
            else if ((a == 'r' && b == 'e') || (a == 'v' && b == 'e') || (a == 'l' && b == 'l')) len = 3;
            (void)lower;
            if (len) {
                for (int k = 0; k < len; k++) piece += cps[i + static_cast<size_t>(k)].second;
                i += static_cast<size_t>(len);
                bytePairs(piece, out);
                continue;
            }
        }
        size_t j = i;
        const bool lead = c == ' ' && i + 1 < n && !isSpace(cps[i + 1].first);
        const size_t k = lead ? i + 1 : i;
        const uint32_t d = cps[k].first;
        if (isLetter(d)) {
            j = k;
            while (j < n && isLetter(cps[j].first)) j++;
        } else if (isDigit(d)) {
            j = k;
            while (j < n && isDigit(cps[j].first)) j++;
        } else if (!isSpace(d)) {
            j = k;
            while (j < n && !isSpace(cps[j].first) && !isLetter(cps[j].first) && !isDigit(cps[j].first)) j++;
        } else {
            // Spaces: all but the last when a non-space follows (that one leads the next piece).
            j = i;
            while (j < n && isSpace(cps[j].first)) j++;
            if (j < n && j - i > 1) j--;
        }
        for (size_t m = i; m < j; m++) piece += cps[m].second;
        i = j;
        bytePairs(piece, out);
    }
    return out;
}

} // namespace sidecar
