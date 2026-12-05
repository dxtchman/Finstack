#include "autoeq.hpp"

#include <algorithm>
#include <cctype>
#include <regex>

namespace finstack::autoeq {
namespace {

std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (unsigned char c : s) {
        if (std::isalnum(c)) cur += static_cast<char>(std::tolower(c));
        else if (!cur.empty()) out.push_back(std::move(cur)), cur.clear();
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

} // namespace

std::vector<Entry> parseIndex(const std::string& text) {
    static const std::regex line(R"(^- \[(.+)\]\(\./(.+)\) by (.+)$)");
    std::vector<Entry> out;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string l = text.substr(start, end - start);
        while (!l.empty() && (l.back() == '\r' || l.back() == ' ')) l.pop_back();
        std::smatch m;
        if (std::regex_match(l, m, line)) out.push_back(Entry{m[1].str(), m[3].str(), m[2].str()});
        start = end + 1;
    }
    return out;
}

std::string parametricPath(const Entry& e) {
    std::string folder = e.path;
    while (!folder.empty() && folder.back() == '/') folder.pop_back();
    const size_t slash = folder.rfind('/');
    return folder + "/" + (slash == std::string::npos ? folder : folder.substr(slash + 1)) + "%20ParametricEQ.txt";
}

std::optional<sonica::AutoEqProfile> parseParametric(const std::string& name, const std::string& source,
                                                     const std::string& text) {
    static const std::regex preamp(R"(^Preamp:\s*(-?[\d.]+)\s*dB)", std::regex::icase);
    static const std::regex filter(
        R"(^Filter\s*\d+:\s*ON\s+(PK|LSC|HSC|LS|HS)\s+Fc\s+([\d.]+)\s*Hz\s+Gain\s+(-?[\d.]+)\s*dB(?:\s+Q\s+([\d.]+))?)",
        std::regex::icase);
    sonica::AutoEqProfile p;
    p.name = name;
    p.source = source;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string l = text.substr(start, end - start);
        start = end + 1;
        while (!l.empty() && std::isspace(static_cast<unsigned char>(l.front()))) l.erase(l.begin());
        std::smatch m;
        try {
            if (std::regex_search(l, m, preamp)) p.preamp = std::stof(m[1].str());
            if (!std::regex_search(l, m, filter)) continue;
            const std::string t = lower(m[1].str());
            sonica::AutoEqFilter f;
            f.type = t == "ls" || t == "lsc" ? "LSC" : t == "hs" || t == "hsc" ? "HSC" : "PK";
            f.fc = std::stof(m[2].str());
            f.gain = std::stof(m[3].str());
            f.q = m[4].matched ? std::stof(m[4].str()) : 0.707f;
            if (f.fc >= 10 && f.fc <= 24000 && f.q > 0 && f.gain >= -30 && f.gain <= 30) p.filters.push_back(f);
        } catch (const std::exception&) {
        }
    }
    if (p.filters.empty()) return std::nullopt;
    if (p.filters.size() > static_cast<size_t>(sonica::AutoEqFormat::MAX_FILTERS))
        p.filters.resize(sonica::AutoEqFormat::MAX_FILTERS);
    p.preamp = std::clamp(p.preamp, -30.f, 0.f);
    return p;
}

std::vector<Entry> matches(const std::vector<Entry>& all, const std::string& query) {
    const auto want = words(query);
    if (want.empty()) return std::vector<Entry>(all.begin(), all.begin() + std::min<size_t>(200, all.size()));
    static const std::vector<std::string> trust = {"oratory1990", "crinacle", "rtings", "innerfidelity", "headphone.com"};
    const auto rank = [&](const Entry& e) {
        const std::string s = lower(e.source);
        for (size_t i = 0; i < trust.size(); i++)
            if (s.find(trust[i]) != std::string::npos) return static_cast<int>(i);
        return static_cast<int>(trust.size());
    };
    struct Scored {
        const Entry* e;
        int hits, length, trust;
    };
    std::vector<Scored> scored;
    for (const auto& e : all) {
        const auto have = words(e.name);
        std::string joined;
        for (const auto& w : have) joined += w;
        int hits = 0;
        for (const auto& w : want)
            if (std::any_of(have.begin(), have.end(), [&](const std::string& h) { return h.rfind(w, 0) == 0; }) ||
                joined.find(w) != std::string::npos)
                hits++;
        if (hits > 0) scored.push_back({&e, hits, static_cast<int>(have.size()), rank(e)});
    }
    const int need = static_cast<int>(want.size());
    std::vector<Scored> pool;
    for (const auto& s : scored)
        if (s.hits == need) pool.push_back(s);
    if (pool.empty())
        for (const auto& s : scored)
            if (s.hits * 2 >= need) pool.push_back(s);
    std::stable_sort(pool.begin(), pool.end(), [](const Scored& a, const Scored& b) {
        if (a.hits != b.hits) return a.hits > b.hits;
        if (a.length != b.length) return a.length < b.length;
        return a.trust < b.trust;
    });
    std::vector<Entry> out;
    for (const auto& s : pool) {
        if (out.size() == 200) break;
        out.push_back(*s.e);
    }
    return out;
}

Json toJson(const sonica::AutoEqProfile& p) {
    Json filters = Json::array();
    for (const auto& f : p.filters) filters.push_back(Json{{"type", f.type}, {"fc", f.fc}, {"gain", f.gain}, {"q", f.q}});
    return Json{{"name", p.name}, {"source", p.source}, {"preamp", p.preamp}, {"filters", filters}};
}

std::optional<sonica::AutoEqProfile> profileFrom(const Json& j) {
    if (!j.is_object()) return std::nullopt;
    sonica::AutoEqProfile p;
    p.name = j.value("name", std::string());
    p.source = j.value("source", std::string());
    p.preamp = std::clamp(j.value("preamp", 0.f), -30.f, 0.f);
    if (auto it = j.find("filters"); it != j.end() && it->is_array())
        for (const auto& f : *it) {
            if (!f.is_object()) continue;
            sonica::AutoEqFilter x;
            x.type = f.value("type", std::string("PK"));
            if (x.type != "PK" && x.type != "LSC" && x.type != "HSC") x.type = "PK";
            x.fc = std::clamp(f.value("fc", 1000.f), 10.f, 24000.f);
            x.gain = std::clamp(f.value("gain", 0.f), -30.f, 30.f);
            x.q = std::clamp(f.value("q", 0.707f), 0.05f, 20.f);
            p.filters.push_back(x);
            if (p.filters.size() == static_cast<size_t>(sonica::AutoEqFormat::MAX_FILTERS)) break;
        }
    if (p.filters.empty()) return std::nullopt;
    return p;
}

} // namespace finstack::autoeq
