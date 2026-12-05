#include "radio.hpp"

#include <algorithm>

#include "finstack/error.hpp"
#include "finstack/url.hpp"

namespace finstack::radio {

Json stationSong(const Json& e) {
    const auto str = [&](const char* k) { return e.contains(k) && e[k].is_string() ? e[k].get<std::string>() : std::string(); };
    std::string about = str("country");
    std::string tags = str("tags");
    if (tags.size() > 40) tags = tags.substr(0, tags.rfind(',', 40));
    if (!tags.empty()) about += (about.empty() ? "" : " · ") + tags;
    std::string url = str("url_resolved");
    if (url.empty()) url = str("url");
    Json j{{"id", "radio:" + str("stationuuid")},
           {"name", str("name")},
           {"albumArtist", about},
           {"streamUrl", url},
           {"radio", true},
           {"accountId", ""},
           {"codec", str("codec")},
           {"images", Json{{"primary", str("favicon")}}}};
    if (e.contains("bitrate") && e["bitrate"].is_number()) j["bitrate"] = e["bitrate"];
    return j;
}

Json search(HttpTransport& http, const std::string& name, int limit) {
    std::string path = name.empty() ? "/json/stations/topclick/" + std::to_string(limit) + "?hidebroken=true"
                                    : "/json/stations/search?name=" + urlEncode(name) + "&limit=" + std::to_string(limit) +
                                          "&hidebroken=true&order=clickcount&reverse=true";
    HttpRequest req;
    req.url = "https://all.api.radio-browser.info" + path;
    req.headers = {{"User-Agent", "Finstack/0.1"}, {"Accept", "application/json"}};
    req.timeoutMs = 15000;
    HttpResponse r = http.send(req);
    if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the radio directory (" + r.error + ")");
    if (!r.ok()) throw Error(ErrorCode::Http, "The radio directory answered " + std::to_string(r.status), r.status);
    Json list;
    try {
        list = Json::parse(r.body);
    } catch (const std::exception&) {
        throw Error(ErrorCode::Parse, "The radio directory's answer couldn't be read");
    }
    Json out = Json::array();
    if (!list.is_array()) return out;
    for (const auto& e : list) {
        if (!e.is_object() || e.value("hls", 0) == 1) continue;
        Json s = stationSong(e);
        if (!s["streamUrl"].get<std::string>().empty()) out.push_back(std::move(s));
    }
    return out;
}

} // namespace finstack::radio
