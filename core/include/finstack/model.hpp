#pragma once

#include <optional>
#include <string>
#include <vector>

// The server-neutral model: every connector turns its server's answers into these, so screens never see a
// server's own format.
namespace finstack {

// The bottom-bar tabs, in bar order. Profile is always shown; the others only when a connected server has that
// kind of content.
enum class Tab { MoviesTv, Music, Books, Games, Photos, Drive, Profile };

const char* tabId(Tab tab);        // "movies_tv", "music", ...
const char* tabTitle(Tab tab);     // "Movies/TV", "Music", ...
std::optional<Tab> tabFromId(const std::string& id);
const std::vector<Tab>& allTabs(); // bar order

enum class ServerKind { Jellyfin, Emby, Plex, Silo, Navidrome, Audiobookshelf, Unknown };

const char* serverKindId(ServerKind kind);      // "jellyfin", ...
const char* serverKindName(ServerKind kind);    // "Jellyfin", ...
ServerKind serverKindFromId(const std::string& id);

struct ServerInfo {
    ServerKind kind = ServerKind::Unknown;
    std::string id;        // the server's own stable id
    std::string name;      // "Andy's Server"
    std::string version;   // "10.11.2"
    std::string product;   // "Jellyfin Server"
    std::string url;       // the address that answered, no trailing slash
};

// One signed-in user on one server.
struct Account {
    std::string id;        // "<serverId>.<userId>": stable across sign-ins
    ServerInfo server;
    std::string userId;
    std::string userName;
    long long createdAt = 0;  // seconds since 1970
};

// What a connector needs to talk to a server as a user.
struct Session {
    ServerInfo server;
    std::string userId;
    std::string token;
};

struct Library {
    std::string accountId;
    std::string id;
    std::string name;
    std::string collectionType;  // the server's own kind ("movies", "tvshows", "music", ...), "" when mixed
    Tab tab = Tab::MoviesTv;     // where it shows up
    std::string imageTag;        // "" when it has no artwork
    int sortIndex = 0;           // the server's order
};

// Who this client is, as servers see it.
struct ClientIdentity {
    std::string clientName = "Finstack";
    std::string clientVersion;
    std::string deviceName;
    std::string deviceId;
};

} // namespace finstack
