// Navidrome and any other Subsonic server, through the Subsonic API (with the OpenSubsonic additions where a
// server has them). Music only: libraries are the server's music folders.
//
// Signing in: Subsonic has no sign-in token. Every request carries the username, a salt and md5(password + salt),
// so the "token" kept for the account is the password itself (in the secret store, like every token). The salt
// is fixed per account so artwork addresses stay the same between launches (the artwork cache keys on them).
#include <algorithm>
#include <chrono>
#include <climits>
#include <cstdio>

#include "finstack/connector.hpp"
#include "finstack/error.hpp"
#include "finstack/json.hpp"
#include "finstack/log.hpp"
#include "finstack/url.hpp"
#include "md5.hpp"

namespace finstack {
namespace {

constexpr const char* kApiVersion = "1.16.1";
constexpr int kTimeoutMs = 15000;
constexpr int kLongTimeoutMs = 60000;  // whole pages of a big library
constexpr int kCoverSize = 500;

std::string s(const Json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || it->is_null()) return {};
    if (it->is_string()) return it->get<std::string>();
    if (it->is_number_integer()) return std::to_string(it->get<long long>());
    return {};
}
long long n(const Json& j, const char* key, long long fallback = 0) {
    auto it = j.find(key);
    if (it == j.end()) return fallback;
    if (it->is_number()) return it->get<long long>();
    if (it->is_string()) {
        try {
            return std::stoll(it->get<std::string>());
        } catch (...) {
        }
    }
    return fallback;
}
const Json& arr(const Json& j, const char* key) {
    static const Json empty = Json::array();
    auto it = j.find(key);
    return it != j.end() && it->is_array() ? *it : empty;
}
const Json& obj(const Json& j, const char* key) {
    static const Json empty = Json::object();
    auto it = j.find(key);
    return it != j.end() && it->is_object() ? *it : empty;
}

class Params {
public:
    Params& add(const std::string& k, const std::string& v) {
        if (!v.empty()) s_ += "&" + k + "=" + urlEncode(v);
        return *this;
    }
    Params& add(const std::string& k, long long v) { return add(k, std::to_string(v)); }
    const std::string& str() const { return s_; }

private:
    std::string s_;
};

class SubsonicConnector : public Connector {
public:
    SubsonicConnector(HttpTransport& http, ClientIdentity identity) : http_(http), id_(std::move(identity)) {}

    ServerKind kind() const override { return ServerKind::Navidrome; }
    bool canListChanges() const override { return false; }

    // ---------------------------------------------------------------- servers and sign-in

    ServerInfo probe(const std::string& baseUrl) override {
        HttpRequest req;
        req.url = joinUrl(baseUrl, "/rest/ping.view?f=json&v=" + std::string(kApiVersion) + "&c=" + urlEncode(id_.clientName));
        req.timeoutMs = 6000;
        HttpResponse r = http_.send(req);
        if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the server (" + r.error + ")");
        Json body;
        try {
            body = Json::parse(r.body);
        } catch (const std::exception&) {
            throw Error(ErrorCode::Parse, "This address answered, but not as a Subsonic server");
        }
        const Json& sr = obj(body, "subsonic-response");
        if (sr.empty()) throw Error(ErrorCode::Parse, "This address answered, but not as a Subsonic server");
        ServerInfo info;
        info.kind = ServerKind::Navidrome;
        info.url = baseUrl;
        while (!info.url.empty() && info.url.back() == '/') info.url.pop_back();
        const std::string type = s(sr, "type");
        info.product = type.empty() ? "Subsonic" : type;
        info.version = s(sr, "serverVersion").empty() ? s(sr, "version") : s(sr, "serverVersion");
        info.name = type == "navidrome" ? "Navidrome" : (type.empty() ? "Subsonic server" : type);
        info.id = "subsonic:" + info.url;
        return info;
    }

    SignInResult signIn(const ServerInfo& server, const std::string& username, const std::string& password) override {
        if (username.empty()) throw Error(ErrorCode::InvalidArgument, "Enter a username");
        Session session{server, username, password};
        call(session, "ping");  // throws Auth when the password is wrong
        SignInResult out;
        out.server = server;
        out.userId = username;
        out.userName = username;
        out.token = password;
        return out;
    }

    void signOut(const Session&) override {}  // nothing to tell the server

    // ---------------------------------------------------------------- libraries

    std::vector<Library> libraries(const Session& session) override {
        Json r = call(session, "getMusicFolders");
        std::vector<Library> out;
        int index = 0;
        for (const Json& f : arr(obj(r, "musicFolders"), "musicFolder")) {
            Library l;
            l.id = s(f, "id");
            l.name = s(f, "name").empty() ? "Music" : s(f, "name");
            l.collectionType = "music";
            l.tab = Tab::Music;
            l.sortIndex = index++;
            out.push_back(std::move(l));
        }
        return out;
    }

    std::string libraryImageUrl(const Session&, const Library&, int) override { return {}; }

    // ---------------------------------------------------------------- browsing

    ItemPage items(const Session& session, const ItemQuery& q) override {
        if (!q.recursive) throw Error(ErrorCode::Unsupported, "Folders aren't browsed on Subsonic servers yet");
        const ItemType type = q.types.size() == 1 ? q.types[0] : ItemType::Unknown;
        const int size = std::clamp(q.limit > 0 ? q.limit : 100, 1, 500);
        const int timeout = q.lean || q.idsOnly ? kLongTimeoutMs : kTimeoutMs;
        ItemPage page;
        page.start = q.start;
        if (!q.ids.empty()) {
            for (const auto& id : q.ids) {
                try {
                    page.items.push_back(item(session, id));
                } catch (const Error& e) {
                    if (e.code() != ErrorCode::NotFound) throw;
                }
            }
            page.total = static_cast<int>(page.items.size());
            return page;
        }
        if (!q.albumId.empty()) {
            Json r = call(session, "getAlbum", Params().add("id", q.albumId), timeout);
            for (const Json& j : arr(obj(r, "album"), "song")) page.items.push_back(song(session, j));
            page.total = static_cast<int>(page.items.size());
            return page;
        }
        if (type == ItemType::MusicArtist) {
            // The whole list comes at once; later pages are empty.
            Json r = call(session, "getArtists", Params().add("musicFolderId", q.parentId), timeout);
            std::vector<MediaItem> all;
            for (const Json& index : arr(obj(r, "artists"), "index"))
                for (const Json& a : arr(index, "artist")) all.push_back(artist(session, a));
            page.total = static_cast<int>(all.size());
            for (size_t i = q.start; i < all.size() && i < static_cast<size_t>(q.start + size); i++)
                page.items.push_back(std::move(all[i]));
            return page;
        }
        if (type == ItemType::MusicAlbum) {
            const char* list = q.sortBy == SortBy::DateAdded ? "newest" : "alphabeticalByName";
            Json r = call(session, "getAlbumList2",
                          Params().add("type", list).add("size", size).add("offset", q.start)
                              .add("musicFolderId", q.parentId),
                          timeout);
            for (const Json& a : arr(obj(r, "albumList2"), "album")) page.items.push_back(album(session, a));
            page.total = -1;  // Subsonic doesn't say how many there are
            return page;
        }
        if (type == ItemType::Audio || type == ItemType::Unknown) {
            // An empty search lists every song (how Navidrome and other OpenSubsonic servers offer a whole copy).
            Json r = call(session, "search3",
                          Params().add("query", q.search.empty() ? "\"\"" : q.search).add("songCount", size)
                              .add("songOffset", q.start).add("artistCount", 0).add("albumCount", 0)
                              .add("musicFolderId", q.parentId),
                          timeout);
            for (const Json& j : arr(obj(r, "searchResult3"), "song")) page.items.push_back(song(session, j));
            page.total = -1;
            return page;
        }
        throw Error(ErrorCode::Unsupported, "Subsonic servers only have music");
    }

    MediaItem item(const Session& session, const std::string& id) override {
        for (const char* method : {"getSong", "getAlbum", "getArtist"}) {
            try {
                Json r = call(session, method, Params().add("id", id));
                if (r.contains("song")) return song(session, r["song"]);
                if (r.contains("album")) return album(session, r["album"]);
                if (r.contains("artist")) return artist(session, r["artist"]);
            } catch (const Error& e) {
                if (e.code() != ErrorCode::NotFound) throw;
            }
        }
        throw Error(ErrorCode::NotFound, "There's no such item on the server");
    }

    std::vector<MediaItem> resume(const Session&, int, bool) override { return {}; }
    std::vector<MediaItem> nextUp(const Session&, int, const std::string&) override { return {}; }

    std::vector<MediaItem> latest(const Session& session, const std::string& libraryId, int limit) override {
        Json r = call(session, "getAlbumList2",
                      Params().add("type", "newest").add("size", std::clamp(limit, 1, 500)).add("musicFolderId", libraryId));
        std::vector<MediaItem> out;
        for (const Json& a : arr(obj(r, "albumList2"), "album")) out.push_back(album(session, a));
        return out;
    }

    std::vector<std::string> genres(const Session& session, const std::string&, const std::vector<ItemType>&) override {
        Json r = call(session, "getGenres");
        std::vector<std::string> out;
        for (const Json& g : arr(obj(r, "genres"), "genre"))
            if (!s(g, "value").empty()) out.push_back(s(g, "value"));
        return out;
    }

    UserData setFavorite(const Session& session, const std::string& id, bool favorite) override {
        call(session, favorite ? "star" : "unstar", Params().add("id", id));
        UserData u;
        u.favorite = favorite;
        return u;
    }

    // ---------------------------------------------------------------- playlists

    std::vector<MediaItem> playlists(const Session& session, bool audio) override {
        if (!audio) return {};
        Json r = call(session, "getPlaylists");
        std::vector<MediaItem> out;
        for (const Json& p : arr(obj(r, "playlists"), "playlist")) out.push_back(playlist(session, p));
        return out;
    }

    std::vector<MediaItem> playlistItems(const Session& session, const std::string& playlistId) override {
        Json r = call(session, "getPlaylist", Params().add("id", playlistId), kLongTimeoutMs);
        std::vector<MediaItem> out;
        int index = 0;
        for (const Json& j : arr(obj(r, "playlist"), "entry")) {
            MediaItem m = song(session, j);
            m.playlistItemId = std::to_string(index++);  // Subsonic removes entries by position
            out.push_back(std::move(m));
        }
        return out;
    }

    std::string createPlaylist(const Session& session, const std::string& name,
                               const std::vector<std::string>& itemIds) override {
        Params p;
        p.add("name", name);
        for (const auto& id : itemIds) p.add("songId", id);
        Json r = call(session, "createPlaylist", p);
        if (std::string id = s(obj(r, "playlist"), "id"); !id.empty()) return id;
        // Older servers don't answer with the playlist: find it by name, the newest of that name.
        std::string found;
        for (const auto& l : playlists(session, true))
            if (l.name == name) found = l.id;
        if (found.empty()) throw Error(ErrorCode::Parse, "The server made the playlist but didn't say which it is");
        return found;
    }

    void addToPlaylist(const Session& session, const std::string& playlistId,
                       const std::vector<std::string>& itemIds) override {
        Params p;
        p.add("playlistId", playlistId);
        for (const auto& id : itemIds) p.add("songIdToAdd", id);
        call(session, "updatePlaylist", p);
    }

    void removeFromPlaylist(const Session& session, const std::string& playlistId,
                            const std::vector<std::string>& entryIds) override {
        Params p;
        p.add("playlistId", playlistId);
        for (const auto& e : entryIds) p.add("songIndexToRemove", e);
        call(session, "updatePlaylist", p);
    }

    void deletePlaylist(const Session& session, const std::string& playlistId) override {
        call(session, "deletePlaylist", Params().add("id", playlistId));
    }

    std::vector<MediaItem> instantMix(const Session& session, const std::string& id, int limit) override {
        Json r = call(session, "getSimilarSongs2", Params().add("id", id).add("count", std::clamp(limit, 1, 200)));
        std::vector<MediaItem> out;
        for (const Json& j : arr(obj(r, "similarSongs2"), "song")) out.push_back(song(session, j));
        return out;
    }

    // ---------------------------------------------------------------- lyrics

    // OpenSubsonic's getLyricsBySongId (timed when the server has timings); older servers have none.
    std::string lyrics(const Session& session, const std::string& songId) override {
        Json r;
        try {
            r = call(session, "getLyricsBySongId", Params().add("id", songId));
        } catch (const Error& e) {
            if (e.code() == ErrorCode::Network || e.code() == ErrorCode::Auth) throw;
            return {};
        }
        for (const Json& l : arr(obj(r, "lyricsList"), "structuredLyrics")) {
            const bool synced = l.value("synced", false);
            std::string out;
            for (const Json& line : arr(l, "line")) {
                if (synced) {
                    const long long ms = n(line, "start");
                    char buf[32];
                    std::snprintf(buf, sizeof buf, "[%02lld:%02lld.%02lld]", ms / 60000, ms / 1000 % 60, ms % 1000 / 10);
                    out += buf;
                }
                out += s(line, "value") + "\n";
            }
            if (!out.empty()) return out;
        }
        return {};
    }

    // ---------------------------------------------------------------- playback

    PlaybackInfo playbackInfo(const Session& session, const PlaybackRequest& req) override {
        MediaItem m = item(session, req.itemId);
        PlaybackInfo info;
        info.itemId = m.id;
        info.method = PlayMethod::DirectPlay;
        Params p;
        p.add("id", m.id);
        if (req.maxBitrate > 0) p.add("maxBitRate", std::max<long long>(32, req.maxBitrate / 1000));
        info.url = restUrl(session, "stream", p);
        info.container = m.container;
        info.runtimeMs = m.runtimeMs;
        info.source.id = m.id;
        info.source.container = m.container;
        info.source.runtimeMs = m.runtimeMs;
        if (!m.mediaSources.empty()) info.source = m.mediaSources.front();
        return info;
    }

    std::optional<PlaybackInfo> directAudio(const Session& session, const std::string& itemId) override {
        PlaybackInfo info;
        info.itemId = itemId;
        info.mediaSourceId = itemId;
        info.method = PlayMethod::DirectPlay;
        info.url = restUrl(session, "stream", Params().add("id", itemId));
        return info;
    }

    // Now playing when a song starts; a play (scrobble) when it stops past half way or four minutes, as Last.fm
    // counts them.
    void report(const Session& session, const PlaybackReport& rep) override {
        try {
            if (rep.event == PlaybackReport::Event::Start) {
                call(session, "scrobble", Params().add("id", rep.itemId).add("submission", "false"));
            } else if (rep.event == PlaybackReport::Event::Stop && rep.positionMs >= 30000) {
                const MediaItem m = item(session, rep.itemId);
                const int64_t needed = std::min<int64_t>(m.runtimeMs / 2, 240000);
                if (rep.positionMs >= needed) {
                    const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                              std::chrono::system_clock::now().time_since_epoch()).count();
                    call(session, "scrobble", Params().add("id", rep.itemId).add("submission", "true").add("time", now));
                }
            }
        } catch (const Error& e) {
            log::debug("subsonic", std::string("A play report was lost: ") + e.what());
        }
    }

private:
    // u, t, s, v, c and f: what every request carries.
    std::string authParams(const Session& session) const {
        const std::string salt = md5Hex("finstack:" + session.userId + "@" + session.server.url).substr(0, 12);
        return "u=" + urlEncode(session.userId) + "&t=" + md5Hex(session.token + salt) + "&s=" + salt + "&v=" +
               kApiVersion + "&c=" + urlEncode(id_.clientName) + "&f=json";
    }

    std::string restUrl(const Session& session, const std::string& method, const Params& p = Params()) const {
        return joinUrl(session.server.url, "/rest/" + method + ".view?" + authParams(session) + p.str());
    }

    // The answer's subsonic-response, or an Error that says what went wrong.
    Json call(const Session& session, const std::string& method, const Params& p = Params(), int timeoutMs = kTimeoutMs) {
        HttpRequest req;
        req.method = "GET";
        req.url = restUrl(session, method, p);
        req.headers = {{"Accept", "application/json"}};
        req.timeoutMs = timeoutMs;
        const auto started = std::chrono::steady_clock::now();
        HttpResponse r = http_.send(req);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        (ms >= 1000 ? log::info : log::debug)("http", "GET /rest/" + method + " → " + std::to_string(r.status) + " in " +
                                                          std::to_string(ms) + " ms (" + std::to_string(r.body.size()) + " bytes)");
        if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the server (" + r.error + ")");
        if (r.status == 401 || r.status == 403) throw Error(ErrorCode::Auth, "Wrong username or password", r.status);
        if (r.status >= 500) throw Error(ErrorCode::Http, "The server answered " + std::to_string(r.status), r.status);
        Json body;
        try {
            body = Json::parse(r.body);
        } catch (const std::exception&) {
            throw Error(ErrorCode::Parse, "The server's answer to " + method + " couldn't be read");
        }
        Json sr = obj(body, "subsonic-response");
        if (s(sr, "status") == "ok") return sr;
        const Json& e = obj(sr, "error");
        const long long code = n(e, "code");
        const std::string message = s(e, "message").empty() ? "The server said no" : s(e, "message");
        if (code == 40 || code == 41 || code == 44) throw Error(ErrorCode::Auth, "Wrong username or password", 401);
        if (code == 70) throw Error(ErrorCode::NotFound, message, 404);
        if (code == 50) throw Error(ErrorCode::Auth, message, 403);
        throw Error(ErrorCode::Http, message, static_cast<int>(r.status));
    }

    std::string cover(const Session& session, const std::string& coverArt) const {
        if (coverArt.empty()) return {};
        return restUrl(session, "getCoverArt", Params().add("id", coverArt).add("size", kCoverSize));
    }

    static std::vector<NamedRef> refs(const Json& list) {
        std::vector<NamedRef> out;
        for (const Json& a : list) out.push_back(NamedRef{s(a, "id"), s(a, "name")});
        return out;
    }

    static std::vector<std::string> genresOf(const Json& j) {
        std::vector<std::string> out;
        for (const Json& g : arr(j, "genres"))
            if (!s(g, "name").empty()) out.push_back(s(g, "name"));
        if (out.empty() && !s(j, "genre").empty()) out.push_back(s(j, "genre"));
        return out;
    }

    MediaItem song(const Session& session, const Json& j) const {
        MediaItem m;
        m.id = s(j, "id");
        m.type = ItemType::Audio;
        m.mediaType = "Audio";
        m.name = s(j, "title");
        m.sortName = m.name;
        m.album = s(j, "album");
        m.albumId = s(j, "albumId");
        m.year = static_cast<int>(n(j, "year"));
        m.index = static_cast<int>(n(j, "track", -1));
        m.parentIndex = static_cast<int>(n(j, "discNumber", 1));
        m.runtimeMs = n(j, "duration") * 1000;
        m.container = s(j, "suffix");
        m.dateCreated = s(j, "created");
        m.genres = genresOf(j);
        m.artists = refs(arr(j, "artists"));
        if (m.artists.empty() && !s(j, "artist").empty()) m.artists.push_back(NamedRef{s(j, "artistId"), s(j, "artist")});
        m.albumArtists = refs(arr(j, "albumArtists"));
        if (m.albumArtists.empty() && !m.artists.empty()) m.albumArtists.push_back(m.artists.front());
        m.albumArtist = s(j, "displayAlbumArtist").empty() ? (m.albumArtists.empty() ? std::string() : m.albumArtists.front().name)
                                                           : s(j, "displayAlbumArtist");
        m.userData.favorite = !s(j, "starred").empty();
        m.userData.playCount = static_cast<int>(n(j, "playCount"));
        m.userData.lastPlayed = s(j, "played");
        const Json& gain = obj(j, "replayGain");
        if (gain.contains("trackGain") && gain["trackGain"].is_number()) m.normalizationGain = gain["trackGain"].get<double>();
        m.images.primary = cover(session, s(j, "coverArt"));
        MediaSource src;
        src.id = m.id;
        src.container = m.container;
        src.size = n(j, "size");
        src.bitrate = n(j, "bitRate") * 1000;
        src.runtimeMs = m.runtimeMs;
        m.mediaSources.push_back(src);
        return m;
    }

    MediaItem album(const Session& session, const Json& j) const {
        MediaItem m;
        m.id = s(j, "id");
        m.type = ItemType::MusicAlbum;
        m.isFolder = true;
        m.name = s(j, "name").empty() ? s(j, "title") : s(j, "name");
        m.sortName = m.name;
        m.year = static_cast<int>(n(j, "year"));
        m.childCount = static_cast<int>(n(j, "songCount", -1));
        m.runtimeMs = n(j, "duration") * 1000;
        m.dateCreated = s(j, "created");
        m.genres = genresOf(j);
        m.albumArtists = refs(arr(j, "artists"));
        if (m.albumArtists.empty() && !s(j, "artist").empty())
            m.albumArtists.push_back(NamedRef{s(j, "artistId"), s(j, "artist")});
        m.albumArtist = s(j, "displayArtist").empty() ? s(j, "artist") : s(j, "displayArtist");
        m.userData.favorite = !s(j, "starred").empty();
        m.userData.playCount = static_cast<int>(n(j, "playCount"));
        m.images.primary = cover(session, s(j, "coverArt"));
        return m;
    }

    MediaItem artist(const Session& session, const Json& j) const {
        MediaItem m;
        m.id = s(j, "id");
        m.type = ItemType::MusicArtist;
        m.isFolder = true;
        m.name = s(j, "name");
        m.sortName = s(j, "sortName").empty() ? m.name : s(j, "sortName");
        m.childCount = static_cast<int>(n(j, "albumCount", -1));
        m.userData.favorite = !s(j, "starred").empty();
        m.images.primary = s(j, "artistImageUrl").empty() ? cover(session, s(j, "coverArt")) : s(j, "artistImageUrl");
        return m;
    }

    MediaItem playlist(const Session& session, const Json& j) const {
        MediaItem m;
        m.id = s(j, "id");
        m.type = ItemType::Playlist;
        m.isFolder = true;
        m.mediaType = "Audio";
        m.name = s(j, "name");
        m.sortName = m.name;
        m.childCount = static_cast<int>(n(j, "songCount", -1));
        m.runtimeMs = n(j, "duration") * 1000;
        m.dateCreated = s(j, "created");
        m.images.primary = cover(session, s(j, "coverArt"));
        return m;
    }

    HttpTransport& http_;
    ClientIdentity id_;
};

} // namespace

std::unique_ptr<Connector> makeSubsonicConnector(HttpTransport& http, ClientIdentity identity) {
    return std::make_unique<SubsonicConnector>(http, std::move(identity));
}

} // namespace finstack
