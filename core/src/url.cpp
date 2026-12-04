#include "finstack/url.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace finstack {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

std::string trim(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

bool isIpv4(const std::string& host) {
    int parts = 0, digits = 0;
    for (char c : host) {
        if (c == '.') {
            if (digits == 0) return false;
            ++parts;
            digits = 0;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            if (++digits > 3) return false;
        } else {
            return false;
        }
    }
    return parts == 3 && digits > 0;
}

// Addresses that are almost always on a home network, where servers usually speak plain HTTP on 8096.
bool looksLocal(const std::string& host) {
    if (isIpv4(host)) return true;
    if (host.find(':') != std::string::npos) return true;  // IPv6 literal
    const std::string h = lower(host);
    if (h == "localhost") return true;
    if (h.find('.') == std::string::npos) return true;  // "nas", "server"
    const auto endsWith = [&](const char* suffix) {
        const std::string s(suffix);
        return h.size() > s.size() && h.compare(h.size() - s.size(), s.size(), s) == 0;
    };
    return endsWith(".local") || endsWith(".lan") || endsWith(".home") || endsWith(".internal");
}

} // namespace

std::optional<Url> Url::parse(const std::string& text) {
    const std::string t = trim(text);
    const size_t sep = t.find("://");
    if (sep == std::string::npos) return std::nullopt;
    Url u;
    u.scheme = lower(t.substr(0, sep));
    if (u.scheme != "http" && u.scheme != "https") return std::nullopt;
    std::string rest = t.substr(sep + 3);
    const size_t slash = rest.find_first_of("/?#");
    std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    u.path = slash == std::string::npos ? "/" : rest.substr(slash);
    if (!u.path.empty() && u.path[0] != '/') u.path = "/" + u.path;
    const size_t at = authority.rfind('@');  // drop user:password@
    if (at != std::string::npos) authority = authority.substr(at + 1);
    if (authority.empty()) return std::nullopt;

    std::string portText;
    if (authority[0] == '[') {
        const size_t close = authority.find(']');
        if (close == std::string::npos) return std::nullopt;
        u.host = authority.substr(1, close - 1);
        if (close + 1 < authority.size()) {
            if (authority[close + 1] != ':') return std::nullopt;
            portText = authority.substr(close + 2);
        }
    } else {
        const size_t colon = authority.rfind(':');
        if (colon != std::string::npos) {
            u.host = authority.substr(0, colon);
            portText = authority.substr(colon + 1);
        } else {
            u.host = authority;
        }
    }
    if (u.host.empty()) return std::nullopt;
    if (!portText.empty()) {
        if (portText.size() > 5 || !std::all_of(portText.begin(), portText.end(),
                                                [](unsigned char c) { return std::isdigit(c); }))
            return std::nullopt;
        u.port = std::stoi(portText);
        if (u.port <= 0 || u.port > 65535) return std::nullopt;
        if (u.port == (u.scheme == "https" ? 443 : 80)) u.port = 0;
    }
    return u;
}

std::string Url::origin() const {
    std::string h = host.find(':') != std::string::npos ? "[" + host + "]" : host;
    std::string s = scheme + "://" + h;
    if (port != 0) s += ":" + std::to_string(port);
    return s;
}

std::string joinUrl(const std::string& base, const std::string& path) {
    std::string b = base;
    while (!b.empty() && b.back() == '/') b.pop_back();
    if (path.empty()) return b;
    return path[0] == '/' ? b + path : b + "/" + path;
}

std::string urlEncode(const std::string& text) {
    std::string out;
    for (unsigned char c : text) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            char buf[4];
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out;
}

std::vector<std::string> candidateServerUrls(const std::string& typed) {
    std::string t = trim(typed);
    while (!t.empty() && t.back() == '/') t.pop_back();
    if (t.empty()) return {};

    std::vector<std::string> out;
    const auto add = [&](const std::string& s) {
        if (std::find(out.begin(), out.end(), s) == out.end()) out.push_back(s);
    };
    const auto strip = [](std::string s) {
        while (!s.empty() && s.back() == '/') s.pop_back();
        return s;
    };

    if (t.find("://") != std::string::npos) {
        auto u = Url::parse(t);
        if (u) add(strip(u->str()));
        return out;
    }

    auto u = Url::parse("http://" + t);
    if (!u) return {};
    const std::string path = u->path == "/" ? "" : strip(u->path);
    const auto with = [&](const char* scheme, int port) {
        Url v = *u;
        v.scheme = scheme;
        v.port = port;
        if (v.port == (v.scheme == std::string("https") ? 443 : 80)) v.port = 0;
        return v.origin() + path;
    };

    if (u->port != 0) {
        add(with("http", u->port));
        add(with("https", u->port));
    } else if (looksLocal(u->host)) {
        add(with("http", 8096));
        add(with("http", 0));
        add(with("https", 0));
    } else {
        add(with("https", 0));
        add(with("http", 0));
        add(with("http", 8096));
    }
    return out;
}

} // namespace finstack
