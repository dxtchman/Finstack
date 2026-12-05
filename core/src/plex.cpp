// Plex Media Server: movies, shows and music.
//
// Signing in is a code typed at plex.tv/link (a plex.tv PIN), through the same steps as Jellyfin's Quick Connect:
// quickConnectStart asks plex.tv for a code, quickConnectCheck asks whether it was linked, and quickConnectSignIn
// finds this server among the account's servers and keeps the token for it (a shared server has its own).
//
// Everything after that is the server's own API with X-Plex-Token. Artwork and stream addresses carry the token in
// the query, since the image loader and the players don't add headers.
#include <algorithm>
#include <chrono>
#include <cstdio>

#include "finstack/connector.hpp"
#include "finstack/error.hpp"
#include "finstack/json.hpp"
#include "finstack/log.hpp"
#include "finstack/url.hpp"

namespace finstack {
namespace {

constexpr const char* kPlexTv = "https://plex.tv";
constexpr int kTimeoutMs = 15000;
constexpr int kLongTimeoutMs = 60000;
constexpr int kPosterWidth = 500;

// Plex's own type numbers, for /library/sections/{key}/all?type=...
int plexType(ItemType t) {
    switch (t) {
    case ItemType::Movie: return 1;
    case ItemType::Series: return 2;
    case ItemType::Season: return 3;
    case ItemType::Episode: return 4;
    case ItemType::MusicArtist: return 8;
    case ItemType::MusicAlbum: return 9;
    case ItemType::Audio: return 10;
    default: return 0;
    }
}

ItemType fromPlex(const std::string& type) {
    if (type == "movie") return ItemType::Movie;
    if (type == "show") return ItemType::Series;
    if (type == "season") return ItemType::Season;
    if (type == "episode") return ItemType::Episode;
    if (type == "artist") return ItemType::MusicArtist;
    if (type == "album") return ItemType::MusicAlbum;
    if (type == "track") return ItemType::Audio;
    if (type == "playlist") return ItemType::Playlist;
    if (type == "collection") return ItemType::BoxSet;
    return ItemType::Unknown;
}

std::string s(const Json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_number_integer()) return std::to_string(it->get<long long>());
    return {};
}
long long n(const Json& j, const char* key, long long fallback = 0) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return fallback;
    if (it->is_number()) return it->get<long long>();
    if (it->is_string()) {
        try {
            return std::stoll(it->get<std::string>());
        } catch (...) {
        }
    }
    return fallback;
}
double d(const Json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_number() ? it->get<double>() : 0.0;
}
const Json& arr(const Json& j, const char* key) {
    static const Json empty = Json::array();
    auto it = j.find(key);
    return it != j.end() && it->is_array() ? *it : empty;
}

// Seconds since 1970 as ISO 8601 UTC, and back.
std::string isoFromEpoch(long long t) {
    if (t <= 0) return {};
    long long days = t / 86400, rem = t % 86400;
    // Civil from days (Howard Hinnant's algorithm).
    days += 719468;
    const long long era = (days >= 0 ? days : days - 146096) / 146097;
    const long long doe = days - era * 146097;
    const long long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = yoe + era * 400;
    const long long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long long mp = (5 * doy + 2) / 153;
    const long long dd = doy - (153 * mp + 2) / 5 + 1;
    const long long mm = mp < 10 ? mp + 3 : mp - 9;
    if (mm <= 2) y++;
    char buf[96];
    std::snprintf(buf, sizeof buf, "%04lld-%02lld-%02lldT%02lld:%02lld:%02lldZ", y, mm, dd, rem / 3600, rem % 3600 / 60,
                  rem % 60);
    return buf;
}
long long epochFromIso(const std::string& iso) {
    int y = 0, m = 0, dd = 0, hh = 0, mi = 0, ss = 0;
    if (std::sscanf(iso.c_str(), "%d-%d-%dT%d:%d:%d", &y, &m, &dd, &hh, &mi, &ss) < 3) return 0;
    y -= m <= 2;
    const long long era = (y >= 0 ? y : y - 399) / 400;
    const long long yoe = y - era * 400;
    const long long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + dd - 1;
    const long long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    const long long days = era * 146097 + doe - 719468;
    return days * 86400 + hh * 3600 + mi * 60 + ss;
}

class Params {
public:
    Params& add(const std::string& k, const std::string& v) {
        if (!v.empty()) s_ += (s_.empty() ? "?" : "&") + k + "=" + urlEncode(v);
        return *this;
    }
    Params& add(const std::string& k, long long v) { return add(k, std::to_string(v)); }
    // A filter such as updatedAt>=123: the operator is part of the key.
    Params& raw(const std::string& kv) {
        s_ += (s_.empty() ? "?" : "&") + kv;
        return *this;
    }
    const std::string& str() const { return s_; }

private:
    std::string s_;
};

class PlexConnector : public Connector {
public:
    PlexConnector(HttpTransport& http, ClientIdentity identity) : http_(http), id_(std::move(identity)) {}

    ServerKind kind() const override { return ServerKind::Plex; }

    // ---------------------------------------------------------------- servers and sign-in

    ServerInfo probe(const std::string& baseUrl) override {
        HttpRequest req;
        req.url = joinUrl(baseUrl, "/identity");
        req.headers = {{"Accept", "application/json"}};
        req.timeoutMs = 6000;
        HttpResponse r = http_.send(req);
        if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the server (" + r.error + ")");
        Json mc = container(r, "server information");
        ServerInfo info;
        info.kind = ServerKind::Plex;
        info.id = s(mc, "machineIdentifier");
        info.version = s(mc, "version");
        info.product = "Plex Media Server";
        info.name = "Plex Media Server";
        info.url = baseUrl;
        while (!info.url.empty() && info.url.back() == '/') info.url.pop_back();
        if (info.id.empty()) throw Error(ErrorCode::Parse, "This address answered, but not as a Plex server");
        return info;
    }

    SignInResult signIn(const ServerInfo&, const std::string&, const std::string&) override {
        throw Error(ErrorCode::Unsupported, "Plex signs in with a code: choose Sign in with a code");
    }

    bool quickConnectEnabled(const ServerInfo&) override { return true; }

    QuickConnectCode quickConnectStart(const ServerInfo&) override {
        HttpResponse r = plexTv("POST", "/api/v2/pins?strong=false", "");
        check(r, "plex.tv");
        Json j = parse(r, "plex.tv");
        QuickConnectCode c{s(j, "code"), s(j, "id")};
        if (c.code.empty() || c.secret.empty()) throw Error(ErrorCode::Parse, "plex.tv sent no code");
        return c;
    }

    bool quickConnectCheck(const ServerInfo&, const std::string& secret) override {
        HttpResponse r = plexTv("GET", "/api/v2/pins/" + urlEncode(secret), "");
        if (r.status == 404) throw Error(ErrorCode::Auth, "The code ran out. Ask for a new one.", 404);
        check(r, "plex.tv");
        return !s(parse(r, "plex.tv"), "authToken").empty();
    }

    SignInResult quickConnectSignIn(const ServerInfo& server, const std::string& secret) override {
        HttpResponse r = plexTv("GET", "/api/v2/pins/" + urlEncode(secret), "");
        check(r, "plex.tv");
        const std::string accountToken = s(parse(r, "plex.tv"), "authToken");
        if (accountToken.empty()) throw Error(ErrorCode::Auth, "The code hasn't been linked yet");
        SignInResult out;
        out.server = server;
        // Who signed in.
        HttpResponse u = plexTv("GET", "/api/v2/user", "", accountToken);
        check(u, "plex.tv");
        Json user = parse(u, "plex.tv");
        out.userId = s(user, "id").empty() ? s(user, "uuid") : s(user, "id");
        out.userName = s(user, "username").empty() ? s(user, "title") : s(user, "username");
        // This server's own token (a server shared with the account has one of its own).
        out.token = accountToken;
        HttpResponse res = plexTv("GET", "/api/v2/resources?includeHttps=1", "", accountToken);
        if (res.ok()) {
            for (const Json& d : parse(res, "plex.tv")) {
                if (s(d, "clientIdentifier") != server.id) continue;
                if (!s(d, "accessToken").empty()) out.token = s(d, "accessToken");
                if (!s(d, "name").empty()) out.server.name = s(d, "name");
            }
        }
        return out;
    }

    void signOut(const Session&) override {}

    // ---------------------------------------------------------------- libraries

    std::vector<Library> libraries(const Session& session) override {
        Json mc = get(session, "/library/sections", "the libraries");
        std::vector<Library> out;
        int index = 0;
        for (const Json& dir : arr(mc, "Directory")) {
            const std::string type = s(dir, "type");
            Library l;
            l.id = s(dir, "key");
            l.name = s(dir, "title");
            l.collectionType = type == "movie" ? "movies" : type == "show" ? "tvshows" : type == "artist" ? "music"
                               : type == "photo" ? "photos" : "";
            l.tab = tabForCollection(l.collectionType, l.name);
            l.imageTag = s(dir, "thumb").empty() ? s(dir, "composite") : s(dir, "thumb");
            l.sortIndex = index++;
            out.push_back(std::move(l));
        }
        return out;
    }

    std::string libraryImageUrl(const Session& session, const Library& library, int width) override {
        return image(session, library.imageTag, width > 0 ? width : kPosterWidth);
    }

    // ---------------------------------------------------------------- browsing

    ItemPage items(const Session& session, const ItemQuery& q) override {
        ItemPage page;
        page.start = q.start;
        const int size = std::clamp(q.limit > 0 ? q.limit : 100, 1, 500);
        if (!q.ids.empty()) {
            std::string list;
            for (const auto& id : q.ids) list += (list.empty() ? "" : ",") + id;
            Json mc = get(session, "/library/metadata/" + list, "the items");
            for (const Json& m : arr(mc, "Metadata")) page.items.push_back(parse(session, m));
            page.total = static_cast<int>(page.items.size());
            return page;
        }
        if (!q.albumId.empty()) {
            Json mc = get(session, "/library/metadata/" + urlEncode(q.albumId) + "/children", "the album");
            for (const Json& m : arr(mc, "Metadata")) page.items.push_back(parse(session, m));
            page.total = static_cast<int>(page.items.size());
            return page;
        }
        Params p;
        if (!q.recursive) {
            // One level: a section's folders, or what's inside an item.
            std::string path = q.parentId.find('/') == std::string::npos && isSection(session, q.parentId)
                                   ? "/library/sections/" + urlEncode(q.parentId) + "/folder"
                                   : "/library/metadata/" + urlEncode(q.parentId) + "/children";
            p.add("X-Plex-Container-Start", q.start).add("X-Plex-Container-Size", size);
            Json mc = get(session, path + p.str(), "the folder");
            for (const Json& m : arr(mc, "Metadata")) page.items.push_back(parse(session, m));
            for (const Json& m : arr(mc, "Directory")) page.items.push_back(parse(session, m));
            page.total = static_cast<int>(n(mc, "totalSize", static_cast<long long>(page.items.size())));
            return page;
        }
        const int type = q.types.size() == 1 ? plexType(q.types[0]) : 0;
        if (type > 0) p.add("type", type);
        p.add("sort", sortKey(q.sortBy, q.descending));
        if (!q.search.empty()) p.add("title", q.search);
        if (q.favoritesOnly) p.raw("userRating>>=9");
        if (q.played) p.raw(*q.played ? "unwatched=0" : "unwatched=1");
        if (!q.changedSince.empty()) p.raw("updatedAt>=" + std::to_string(epochFromIso(q.changedSince)));
        if (!q.userChangedSince.empty()) p.raw("lastViewedAt>=" + std::to_string(epochFromIso(q.userChangedSince)));
        if (!q.genres.empty()) p.add("genre", q.genres.front());
        p.add("X-Plex-Container-Start", q.start).add("X-Plex-Container-Size", size);
        Json mc = get(session, "/library/sections/" + urlEncode(q.parentId) + "/all" + p.str(), "the item list",
                      q.lean || q.idsOnly ? kLongTimeoutMs : kTimeoutMs);
        for (const Json& m : arr(mc, "Metadata")) page.items.push_back(parse(session, m));
        page.total = static_cast<int>(n(mc, "totalSize", static_cast<long long>(q.start + page.items.size())));
        return page;
    }

    MediaItem item(const Session& session, const std::string& id) override {
        Json mc = get(session, "/library/metadata/" + urlEncode(id), "this item");
        const Json& list = arr(mc, "Metadata");
        if (list.empty()) throw Error(ErrorCode::NotFound, "There's no such item on the server");
        return parse(session, list[0]);
    }

    std::vector<MediaItem> resume(const Session& session, int limit, bool audio) override {
        if (audio) return {};
        std::vector<MediaItem> out;
        for (auto& m : onDeck(session))
            if (m.userData.positionMs > 0 && static_cast<int>(out.size()) < limit) out.push_back(std::move(m));
        return out;
    }

    std::vector<MediaItem> nextUp(const Session& session, int limit, const std::string& seriesId) override {
        std::vector<MediaItem> out;
        for (auto& m : onDeck(session)) {
            if (m.type != ItemType::Episode || m.userData.positionMs > 0) continue;
            if (!seriesId.empty() && m.seriesId != seriesId) continue;
            if (static_cast<int>(out.size()) < limit) out.push_back(std::move(m));
        }
        return out;
    }

    std::vector<MediaItem> latest(const Session& session, const std::string& libraryId, int limit) override {
        Json mc = get(session, "/library/sections/" + urlEncode(libraryId) + "/recentlyAdded" +
                                   Params().add("X-Plex-Container-Start", 0).add("X-Plex-Container-Size", limit).str(),
                      "the latest items");
        std::vector<MediaItem> out;
        for (const Json& m : arr(mc, "Metadata")) out.push_back(parse(session, m));
        return out;
    }

    std::vector<MediaItem> seasons(const Session& session, const std::string& seriesId) override {
        Json mc = get(session, "/library/metadata/" + urlEncode(seriesId) + "/children", "the seasons");
        std::vector<MediaItem> out;
        for (const Json& m : arr(mc, "Metadata")) out.push_back(parse(session, m));
        return out;
    }

    std::vector<MediaItem> episodes(const Session& session, const std::string& seriesId, const std::string& seasonId) override {
        const std::string path = seasonId.empty() ? "/library/metadata/" + urlEncode(seriesId) + "/allLeaves"
                                                  : "/library/metadata/" + urlEncode(seasonId) + "/children";
        Json mc = get(session, path, "the episodes");
        std::vector<MediaItem> out;
        for (const Json& m : arr(mc, "Metadata")) out.push_back(parse(session, m));
        return out;
    }

    std::vector<MediaItem> similar(const Session& session, const std::string& id, int limit) override {
        try {
            Json mc = get(session, "/library/metadata/" + urlEncode(id) + "/similar" +
                                       Params().add("count", limit).str(), "similar items");
            std::vector<MediaItem> out;
            for (const Json& m : arr(mc, "Metadata")) out.push_back(parse(session, m));
            return out;
        } catch (const Error&) {
            return {};
        }
    }

    UserData setPlayed(const Session& session, const std::string& id, bool played) override {
        HttpResponse r = send(session, "GET", std::string(played ? "/:/scrobble" : "/:/unscrobble") +
                                                  Params().add("key", id).add("identifier", "com.plexapp.plugins.library").str());
        check(r, "the change");
        UserData u;
        u.played = played;
        return u;
    }

    // Plex has ratings, not favourites: a favourite is five stars (10), and taking it away clears the rating.
    UserData setFavorite(const Session& session, const std::string& id, bool favorite) override {
        HttpResponse r = send(session, "PUT", "/:/rate" + Params().add("key", id).add("identifier", "com.plexapp.plugins.library")
                                                              .add("rating", favorite ? 10 : -1).str());
        check(r, "the change");
        UserData u;
        u.favorite = favorite;
        return u;
    }

    // ---------------------------------------------------------------- playlists

    std::vector<MediaItem> playlists(const Session& session, bool audio) override {
        Json mc = get(session, "/playlists" + Params().add("playlistType", audio ? "audio" : "video").str(), "the playlists");
        std::vector<MediaItem> out;
        for (const Json& m : arr(mc, "Metadata"))
            if (s(m, "smart") != "1" && !(m.contains("smart") && m["smart"].is_boolean() && m["smart"].get<bool>()))
                out.push_back(parse(session, m));
        return out;
    }

    std::vector<MediaItem> playlistItems(const Session& session, const std::string& playlistId) override {
        Json mc = get(session, "/playlists/" + urlEncode(playlistId) + "/items", "the playlist", kLongTimeoutMs);
        std::vector<MediaItem> out;
        for (const Json& m : arr(mc, "Metadata")) out.push_back(parse(session, m));
        return out;
    }

    std::string createPlaylist(const Session& session, const std::string& name,
                               const std::vector<std::string>& itemIds) override {
        HttpResponse r = send(session, "POST", "/playlists" + Params().add("type", "audio").add("title", name)
                                                                  .add("smart", 0).add("uri", itemsUri(session, itemIds)).str());
        check(r, "the new playlist");
        const Json made = container(r, "the new playlist");
        const Json& list = arr(made, "Metadata");
        if (list.empty() || s(list[0], "ratingKey").empty())
            throw Error(ErrorCode::Parse, "The server made the playlist but didn't say which it is");
        return s(list[0], "ratingKey");
    }

    void addToPlaylist(const Session& session, const std::string& playlistId,
                       const std::vector<std::string>& itemIds) override {
        check(send(session, "PUT", "/playlists/" + urlEncode(playlistId) + "/items" +
                                       Params().add("uri", itemsUri(session, itemIds)).str()),
              "the playlist");
    }

    void removeFromPlaylist(const Session& session, const std::string& playlistId,
                            const std::vector<std::string>& entryIds) override {
        for (const auto& e : entryIds)
            check(send(session, "DELETE", "/playlists/" + urlEncode(playlistId) + "/items/" + urlEncode(e)), "the playlist");
    }

    void deletePlaylist(const Session& session, const std::string& playlistId) override {
        check(send(session, "DELETE", "/playlists/" + urlEncode(playlistId)), "the playlist");
    }

    // ---------------------------------------------------------------- playback

    PlaybackInfo playbackInfo(const Session& session, const PlaybackRequest& req) override {
        Json mc = get(session, "/library/metadata/" + urlEncode(req.itemId), "this item");
        const Json& list = arr(mc, "Metadata");
        if (list.empty()) throw Error(ErrorCode::NotFound, "There's no such item on the server");
        const Json& m = list[0];
        const Json& media = arr(m, "Media").empty() ? Json::object() : arr(m, "Media")[0];
        const Json& part = arr(media, "Part").empty() ? Json::object() : arr(media, "Part")[0];
        const std::string key = s(part, "key");
        if (key.empty()) throw Error(ErrorCode::NotFound, "The server has no file for this");
        PlaybackInfo info;
        info.itemId = s(m, "ratingKey");
        info.mediaSourceId = s(media, "id");
        info.method = PlayMethod::DirectPlay;
        info.url = joinUrl(session.server.url, key + "?X-Plex-Token=" + urlEncode(session.token));
        info.container = s(part, "container").empty() ? s(media, "container") : s(part, "container");
        info.runtimeMs = n(m, "duration");
        info.source.id = info.mediaSourceId;
        info.source.container = info.container;
        info.source.size = n(part, "size");
        info.source.bitrate = n(media, "bitrate") * 1000;
        info.source.runtimeMs = info.runtimeMs;
        return info;
    }

    // Plex's timeline: it counts a play by itself near the end, and keeps where a film or episode was left.
    void report(const Session& session, const PlaybackReport& rep) override {
        const char* state = rep.event == PlaybackReport::Event::Stop ? "stopped"
                            : rep.paused || rep.event == PlaybackReport::Event::Pause ? "paused" : "playing";
        try {
            send(session, "GET", "/:/timeline" + Params().add("ratingKey", rep.itemId)
                                                    .add("key", "/library/metadata/" + rep.itemId)
                                                    .add("state", state).add("time", rep.positionMs).str(), 8000);
        } catch (const Error& e) {
            log::debug("plex", std::string("A play report was lost: ") + e.what());
        }
    }

private:
    Headers plexHeaders(const std::string& token) const {
        Headers h{{"Accept", "application/json"},
                  {"X-Plex-Product", id_.clientName.empty() ? "Finstack" : id_.clientName},
                  {"X-Plex-Version", id_.clientVersion},
                  {"X-Plex-Client-Identifier", id_.deviceId.empty() ? "finstack" : id_.deviceId},
                  {"X-Plex-Device-Name", id_.deviceName},
                  {"X-Plex-Platform", "Finstack"}};
        if (!token.empty()) h.emplace_back("X-Plex-Token", token);
        return h;
    }

    HttpResponse plexTv(const std::string& method, const std::string& path, const std::string& body,
                        const std::string& token = "") {
        HttpRequest req;
        req.method = method;
        req.url = std::string(kPlexTv) + path;
        req.headers = plexHeaders(token);
        req.body = body;
        req.timeoutMs = kTimeoutMs;
        return http_.send(req);
    }

    HttpResponse send(const Session& session, const std::string& method, const std::string& path, int timeoutMs = kTimeoutMs) {
        HttpRequest req;
        req.method = method;
        req.url = joinUrl(session.server.url, path);
        req.headers = plexHeaders(session.token);
        req.timeoutMs = timeoutMs;
        const auto started = std::chrono::steady_clock::now();
        HttpResponse r = http_.send(req);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        const std::string what = method + " " + path.substr(0, path.find('?')) + " → " + std::to_string(r.status) + " in " +
                                 std::to_string(ms) + " ms";
        if (ms >= 1000) log::info("http", what);
        else log::debug("http", what);
        return r;
    }

    static void check(const HttpResponse& r, const std::string& what) {
        if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the server (" + r.error + ")");
        if (r.ok()) return;
        if (r.status == 401) throw Error(ErrorCode::Auth, "Plex signed you out. Sign in again.", r.status);
        if (r.status == 404) throw Error(ErrorCode::NotFound, "The server doesn't have " + what, r.status);
        throw Error(ErrorCode::Http, "The server answered " + std::to_string(r.status) + " to " + what, r.status);
    }

    static Json parse(const HttpResponse& r, const std::string& what) {
        try {
            return r.body.empty() ? Json::object() : Json::parse(r.body);
        } catch (const std::exception&) {
            throw Error(ErrorCode::Parse, "The answer to " + what + " couldn't be read");
        }
    }

    static Json container(const HttpResponse& r, const std::string& what) {
        Json j = parse(r, what);
        return j.contains("MediaContainer") ? j["MediaContainer"] : j;
    }

    Json get(const Session& session, const std::string& path, const std::string& what, int timeoutMs = kTimeoutMs) {
        HttpResponse r = send(session, "GET", path, timeoutMs);
        check(r, what);
        return container(r, what);
    }

    bool isSection(const Session& session, const std::string& id) {
        for (const auto& l : libraries(session))
            if (l.id == id) return true;
        return false;
    }

    std::vector<MediaItem> onDeck(const Session& session) {
        Json mc = get(session, "/library/onDeck", "On Deck");
        std::vector<MediaItem> out;
        for (const Json& m : arr(mc, "Metadata")) out.push_back(parse(session, m));
        return out;
    }

    static std::string sortKey(SortBy s, bool descending) {
        std::string k;
        switch (s) {
        case SortBy::DateAdded: k = "addedAt"; break;
        case SortBy::Year: k = "year"; break;
        case SortBy::PremiereDate: k = "originallyAvailableAt"; break;
        case SortBy::Rating: k = "rating"; break;
        case SortBy::Runtime: k = "duration"; break;
        case SortBy::DatePlayed: k = "lastViewedAt"; break;
        case SortBy::PlayCount: k = "viewCount"; break;
        case SortBy::Random: k = "random"; break;
        default: k = "titleSort"; break;
        }
        return k + (descending ? ":desc" : "");
    }

    std::string itemsUri(const Session& session, const std::vector<std::string>& ids) const {
        std::string list;
        for (const auto& id : ids) list += (list.empty() ? "" : ",") + id;
        return "server://" + session.server.id + "/com.plexapp.plugins.library/library/metadata/" + list;
    }

    // A picture through the server's resizer, with the token, so the image loader can fetch it as it is.
    std::string image(const Session& session, const std::string& path, int width) const {
        if (path.empty()) return {};
        if (path.rfind("http", 0) == 0) return path;
        return joinUrl(session.server.url, "/photo/:/transcode?width=" + std::to_string(width) + "&height=" +
                                               std::to_string(width) + "&minSize=1&upscale=1&url=" + urlEncode(path) +
                                               "&X-Plex-Token=" + urlEncode(session.token));
    }

    static std::vector<std::string> tags(const Json& m, const char* key) {
        std::vector<std::string> out;
        for (const Json& t : arr(m, key))
            if (!s(t, "tag").empty()) out.push_back(s(t, "tag"));
        return out;
    }

    MediaItem parse(const Session& session, const Json& m) const {
        MediaItem it;
        it.id = s(m, "ratingKey");
        it.type = fromPlex(s(m, "type"));
        if (it.id.empty()) {
            it.id = s(m, "key");  // a folder in a folder listing
            it.type = ItemType::Folder;
            it.isFolder = true;
        }
        it.name = s(m, "title");
        it.sortName = s(m, "titleSort").empty() ? it.name : s(m, "titleSort");
        it.originalTitle = s(m, "originalTitle");
        it.overview = s(m, "summary");
        it.tagline = s(m, "tagline");
        it.year = static_cast<int>(n(m, "year"));
        it.premiereDate = s(m, "originallyAvailableAt");
        it.officialRating = s(m, "contentRating");
        it.communityRating = d(m, "audienceRating") > 0 ? d(m, "audienceRating") : d(m, "rating");
        it.runtimeMs = n(m, "duration");
        it.genres = tags(m, "Genre");
        it.studios = s(m, "studio").empty() ? std::vector<std::string>{} : std::vector<std::string>{s(m, "studio")};
        it.dateCreated = isoFromEpoch(n(m, "addedAt"));
        it.childCount = static_cast<int>(n(m, "childCount", n(m, "leafCount", -1)));
        it.index = static_cast<int>(n(m, "index", -1));
        it.parentIndex = static_cast<int>(n(m, "parentIndex", -1));
        it.playlistItemId = s(m, "playlistItemID");

        it.userData.positionMs = n(m, "viewOffset");
        it.userData.playCount = static_cast<int>(n(m, "viewCount"));
        it.userData.played = it.userData.playCount > 0;
        it.userData.lastPlayed = isoFromEpoch(n(m, "lastViewedAt"));
        it.userData.favorite = d(m, "userRating") >= 9;
        if (it.runtimeMs > 0 && it.userData.positionMs > 0)
            it.userData.playedPercent = 100.0 * static_cast<double>(it.userData.positionMs) / static_cast<double>(it.runtimeMs);
        if (it.type == ItemType::Series || it.type == ItemType::Season) {
            const long long leaves = n(m, "leafCount", -1), viewed = n(m, "viewedLeafCount", 0);
            if (leaves >= 0) it.userData.unplayedCount = static_cast<int>(std::max(0LL, leaves - viewed));
            it.userData.played = leaves > 0 && viewed >= leaves;
        }

        const std::string thumb = s(m, "thumb"), art = s(m, "art");
        switch (it.type) {
        case ItemType::Episode:
            it.seriesId = s(m, "grandparentRatingKey");
            it.seriesName = s(m, "grandparentTitle");
            it.seasonId = s(m, "parentRatingKey");
            it.seasonName = s(m, "parentTitle");
            it.images.primary = image(session, thumb, 720);
            it.images.seriesPrimary = image(session, s(m, "grandparentThumb"), kPosterWidth);
            it.images.backdrop = image(session, s(m, "grandparentArt").empty() ? art : s(m, "grandparentArt"), 1600);
            break;
        case ItemType::Season:
            it.seriesId = s(m, "parentRatingKey");
            it.seriesName = s(m, "parentTitle");
            it.images.primary = image(session, thumb, kPosterWidth);
            break;
        case ItemType::Audio: {
            it.mediaType = "Audio";
            it.album = s(m, "parentTitle");
            it.albumId = s(m, "parentRatingKey");
            const NamedRef albumArtist{s(m, "grandparentRatingKey"), s(m, "grandparentTitle")};
            it.albumArtist = albumArtist.name;
            if (!albumArtist.name.empty()) it.albumArtists.push_back(albumArtist);
            // A track's own artist, when it isn't the album's.
            if (!it.originalTitle.empty() && it.originalTitle != albumArtist.name)
                it.artists.push_back(NamedRef{"", it.originalTitle});
            else if (!albumArtist.name.empty())
                it.artists.push_back(albumArtist);
            it.originalTitle.clear();
            it.parentIndex = static_cast<int>(n(m, "parentIndex", 1));
            it.images.primary = image(session, s(m, "parentThumb").empty() ? thumb : s(m, "parentThumb"), kPosterWidth);
            break;
        }
        case ItemType::MusicAlbum:
            it.isFolder = true;
            it.albumArtist = s(m, "parentTitle");
            if (!it.albumArtist.empty()) it.albumArtists.push_back(NamedRef{s(m, "parentRatingKey"), it.albumArtist});
            it.images.primary = image(session, thumb, kPosterWidth);
            break;
        default:
            if (it.type == ItemType::MusicArtist || it.type == ItemType::Series || it.type == ItemType::Playlist)
                it.isFolder = true;
            it.images.primary = image(session, thumb.empty() ? s(m, "composite") : thumb, kPosterWidth);
            it.images.backdrop = image(session, art, 1600);
            break;
        }
        if (it.type == ItemType::Movie || it.type == ItemType::Episode) it.mediaType = "Video";
        for (const Json& media : arr(m, "Media")) {
            MediaSource src;
            src.id = s(media, "id");
            src.container = s(media, "container");
            src.bitrate = n(media, "bitrate") * 1000;
            src.runtimeMs = n(media, "duration", it.runtimeMs);
            if (!arr(media, "Part").empty()) src.size = n(arr(media, "Part")[0], "size");
            it.mediaSources.push_back(src);
            if (it.container.empty()) it.container = src.container;
        }
        return it;
    }

    HttpTransport& http_;
    ClientIdentity id_;
};

} // namespace

std::unique_ptr<Connector> makePlexConnector(HttpTransport& http, ClientIdentity identity) {
    return std::make_unique<PlexConnector>(http, std::move(identity));
}

} // namespace finstack
