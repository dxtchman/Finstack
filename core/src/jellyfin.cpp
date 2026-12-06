// Jellyfin (and the servers that speak its API: Silo; Emby in Phase 2).
//
// Endpoints: the Jellyfin 10.9+ names first (/Items?userId=, /UserItems/Resume, ...). Where a server answers 404,
// the older /Users/{userId}/... form is tried, so 10.8 servers keep working.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cctype>
#include <cmath>
#include <functional>

#include "finstack/connector.hpp"
#include "finstack/error.hpp"
#include "finstack/json.hpp"
#include "finstack/log.hpp"
#include "finstack/url.hpp"
#include "lyrics.hpp"

namespace finstack {
namespace {

// Artwork widths in pixels: sharp on a 1440p phone without wasting data.
constexpr int kPosterWidth = 500;
constexpr int kStillWidth = 720;
constexpr int kBackdropWidth = 1600;
constexpr int kThumbWidth = 800;
constexpr int kLogoWidth = 600;
constexpr int kPersonWidth = 300;

// What lists ask for (cheap), and what a details page adds.
const char* kListFields =
    "PrimaryImageAspectRatio,Overview,Genres,DateCreated,ChildCount,RecursiveItemCount,SortName,OriginalTitle";
// Copying a music library: what its lists show and sort by, without the counts and overviews that make a big
// page slow for the server to answer.
const char* kLeanFields = "PrimaryImageAspectRatio,Genres,DateCreated,SortName";
// A grid of posters: the card's own words and the poster, nothing else for the server to work out.
const char* kGridFields = "PrimaryImageAspectRatio,SortName,ChildCount";
// How long an ordinary request may take.
constexpr int kTimeoutMs = 15000;
// How long a lean page may take: thousands of songs on a NAS can take a while.
constexpr int kLeanTimeoutMs = 60000;
const char* kDetailFields =
    "PrimaryImageAspectRatio,Overview,Genres,DateCreated,ChildCount,RecursiveItemCount,SortName,OriginalTitle,"
    "People,Studios,Taglines,MediaSources,MediaStreams,Chapters,RemoteTrailers";

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

bool contains(const std::string& haystack, const std::string& needle) {
    return lower(haystack).find(lower(needle)) != std::string::npos;
}

std::string str(const Json& j, const char* key) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

long long num(const Json& j, const char* key, long long fallback = 0) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return fallback;
    if (it->is_number_float()) return static_cast<long long>(it->get<double>());
    return it->get<long long>();
}

double real(const Json& j, const char* key, double fallback = 0) {
    auto it = j.find(key);
    if (it == j.end() || !it->is_number()) return fallback;
    return it->get<double>();
}

bool flag(const Json& j, const char* key) {
    auto it = j.find(key);
    return it != j.end() && it->is_boolean() && it->get<bool>();
}

const Json& objectAt(const Json& j, const char* key) {
    static const Json empty = Json::object();
    auto it = j.find(key);
    return it != j.end() && it->is_object() ? *it : empty;
}

const Json& arrayAt(const Json& j, const char* key) {
    static const Json empty = Json::array();
    auto it = j.find(key);
    return it != j.end() && it->is_array() ? *it : empty;
}

std::string firstString(const Json& arr) {
    for (const auto& v : arr)
        if (v.is_string()) return v.get<std::string>();
    return {};
}

std::vector<std::string> strings(const Json& arr) {
    std::vector<std::string> out;
    for (const auto& v : arr)
        if (v.is_string()) out.push_back(v.get<std::string>());
    return out;
}

Json parseBody(const HttpResponse& r, const std::string& what) {
    try {
        return Json::parse(r.body);
    } catch (const std::exception&) {
        throw Error(ErrorCode::Parse, "The server's answer to " + what + " was not JSON");
    }
}

// Turns an unusable response into the right Error.
void check(const HttpResponse& r, const std::string& what) {
    if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the server (" + r.error + ")");
    if (r.ok()) return;
    if (r.status == 401) throw Error(ErrorCode::Auth, "The server signed you out. Sign in again.", r.status);
    if (r.status == 403)
        throw Error(ErrorCode::Auth, "The server refused " + what + " (" + std::to_string(r.status) + ")", r.status);
    if (r.status == 404) throw Error(ErrorCode::NotFound, "The server has no " + what, r.status);
    throw Error(ErrorCode::Http, "The server answered " + std::to_string(r.status) + " to " + what, r.status);
}

// Query strings, values percent-encoded.
class Query {
public:
    Query& add(const std::string& key, const std::string& value) {
        if (value.empty()) return *this;
        s_ += (s_.empty() ? "?" : "&") + key + "=" + urlEncode(value);
        return *this;
    }
    Query& add(const std::string& key, long long value) { return add(key, std::to_string(value)); }
    Query& flag(const std::string& key, bool value) { return add(key, value ? "true" : "false"); }
    const std::string& str() const { return s_; }

private:
    std::string s_;
};

std::string join(const std::vector<std::string>& parts, const char* sep) {
    std::string out;
    for (const auto& p : parts) {
        if (!out.empty()) out += sep;
        out += p;
    }
    return out;
}

ItemType typeFromJellyfin(const std::string& t) {
    if (t == "Movie") return ItemType::Movie;
    if (t == "Series") return ItemType::Series;
    if (t == "Season") return ItemType::Season;
    if (t == "Episode") return ItemType::Episode;
    if (t == "BoxSet") return ItemType::BoxSet;
    if (t == "Person") return ItemType::Person;
    if (t == "MusicAlbum") return ItemType::MusicAlbum;
    if (t == "MusicArtist") return ItemType::MusicArtist;
    if (t == "Audio") return ItemType::Audio;
    if (t == "Playlist") return ItemType::Playlist;
    if (t == "MusicVideo") return ItemType::MusicVideo;
    if (t == "Video" || t == "Trailer") return ItemType::Video;
    if (t == "Folder" || t == "CollectionFolder" || t == "UserView" || t == "PhotoAlbum") return ItemType::Folder;
    return ItemType::Unknown;
}

const char* jellyfinType(ItemType t) {
    switch (t) {
    case ItemType::Movie: return "Movie";
    case ItemType::Series: return "Series";
    case ItemType::Season: return "Season";
    case ItemType::Episode: return "Episode";
    case ItemType::BoxSet: return "BoxSet";
    case ItemType::Person: return "Person";
    case ItemType::MusicAlbum: return "MusicAlbum";
    case ItemType::MusicArtist: return "MusicArtist";
    case ItemType::Audio: return "Audio";
    case ItemType::Playlist: return "Playlist";
    case ItemType::MusicVideo: return "MusicVideo";
    case ItemType::Video: return "Video";
    case ItemType::Folder: return "Folder";
    case ItemType::Unknown: return "";
    }
    return "";
}

std::string jellyfinSort(SortBy s) {
    switch (s) {
    case SortBy::Name: return "SortName";
    case SortBy::DateAdded: return "DateCreated,SortName";
    case SortBy::Year: return "ProductionYear,PremiereDate,SortName";
    case SortBy::PremiereDate: return "PremiereDate,SortName";
    case SortBy::Rating: return "CommunityRating,SortName";
    case SortBy::CriticRating: return "CriticRating,SortName";
    case SortBy::Runtime: return "Runtime,SortName";
    case SortBy::DatePlayed: return "DatePlayed,SortName";
    case SortBy::PlayCount: return "PlayCount,SortName";
    case SortBy::Random: return "Random";
    case SortBy::Album: return "Album,ParentIndexNumber,IndexNumber,SortName";
    case SortBy::Artist: return "AlbumArtist,Album,ParentIndexNumber,IndexNumber,SortName";
    case SortBy::Index: return "ParentIndexNumber,IndexNumber,SortName";
    }
    return "SortName";
}

MediaStream::Kind streamKind(const std::string& t) {
    if (t == "Video") return MediaStream::Kind::Video;
    if (t == "Audio") return MediaStream::Kind::Audio;
    if (t == "Subtitle") return MediaStream::Kind::Subtitle;
    return MediaStream::Kind::Other;
}

UserData parseUserData(const Json& u) {
    UserData d;
    d.played = flag(u, "Played");
    d.favorite = flag(u, "IsFavorite");
    d.positionMs = ticksToMs(num(u, "PlaybackPositionTicks"));
    d.playCount = static_cast<int>(num(u, "PlayCount"));
    d.playedPercent = real(u, "PlayedPercentage");
    d.unplayedCount = static_cast<int>(num(u, "UnplayedItemCount", -1));
    d.lastPlayed = str(u, "LastPlayedDate");
    return d;
}

// The year from "2019-05-24T00:00:00.0000000Z".
int yearOf(const std::string& date) {
    if (date.size() < 4) return 0;
    int y = 0;
    for (int i = 0; i < 4; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(date[i]))) return 0;
        y = y * 10 + (date[i] - '0');
    }
    return y;
}

class JellyfinConnector : public Connector {
public:
    JellyfinConnector(HttpTransport& http, ClientIdentity identity) : http_(http), id_(std::move(identity)) {}

    ServerKind kind() const override { return ServerKind::Jellyfin; }

    // ---------------------------------------------------------------- servers and sign-in

    ServerInfo probe(const std::string& baseUrl) override {
        HttpRequest req;
        req.url = joinUrl(baseUrl, "/System/Info/Public");
        req.headers = {{"Accept", "application/json"}};
        req.timeoutMs = 6000;
        HttpResponse r = http_.send(req);
        check(r, "server information");
        Json j = parseBody(r, "server information");
        ServerInfo s;
        s.id = str(j, "Id");
        s.name = str(j, "ServerName");
        s.version = str(j, "Version");
        s.product = str(j, "ProductName");
        s.url = baseUrl;
        while (!s.url.empty() && s.url.back() == '/') s.url.pop_back();
        if (s.id.empty() || s.version.empty())
            throw Error(ErrorCode::Parse, "This address answered, but not as a Jellyfin-compatible server");
        if (contains(s.product, "emby"))
            s.kind = ServerKind::Emby;
        else if (contains(s.product, "silo"))
            s.kind = ServerKind::Silo;
        else
            s.kind = ServerKind::Jellyfin;
        if (s.name.empty()) s.name = serverKindName(s.kind);
        return s;
    }

    SignInResult signIn(const ServerInfo& server, const std::string& username, const std::string& password) override {
        if (username.empty()) throw Error(ErrorCode::InvalidArgument, "Enter a username");

        HttpResponse r = anonymous(server, "POST", "/Users/AuthenticateByName",
                                   Json{{"Username", username}, {"Pw", password}}.dump());
        if (r.status == 401 || r.status == 400) throw Error(ErrorCode::Auth, "Wrong username or password", r.status);
        check(r, "the sign-in");
        SignInResult out = parseSignIn(server, parseBody(r, "the sign-in"));
        if (out.userName.empty()) out.userName = username;
        return out;
    }

    bool quickConnectEnabled(const ServerInfo& server) override {
        if (server.kind == ServerKind::Emby) return false;
        HttpResponse r = anonymous(server, "GET", "/QuickConnect/Enabled", "");
        if (!r.answered()) throw Error(ErrorCode::Network, "No answer from the server (" + r.error + ")");
        if (!r.ok()) return false;
        try {
            Json j = Json::parse(r.body);
            return j.is_boolean() && j.get<bool>();
        } catch (const std::exception&) {
            return false;
        }
    }

    QuickConnectCode quickConnectStart(const ServerInfo& server) override {
        // POST since Jellyfin 10.9, GET before.
        HttpResponse r = anonymous(server, "POST", "/QuickConnect/Initiate", "");
        if (r.status == 404 || r.status == 405) r = anonymous(server, "GET", "/QuickConnect/Initiate", "");
        if (r.status == 401 || r.status == 403)
            throw Error(ErrorCode::Unsupported, "Quick Connect is turned off on this server", r.status);
        check(r, "Quick Connect");
        Json j = parseBody(r, "Quick Connect");
        QuickConnectCode c{str(j, "Code"), str(j, "Secret")};
        if (c.code.empty() || c.secret.empty()) throw Error(ErrorCode::Parse, "The server sent no Quick Connect code");
        return c;
    }

    bool quickConnectCheck(const ServerInfo& server, const std::string& secret) override {
        HttpResponse r = anonymous(server, "GET", "/QuickConnect/Connect" + Query().add("secret", secret).str(), "");
        if (r.status == 404) throw Error(ErrorCode::NotFound, "The Quick Connect code expired. Start again.", 404);
        check(r, "Quick Connect");
        return flag(parseBody(r, "Quick Connect"), "Authenticated");
    }

    SignInResult quickConnectSignIn(const ServerInfo& server, const std::string& secret) override {
        HttpResponse r =
            anonymous(server, "POST", "/Users/AuthenticateWithQuickConnect", Json{{"Secret", secret}}.dump());
        if (r.status == 400 || r.status == 401)
            throw Error(ErrorCode::Auth, "The Quick Connect code wasn't approved", r.status);
        check(r, "the sign-in");
        return parseSignIn(server, parseBody(r, "the sign-in"));
    }

    void signOut(const Session& session) override {
        HttpRequest req;
        req.method = "POST";
        req.url = joinUrl(session.server.url, "/Sessions/Logout");
        req.headers = authHeaders(session.server.kind, session.token);
        req.timeoutMs = 5000;
        http_.send(req);
    }

    // ---------------------------------------------------------------- libraries

    std::vector<Library> libraries(const Session& session) override {
        Json j = getJson(session, "/UserViews" + Query().add("userId", session.userId).str(),
                         "/Users/" + urlEncode(session.userId) + "/Views", "the library list");
        std::vector<Library> out;
        int index = 0;
        for (const Json& item : arrayAt(j, "Items")) {
            Library lib;
            lib.id = str(item, "Id");
            lib.name = str(item, "Name");
            lib.collectionType = lower(str(item, "CollectionType"));
            if (lib.id.empty()) continue;
            // Playlists show up inside Music and Movies/TV, not as a library of their own.
            if (lib.collectionType == "playlists") continue;
            lib.tab = tabForCollection(lib.collectionType, lib.name);
            lib.imageTag = str(objectAt(item, "ImageTags"), "Primary");
            lib.sortIndex = index++;
            out.push_back(std::move(lib));
        }
        return out;
    }

    std::string libraryImageUrl(const Session& session, const Library& library, int width) override {
        if (library.imageTag.empty()) return {};
        std::string url = joinUrl(session.server.url, "/Items/" + urlEncode(library.id) + "/Images/Primary?tag=" +
                                                          urlEncode(library.imageTag) + "&quality=90");
        if (width > 0) url += "&fillWidth=" + std::to_string(width);
        return url;
    }

    // ---------------------------------------------------------------- browsing

    ItemPage items(const Session& session, const ItemQuery& q) override {
        // People aren't in the libraries' folders: they have their own list.
        if (q.types.size() == 1 && q.types[0] == ItemType::Person) {
            Query pq;
            pq.add("userId", session.userId)
                .add("searchTerm", q.search)
                .add("startIndex", q.start)
                .add("limit", q.limit > 0 ? q.limit : 50)
                .add("fields", "PrimaryImageAspectRatio")
                .flag("enableTotalRecordCount", true);
            Json j = getJson(session, "/Persons" + pq.str(), "", "the people list");
            ItemPage page;
            for (const Json& item : arrayAt(j, "Items")) page.items.push_back(parseItem(session, item));
            page.total = static_cast<int>(num(j, "TotalRecordCount", static_cast<long long>(page.items.size())));
            page.start = q.start;
            return page;
        }
        // Nor are artists: the album artists of a library have their own list too.
        if (q.types.size() == 1 && q.types[0] == ItemType::MusicArtist) {
            Query aq;
            aq.add("userId", session.userId)
                .add("parentId", q.parentId)
                .add("searchTerm", q.search)
                .add("sortBy", "SortName")
                .add("sortOrder", q.descending ? "Descending" : "Ascending")
                .add("startIndex", q.start)
                .add("limit", q.limit > 0 ? q.limit : 100)
                .add("fields", q.lean ? kLeanFields : kListFields)
                .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
                .add("imageTypeLimit", 1)
                .flag("enableTotalRecordCount", true);
            if (q.favoritesOnly) aq.add("filters", "IsFavorite");
            Json j = getJson(session, "/Artists/AlbumArtists" + aq.str(), "", "the artist list",
                             q.lean ? kLeanTimeoutMs : kTimeoutMs);
            ItemPage page;
            for (const Json& item : arrayAt(j, "Items")) page.items.push_back(parseItem(session, item));
            page.total = static_cast<int>(num(j, "TotalRecordCount", static_cast<long long>(page.items.size())));
            page.start = q.start;
            return page;
        }
        Query query;
        query.add("userId", session.userId);
        query.add("parentId", q.parentId);
        std::vector<std::string> types;
        for (ItemType t : q.types)
            if (*jellyfinType(t)) types.push_back(jellyfinType(t));
        query.add("includeItemTypes", join(types, ","));
        query.flag("recursive", q.recursive);
        query.add("sortBy", jellyfinSort(q.sortBy));
        query.add("sortOrder", q.descending ? "Descending" : "Ascending");
        std::vector<std::string> filters;
        if (q.played) filters.push_back(*q.played ? "IsPlayed" : "IsUnplayed");
        if (q.favoritesOnly) filters.push_back("IsFavorite");
        if (q.resumableOnly) filters.push_back("IsResumable");
        query.add("filters", join(filters, ","));
        query.add("genres", join(q.genres, "|"));
        std::vector<std::string> years;
        for (int y : q.years) years.push_back(std::to_string(y));
        query.add("years", join(years, ","));
        query.add("searchTerm", q.search);
        if (q.nameStartsWith == "#")
            query.add("nameLessThan", "A");
        else
            query.add("nameStartsWith", q.nameStartsWith);
        if (!q.nameLessThan.empty()) query.add("nameLessThan", q.nameLessThan);
        query.add("personIds", q.personId);
        query.add("artistIds", q.artistId);
        query.add("albumIds", q.albumId);
        query.add("ids", join(q.ids, ","));
        query.add("minDateLastSaved", q.changedSince);
        query.add("minDateLastSavedForUser", q.userChangedSince);
        query.add("startIndex", q.start);
        if (q.limit > 0) query.add("limit", q.limit);
        if (q.idsOnly) {
            query.flag("enableImages", false).flag("enableUserData", false);
        } else {
            query.add("fields", q.details ? kDetailFields : q.lean ? kLeanFields : q.grid ? kGridFields : kListFields);
            query.add("enableImageTypes", q.grid ? "Primary" : "Primary,Backdrop,Thumb,Logo");
            query.add("imageTypeLimit", 1);
        }
        query.flag("enableTotalRecordCount", true);

        Json j = getJson(session, "/Items" + query.str(), "", "the item list", q.lean ? kLeanTimeoutMs : kTimeoutMs);
        ItemPage page;
        for (const Json& item : arrayAt(j, "Items")) page.items.push_back(parseItem(session, item));
        page.total = static_cast<int>(num(j, "TotalRecordCount", static_cast<long long>(page.items.size())));
        page.start = static_cast<int>(num(j, "StartIndex", q.start));
        return page;
    }

    MediaItem item(const Session& session, const std::string& id) override {
        const std::string fields = Query().add("userId", session.userId).add("fields", kDetailFields).str();
        Json j = getJson(session, "/Items/" + urlEncode(id) + fields,
                         "/Users/" + urlEncode(session.userId) + "/Items/" + urlEncode(id) +
                             Query().add("fields", kDetailFields).str(),
                         "this item");
        return parseItem(session, j);
    }

    std::vector<MediaItem> resume(const Session& session, int limit, bool audio) override {
        Query q;
        q.add("userId", session.userId)
            .add("limit", limit)
            .add("mediaTypes", audio ? "Audio" : "Video")
            .add("fields", kListFields)
            .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
            .add("imageTypeLimit", 1)
            .flag("enableTotalRecordCount", false);
        Query legacy;
        legacy.add("limit", limit)
            .add("mediaTypes", audio ? "Audio" : "Video")
            .add("fields", kListFields)
            .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
            .add("imageTypeLimit", 1);
        Json j = getJson(session, "/UserItems/Resume" + q.str(),
                         "/Users/" + urlEncode(session.userId) + "/Items/Resume" + legacy.str(), "Continue watching");
        return parseList(session, arrayAt(j, "Items"));
    }

    std::vector<MediaItem> nextUp(const Session& session, int limit, const std::string& seriesId) override {
        Query q;
        q.add("userId", session.userId)
            .add("limit", limit)
            .add("seriesId", seriesId)
            .add("fields", kListFields)
            .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
            .add("imageTypeLimit", 1)
            .flag("enableTotalRecordCount", false)
            .flag("disableFirstEpisode", false)
            .flag("enableResumable", false)
            .flag("enableRewatching", false);
        Json j = getJson(session, "/Shows/NextUp" + q.str(), "", "Next up");
        return parseList(session, arrayAt(j, "Items"));
    }

    std::vector<MediaItem> latest(const Session& session, const std::string& libraryId, int limit) override {
        Query common;
        common.add("parentId", libraryId)
            .add("limit", limit)
            .add("fields", kListFields)
            .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
            .add("imageTypeLimit", 1)
            .flag("groupItems", true);
        Query q = common;
        q.add("userId", session.userId);
        // /Items/Latest answers with a bare array.
        Json j = getJson(session, "/Items/Latest" + q.str(),
                         "/Users/" + urlEncode(session.userId) + "/Items/Latest" + common.str(), "the latest items");
        return parseList(session, j.is_array() ? j : arrayAt(j, "Items"));
    }

    std::vector<MediaItem> seasons(const Session& session, const std::string& seriesId) override {
        Query q;
        q.add("userId", session.userId)
            .add("fields", kListFields)
            .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
            .add("imageTypeLimit", 1);
        Json j = getJson(session, "/Shows/" + urlEncode(seriesId) + "/Seasons" + q.str(), "", "the seasons");
        return parseList(session, arrayAt(j, "Items"));
    }

    std::vector<MediaItem> episodes(const Session& session, const std::string& seriesId,
                                    const std::string& seasonId) override {
        Query q;
        q.add("userId", session.userId)
            .add("seasonId", seasonId)
            .add("fields", std::string(kListFields) + ",MediaSources")
            .add("enableImageTypes", "Primary,Backdrop,Thumb,Logo")
            .add("imageTypeLimit", 1);
        Json j = getJson(session, "/Shows/" + urlEncode(seriesId) + "/Episodes" + q.str(), "", "the episodes");
        return parseList(session, arrayAt(j, "Items"));
    }

    std::vector<MediaItem> similar(const Session& session, const std::string& id, int limit) override {
        Query q;
        q.add("userId", session.userId)
            .add("limit", limit)
            .add("fields", kListFields)
            .add("enableImageTypes", "Primary,Backdrop,Thumb");
        Json j = getJson(session, "/Items/" + urlEncode(id) + "/Similar" + q.str(), "", "similar items");
        return parseList(session, arrayAt(j, "Items"));
    }

    std::vector<std::string> genres(const Session& session, const std::string& parentId,
                                    const std::vector<ItemType>& types) override {
        std::vector<std::string> t;
        for (ItemType it : types)
            if (*jellyfinType(it)) t.push_back(jellyfinType(it));
        Query q;
        q.add("userId", session.userId)
            .add("parentId", parentId)
            .add("includeItemTypes", join(t, ","))
            .add("sortBy", "SortName")
            .flag("enableImages", false)
            .flag("enableTotalRecordCount", false);
        Json j = getJson(session, "/Genres" + q.str(), "", "the genres");
        std::vector<std::string> out;
        for (const Json& g : arrayAt(j, "Items"))
            if (auto name = str(g, "Name"); !name.empty()) out.push_back(name);
        return out;
    }

    UserData setPlayed(const Session& session, const std::string& id, bool played) override {
        return changeUserData(session, played ? "POST" : "DELETE",
                              "/UserPlayedItems/" + urlEncode(id) + Query().add("userId", session.userId).str(),
                              "/Users/" + urlEncode(session.userId) + "/PlayedItems/" + urlEncode(id));
    }

    UserData setFavorite(const Session& session, const std::string& id, bool favorite) override {
        return changeUserData(session, favorite ? "POST" : "DELETE",
                              "/UserFavoriteItems/" + urlEncode(id) + Query().add("userId", session.userId).str(),
                              "/Users/" + urlEncode(session.userId) + "/FavoriteItems/" + urlEncode(id));
    }

    // ---------------------------------------------------------------- playlists

    std::vector<MediaItem> playlists(const Session& session, bool audio) override {
        Query q;
        q.add("userId", session.userId)
            .add("includeItemTypes", "Playlist")
            .flag("recursive", true)
            .add("sortBy", "SortName")
            .add("fields", "ChildCount,DateCreated,SortName")
            .add("enableImageTypes", "Primary")
            .add("imageTypeLimit", 1);
        // Not filtered by media type: older playlists often don't say theirs. Each one's own type says it when it
        // can; the caller looks inside the rest.
        Json j = getJson(session, "/Items" + q.str(), "", "the playlists");
        std::vector<MediaItem> out;
        for (auto& p : parseList(session, arrayAt(j, "Items")))
            if (p.mediaType.empty() || (p.mediaType == "Audio") == audio) out.push_back(std::move(p));
        return out;
    }

    std::vector<MediaItem> playlistItems(const Session& session, const std::string& playlistId) override {
        Query q;
        q.add("userId", session.userId).add("fields", kLeanFields).add("enableImageTypes", "Primary")
            .add("imageTypeLimit", 1);
        Json j = getJson(session, "/Playlists/" + urlEncode(playlistId) + "/Items" + q.str(), "", "the playlist",
                         kLeanTimeoutMs);
        return parseList(session, arrayAt(j, "Items"));
    }

    std::string createPlaylist(const Session& session, const std::string& name,
                               const std::vector<std::string>& itemIds) override {
        // Jellyfin takes a body; Emby takes the same as query parameters.
        Json body{{"Name", name}, {"Ids", itemIds}, {"UserId", session.userId}, {"MediaType", "Audio"}};
        HttpResponse r = session.server.kind == ServerKind::Emby
                             ? send(session, "POST", "/Playlists" + Query().add("Name", name).add("Ids", join(itemIds, ","))
                                                                       .add("UserId", session.userId).add("MediaType", "Audio").str())
                             : send(session, "POST", "/Playlists", body.dump());
        check(r, "the new playlist");
        const std::string id = str(parseBody(r, "the new playlist"), "Id");
        if (id.empty()) throw Error(ErrorCode::Parse, "The server made the playlist but didn't say its id");
        return id;
    }

    void addToPlaylist(const Session& session, const std::string& playlistId,
                       const std::vector<std::string>& itemIds) override {
        HttpResponse r = send(session, "POST", "/Playlists/" + urlEncode(playlistId) + "/Items" +
                                                   Query().add("ids", join(itemIds, ",")).add("userId", session.userId).str());
        check(r, "the playlist");
    }

    void removeFromPlaylist(const Session& session, const std::string& playlistId,
                            const std::vector<std::string>& entryIds) override {
        HttpResponse r = send(session, "DELETE", "/Playlists/" + urlEncode(playlistId) + "/Items" +
                                                     Query().add("entryIds", join(entryIds, ",")).str());
        check(r, "the playlist");
    }

    void deletePlaylist(const Session& session, const std::string& playlistId) override {
        HttpResponse r = send(session, "DELETE", "/Items/" + urlEncode(playlistId));
        check(r, "the playlist");
    }

    std::vector<MediaItem> instantMix(const Session& session, const std::string& id, int limit) override {
        Query q;
        q.add("userId", session.userId).add("limit", limit).add("fields", kLeanFields).add("enableImageTypes", "Primary")
            .add("imageTypeLimit", 1);
        Json j = getJson(session, "/Items/" + urlEncode(id) + "/InstantMix" + q.str(), "", "the instant mix", kLeanTimeoutMs);
        return parseList(session, arrayAt(j, "Items"));
    }

    // ---------------------------------------------------------------- lyrics and the companion

    std::string lyrics(const Session& session, const std::string& songId) override {
        if (session.server.kind == ServerKind::Emby) return {};  // Emby keeps lyrics as subtitle streams
        HttpResponse r = send(session, "GET", "/Audio/" + urlEncode(songId) + "/Lyrics");
        if (r.status == 404) return {};
        check(r, "the lyrics");
        try {
            return lyrics::fromJellyfin(Json::parse(r.body));
        } catch (const std::exception&) {
            return {};
        }
    }

    HttpResponse companion(const Session& session, const std::string& path, const Headers& extra,
                           const std::string& method, const std::string& body, int timeoutMs) override {
        HttpRequest req;
        req.method = method;
        req.url = joinUrl(session.server.url, path);
        req.headers = authHeaders(session.server.kind, session.token);
        for (const auto& h : extra) req.headers.push_back(h);
        if (!body.empty()) {
            req.body = body;
            req.headers.emplace_back("Content-Type", "application/json");
        }
        req.timeoutMs = timeoutMs > 0 ? timeoutMs : kLeanTimeoutMs;
        return http_.send(req);
    }

    Headers companionHeaders(const Session& session) override { return authHeaders(session.server.kind, session.token); }

    // The Sonica app's place for its settings: display preferences named "jellywave", so picks made there carry over.
    std::string prefsPath(const Session& session) const {
        return "/DisplayPreferences/jellywave" + Query().add("userId", session.userId).add("client", "jellywave").str();
    }

    std::optional<std::string> serverPref(const Session& session, const std::string& key) override {
        HttpResponse r = send(session, "GET", prefsPath(session));
        if (!r.ok()) return std::nullopt;
        try {
            const Json j = Json::parse(r.body);
            auto c = j.find("CustomPrefs");
            if (c == j.end() || !c->is_object()) return std::nullopt;
            auto v = c->find(key);
            if (v == c->end() || !v->is_string()) return std::nullopt;
            return v->get<std::string>();
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    std::optional<std::map<std::string, std::string>> serverPrefs(const Session& session) override {
        HttpResponse r = send(session, "GET", prefsPath(session));
        if (!r.ok()) return std::nullopt;
        std::map<std::string, std::string> out;
        try {
            const Json j = Json::parse(r.body);
            if (auto c = j.find("CustomPrefs"); c != j.end() && c->is_object())
                for (const auto& [k, v] : c->items())
                    if (v.is_string()) out[k] = v.get<std::string>();
        } catch (const std::exception&) {
            return std::nullopt;
        }
        return out;
    }

    void setServerPref(const Session& session, const std::string& key, const std::string& value) override {
        HttpResponse r = send(session, "GET", prefsPath(session));
        Json j = Json::object();
        if (r.ok()) {
            try {
                j = Json::parse(r.body);
            } catch (const std::exception&) {
            }
        }
        if (!j.is_object()) j = Json::object();
        if (!j.contains("CustomPrefs") || !j["CustomPrefs"].is_object()) j["CustomPrefs"] = Json::object();
        j["CustomPrefs"][key] = value;
        if (str(j, "Client").empty()) j["Client"] = "jellywave";
        if (session.server.kind == ServerKind::Emby && str(j, "Id").empty()) j["Id"] = "jellywave";
        check(send(session, "POST", prefsPath(session), j.dump()), "saving your settings on the server");
    }

    // ---------------------------------------------------------------- playback

    PlaybackInfo playbackInfo(const Session& session, const PlaybackRequest& req) override {
        const int64_t maxBitrate = req.maxBitrate > 0 ? req.maxBitrate : 1'000'000'000;
        Json body{{"UserId", session.userId},
                  {"MaxStreamingBitrate", maxBitrate},
                  {"StartTimeTicks", msToTicks(req.startMs)},
                  {"EnableDirectPlay", true},
                  {"EnableDirectStream", true},
                  {"EnableTranscoding", true},
                  {"AllowVideoStreamCopy", true},
                  {"AllowAudioStreamCopy", true},
                  {"AutoOpenLiveStream", true},
                  {"DeviceProfile", deviceProfile(maxBitrate)}};
        if (!req.mediaSourceId.empty()) body["MediaSourceId"] = req.mediaSourceId;
        if (req.audioIndex >= 0) body["AudioStreamIndex"] = req.audioIndex;
        if (req.subtitleIndex >= 0) body["SubtitleStreamIndex"] = req.subtitleIndex;

        HttpResponse r = send(session, "POST",
                              "/Items/" + urlEncode(req.itemId) + "/PlaybackInfo" +
                                  Query().add("userId", session.userId).str(),
                              body.dump());
        check(r, "playback information");
        Json j = parseBody(r, "playback information");
        if (auto code = str(j, "ErrorCode"); !code.empty())
            throw Error(ErrorCode::Http, "The server can't play this (" + code + ")");

        const Json& sources = arrayAt(j, "MediaSources");
        const Json* chosen = nullptr;
        for (const Json& s : sources) {
            if (req.mediaSourceId.empty() || str(s, "Id") == req.mediaSourceId) {
                chosen = &s;
                break;
            }
        }
        if (!chosen) throw Error(ErrorCode::NotFound, "The server has no playable file for this");
        const Json& s = *chosen;

        PlaybackInfo info;
        info.itemId = req.itemId;
        info.playSessionId = str(j, "PlaySessionId");
        info.source = parseSource(session, req.itemId, s);
        info.mediaSourceId = info.source.id;
        info.container = info.source.container;
        info.runtimeMs = info.source.runtimeMs;
        info.headers = authHeaders(session.server.kind, session.token);
        info.audioIndex = req.audioIndex >= 0 ? req.audioIndex : info.source.defaultAudioIndex;
        info.subtitleIndex = req.subtitleIndex >= 0 ? req.subtitleIndex
                             : req.subtitleIndex == -2 ? -1
                                                       : info.source.defaultSubtitleIndex;

        const std::string transcodingUrl = str(s, "TranscodingUrl");
        const bool direct = flag(s, "SupportsDirectPlay") || flag(s, "SupportsDirectStream");
        if (direct || transcodingUrl.empty()) {
            info.method = PlayMethod::DirectPlay;
            Query q;
            q.flag("static", true)
                .add("mediaSourceId", info.mediaSourceId)
                .add("playSessionId", info.playSessionId)
                .add("deviceId", id_.deviceId);
            info.url = joinUrl(session.server.url, std::string(req.video ? "/Videos/" : "/Audio/") +
                                                       urlEncode(req.itemId) + "/stream" + q.str());
        } else {
            info.method = PlayMethod::Transcode;
            info.url = joinUrl(session.server.url, transcodingUrl);
            info.streamStartMs = req.startMs;
        }
        if (req.video) info.segments = segments(session, req.itemId);
        return info;
    }

    std::optional<PlaybackInfo> directAudio(const Session& session, const std::string& itemId) override {
        PlaybackInfo info;
        info.itemId = itemId;
        info.mediaSourceId = itemId;
        info.method = PlayMethod::DirectPlay;
        info.headers = authHeaders(session.server.kind, session.token);
        // Without the server's answer there's no play session from it: one of our own, so its reports hang together.
        static std::atomic<uint64_t> counter{0};
        char sid[40];
        std::snprintf(sid, sizeof sid, "fs%016llx%08llx",
                      static_cast<unsigned long long>(std::chrono::system_clock::now().time_since_epoch().count()),
                      static_cast<unsigned long long>(++counter));
        info.playSessionId = sid;
        Query q;
        q.flag("static", true).add("mediaSourceId", itemId).add("deviceId", id_.deviceId);
        info.url = joinUrl(session.server.url, "/Audio/" + urlEncode(itemId) + "/stream" + q.str());
        return info;
    }

    void report(const Session& session, const PlaybackReport& rep) override {
        std::string path = "/Sessions/Playing/Progress";
        if (rep.event == PlaybackReport::Event::Start) path = "/Sessions/Playing";
        if (rep.event == PlaybackReport::Event::Stop) path = "/Sessions/Playing/Stopped";

        Json body{{"ItemId", rep.itemId},
                  {"MediaSourceId", rep.mediaSourceId.empty() ? rep.itemId : rep.mediaSourceId},
                  {"PlaySessionId", rep.playSessionId},
                  {"PositionTicks", msToTicks(rep.positionMs)},
                  {"IsPaused", rep.paused},
                  {"IsMuted", false},
                  {"CanSeek", true},
                  {"PlayMethod", playMethodId(rep.method)}};
        if (rep.audioIndex >= 0) body["AudioStreamIndex"] = rep.audioIndex;
        if (!rep.audioOnly) body["SubtitleStreamIndex"] = rep.subtitleIndex;
        if (rep.volume >= 0) body["VolumeLevel"] = rep.volume;
        // The queue, so another device can carry it on (the server keeps the last one it was sent).
        if (!rep.entryId.empty()) body["PlaylistItemId"] = rep.entryId;
        if (!rep.queue.empty()) {
            Json queue = Json::array();
            for (const auto& [item, entry] : rep.queue) queue.push_back(Json{{"Id", item}, {"PlaylistItemId", entry}});
            body["NowPlayingQueue"] = queue;
        }
        if (!rep.repeat.empty()) {
            body["RepeatMode"] = rep.repeat == "one" ? "RepeatOne" : rep.repeat == "all" ? "RepeatAll" : "RepeatNone";
            body["PlaybackOrder"] = rep.shuffle ? "Shuffle" : "Default";
        }
        switch (rep.event) {
        case PlaybackReport::Event::Pause: body["EventName"] = "Pause"; break;
        case PlaybackReport::Event::Unpause: body["EventName"] = "Unpause"; break;
        case PlaybackReport::Event::Progress: body["EventName"] = "TimeUpdate"; break;
        case PlaybackReport::Event::Seek: body["EventName"] = "TimeUpdate"; break;
        default: break;
        }
        HttpResponse r = send(session, "POST", path, body.dump(), 8000);
        check(r, "the playback report");
    }

    // ---------------------------------------------------------------- other devices (Connect)

    std::vector<RemoteSession> sessions(const Session& session) override {
        HttpResponse r = send(session, "GET", "/Sessions", "", 8000);
        check(r, "the list of devices");
        return parseSessions(session, parseBody(r, "the list of devices"));
    }

    std::vector<RemoteSession> parseSessions(const Session& session, const Json& list) override {
        std::vector<RemoteSession> out;
        if (!list.is_array()) return out;
        for (const Json& s : list) {
            if (!s.is_object() || str(s, "Id").empty()) continue;
            // Only this user's (an administrator is sent everyone's), and not this app itself.
            bool mine = lower(str(s, "UserId")) == lower(session.userId);
            for (const Json& u : arrayAt(s, "AdditionalUsers")) mine = mine || lower(str(u, "UserId")) == lower(session.userId);
            if (!mine || str(s, "DeviceId") == id_.deviceId) continue;
            RemoteSession d = parseSession(session, s);
            // An app that neither plays anything nor takes commands is of no use here.
            if (!d.canControl && !d.nowPlaying) continue;
            out.push_back(std::move(d));
        }
        return out;
    }

    void sessionCommand(const Session& session, const std::string& sessionId, const std::string& command,
                        int64_t positionMs) override {
        static const std::pair<const char*, const char*> kNames[] = {
            {"pause", "Pause"}, {"resume", "Unpause"},       {"toggle", "PlayPause"}, {"next", "NextTrack"},
            {"previous", "PreviousTrack"}, {"stop", "Stop"}, {"seek", "Seek"}};
        const char* name = nullptr;
        for (const auto& [ours, theirs] : kNames)
            if (command == ours) name = theirs;
        if (!name) throw Error(ErrorCode::InvalidArgument, "Unknown command \"" + command + "\"");
        std::string path = "/Sessions/" + urlEncode(sessionId) + "/Playing/" + name;
        if (command == "seek") path += Query().add("seekPositionTicks", msToTicks(std::max<int64_t>(0, positionMs))).str();
        HttpResponse r = send(session, "POST", path, "", 8000);
        check(r, "the command");
    }

    void sessionPlay(const Session& session, const std::string& sessionId, const std::vector<std::string>& itemIds,
                     int startIndex, int64_t startMs) override {
        if (itemIds.empty()) throw Error(ErrorCode::InvalidArgument, "Nothing to play");
        Query q;
        q.add("playCommand", "PlayNow").add("itemIds", join(itemIds, ","));
        if (startIndex > 0) q.add("startIndex", startIndex);
        if (startMs > 0) q.add("startPositionTicks", msToTicks(startMs));
        HttpResponse r = send(session, "POST", "/Sessions/" + urlEncode(sessionId) + "/Playing" + q.str(), "", 8000);
        check(r, "playing it there");
    }

    void reportCapabilities(const Session& session) override {
        Json body{{"PlayableMediaTypes", Json::array({"Audio", "Video"})},
                  {"SupportedCommands", Json::array({"PlayState", "Play", "PlayNext", "SetVolume", "VolumeUp",
                                                     "VolumeDown", "SetShuffleQueue", "SetRepeatMode"})},
                  {"SupportsMediaControl", true},
                  {"SupportsPersistentIdentifier", true}};
        HttpResponse r = send(session, "POST", "/Sessions/Capabilities/Full", body.dump(), 8000);
        // An older server that doesn't know a command's name refuses the lot: the playing ones are what matter.
        if (r.status == 400) {
            body["SupportedCommands"] = Json::array();
            r = send(session, "POST", "/Sessions/Capabilities/Full", body.dump(), 8000);
        }
        check(r, "telling the server what this app can do");
    }

    std::string socketUrl(const Session& session) override {
        std::string base = session.server.url;
        if (base.rfind("https://", 0) == 0) base = "wss://" + base.substr(8);
        else if (base.rfind("http://", 0) == 0) base = "ws://" + base.substr(7);
        else return {};
        const char* path = session.server.kind == ServerKind::Emby ? "/embywebsocket" : "/socket";
        return joinUrl(base, path + Query().add("api_key", session.token).add("deviceId", id_.deviceId).str());
    }

    Headers socketHeaders(const Session& session) override { return authHeaders(session.server.kind, session.token); }

private:
    RemoteSession parseSession(const Session& session, const Json& s) {
        RemoteSession d;
        d.id = str(s, "Id");
        d.deviceId = str(s, "DeviceId");
        d.deviceName = str(s, "DeviceName");
        d.client = str(s, "Client");
        d.clientVersion = str(s, "ApplicationVersion");
        d.canControl = flag(s, "SupportsRemoteControl");
        for (const Json& t : arrayAt(s, "PlayableMediaTypes")) {
            if (!t.is_string()) continue;
            d.canPlayAudio = d.canPlayAudio || t.get<std::string>() == "Audio";
            d.canPlayVideo = d.canPlayVideo || t.get<std::string>() == "Video";
        }
        d.lastActive = str(s, "LastActivityDate");
        const Json& np = objectAt(s, "NowPlayingItem");
        if (!str(np, "Id").empty()) d.nowPlaying = parseItem(session, np);
        const Json& ps = objectAt(s, "PlayState");
        d.paused = flag(ps, "IsPaused");
        d.positionMs = ticksToMs(num(ps, "PositionTicks"));
        d.positionAt = str(s, "LastPlaybackCheckIn");
        d.volume = static_cast<int>(num(ps, "VolumeLevel", -1));
        d.shuffle = str(ps, "PlaybackOrder") == "Shuffle" || str(ps, "ShuffleMode") == "Shuffle";
        const std::string repeat = str(ps, "RepeatMode");
        d.repeat = repeat == "RepeatAll" ? "all" : repeat == "RepeatOne" ? "one" : "off";
        // Where it is in its queue: by its entry, else by the item.
        const std::string entry = str(s, "PlaylistItemId");
        for (const Json& q : arrayAt(s, "NowPlayingQueue")) {
            if (str(q, "Id").empty()) continue;
            if (!entry.empty() && str(q, "PlaylistItemId") == entry) d.queueIndex = static_cast<int>(d.queue.size());
            d.queue.push_back(str(q, "Id"));
        }
        if (d.nowPlaying) {
            if (d.queueIndex < 0)
                for (size_t i = 0; i < d.queue.size(); i++)
                    if (d.queue[i] == d.nowPlaying->id) {
                        d.queueIndex = static_cast<int>(i);
                        break;
                    }
            if (d.queueIndex < 0) {
                d.queue = {d.nowPlaying->id};
                d.queueIndex = 0;
            }
        }
        return d;
    }

    // MediaBrowser Client="Finstack", Device="...", DeviceId="...", Version="...", Token="..."
    // Values are URL-encoded, which Jellyfin and Emby decode, so names with quotes or commas are safe.
    std::string authorization(const std::string& token) const {
        std::string s = "MediaBrowser Client=\"" + urlEncode(id_.clientName) + "\", Device=\"" +
                        urlEncode(id_.deviceName) + "\", DeviceId=\"" + urlEncode(id_.deviceId) + "\", Version=\"" +
                        urlEncode(id_.clientVersion) + "\"";
        if (!token.empty()) s += ", Token=\"" + token + "\"";
        return s;
    }

    // Jellyfin reads the Authorization header. Emby reads its own header names (and the token on its own).
    Headers authHeaders(ServerKind kind, const std::string& token) const {
        if (kind != ServerKind::Emby) return {{"Authorization", authorization(token)}};
        Headers h{{"X-Emby-Authorization", authorization(token)}};
        if (!token.empty()) h.emplace_back("X-Emby-Token", token);
        return h;
    }

    // Emby only has the routes Jellyfin calls legacy: ask those first there, rather than after a 404 each time.
    static bool legacyFirst(const Session& session) { return session.server.kind == ServerKind::Emby; }

    HttpResponse anonymous(const ServerInfo& server, const std::string& method, const std::string& path,
                           const std::string& body) {
        HttpRequest req;
        req.method = method;
        req.url = joinUrl(server.url, path);
        req.headers = authHeaders(server.kind, "");
        req.headers.emplace_back("Accept", "application/json");
        if (!body.empty()) req.headers.emplace_back("Content-Type", "application/json");
        req.body = body;
        return http_.send(req);
    }

    HttpResponse send(const Session& session, const std::string& method, const std::string& path,
                      const std::string& body = "", int timeoutMs = kTimeoutMs) {
        HttpRequest req;
        req.method = method;
        req.url = joinUrl(session.server.url, path);
        req.headers = authHeaders(session.server.kind, session.token);
        req.headers.emplace_back("Accept", "application/json");
        if (!body.empty()) req.headers.emplace_back("Content-Type", "application/json");
        req.body = body;
        req.timeoutMs = timeoutMs;
        const auto started = std::chrono::steady_clock::now();
        HttpResponse r = http_.send(req);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
        // Every request's time is in the log, so "it's slow" can be read off the phone. The query is left out:
        // it can be long, and the path says what was asked.
        const std::string what = method + " " + path.substr(0, path.find('?')) + " → " + std::to_string(r.status) +
                                 " in " + std::to_string(ms) + " ms (" + std::to_string(r.body.size()) + " bytes)";
        if (ms >= 1000) log::info("http", what);
        else log::debug("http", what);
        return r;
    }

    // GETs path; on 404 tries legacyPath (the pre-10.9 route) when there is one.
    Json getJson(const Session& session, const std::string& path, const std::string& legacyPath,
                 const std::string& what, int timeoutMs = kTimeoutMs) {
        if (legacyFirst(session) && !legacyPath.empty()) {
            HttpResponse r = send(session, "GET", legacyPath, "", timeoutMs);
            check(r, what);
            return parseBody(r, what);
        }
        HttpResponse r = send(session, "GET", path, "", timeoutMs);
        if (r.status == 404 && !legacyPath.empty()) r = send(session, "GET", legacyPath, "", timeoutMs);
        check(r, what);
        return parseBody(r, what);
    }

    UserData changeUserData(const Session& session, const std::string& method, const std::string& path,
                            const std::string& legacyPath) {
        HttpResponse r = send(session, method, legacyFirst(session) ? legacyPath : path);
        if (r.status == 404 && !legacyFirst(session)) r = send(session, method, legacyPath);
        check(r, "the change");
        try {
            return parseUserData(Json::parse(r.body));
        } catch (const std::exception&) {
            return {};
        }
    }

    SignInResult parseSignIn(const ServerInfo& server, const Json& j) {
        SignInResult out;
        out.server = server;
        out.token = str(j, "AccessToken");
        const Json& u = objectAt(j, "User");
        out.userId = str(u, "Id");
        out.userName = str(u, "Name");
        if (out.token.empty() || out.userId.empty())
            throw Error(ErrorCode::Parse, "The server accepted the sign-in but sent no token");
        if (auto sid = str(j, "ServerId"); !sid.empty()) out.server.id = sid;
        return out;
    }

    std::string imageUrl(const Session& session, const std::string& itemId, const std::string& type,
                         const std::string& tag, int width, int index = -1) const {
        if (itemId.empty() || tag.empty()) return {};
        std::string path = "/Items/" + urlEncode(itemId) + "/Images/" + type;
        if (index >= 0) path += "/" + std::to_string(index);
        return joinUrl(session.server.url, path + Query().add("tag", tag).add("quality", 90).add("maxWidth", width).str());
    }

    std::vector<MediaItem> parseList(const Session& session, const Json& arr) {
        std::vector<MediaItem> out;
        for (const Json& item : arr)
            if (item.is_object()) out.push_back(parseItem(session, item));
        return out;
    }

    MediaItem parseItem(const Session& session, const Json& j) {
        MediaItem m;
        m.id = str(j, "Id");
        m.type = typeFromJellyfin(str(j, "Type"));
        m.name = str(j, "Name");
        m.originalTitle = str(j, "OriginalTitle");
        m.sortName = str(j, "SortName");
        m.overview = str(j, "Overview");
        m.tagline = firstString(arrayAt(j, "Taglines"));
        m.premiereDate = str(j, "PremiereDate");
        m.year = static_cast<int>(num(j, "ProductionYear"));
        if (m.year == 0) m.year = yearOf(m.premiereDate);
        m.endDate = str(j, "EndDate");
        m.status = str(j, "Status");
        m.officialRating = str(j, "OfficialRating");
        m.communityRating = real(j, "CommunityRating");
        m.criticRating = real(j, "CriticRating");
        m.runtimeMs = ticksToMs(num(j, "RunTimeTicks"));
        m.genres = strings(arrayAt(j, "Genres"));
        m.playlistItemId = str(j, "PlaylistItemId");
        for (const Json& s : arrayAt(j, "Studios"))
            if (auto name = str(s, "Name"); !name.empty()) m.studios.push_back(name);
        m.seriesId = str(j, "SeriesId");
        m.seriesName = str(j, "SeriesName");
        m.seasonId = str(j, "SeasonId");
        m.seasonName = str(j, "SeasonName");
        m.index = static_cast<int>(num(j, "IndexNumber", -1));
        m.indexEnd = static_cast<int>(num(j, "IndexNumberEnd", -1));
        m.parentIndex = static_cast<int>(num(j, "ParentIndexNumber", -1));
        m.childCount = static_cast<int>(num(j, "ChildCount", -1));
        m.itemCount = static_cast<int>(num(j, "RecursiveItemCount", -1));
        m.isFolder = flag(j, "IsFolder");
        m.collectionType = lower(str(j, "CollectionType"));
        m.albumId = str(j, "AlbumId");
        m.album = str(j, "Album");
        m.albumArtist = str(j, "AlbumArtist");
        for (const Json& a : arrayAt(j, "ArtistItems")) m.artists.push_back({str(a, "Id"), str(a, "Name")});
        for (const Json& a : arrayAt(j, "AlbumArtists")) m.albumArtists.push_back({str(a, "Id"), str(a, "Name")});
        if (auto g = j.find("NormalizationGain"); g != j.end() && g->is_number()) m.normalizationGain = g->get<double>();
        m.mediaType = str(j, "MediaType");
        m.container = str(j, "Container");
        m.dateCreated = str(j, "DateCreated");
        m.userData = parseUserData(objectAt(j, "UserData"));
        for (const Json& t : arrayAt(j, "RemoteTrailers"))
            if (auto url = str(t, "Url"); !url.empty()) m.trailerUrls.push_back(url);

        // Artwork: the item's own, else what it inherits (a show's backdrop for its episodes, an album's cover
        // for its songs).
        const Json& tags = objectAt(j, "ImageTags");
        const bool wide = m.type == ItemType::Episode || m.type == ItemType::Video;
        m.images.primary = imageUrl(session, m.id, "Primary", str(tags, "Primary"), wide ? kStillWidth : kPosterWidth);
        if (m.images.primary.empty() && m.type == ItemType::Audio)
            m.images.primary = imageUrl(session, m.albumId, "Primary", str(j, "AlbumPrimaryImageTag"), kPosterWidth);
        if (!m.seriesId.empty())
            m.images.seriesPrimary =
                imageUrl(session, m.seriesId, "Primary", str(j, "SeriesPrimaryImageTag"), kPosterWidth);
        if (m.images.primary.empty() && m.type == ItemType::Season) m.images.primary = m.images.seriesPrimary;

        if (auto b = firstString(arrayAt(j, "BackdropImageTags")); !b.empty())
            m.images.backdrop = imageUrl(session, m.id, "Backdrop", b, kBackdropWidth, 0);
        else if (auto pb = firstString(arrayAt(j, "ParentBackdropImageTags")); !pb.empty())
            m.images.backdrop = imageUrl(session, str(j, "ParentBackdropItemId"), "Backdrop", pb, kBackdropWidth, 0);

        if (auto t = str(tags, "Thumb"); !t.empty())
            m.images.thumb = imageUrl(session, m.id, "Thumb", t, kThumbWidth);
        else if (auto pt = str(j, "ParentThumbImageTag"); !pt.empty())
            m.images.thumb = imageUrl(session, str(j, "ParentThumbItemId"), "Thumb", pt, kThumbWidth);

        if (auto l = str(tags, "Logo"); !l.empty())
            m.images.logo = imageUrl(session, m.id, "Logo", l, kLogoWidth);
        else if (auto pl = str(j, "ParentLogoImageTag"); !pl.empty())
            m.images.logo = imageUrl(session, str(j, "ParentLogoItemId"), "Logo", pl, kLogoWidth);
        m.images.primaryAspect = real(j, "PrimaryImageAspectRatio");

        for (const Json& p : arrayAt(j, "People")) {
            PersonRef r;
            r.id = str(p, "Id");
            r.name = str(p, "Name");
            r.role = str(p, "Role");
            r.type = str(p, "Type");
            r.image = imageUrl(session, r.id, "Primary", str(p, "PrimaryImageTag"), kPersonWidth);
            if (!r.name.empty()) m.people.push_back(std::move(r));
        }
        for (const Json& s : arrayAt(j, "MediaSources")) m.mediaSources.push_back(parseSource(session, m.id, s));
        for (const Json& c : arrayAt(j, "Chapters"))
            m.chapters.push_back({ticksToMs(num(c, "StartPositionTicks")), str(c, "Name")});
        return m;
    }

    MediaSource parseSource(const Session& session, const std::string& itemId, const Json& s) {
        MediaSource src;
        src.id = str(s, "Id");
        src.name = str(s, "Name");
        src.container = str(s, "Container");
        src.size = num(s, "Size");
        src.bitrate = num(s, "Bitrate");
        src.runtimeMs = ticksToMs(num(s, "RunTimeTicks"));
        src.defaultAudioIndex = static_cast<int>(num(s, "DefaultAudioStreamIndex", -1));
        src.defaultSubtitleIndex = static_cast<int>(num(s, "DefaultSubtitleStreamIndex", -1));
        for (const Json& st : arrayAt(s, "MediaStreams")) {
            MediaStream m;
            m.kind = streamKind(str(st, "Type"));
            if (m.kind == MediaStream::Kind::Other) continue;
            m.index = static_cast<int>(num(st, "Index", -1));
            m.codec = lower(str(st, "Codec"));
            m.language = str(st, "Language");
            m.title = str(st, "Title");
            m.displayTitle = str(st, "DisplayTitle");
            m.isDefault = flag(st, "IsDefault");
            m.isForced = flag(st, "IsForced");
            m.isExternal = flag(st, "IsExternal");
            m.isHearingImpaired = flag(st, "IsHearingImpaired");
            m.channels = static_cast<int>(num(st, "Channels"));
            m.width = static_cast<int>(num(st, "Width"));
            m.height = static_cast<int>(num(st, "Height"));
            m.bitDepth = static_cast<int>(num(st, "BitDepth"));
            m.bitrate = num(st, "BitRate");
            m.videoRange = str(st, "VideoRange");
            m.videoRangeType = str(st, "VideoRangeType");
            // External files, and subtitles a converted stream leaves out (the server sends them on their own).
            if (m.kind == MediaStream::Kind::Subtitle &&
                (m.isExternal || (str(st, "DeliveryMethod") == "External" && !str(st, "DeliveryUrl").empty()))) {
                std::string url = str(st, "DeliveryUrl");
                if (url.empty()) {
                    const std::string format = m.codec == "subrip" || m.codec.empty() ? "srt" : m.codec;
                    url = "/Videos/" + urlEncode(itemId) + "/" + urlEncode(src.id) + "/Subtitles/" +
                          std::to_string(m.index) + "/0/Stream." + format;
                }
                m.deliveryUrl = url.rfind("http", 0) == 0 ? url : joinUrl(session.server.url, url);
            }
            src.streams.push_back(std::move(m));
        }
        return src;
    }

    // Intro, credits and recap markers (Jellyfin 10.10+). Older servers have none: no error.
    std::vector<MediaSegment> segments(const Session& session, const std::string& itemId) {
        std::vector<MediaSegment> out;
        HttpResponse r = send(session, "GET", "/MediaSegments/" + urlEncode(itemId), "", 6000);
        if (!r.ok()) return out;
        try {
            Json j = Json::parse(r.body);
            for (const Json& s : arrayAt(j, "Items")) {
                MediaSegment seg{str(s, "Type"), ticksToMs(num(s, "StartTicks")), ticksToMs(num(s, "EndTicks"))};
                if (!seg.type.empty() && seg.endMs > seg.startMs) out.push_back(seg);
            }
        } catch (const std::exception&) {
        }
        return out;
    }

    // What this player can play: everything, directly, up to the bitrate. mpv and the Sonica engine decode any
    // container and codec Jellyfin knows, and subtitles stay in the file. When the server must convert (over the
    // bitrate limit), it sends a progressive Matroska stream rather than HLS.
    static Json deviceProfile(int64_t maxBitrate) {
        Json subtitles = Json::array();
        for (const char* f : {"ass", "ssa", "srt", "subrip", "vtt", "webvtt", "pgssub", "pgs", "dvdsub", "dvbsub",
                              "mov_text", "ttml", "sub", "microdvd"})
            subtitles.push_back(Json{{"Format", f}, {"Method", "Embed"}});
        for (const char* f : {"ass", "ssa", "srt", "subrip", "vtt", "webvtt", "sub"})
            subtitles.push_back(Json{{"Format", f}, {"Method", "External"}});
        return Json{
            {"Name", "Finstack"},
            {"MaxStreamingBitrate", maxBitrate},
            {"MaxStaticBitrate", maxBitrate},
            {"MusicStreamingTranscodingBitrate", 320000},
            {"DirectPlayProfiles", Json::array({Json{{"Type", "Video"}}, Json{{"Type", "Audio"}}})},
            {"TranscodingProfiles",
             Json::array({Json{{"Container", "mkv"},
                               {"Type", "Video"},
                               {"VideoCodec", "hevc,h264"},
                               {"AudioCodec", "aac,ac3,eac3,opus,flac,mp3"},
                               {"Protocol", "http"},
                               {"Context", "Streaming"},
                               {"CopyTimestamps", true},
                               {"BreakOnNonKeyFrames", true},
                               {"MaxAudioChannels", "8"}},
                          Json{{"Container", "mp3"},
                               {"Type", "Audio"},
                               {"AudioCodec", "mp3"},
                               {"Protocol", "http"},
                               {"Context", "Streaming"},
                               {"MaxAudioChannels", "2"}}})},
            {"ContainerProfiles", Json::array()},
            {"CodecProfiles", Json::array()},
            {"SubtitleProfiles", subtitles},
        };
    }

    HttpTransport& http_;
    ClientIdentity id_;
};

// Other servers answer these, so discovery can name what it found even before Finstack supports it.
std::optional<ServerInfo> probeOther(HttpTransport& http, const std::string& base) {
    const auto fetch = [&](const std::string& path) {
        HttpRequest req;
        req.url = joinUrl(base, path);
        req.timeoutMs = 5000;
        return http.send(req);
    };
    ServerInfo s;
    s.url = base;
    if (auto r = fetch("/identity"); r.ok() && r.body.find("machineIdentifier") != std::string::npos) {
        try {
            return makePlexConnector(http, ClientIdentity{})->probe(base);
        } catch (const Error&) {
            s.kind = ServerKind::Plex;
            s.name = "Plex Media Server";
            return s;
        }
    }
    if (auto r = fetch("/rest/ping.view?f=json"); r.answered() && r.body.find("subsonic-response") != std::string::npos) {
        try {
            return makeSubsonicConnector(http, ClientIdentity{})->probe(base);
        } catch (const Error&) {
            s.kind = ServerKind::Navidrome;
            s.name = contains(r.body, "navidrome") ? "Navidrome" : "Subsonic server";
            return s;
        }
    }
    if (auto r = fetch("/status"); r.ok() && contains(r.body, "audiobookshelf")) {
        s.kind = ServerKind::Audiobookshelf;
        s.name = "Audiobookshelf";
        return s;
    }
    return std::nullopt;
}

} // namespace

Tab tabForCollection(const std::string& collectionType, const std::string& name) {
    const std::string t = lower(collectionType);
    if (t == "music") return Tab::Music;
    if (t == "books" || t == "audiobooks") return Tab::Books;
    if (t == "photos" || t == "homevideos") return Tab::Photos;
    if (t == "movies" || t == "tvshows" || t == "boxsets" || t == "musicvideos" || t == "trailers" || t == "livetv")
        return Tab::MoviesTv;
    // Mixed content and plain folders: Moonfin's rule for game libraries.
    if (contains(name, "game") || contains(name, "rom") || contains(name, "emulat")) return Tab::Games;
    return Tab::MoviesTv;
}

std::unique_ptr<Connector> makeJellyfinConnector(HttpTransport& http, ClientIdentity identity) {
    return std::make_unique<JellyfinConnector>(http, std::move(identity));
}

ServerInfo discoverServer(HttpTransport& http, const ClientIdentity& identity, const std::string& typed) {
    const auto candidates = candidateServerUrls(typed);
    if (candidates.empty()) throw Error(ErrorCode::InvalidArgument, "Enter a server address");

    auto jellyfin = makeJellyfinConnector(http, identity);
    std::optional<Error> firstNetwork, firstOther;
    for (const auto& base : candidates) {
        try {
            ServerInfo s = jellyfin->probe(base);
            log::info("discover", "Found " + std::string(serverKindName(s.kind)) + " " + s.version + " at " + base);
            return s;
        } catch (const Error& e) {
            log::debug("discover", base + ": " + e.what());
            if (e.code() == ErrorCode::Network) {
                if (!firstNetwork) firstNetwork = e;
                continue;
            }
            if (auto other = probeOther(http, base)) return *other;
            if (!firstOther) firstOther = e;
        }
    }
    if (firstOther)
        throw Error(ErrorCode::Unsupported,
                    "Something answered at that address, but it isn't a media server Finstack knows yet");
    throw Error(ErrorCode::Network, "Couldn't reach a server at \"" + typed + "\". Check the address and that the "
                                    "server is running. (" + std::string(firstNetwork ? firstNetwork->what() : "") + ")");
}

} // namespace finstack
