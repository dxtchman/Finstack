// Jellyfin (and the servers that speak its API: Silo; Emby in Phase 2).
#include <algorithm>
#include <cctype>

#include "finstack/connector.hpp"
#include "finstack/error.hpp"
#include "finstack/json.hpp"
#include "finstack/log.hpp"
#include "finstack/url.hpp"

namespace finstack {
namespace {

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
    if (r.status == 401 || r.status == 403)
        throw Error(ErrorCode::Auth, "The server refused " + what + " (" + std::to_string(r.status) + ")", r.status);
    if (r.status == 404) throw Error(ErrorCode::NotFound, "The server has no " + what, r.status);
    throw Error(ErrorCode::Http, "The server answered " + std::to_string(r.status) + " to " + what, r.status);
}

class JellyfinConnector : public Connector {
public:
    JellyfinConnector(HttpTransport& http, ClientIdentity identity) : http_(http), id_(std::move(identity)) {}

    ServerKind kind() const override { return ServerKind::Jellyfin; }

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
        if (server.kind == ServerKind::Emby)
            throw Error(ErrorCode::Unsupported, "Emby sign-in arrives in Phase 2");
        if (username.empty()) throw Error(ErrorCode::InvalidArgument, "Enter a username");

        HttpRequest req;
        req.method = "POST";
        req.url = joinUrl(server.url, "/Users/AuthenticateByName");
        req.headers = {{"Accept", "application/json"},
                       {"Content-Type", "application/json"},
                       {"Authorization", authorization("")}};
        req.body = Json{{"Username", username}, {"Pw", password}}.dump();
        HttpResponse r = http_.send(req);
        if (r.status == 401 || r.status == 400)
            throw Error(ErrorCode::Auth, "Wrong username or password", r.status);
        check(r, "the sign-in");
        Json j = parseBody(r, "the sign-in");

        SignInResult out;
        out.server = server;
        out.token = str(j, "AccessToken");
        if (auto u = j.find("User"); u != j.end() && u->is_object()) {
            out.userId = str(*u, "Id");
            out.userName = str(*u, "Name");
        }
        if (out.token.empty() || out.userId.empty())
            throw Error(ErrorCode::Parse, "The server accepted the sign-in but sent no token");
        if (out.userName.empty()) out.userName = username;
        if (auto sid = str(j, "ServerId"); !sid.empty()) out.server.id = sid;
        return out;
    }

    void signOut(const Session& session) override {
        HttpRequest req;
        req.method = "POST";
        req.url = joinUrl(session.server.url, "/Sessions/Logout");
        req.headers = {{"Authorization", authorization(session.token)}};
        req.timeoutMs = 5000;
        http_.send(req);
    }

    std::vector<Library> libraries(const Session& session) override {
        HttpResponse r = get(session, "/UserViews?userId=" + urlEncode(session.userId));
        if (r.status == 404)  // servers older than Jellyfin 10.9
            r = get(session, "/Users/" + urlEncode(session.userId) + "/Views");
        if (r.status == 401) throw Error(ErrorCode::Auth, "The server signed you out. Sign in again.", 401);
        check(r, "library list");
        Json j = parseBody(r, "the library list");

        std::vector<Library> out;
        auto items = j.find("Items");
        if (items == j.end() || !items->is_array()) return out;
        int index = 0;
        for (const Json& item : *items) {
            Library lib;
            lib.id = str(item, "Id");
            lib.name = str(item, "Name");
            lib.collectionType = lower(str(item, "CollectionType"));
            if (lib.id.empty()) continue;
            // Playlists show up inside Music and Movies/TV, not as a library of their own.
            if (lib.collectionType == "playlists") continue;
            lib.tab = tabForCollection(lib.collectionType, lib.name);
            if (auto tags = item.find("ImageTags"); tags != item.end() && tags->is_object())
                lib.imageTag = str(*tags, "Primary");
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

private:
    // MediaBrowser Client="Finstack", Device="...", DeviceId="...", Version="...", Token="..."
    // Values are URL-encoded, which Jellyfin and Emby decode, so names with quotes or commas are safe.
    std::string authorization(const std::string& token) const {
        std::string s = "MediaBrowser Client=\"" + urlEncode(id_.clientName) + "\", Device=\"" +
                        urlEncode(id_.deviceName) + "\", DeviceId=\"" + urlEncode(id_.deviceId) +
                        "\", Version=\"" + urlEncode(id_.clientVersion) + "\"";
        if (!token.empty()) s += ", Token=\"" + token + "\"";
        return s;
    }

    HttpResponse get(const Session& session, const std::string& path) {
        HttpRequest req;
        req.url = joinUrl(session.server.url, path);
        req.headers = {{"Accept", "application/json"}, {"Authorization", authorization(session.token)}};
        return http_.send(req);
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
        s.kind = ServerKind::Plex;
        s.name = "Plex Media Server";
        return s;
    }
    if (auto r = fetch("/rest/ping.view?f=json"); r.answered() && r.body.find("subsonic-response") != std::string::npos) {
        s.kind = ServerKind::Navidrome;
        s.name = contains(r.body, "navidrome") ? "Navidrome" : "Subsonic server";
        return s;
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
    if (t == "movies" || t == "tvshows" || t == "boxsets" || t == "musicvideos" || t == "trailers" ||
        t == "livetv")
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
