#include "finstack/http.hpp"

#include <algorithm>
#include <cctype>

namespace finstack {

namespace {
bool equalsIgnoreCase(const std::string& a, const std::string& b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
               return std::tolower(x) == std::tolower(y);
           });
}
} // namespace

std::string HttpResponse::header(const std::string& name) const {
    for (const auto& [k, v] : headers)
        if (equalsIgnoreCase(k, name)) return v;
    return {};
}

std::string joinHeaderLines(const Headers& headers) {
    std::string out;
    for (const auto& [k, v] : headers) {
        if (!out.empty()) out += '\n';
        out += k;
        out += ": ";
        out += v;
    }
    return out;
}

Headers splitHeaderLines(const std::string& lines) {
    Headers out;
    size_t start = 0;
    while (start <= lines.size()) {
        size_t end = lines.find('\n', start);
        if (end == std::string::npos) end = lines.size();
        std::string line = lines.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t colon = line.find(':');
        if (colon != std::string::npos && colon > 0) {
            std::string value = line.substr(colon + 1);
            const size_t first = value.find_first_not_of(" \t");
            value = first == std::string::npos ? "" : value.substr(first);
            out.emplace_back(line.substr(0, colon), value);
        }
        start = end + 1;
    }
    return out;
}

} // namespace finstack
