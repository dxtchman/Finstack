#pragma once

#include <optional>
#include <string>
#include <vector>

namespace finstack {

struct Url {
    std::string scheme;  // "http" or "https"
    std::string host;    // without brackets for IPv6
    int port = 0;        // 0: the scheme's default
    std::string path;    // starts with '/', may hold a query; "/" when empty

    static std::optional<Url> parse(const std::string& text);

    int effectivePort() const { return port != 0 ? port : (scheme == "https" ? 443 : 80); }
    // "https://host:port" (the port only when it is not the default)
    std::string origin() const;
    std::string str() const { return origin() + path; }
};

// Joins a server base URL ("http://nas:8096/jellyfin") and an API path ("/System/Info/Public").
std::string joinUrl(const std::string& base, const std::string& path);

// Percent-encodes one query value or path segment.
std::string urlEncode(const std::string& text);

// The addresses to try for what someone typed in the "server address" box, best guess first:
//   "https://media.example.com"  -> as typed (trailing slash dropped)
//   "media.example.com"          -> https://media.example.com, http://media.example.com,
//                                   http://media.example.com:8096
//   "192.168.1.10"               -> http://192.168.1.10:8096, http://192.168.1.10, https://192.168.1.10
//   "192.168.1.10:8096"          -> http://192.168.1.10:8096, https://192.168.1.10:8096
std::vector<std::string> candidateServerUrls(const std::string& typed);

} // namespace finstack
